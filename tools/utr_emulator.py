#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Эмулятор устройств УТР перегона для проверки АРМ-ШН (ЧКАБ).

Воспроизводит UDP-телеметрию ПРОИЗВОДСТВЕННОЙ прошивки УТР v1.0.3:
ДВОИЧНЫЙ формат udiag v2 — схема формата (2 с) + записи K_OK/N_ON/
I_OI/ZS_OZS/LOGIC (полный пакет 200 мс, изменения чаще; счётчики сбросов
синхронизации, сторож, lock). Текстовый протокол v1.0.x НЕ поддерживается
(снят и в прошивке, и в АРМ).

Сценарии: normal, train, direction, faults, offline; пропуски SEQ для
проверки счётчика потерь.

Использование:
  python3 utr_emulator.py                          # обычный режим, 127.0.0.1:12345
  python3 utr_emulator.py --dest 255.255.255.255   # широковещательно
  python3 utr_emulator.py --scheme arm-shn.json  # УТР из конфига/схемы
  python3 utr_emulator.py --scheme peregon.json  # (секция "scheme" или файл схемы)
  python3 utr_emulator.py --scenario train          # «поезд» по перегону
  python3 utr_emulator.py --fsfb2                   # + обмены FSFB/2
  python3 utr_emulator.py --duration 60             # остановка через 60 с

Интерактивные команды (если stdin — терминал):
  status | list | scenario <имя> | offline <адр> <сек> |
  shunt <адр> <0|1> | fault <адр> <none|cpu|sensors> | quit
"""
import argparse
import json
import math

import socket
import struct
import sys
import threading
import time

CHANS = ["K_OK", "N_ON", "I_OI", "ZS_OZS"]

# Статусы (из прошивки): 0=unkn,1=none,2=+U,3=-U,4=+I мал.,5=-I мал.,6=+I бол.,7=-I бол.
ST_UNKN, ST_NONE, ST_POS_U, ST_NEG_U, ST_POS_I_LO, ST_NEG_I_LO, \
    ST_POS_I_HI, ST_NEG_I_HI = range(8)


def default_modules():
    """Встроенная схема перегона Новая — Маккавеево (как в АРМ-ШН).

    Адреса УТР — линейно слева направо: Ст. Новая — 1, далее по два на
    каждую сигнальную установку, Ст. Маккавеево — 12.
    """
    return [
        {"module": 1, "label": "Ст. Новая — УТР 1"},
        {"module": 2, "label": "С/У № 10 — УТР 1"},
        {"module": 3, "label": "С/У № 10 — УТР 2"},
        {"module": 4, "label": "С/У № 8 — УТР 1"},
        {"module": 5, "label": "С/У № 8 — УТР 2"},
        {"module": 6, "label": "С/У № 6 — УТР 1"},
        {"module": 7, "label": "С/У № 6 — УТР 2"},
        {"module": 8, "label": "С/У № 4 — УТР 1"},
        {"module": 9, "label": "С/У № 4 — УТР 2"},
        {"module": 10, "label": "С/У № 2 — УТР 1"},
        {"module": 11, "label": "С/У № 2 — УТР 2"},
        {"module": 12, "label": "Ст. Маккавеево — УТР 1"},
    ]


def _strip_jsonc(text):
    """Вырезание «//»-комментариев ВНЕ строковых литералов (единый
    конфигурационный файл arm-shn.json написан с пояснениями)."""
    out = []
    i, n = 0, len(text)
    in_str = False
    esc = False
    while i < n:
        c = text[i]
        if in_str:
            out.append(c)
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                in_str = False
            i += 1
            continue
        if c == '"':
            in_str = True
            out.append(c)
            i += 1
            continue
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out)


def load_modules_from_scheme(path):
    """УТР из файла: единый конфигурационный (arm-shn.json, секция
    "scheme") или отдельный файл схемы перегона."""
    with open(path, "r", encoding="utf-8-sig") as f:
        text = f.read()
    cfg = json.loads(_strip_jsonc(text))
    # Единый конфигурационный файл: схема внутри секции "scheme"
    if "objects" not in cfg and "scheme" in cfg:
        cfg = cfg["scheme"]
    mods = []
    for obj in cfg.get("objects", []):
        for u in obj.get("utrs", []):
            mods.append({
                "module": int(u["module"]),
                "label": "%s — %s" % (obj.get("name", "?"),
                                      u.get("label", "УТР")),
            })
    return mods


class UtrSim:
    """Состояние одного эмулируемого УТР."""

    def __init__(self, module, label, idx):
        self.module = module
        self.label = label
        self.idx = idx                    # порядковый номер в цепочке
        self.seq = 1
        self.dev_time = 3600 * 1000 * (1 + idx)   # наработка, мс
        self.ipc_rx = 1000 + idx * 7
        self.offline_until = 0.0          # time.time() до которого молчим
        self.fault = "none"               # none | cpu | sensors
        self.shunt_forced = None          # None | 0 | 1
        self.packets_sent = 0
        # udiag v1.0.3: счётчики сбросов синхронизации
        self.rst_local = idx % 3
        self.rst_remote = 1 if (module % 4 == 0) else 0

    # --- текущие значения каналов ------------------------------------------------
    def channel(self, ci, t, scenario, direction):
        """Возвращает (поля, АЦП или None, есть_ли_АЦП)."""
        f = {
            "HAL_STATUS": ST_NONE, "ETH_STATUS": ST_NONE,
            "HAL_STATE": 0, "ETH_STATE": 0, "STATE": 0, "SETUP": 0,
            "UP": 0, "UG": 0, "LP": 0, "LG": 0, "LD": 0,
            "PVS_A": 0, "NVS_A": 0, "PVS_B": 0, "NVS_B": 0,
        }

        if ci == 0:
            # К/ОК — кодовая цепь: импульсы числового кода
            period = 1.6
            ph = (t / period + self.idx * 0.35) % 1.0
            in_pulse = ph < 0.22
            adc = 0
            if in_pulse:
                adc = int(320 + 40 * math.sin(t * 3 + self.idx))
                state = 3 if direction == "recv" else 9
                f.update({
                    "PVS_A": 1 if direction == "recv" else 0,
                    "NVS_A": 0 if direction == "recv" else 1,
                    "PVS_B": 1 if direction == "recv" else 0,
                    "NVS_B": 0 if direction == "recv" else 1,
                    "HAL_STATUS": ST_POS_I_HI if direction == "recv"
                                  else ST_NEG_I_HI,
                    "STATE": state, "LD": 1,
                })
            elif ph < 0.26:
                adc = int(8 + 4 * math.sin(t + self.idx))
                state = 2 if direction == "recv" else 8
                f.update({"PVS_A": 1, "PVS_B": 1,
                          "HAL_STATUS": ST_POS_U,
                          "STATE": state})
            # сценарий «faults»: противоречивые датчики у УТР 8
            if self.fault == "sensors":
                f["PVS_A"] = 1
                f["NVS_A"] = 1
                f["PVS_B"] = 1
                f["NVS_B"] = 1
            return f, adc, True

        if ci == 1:
            # Н/ОН — цепь смены направления: постоянное напряжение
            pos = (direction == "recv")
            f.update({
                "PVS_A": 1 if pos else 0, "NVS_A": 0 if pos else 1,
                "PVS_B": 1 if pos else 0, "NVS_B": 0 if pos else 1,
                "HAL_STATUS": ST_POS_U if pos else ST_NEG_U,
                "STATE": 1 if pos else 7,
            })
            adc = int(35 + 6 * math.sin(t * 0.7 + self.idx * 2))
            if self.fault == "sensors":
                f["NVS_A"] = 1
            return f, adc, True

        if ci == 2:
            # И/ОИ — цепь извещения: редкие импульсы
            ph = (t / 6.0 + self.idx * 0.5) % 1.0
            if ph < 0.05:
                f.update({"PVS_A": 1, "PVS_B": 1,
                          "HAL_STATUS": ST_POS_U, "STATE": 2, "LP": 1})
            return f, None, False

        # ЗС/ОЗС
        ph = (t / 12.0 + self.idx * 0.3) % 1.0
        if ph < 0.03:
            f.update({"PVS_A": 1, "PVS_B": 1,
                      "HAL_STATUS": ST_POS_U, "STATE": 2})
        if self.fault == "cpu":
            # расхождение двух процессоров
            f["HAL_STATUS"] = ST_POS_U
            f["ETH_STATUS"] = ST_NONE
            f["HAL_STATE"] = 2
            f["ETH_STATE"] = 0
        return f, None, False

    def train_zone(self, t):
        """Позиция «поезда» для сценария train: последовательно по С/У."""
        pos = int(t / 12.0)
        return (self.idx % 12) == (pos % 12)

    # --- сборка строк ---------------------------------------------------------------
    def build_lines(self, t, scenario, direction):
        lines = []
        for ci, ch in enumerate(CHANS):
            f, adc, has_adc = self.channel(ci, t, scenario, direction)
            parts = [
                "TIME=%d" % self.dev_time,
                "MODULE=%d" % self.module,
                "ROLE=A",
                "SEQ=%d" % self.seq,
                "CH=%s" % ch,
            ]
            self.seq += 1
            for k in ("HAL_STATUS", "ETH_STATUS", "HAL_STATE", "ETH_STATE",
                      "STATE", "SETUP"):
                parts.append("%s=%d" % (k, f.get(k, 0)))
            parts.append("UP=%d,UG=%d,LP=%d,LG=%d,LD=%d"
                         % (f["UP"], f["UG"], f["LP"], f["LG"], f["LD"]))
            parts.append("PVS_A=%d,NVS_A=%d,PVS_B=%d,NVS_B=%d"
                         % (f["PVS_A"], f["NVS_A"], f["PVS_B"], f["NVS_B"]))
            if ci == 3:
                parts.append("RPVS_A=0,RNVS_A=0")
            if has_adc:
                parts.append("ADC_A=%d,ADC_B=%d" % (adc, adc))
            shnt = 0
            if self.shunt_forced is not None:
                shnt = self.shunt_forced
            elif scenario == "train" and ci == 0 and self.train_zone(t):
                shnt = 1
            blst = 1 if (scenario == "faults" and self.module == 3
                         and 10 <= (t % 30) < 20) else 0
            if ci == 0:
                parts.append("SHNT=%d,BLST=%d" % (shnt, blst))
            elif ci == 1:
                parts.append("SHNT=%d" % shnt)
            lines.append(",".join(parts))

        # Строка логики
        logic = [
            "TIME=%d" % self.dev_time,
            "MODULE=%d" % self.module,
            "ROLE=A",
            "SEQ=%d" % self.seq,
            "CH=LOGIC",
            "FSM_ID=%d" % (int(t) % 1000),
            "FSM=%d" % (5 if scenario == "direction" else 2),
            "FSM_LINE=%d" % (400 + self.idx),
            "FSFB2_ID=%d" % (int(t) % 1000),
            "FSFB2=4",
            "IPC_RX=%d" % self.ipc_rx,
            "IPC_ER=0",
        ]
        self.seq += 1
        self.ipc_rx += 2
        lines.append(",".join(logic))
        return lines


def build_fsfb2(sn, src_ssty, src_ssid, dst_ssty, dst_ssid, src, dst):
    """Синтетический FSFB/2 BSD-пакет (формат fsfb2_udp_message).

    red.len = sizeof(sig) + sig.len — КАК В ПРОШИВКЕ: sig.len включает
    CRC16, т.е. red.len = размер дейтаграммы − 11 (проверено приёмником
    АРМ-ШН и записью реального трафика).
    """
    body = struct.pack(">IHH", 1000, 16, 0) + struct.pack(">I", 0)
    body += bytes([1, 0, 0, 0, 2, 2, 1, 1])
    com = struct.pack(">BBHH", 1, 0x80, src, dst) + body
    sig = struct.pack(">BH", 1, len(com))
    sig += bytes([src_ssty, src_ssid, src_ssid,
                  dst_ssty, dst_ssid, dst_ssid])
    sig += struct.pack(">QBB", 0, 20, 2)
    total = len(sig) + len(com)
    red = struct.pack(">BHBBBBI", 1, total + 2, src_ssty, src_ssid,
                      dst_ssty, dst_ssid, sn)   # +2: CRC16 в sig.len
    return red + sig + com + b"\x00\x00"


# --- туннель УТР (EtherType 0x892F) — КАК РЕАЛЬНЫЕ УСТРОЙСТВА -------------
# По записи трафика record_utr_2pcs.pcapng (550 кадров, 2 устройства):
#   dst ff:ff:ff:ff:ff:ff, src 00:80:e1:XX:XX:XX (XX = адрес УТР),
#   EtherType 0x892F, 6 байт заголовка: [0x1000|длина IP][счётчик][0x0800],
#   затем IPv4 (контрольные суммы 0) с UDP и текстом телеметрии CRLF.

def build_ip_udp(src_ip, dst_ip, sport, dport, payload, ttl=255):
    """IPv4 + UDP с нулевыми контрольными суммами (как в туннеле УТР)."""
    udp = struct.pack(">HHHH", sport, dport, 8 + len(payload), 0) + payload
    total = 20 + len(udp)
    ip = struct.pack(">BBHHHBBH4s4s", 0x45, 0, total, 0, 0, ttl, 17, 0,
                     socket.inet_aton(src_ip), socket.inet_aton(dst_ip))
    return ip + udp


def utr_sport(module):
    """UDP-порт источника телеметрии УТР (сокет FSFB/2 общий;
    hardcode_cfg.h: нечётные адреса — 20002, чётные — 20001)."""
    return 20002 if module % 2 == 1 else 20001


def build_utr_tunnel_frame(module, inner_ip, seq):
    """Кадр Ethernet туннеля УТР (EtherType 0x892F)."""
    mac = bytes.fromhex("0080e1") + bytes([module & 0xff] * 3)
    len_flag = 0x1000 | len(inner_ip)          # флаги 0x1000 | длина IP
    hdr = struct.pack(">HHH", len_flag, seq & 0xffff, 0x0800)
    return (b"\xff" * 6 + mac + struct.pack(">H", 0x892F)
            + hdr + inner_ip)


# --- udiag v2 — ДВОИЧНАЯ ТЕЛЕМЕТРИЯ ПРОШИВКИ v1.0.3 ----------------------
# Формат по utr_v1.0.3: port/general/udiag/udiag.hpp (v2) и схема
# udp_dbg_schema.hpp. Сообщение: 0xD5 0xB7 02 <type> CRC32 <source u16>
# <seq u16> <time_us u64> + тело. Всё little-endian.

UDIAG_MAGIC = b"\xd5\xb7\x02"
UDIAG_MSG_SCHEMA = 0
UDIAG_MSG_DATA = 1
UDIAG_REC_TIME_MARK = 0xFF

# Перечисления схемы (порядок = enum_id_t udp_dbg_schema.hpp)
UDIAG_ENUMS = [
    ("CH_STATUS", ["unkn", "none", "pos_u", "neg_u",
                   "pos_i_lo", "neg_i_lo", "pos_i_hi", "neg_i_hi"]),
    ("CH_STATE", ["idle",
                  "recv_pos_u", "recv_neg_u", "recv_pos_i_lo",
                  "recv_neg_i_lo", "recv_pos_i_hi", "recv_neg_i_hi",
                  "tran_pos_u", "tran_neg_u", "tran_pos_i_lo",
                  "tran_neg_i_lo", "tran_pos_i_hi", "tran_neg_i_hi"]),
    ("CH_SETUP", ["none", "shnt", "pos", "neg", "pos_blst", "neg_blst"]),
    ("FSM", ["stop", "init", "idle", "exch", "exec", "lock"]),
    ("FSFB2", ["wait_for_bsd", "wait_for_ssr", "wait_for_data",
               "wait_time_resync", "wait_sequence_resync"]),
]

# Поля каналов (имя, тип, bit_offset, bit_width, enum_id); TYPE: 0 uint,
# 1 int, 2 float, 3 string. Порядок = field_id.
UDIAG_CH_FIELDS = [
    ("HAL_STATUS", 0, 0, 8, 0), ("ETH_STATUS", 0, 8, 8, 0),
    ("HAL_STATE", 0, 16, 8, 1), ("ETH_STATE", 0, 24, 8, 1),
    ("STATE", 0, 32, 8, 1), ("SETUP", 0, 40, 8, 2),
    ("UP", 0, 48, 1, None), ("UG", 0, 49, 1, None),
    ("LP", 0, 50, 1, None), ("LG", 0, 51, 1, None),
    ("LD", 0, 52, 1, None), ("SHNT", 0, 53, 1, None),
    ("BLST", 0, 54, 1, None),
    ("PVS_A", 0, 56, 1, None), ("NVS_A", 0, 57, 1, None),
    ("PVS_B", 0, 58, 1, None), ("NVS_B", 0, 59, 1, None),
    ("FB_NC", 0, 60, 1, None), ("FB_NO", 0, 61, 1, None),
    ("RPVS_A", 0, 62, 1, None), ("RNVS_A", 0, 63, 1, None),
    ("ADC_A", 1, 64, 16, None), ("ADC_B", 1, 80, 16, None),
]

# Поля записи LOGIC (поле FSM_ID u32 @0, счётчики сбросов u16, WD/LOCK u8)
UDIAG_LOGIC_FIELDS = [
    ("FSM_ID", 0, 0, 32, None),
    ("RST_LOCAL", 0, 32, 16, None), ("RST_REMOTE", 0, 48, 16, None),
    ("RST_DONE", 0, 64, 16, None),
    ("WD_STATE", 0, 80, 8, 3), ("LOCK_CNT", 0, 88, 8, None),
    ("FSM_LINE", 0, 96, 16, None), ("FSM", 0, 112, 8, 3),
    ("FSFB2", 0, 120, 8, 4), ("FSFB2_ID", 0, 128, 8, None),
]

# Записи: имя, размер постоянной части, поля (имена)
UDIAG_CH_PAYLOAD = 12
UDIAG_CH_PAYLOAD_NO_ADC = 8
UDIAG_LOGIC_PAYLOAD = 17

UDIAG_CH_COMMON = ["HAL_STATUS", "ETH_STATUS", "HAL_STATE", "ETH_STATE",
                    "STATE", "SETUP", "UP", "UG", "LP", "LG", "LD",
                    "FB_NC", "FB_NO", "PVS_A", "NVS_A", "PVS_B", "NVS_B"]
UDIAG_RECORDS = [
    ("K_OK", UDIAG_CH_PAYLOAD,
     UDIAG_CH_COMMON + ["ADC_A", "ADC_B", "SHNT", "BLST"]),
    ("N_ON", UDIAG_CH_PAYLOAD, UDIAG_CH_COMMON + ["ADC_A", "ADC_B", "SHNT"]),
    ("I_OI", UDIAG_CH_PAYLOAD_NO_ADC, UDIAG_CH_COMMON),
    ("ZS_OZS", UDIAG_CH_PAYLOAD_NO_ADC, UDIAG_CH_COMMON + ["RPVS_A", "RNVS_A"]),
    ("LOGIC", UDIAG_LOGIC_PAYLOAD,
     ["FSM_ID", "FSM", "FSM_LINE", "FSFB2_ID", "FSFB2",
      "RST_LOCAL", "RST_REMOTE", "RST_DONE", "WD_STATE", "LOCK_CNT"]),
]


def _udiag_crc32(data):
    """CRC-32 как в udiag.hpp (полином 0xEDB88320, отражённый)."""
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1)) & 0xFFFFFFFF
            crc &= 0xFFFFFFFF
    return crc ^ 0xFFFFFFFF


def build_udiag_schema_body():
    """Тело схемы уТР (как put_schema прошивки): перечисления, поля,
    записи. Поля идут с enum-атрибутом, если он задан."""
    out = bytearray()
    out.append(len(UDIAG_ENUMS))
    for _, names in UDIAG_ENUMS:
        out += struct.pack("<H", len(names))
        for i, nm in enumerate(names):
            out += struct.pack("<i", i)
            out.append(len(nm))
            out += nm.encode("ascii")
    fields = UDIAG_CH_FIELDS + UDIAG_LOGIC_FIELDS
    out += struct.pack("<H", len(fields))
    for nm, ty, off, wid, enum in fields:
        out.append(len(nm))
        out += nm.encode("ascii")
        out.append(ty)
        out += struct.pack("<HH", off, wid)
        attrs = (1 if enum is not None else 0)
        out.append(attrs)
        if enum is not None:
            out += bytes([1, 1, enum])          # ATTR_ENUM, len 1, id
    out.append(len(UDIAG_RECORDS))
    for rid, (nm, payload, fnames) in enumerate(UDIAG_RECORDS):
        out.append(rid)
        out.append(len(nm))
        out += nm.encode("ascii")
        out += struct.pack("<HH", payload, len(fnames))
        for fn in fnames:
            out += struct.pack("<H",
                               [f[0] for f in fields].index(fn))
    return bytes(out)


def build_udiag_header(msg_type, schema_crc, source, seq, time_us):
    hdr = bytearray()
    hdr += UDIAG_MAGIC
    hdr.append(msg_type)
    hdr += struct.pack("<I", schema_crc)
    hdr += struct.pack("<H", source)
    hdr += struct.pack("<H", seq & 0xFFFF)
    hdr += struct.pack("<Q", time_us)
    return bytes(hdr)


def build_udiag_schema_messages(source, seq, time_us, chunk=770):
    """Схема, разбитая на части (как send_udp_debug_schema: часть ≤
    потолка сообщения 800). Возвращает [(bytes, next_seq)]."""
    body = build_udiag_schema_body()
    crc = _udiag_crc32(body)
    name = "UTR %d/A" % source
    parts = (len(body) + chunk - 1) // chunk
    msgs = []
    for part in range(parts):
        piece = body[part * chunk:(part + 1) * chunk]
        payload = bytes([part, parts, len(name)]) + name.encode("ascii") + piece
        msgs.append((build_udiag_header(UDIAG_MSG_SCHEMA, crc, source,
                                        seq, time_us) + payload, seq))
        seq = (seq + 1) & 0xFFFF
    return msgs, seq


def put_udiag_bits(buf, bit_offset, bit_width, value):
    """Запись значения в биты записи (как put_bits прошивки)."""
    left, rest, pos = bit_width, int(value), bit_offset
    while left > 0:
        shift = pos & 7
        take = min(8 - shift, left)
        mask = ((1 << take) - 1) << shift
        buf[pos >> 3] = ((buf[pos >> 3] & ~mask)
                         | ((rest << shift) & mask)) & 0xFF
        rest >>= take
        pos += take
        left -= take


def build_udiag_data_message(source, seq, time_us, records):
    """Сообщение данных: [(rec_id, поля {имя: значение}, time_us|None)].
    Запись с time_us != None получает метку времени перед собой."""
    body = bytearray()
    cur_time = time_us
    for rec_id, fields, t in records:
        if t is not None and t != cur_time:
            body.append(UDIAG_REC_TIME_MARK)
            body += struct.pack("<H", 4)
            body += struct.pack("<I", t & 0xFFFFFFFF)
            cur_time = t
        payload_size = UDIAG_RECORDS[rec_id][1]
        payload = bytearray(payload_size)
        field_defs = UDIAG_CH_FIELDS + UDIAG_LOGIC_FIELDS
        for nm, val in fields.items():
            fd = field_defs[[f[0] for f in field_defs].index(nm)]
            put_udiag_bits(payload, fd[2], fd[3], int(val) & ((1 << 64) - 1))
        body.append(rec_id)
        body += struct.pack("<H", len(payload))
        body += payload
    return build_udiag_header(UDIAG_MSG_DATA, UDIAG_SCHEMA_CRC[source],
                              source, seq, time_us) + bytes(body)


UDIAG_SCHEMA_CRC = {}          # кэш CRC по модулю (после первой сборки)


class Emulator:
    def __init__(self, args):
        self.args = args
        self.modules = (load_modules_from_scheme(args.scheme)
                        if args.scheme else default_modules())
        self.sims = [UtrSim(u["module"], u["label"], i)
                     for i, u in enumerate(self.modules)]
        self.scenario = args.scenario
        self.t0 = time.time()
        self.stop = threading.Event()
        self.tunnel_seq = 0                 # счётчик пакетов туннеля УТР
        # udiag: счётчики сообщений и последние отправленные снимки
        self.udiag_seq = {}
        self.udiag_last_schema = {}
        self.udiag_sent = {}
        for sim in self.sims:
            self.udiag_seq[sim.module] = 1
            self.udiag_sent[sim.module] = None
            if sim.module not in UDIAG_SCHEMA_CRC:
                UDIAG_SCHEMA_CRC[sim.module] = _udiag_crc32(
                    build_udiag_schema_body())
        if args.tunnel:
            # Режим туннеля: кадры Ethernet 0x892F сырым сокетом — как
            # реальные УТР (обычный UDP-сокет их НЕ принимает). Нужен root.
            self.sock = None
            self.raw = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
            self.raw.bind((args.tunnel, 0))
        else:
            self.raw = None
            self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            if args.broadcast or args.dest_ip == "255.255.255.255":
                self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.fsfb2_sn = 1
        self.lock = threading.Lock()

    def send_packet(self, payload, dport, src_module, dst_ip):
        """Отправка пакета: туннелем УТР (0x892F) или обычным UDP."""
        if self.raw is not None:
            self.tunnel_seq += 1
            inner = build_ip_udp("10.250.0.%d" % src_module, dst_ip,
                                 utr_sport(src_module), dport, payload)
            frame = build_utr_tunnel_frame(src_module, inner,
                                           self.tunnel_seq)
            self.raw.send(frame)
        else:
            self.sock.sendto(payload, (self.args.dest_ip, dport))

    # --- udiag v2: двоичная телеметрия v1.0.3 -----------------------------------
    def udiag_channel_fields(self, sim, ci, t, scenario, direction):
        """Поля канала для записи udiag (та же динамика, что и в тексте)."""
        f, adc, _ = sim.channel(ci, t, scenario, direction)
        fields = {
            "HAL_STATUS": f.get("HAL_STATUS", 0),
            "ETH_STATUS": f.get("ETH_STATUS", 0),
            "HAL_STATE": f.get("HAL_STATE", 0),
            "ETH_STATE": f.get("ETH_STATE", 0),
            "STATE": f.get("STATE", 0),
            "SETUP": f.get("SETUP", 0),
            "UP": f.get("UP", 0), "UG": f.get("UG", 0),
            "LP": f.get("LP", 0), "LG": f.get("LG", 0),
            "LD": f.get("LD", 0),
            "PVS_A": f.get("PVS_A", 0), "NVS_A": f.get("NVS_A", 0),
            "PVS_B": f.get("PVS_B", 0), "NVS_B": f.get("NVS_B", 0),
            "FB_NC": 0, "FB_NO": 0,
        }
        if ci == 3:
            fields["RPVS_A"] = 0
            fields["RNVS_A"] = 0
        if adc is not None:
            fields["ADC_A"] = adc
            fields["ADC_B"] = adc
        shnt = 0
        if sim.shunt_forced is not None:
            shnt = sim.shunt_forced
        elif scenario == "train" and ci == 0 and sim.train_zone(t):
            shnt = 1
        blst = 1 if (scenario == "faults" and sim.module == 3
                     and 10 <= (t % 30) < 20) else 0
        if ci == 0:
            fields["SHNT"] = shnt
            fields["BLST"] = blst
        elif ci == 1:
            fields["SHNT"] = shnt
        return fields

    def udiag_snapshot(self, sim, t, scenario, direction):
        """Записи каналов одного УТР (rec_id = индекс в UDIAG_RECORDS)."""
        snaps = []
        for ci in range(4):
            snaps.append(self.udiag_channel_fields(sim, ci, t, scenario,
                                                   direction))
        return snaps

    def send_udiag(self, sim, t, scenario, direction):
        """Схема каждые 2 с; данные: полный пакет раз в interval-ms, между
        ними — только изменившиеся каналы (как send_udp_debug_info)."""
        # Прошивка v1.0.3: source udiag = curr_index (0..N-1), а адрес
        # УТР в сети = index+1. Эмулятор шлёт source = module-1, АРМ-ШН
        # показывает адрес = source+1 — как с реальных УТР.
        m = sim.module
        src_no = m - 1
        time_us = int(sim.dev_time * 1000)
        # Схема — раз в 2 с (UDP_DBG_SCHEMA_PERIOD прошивки)
        if (t - self.udiag_last_schema.get(m, -2.0)) >= 2.0:
            self.udiag_last_schema[m] = t
            msgs, seq = build_udiag_schema_messages(
                src_no, self.udiag_seq[m], int(t * 1e6))
            self.udiag_seq[m] = seq
            for msg, _ in msgs:
                self.send_packet(msg, self.args.port, m, "255.255.255.255")
        # Данные
        snaps = self.udiag_snapshot(sim, t, scenario, direction)
        prev = self.udiag_sent[m]
        full = (prev is None) or (sim.packets_sent % 10 == 0)
        records = []
        for ci, fields in enumerate(snaps):
            if full or (prev is not None
                        and prev[ci] != fields):
                records.append((ci, fields, None))
        # Логика — по «событию» (для эмуляции: раз в полный пакет)
        if full:
            logic = {
                "FSM_ID": int(t) % 1000,
                "FSM": 5 if scenario == "direction" else 2,
                "FSM_LINE": 400 + sim.idx,
                "FSFB2_ID": int(t) % 1000,
                "FSFB2": 0,                  # v1.0.3: обмена нет
                "RST_LOCAL": sim.rst_local,
                "RST_REMOTE": sim.rst_remote,
                "RST_DONE": sim.rst_local + sim.rst_remote,
                "WD_STATE": 2,
                "LOCK_CNT": 1 if scenario == "faults" and m == 9 else 0,
            }
            records.append((4, logic, int(sim.dev_time * 1000)))
        if records:
            msg = build_udiag_data_message(src_no, self.udiag_seq[m],
                                           time_us, records)
            self.udiag_seq[m] = (self.udiag_seq[m] + 1) & 0xFFFF
            self.send_packet(msg, self.args.port, m, "255.255.255.255")
        self.udiag_sent[m] = snaps

    # --- поток передачи -----------------------------------------------------------
    def run(self):
        interval = self.args.interval_ms / 1000.0
        next_t = time.time()
        last_report = time.time()
        tick = 0
        while not self.stop.is_set():
            now = time.time()
            t = now - self.t0
            direction = "recv"
            if self.scenario == "direction":
                cycle = int(t // 40) % 2
                direction = "recv" if cycle == 0 else "tran"

            with self.lock:
                for sim in self.sims:
                    if now < sim.offline_until:
                        continue           # УТР «отключён» — молчим (TTL-тест)
                    # пропуски SEQ для УТР 11 в сценарии faults
                    if self.scenario == "faults" and sim.module == 11 \
                            and sim.packets_sent % 5 == 4:
                        sim.seq += 3
                    # расхождения по сценария faults
                    if self.scenario == "faults" and sim.module == 5:
                        sim.fault = "cpu"
                    elif self.scenario == "faults" and sim.module == 8:
                        sim.fault = "sensors"
                    elif self.scenario != "faults" \
                            and sim.fault in ("cpu", "sensors"):
                        sim.fault = "none"
                    # Двоичная телеметрия udiag v2 (v1.0.3) — единственный
                    # формат: схема каждые 2 с, полный пакет каждые
                    # 200 мс, между ними — только изменившиеся каналы
                    self.send_udiag(sim, t, self.scenario, direction)
                    sim.dev_time += int(interval * 1000)
                    sim.packets_sent += 1

                # Сценарий offline: УТР 6 молчит 30 с каждые 2 мин
                if self.scenario == "offline":
                    for sim in self.sims:
                        if sim.module == 6:
                            cyc = t % 120
                            if cyc < 30:
                                sim.offline_until = now + (30 - cyc)

            if self.args.fsfb2 and tick % 5 == 0 and len(self.sims) >= 2:
                i = (tick // 5) % len(self.sims)
                a = self.sims[i]
                b = self.sims[(i + 1) % len(self.sims)]
                pkt = build_fsfb2(self.fsfb2_sn, 60, 1, 80, 2,
                                   a.module, b.module)
                # Обмен между УТР: одноадресно партнёру (как в прошивке),
                # порт назначения — сокет партнёра (нечётный: 20002, чётный: 20001)
                dst_ip = ("255.255.255.255" if self.raw is None
                          else "10.250.0.%d" % b.module)
                self.send_packet(pkt, utr_sport(b.module), a.module, dst_ip)
                self.fsfb2_sn += 1

            tick += 1
            if self.args.duration > 0 and t >= self.args.duration:
                break
            if now - last_report >= 10.0:
                last_report = now
                self.report()
            next_t += interval
            delay = next_t - time.time()
            if delay > 0:
                time.sleep(delay)
            else:
                next_t = time.time()
        self.report()

    def report(self):
        with self.lock:
            up = sum(1 for s in self.sims if time.time() >= s.offline_until)
            heads = ", ".join("%d:%d" % (s.module, s.packets_sent)
                              for s in self.sims[:5])
            print("[%.1f с] сценарий=%s  УТР в сети: %d/%d  пакетов: %s..."
                  % (time.time() - self.t0, self.scenario, up,
                     len(self.sims), heads))

    # --- интерактивные команды ------------------------------------------------------
    def command_loop(self):
        print("Команды: status | list | scenario <имя> | offline <адр> <сек>"
              " | shunt <адр> <0|1> | fault <адр> <none|cpu|sensors> | quit")
        while not self.stop.is_set():
            try:
                line = input()
            except EOFError:
                return
            cmd = line.strip().split()
            if not cmd:
                continue
            with self.lock:
                if cmd[0] == "quit":
                    self.stop.set()
                    return
                if cmd[0] == "status":
                    self.report()
                elif cmd[0] == "list":
                    for s in self.sims:
                        print("  адрес %2d  %-28s пакетов %d"
                              % (s.module, s.label, s.packets_sent))
                elif cmd[0] == "scenario" and len(cmd) > 1:
                    if cmd[1] in ("normal", "train", "direction", "faults",
                                  "offline"):
                        self.scenario = cmd[1]
                        print("сценарий: %s" % self.scenario)
                    else:
                        print("нет такого сценария: %s" % cmd[1])
                elif cmd[0] == "offline" and len(cmd) > 2:
                    for s in self.sims:
                        if s.module == int(cmd[1]):
                            s.offline_until = time.time() + float(cmd[2])
                            print("УТР %d молчит %s с" % (s.module, cmd[2]))
                elif cmd[0] == "shunt" and len(cmd) > 2:
                    for s in self.sims:
                        if s.module == int(cmd[1]):
                            s.shunt_forced = int(cmd[2])
                            print("УТР %d: шунт=%s" % (s.module, cmd[2]))
                elif cmd[0] == "fault" and len(cmd) > 2:
                    for s in self.sims:
                        if s.module == int(cmd[1]):
                            s.fault = cmd[2]
                            print("УТР %d: неисправность=%s"
                                  % (s.module, cmd[2]))
                else:
                    print("неизвестная команда")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Эмулятор УТР для проверки АРМ-ШН (ЧКАБ)")
    parser.add_argument("--scheme", help="файл JSON: единый конфиг "
                        "(arm-shn.json, схема из секции \"scheme\") или "
                        "отдельная схема перегона")
    parser.add_argument("--dest", default="127.0.0.1:12345",
                        help="адрес:порт АРМ-ШН (по умолчанию 127.0.0.1:12345;"
                             " для реальной сети 255.255.255.255:12345)")
    parser.add_argument("--interval-ms", type=int, default=200,
                        help="период полного пакета, мс (по умолчанию 200)")
    parser.add_argument("--scenario", default="normal",
                        choices=["normal", "train", "direction", "faults",
                                 "offline"],
                        help="сценарий работы перегона")
    parser.add_argument("--duration", type=float, default=0,
                        help="длительность, с (0 — бесконечно)")
    parser.add_argument("--fsfb2", action="store_true",
                        help="дополнительно слать обмены FSFB/2 (порт 20001)")
    parser.add_argument("--fsfb2-port", type=int, default=20001)
    parser.add_argument("--broadcast", action="store_true",
                        help="включить флаг SO_BROADCAST")
    parser.add_argument("--tunnel", metavar="IFACE", default=None,
                        help="режим туннеля УТР: слать кадры Ethernet "
                             "EtherType 0x892F сырым сокетом AF_PACKET на "
                             "интерфейсе (КАК РЕАЛЬНЫЕ УТР; нужен root) — "
                             "обычный UDP при этом не используется")
    args = parser.parse_args()

    if ":" in args.dest:
        args.dest_ip, p = args.dest.rsplit(":", 1)
        args.port = int(p)
    else:
        args.dest_ip, args.port = args.dest, 12345
    if args.tunnel and args.fsfb2_port:
        pass  # порт FSFB/2 в режиме туннеля берётся из сокета партнёра

    try:
        emu = Emulator(args)
    except PermissionError:
        print("ОШИБКА: режим --tunnel требует прав на сырой сокет "
              "(запустите через sudo)")
        sys.exit(1)
    except OSError as e:
        print("ОШИБКА: не удалось открыть интерфейс %s: %s"
              % (args.tunnel, e))
        sys.exit(1)
    print("Эмулятор УТР: %d устройств (%s) → %s, сценарий «%s»%s"
          % (len(emu.sims),
             ", ".join(str(s.module) for s in emu.sims),
             ("туннель 0x892F на %s" % args.tunnel) if args.tunnel
             else "%s:%d" % (args.dest_ip, args.port),
             args.scenario,
             ", udiag v2"))
    interactive = sys.stdin.isatty()
    try:
        if interactive:
            th = threading.Thread(target=emu.command_loop, daemon=True)
            th.start()
        emu.run()
    except KeyboardInterrupt:
        pass
    print("Эмулятор остановлен")
