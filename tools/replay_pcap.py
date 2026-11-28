#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Отправка Ethernet-кадров из записи Wireshark (pcapng/pcap) на сетевой
интерфейс сырым сокетом AF_PACKET — воспроизведение трафика УТР «как с
устройств».

Назначение: проверка приёма АРМ-ШН на РАБОЧЕЙ машине до выезда на перегон.
Запись, сделанная на реальной сети УТР (например, record_utr_2pcs.pcapng),
отправляется в сеть АРМ — программа должна показать устройства «живыми»
(туннель 0x892F принимается сырым сокетом, см. config/arm-shn.json,
ключ network.raw_capture).

Требует прав root (сырой сокет):
    sudo python3 replay_pcap.py --iface eth1 record_utr_2pcs.pcapng

Пример (два компьютера, соединённые кабелем, или пара veth на одной машине):
    # машина АРМ: запустите arm-shn (адаптер — интерфейс к «сети УТР»)
    # вторая машина: sudo python3 replay_pcap.py --iface eth1 запись.pcapng

Аргументы:
    файл pcapng/pcap              — запись трафика (обязательный)
    --iface ИМЯ                   — интерфейс отправки (обязательный)
    --speed N                     — ускорение воспроизведения (2 = вдвое
                                    быстрее; 0 — без пауз, максимум)
    --count N                     —повторить запись N раз (0 — бесконечно)
    --only-tunnel                 — слать только кадры туннеля УТР (0x892F)
"""

import argparse
import socket
import struct
import sys
import time


# --- чтение pcapng / pcap (linktype Ethernet) -------------------------------

def read_frames(path):
    """Ethernet-кадры из pcapng или классического pcap."""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 24:
        raise SystemExit("файл слишком мал (нет заголовка)")
    if data[0:4] == b"\x0a\x0d\x0d\x0a":
        return _read_pcapng(data)
    first = struct.unpack("<I", data[0:4])[0]
    if first in (0xA1B2C3D4, 0xA1B23C4D, 0xD4C3B2A1, 0x4D3CB2A1):
        return _read_classic(data)
    raise SystemExit("файл не является записью pcap/pcapng (Wireshark/Tcpdump)")


def _read_pcapng(data):
    if data[8:12] == b"\x4d\x3c\x2b\x1a":
        end = "<"       # little-endian файл (Wireshark на x86/ARM)
    elif data[8:12] == b"\x1a\x2b\x3c\x4d":
        end = ">"
    else:
        raise SystemExit("pcapng: неизвестная магия порядка байт")
    frames = []
    linktypes = {}
    next_if = 0
    pos = 0
    while pos + 12 <= len(data):
        btype, blen = struct.unpack(end + "II", data[pos:pos + 8])
        if blen < 12 or pos + blen > len(data):
            break
        if btype == 1 and pos + 16 <= len(data):            # IDB
            lt = struct.unpack(end + "H", data[pos + 8:pos + 10])[0]
            linktypes[next_if] = lt
            next_if += 1
        elif btype == 6 and blen >= 32:                     # EPB
            ifid, _, _, incl, _ = struct.unpack(
                end + "IIIII", data[pos + 8:pos + 28])
            off = pos + 28
            if linktypes.get(ifid) == 1 and incl >= 14 \
                    and off + incl <= pos + blen - 4:
                frames.append(data[off:off + incl])
        pos += blen
    return frames


def _read_classic(data):
    magic = struct.unpack("<I", data[0:4])[0]
    if magic not in (0xA1B2C3D4, 0xA1B23C4D):
        raise SystemExit("pcap: big-endian файл не поддерживается "
                         "(пересохраните в Wireshark)")
    if struct.unpack("<H", data[20:22])[0] != 1:
        raise SystemExit("pcap: linktype не Ethernet")
    frames = []
    pos = 24
    while pos + 16 <= len(data):
        incl = struct.unpack("<I", data[pos + 8:pos + 12])[0]
        pos += 16
        if pos + incl > len(data):
            break
        if incl >= 14:
            frames.append(data[pos:pos + incl])
        pos += incl
    return frames


def read_timestamps(path):
    """Метки времени кадров в СЕКУНДАХ (для соблюдения pacing'а записи).

    Разрешение меток берётся из опции if_tsresol блока IDB (по умолчанию
    6 — микросекунды; Wireshark на Windows пишет 3 — миллисекунды).
    """
    with open(path, "rb") as f:
        data = f.read()
    ts = []
    if data[0:4] == b"\x0a\x0d\x0d\x0a":
        end = "<" if data[8:12] == b"\x4d\x3c\x2b\x1a" else ">"
        pos = 0
        resol = 6                                # 10^-6 по умолчанию
        while pos + 12 <= len(data):
            btype, blen = struct.unpack(end + "II", data[pos:pos + 8])
            if blen < 12 or pos + blen > len(data):
                break
            if btype == 1 and blen >= 16:        # IDB: опции после 16 байт
                # тело IDB: linktype u16 + reserved u16 + snaplen u32 = 8,
                # т.е. опции начинаются в pos+16 (pos+8 — тело + 8 фикс.)
                off = pos + 16
                while off + 4 <= pos + blen - 4:
                    code, olen = struct.unpack(end + "HH",
                                               data[off:off + 4])
                    if code == 0:
                        break                     # opt_endofopt
                    if off + 4 + olen > pos + blen:
                        break
                    if code == 9 and olen >= 1:   # if_tsresol
                        r = data[off + 4]
                        if r < 16:
                            resol = r             # степень десяти
                    off += 4 + ((olen + 3) & ~3)   # выравнивание опции на 4
            elif btype == 6 and blen >= 32:      # EPB
                hi, lo = struct.unpack(end + "II", data[pos + 12:pos + 20])
                ts.append(((hi << 32) | lo) / float(10 ** resol))
            pos += blen
    else:
        pos = 24
        while pos + 16 <= len(data):
            sec, usec = struct.unpack("<II", data[pos:pos + 8])
            ts.append(sec + usec / 1e6)
            incl = struct.unpack("<I", data[pos + 8:pos + 12])[0]
            pos += 16 + incl
    return ts


def frame_is_utr_tunnel(fr):
    """Кадр туннеля УТР: EtherType 0x892F."""
    return len(fr) >= 14 and struct.unpack(">H", fr[12:14])[0] == 0x892F


def main():
    ap = argparse.ArgumentParser(
        description="Воспроизведение записи Wireshark на сетевом интерфейсе "
                    "(проверка приёма АРМ-ШН без железа)")
    ap.add_argument("pcap", help="файл записи pcapng/pcap")
    ap.add_argument("--iface", required=True,
                    help="интерфейс отправки (например, eth1)")
    ap.add_argument("--speed", type=float, default=1.0,
                    help="ускорение (2 — вдвое быстрее, 0 — без пауз)")
    ap.add_argument("--count", type=int, default=1,
                    help="повторов записи (0 — бесконечно)")
    ap.add_argument("--only-tunnel", action="store_true",
                    help="отправлять только кадры туннеля УТР (0x892F)")
    args = ap.parse_args()

    frames = read_frames(args.pcap)
    ts = read_timestamps(args.pcap)
    if not frames:
        raise SystemExit("в записи нет Ethernet-кадров")
    send_idx = list(range(len(frames)))
    if args.only_tunnel:
        send_idx = [i for i in send_idx if frame_is_utr_tunnel(frames[i])]
        if not send_idx:
            raise SystemExit("в записи нет кадров туннеля УТР (0x892F)")
    tunnel_n = sum(1 for i in send_idx if frame_is_utr_tunnel(frames[i]))

    try:
        raw = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    except PermissionError:
        raise SystemExit("нужен root: sudo python3 replay_pcap.py ...")
    try:
        raw.bind((args.iface, 0))
    except OSError as e:
        raise SystemExit("интерфейс %s: %s" % (args.iface, e))

    print("Запись: %s" % args.pcap)
    print("Кадров к отправке: %d (туннель УТР 0x892F: %d), интерфейс: %s"
          % (len(send_idx), tunnel_n, args.iface))
    print("Скорость: %s, повторов: %s"
          % (args.speed if args.speed > 0 else "максимум",
             args.count if args.count > 0 else "∞"))

    repeat = 0
    while args.count == 0 or repeat < args.count:
        prev_wall = time.monotonic()
        for n, i in enumerate(send_idx):
            if args.speed > 0 and n > 0 and i < len(ts) and (i - 1) < len(ts):
                # пауза между кадрами по записи (в секундах), с ускорением;
                # большие разрывы (паузы в записи) — без пауз
                gap = (ts[i] - ts[i - 1]) / args.speed
                if 0 < gap < 5.0:
                    now = time.monotonic()
                    if now - prev_wall < gap:
                        time.sleep(gap - (now - prev_wall))
                prev_wall = time.monotonic()
            raw.send(frames[i])
        print("проход %d: отправлено %d кадров" % (repeat + 1, len(send_idx)))
        repeat += 1
    print("Готово")


if __name__ == "__main__":
    main()
