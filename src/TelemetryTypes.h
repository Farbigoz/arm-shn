#pragma once

// Модель данных телеметрии УТР — ДВОИЧНЫЙ формат udiag v2 прошивки
// v1.0.3 (utr_v1.0.3: port/general/udiag/udiag.hpp, udp_dbg_schema.hpp;
// отправка — a_stm32f407/main.cpp). Прежний ТЕКСТОВЫЙ протокол v1.0.x
// (строки «TIME=…,CH=…» через CR/LF и ручной диалект core.hpp) ПОДДЕРЖКИ
// НЕ ИМЕЕТ. Обмен FSFB/2 из прошивки удалён; запись LOGIC несёт счётчики
// сбросов синхронизации RST_LOCAL/RST_REMOTE/RST_DONE, WD_STATE, LOCK_CNT.
//
// УДИАГ v2: порт 12345, пакет начинается с магии 0xD5 0xB7 — см. Udiag.h. Канальные записи K_OK/
// N_ON/I_OI/ZS_OZS несут ТЕ ЖЕ поля (HAL/ETH_STATUS, STATE, SETUP, UP/
// UG/LP/LG/LD, PVS/NVS обоих процессоров, АЦП, RPVS/RNVS у ЗС/ОЗС),
// запись LOGIC — FSM_ID/FSM/FSM_LINE/FSFB2_ID/FSFB2 и счётчики
// RST_LOCAL/RST_REMOTE/RST_DONE/WD_STATE/LOCK_CNT (значения на момент
// отправки, не события). Разбор строго по схеме, присланной устройством.
//
// ВЫХОДЫ UP/UG/LP/LG — это «намерение» io_setup прошивки, причём
// СКРЕЩЕННО (utr_io::process): HL=+ → UP, LL=− → UG, HL_O=−(!) → LP,
// LL_O=+(!) → LG, LINE_DIR → LD. Иными словами, при формировании «+»:
// UP=1 LG=1; при формировании «−»: UG=1 LP=1.
//
// Счётчики сбросов (utr_t::diag_t): LOCAL — свой сторож цикла, REMOTE —
// запрос соседнего процессора, DONE — выполнено сбросов. WD_STATE —
// состояние, в котором автомат застал сторож в последний раз. LOCK_CNT —
// счётчик входов в состояние lock.
//
// ЗНАЧЕНИЯ (перечисления utr_ch_t прошивки, передаются числами):
//   * статус  (HAL_STATUS/ETH_STATUS): 0=unkn 1=none 2=+U 3=−U
//     4=+I мал. 5=−I мал. 6=+I бол. 7=−I бол.;
//   * состояние (STATE): 0=idle; 1..6 = recv_{pos,neg}_{u,i_lo,i_hi};
//     7..12 = tran_{pos,neg}_{u,i_lo,i_hi} (7 = state − 6);
//   * режим (SETUP): 0=none 1=shnt 2=pos 3=neg 4=pos_blst 5=neg_blst;
//   * FSM (логика): 0=stop 1=init 2=idle 3=exch 4=fsfb 5=exec 6=lock;
//   * датчики PVS/NVS, АЦП ±2048 (ступени прошивки 50/300).

#include <QString>
#include <QMetaType>
#include <cstdint>

namespace utr {

// Индексы каналов УТР
enum ChannelIndex {
    ChKOk   = 0, // К/ОК  (кодовая цепь)
    ChNOn   = 1, // Н/ОН  (цепь смены направления)
    ChIOi   = 2, // И/ОИ  (цепь извещения)
    ChZsOzs = 3, // ЗС/ОЗС
    ChCount = 4
};

inline const char *channelKey(int ch) {
    switch (ch) {
        case ChKOk:   return "K_OK";
        case ChNOn:   return "N_ON";
        case ChIOi:   return "I_OI";
        case ChZsOzs: return "ZS_OZS";
    }
    return "??";
}

inline QString channelName(int ch) {
    switch (ch) {
        case ChKOk:   return QStringLiteral("К/ОК");
        case ChNOn:   return QStringLiteral("Н/ОН");
        case ChIOi:   return QStringLiteral("И/ОИ");
        case ChZsOzs: return QStringLiteral("ЗС/ОЗС");
    }
    return QStringLiteral("??");
}

// Статус канала (значение полей HAL_STATUS/ETH_STATUS телеметрии)
enum ChStatus {
    StUnkn = 0, // неопределено
    StNone = 1, // нет сигнала
    StPosU = 2, // +напряжение
    StNegU = 3, // −напряжение
    StPosILo = 4, // +ток малый
    StNegILo = 5, // −ток малый
    StPosIHi = 6, // +ток большой
    StNegIHi = 7  // −ток большой
};

inline QString statusName(int s) {
    switch (s) {
        case StUnkn:   return QStringLiteral("неопр.");
        case StNone:   return QStringLiteral("нет");
        case StPosU:   return QStringLiteral("+U");
        case StNegU:   return QStringLiteral("−U");
        case StPosILo: return QStringLiteral("+I мал.");
        case StNegILo: return QStringLiteral("−I мал.");
        case StPosIHi: return QStringLiteral("+I бол.");
        case StNegIHi: return QStringLiteral("−I бол.");
    }
    return QString::number(s);
}

// Режим канала (SETUP)
enum ChSetup {
    SuNone    = 0,
    SuShnt    = 1, // шунт
    SuPos     = 2, // +формирование
    SuNeg     = 3, // −формирование
    SuPosBlst = 4, // +балласт
    SuNegBlst = 5  // −балласт
};

inline QString setupName(int s) {
    switch (s) {
        case SuNone:    return QStringLiteral("нет");
        case SuShnt:    return QStringLiteral("шунт");
        case SuPos:     return QStringLiteral("+форм.");
        case SuNeg:     return QStringLiteral("−форм.");
        case SuPosBlst: return QStringLiteral("+балласт");
        case SuNegBlst: return QStringLiteral("−балласт");
    }
    return QString::number(s);
}

// Направление работы канала (из STATE)
enum Direction { DirNone = 0, DirRecv = 1, DirTran = 2 };

inline Direction directionOfState(int state) {
    if (state >= 1 && state <= 6)  return DirRecv; // считывает
    if (state >= 7 && state <= 12) return DirTran; // формирует
    return DirNone;
}

inline QString stateName(int state) {
    const Direction d = directionOfState(state);
    const int s = (state >= 7) ? state - 6 : state; // остаток кодирует подстатус
    QString sub;
    switch (s) {
        case 1: sub = QStringLiteral("U");     break;
        case 2: sub = QStringLiteral("U");     break; // см. прошивку: recv_pos_u/neg_u…
        case 3: sub = QStringLiteral("I мал."); break;
        case 4: sub = QStringLiteral("I мал."); break;
        case 5: sub = QStringLiteral("I бол."); break;
        case 6: sub = QStringLiteral("I бол."); break;
        default: sub = QStringLiteral("—");     break;
    }
    if (d == DirRecv) return QStringLiteral("считыв. ") + sub;
    if (d == DirTran) return QStringLiteral("формир. ") + sub;
    return QStringLiteral("покой");
}

// Ступень тока
enum CurrentLevel { CurNone = 0, CurLo = 1, CurHi = 2, CurUnknown = 3 };

// Снимок одного канала УТР
struct ChannelData {
    int      seq       = 0;      // SEQ строки
    quint32  devTime   = 0;      // TIME (наработка устройства, мс)
    int      halStatus = 0;      // статус, измеренный локальным процессором
    int      ethStatus = 0;      // статус, полученный от второго процессора
    int      halState  = 0;      // состояние локальное
    int      ethState  = 0;      // состояние удалённое
    int      state     = 0;      // итоговое состояние (0..12)
    int      setup     = 0;      // режим (SETUP)
    bool     up = false, ug = false, lp = false, lg = false, ld = false;
    bool     pvsA = false, nvsA = false, pvsB = false, nvsB = false;
    bool     rawPvs = false, rawNvs = false;      // только ЗС/ОЗС
    int      adcA = 0, adcB = 0;                  // АЦП тока (только К/ОК, Н/ОН)
    bool     hasAdc = false;
    bool     shnt = false, blst = false;
    // Прошивка v1.0.3 НЕ шлёт ETH_STATUS/HAL_STATE/ETH_STATE (поля
    // закомментированы в send_udp_debug_info, см. main.cpp:628): они
    // всегда 0. Признак hasEth — «прошивка реально шлёт поля второго
    // процессора» (v1.0.4+): без него сравнение HAL/ETH не выполняется.
    bool     hasEth = false;

    bool operator==(const ChannelData &o) const {
        return seq == o.seq && devTime == o.devTime
            && halStatus == o.halStatus && ethStatus == o.ethStatus
            && halState == o.halState && ethState == o.ethState
            && state == o.state && setup == o.setup
            && up == o.up && ug == o.ug && lp == o.lp && lg == o.lg && ld == o.ld
            && pvsA == o.pvsA && nvsA == o.nvsA && pvsB == o.pvsB && nvsB == o.nvsB
            && rawPvs == o.rawPvs && rawNvs == o.rawNvs
            && adcA == o.adcA && adcB == o.adcB && hasAdc == o.hasAdc
            && shnt == o.shnt && blst == o.blst && hasEth == o.hasEth;
    }
    bool operator!=(const ChannelData &o) const { return !(*this == o); }

    // --- производные показатели -------------------------------------------
    bool hasVoltage() const { return pvsA || nvsA || pvsB || nvsB; }
    bool hasSensorFault() const { return (pvsA || pvsB) && (nvsA || nvsB); }
    int  polarity() const {          // +1 / −1 / 0 / 2 — противоречие
        const bool p = pvsA || pvsB, n = nvsA || nvsB;
        if (p && n) return 2;
        if (p) return 1;
        if (n) return -1;
        return 0;
    }
    Direction direction() const { return directionOfState(state); }
    // Расхождение процессоров — только когда оба поля реально приходят
    bool mismatch2cpu() const {
        return hasEth && (halStatus != ethStatus || halState != ethState);
    }
};

// Снимок УТР целиком
struct UtrData {
    int module = 0;                // MODULE = номер модуля (последний октет IP 10.250.0.x)
    QString deviceName;            // имя устройства из схемы udiag («UTR 0/A»)
    ChannelData ch[ChCount];
    // Раунд 44 (П2): диагностика портов ВОЛС по HSR-тегу кадров
    // (hsr.laneid). Раунд 46 (инверсия laneid): laneid 0 = порт
    // ВОЛС 2 (LANE_B), laneid 1 = порт ВОЛС 1 (LANE_A); индексы
    // массива — ПОРТЫ: laneAliveMs[0] = ВОЛС 1, [1] = ВОЛС 2
    // (локальные часы последнего кадра в этот порт; 0 — кадров
    // не было). Порт без данных дольше TTL рисуется КРАСНЫМ,
    // как и линия ВОЛС
    quint64 laneAliveMs[2] = {0, 0};
    // Скорость приёма (для панели): пакетов за последние 5 с
    quint64 ppsWindow = 0;         // замер окна скорости
    quint64 ppsMark = 0;            // packets на начало окна
    qint64  ppsMarkMs = 0;          // стена начала окна
    quint64 lastUpdateMs = 0;      // локальное (или архивное) время приёма
    int     lastSeq = 0;           // последний SEQ (для контроля потерь)
    qint64  seqLost = 0;           // потеряно сообщений/строк телеметрии
    quint64 packets  = 0;          // принято пакетов
    quint32 devTimeMs = 0;         // наработка устройства из заголовка udiag
    int     udiagLastSeq = 0;     // SEQ последнего сообщения udiag
    // Данные строки CH=LOGIC / записи LOGIC
    int fsmId = 0, fsm = 0, fsmLine = 0;
    // udiag v1.0.3: счётчики синхронизации (utr_t::diag_t)
    quint32 rstLocal = 0, rstRemote = 0, rstDone = 0;
    int  wdState = 0;                     // состояние FSM, застал сторож
    int  lockCnt = 0;                     // счётчик входов в lock
    bool hasLogic = false;
    bool hasResets = false;               // udiag-поля сбросов пришли

    // Шлёт ли хоть один канал поля ETH (v1.0.4+): если нет, контроль
    // 2CPU неприменим («н/д» в сводке)
    bool has2cpuData() const {
        for (int i = 0; i < ChCount; ++i)
            if (ch[i].hasEth)
                return true;
        return false;
    }

    bool channelEquals(int idx, const ChannelData &c) const {
        return idx >= 0 && idx < ChCount && ch[idx] == c;
    }
    bool mismatch2cpu() const {
        for (int i = 0; i < ChCount; ++i)
            if (ch[i].mismatch2cpu()) return true;
        return false;
    }
    quint32 maxDevTime() const {
        quint32 t = 0;
        for (int i = 0; i < ChCount; ++i) t = qMax(t, ch[i].devTime);
        return t;
    }
};

// Активность УТР (TTL)
// Раунд 44 (П2): жив ли порт ВОЛС (индекс 0 — порт ВОЛС 1,
// 1 — порт ВОЛС 2): кадры в этот порт приходят позже TTL
// (или их не было вовсе). laneid из HSR-тега инвертирован
// в индекс порта при записи (Раунд 46: laneid 0 = ВОЛС 2)
inline bool laneAlive(const UtrData &d, int lane, quint64 nowMs, int ttlMs) {
    const quint64 last = d.laneAliveMs[lane];
    if (last == 0)
        return false;
    if (last >= nowMs)
        return true;
    return (nowMs - last) <= quint64(ttlMs);
}

inline bool utrAlive(const UtrData &d, quint64 nowMs, int ttlMs) {
    if (d.lastUpdateMs == 0)
        return false;
    // Данные «из будущего» (метка времени новее текущих часов) встречаются
    // сразу после перемотки архива: применённая запись свежее, чем позиция
    // часов на момент проверки. Такая запись считается свежей — без этой
    // проверки беззнаковая разность времени переполнялась бы и «убивала»
    // живой модуль на время перемотки.
    if (d.lastUpdateMs >= nowMs)
        return true;
    return (nowMs - d.lastUpdateMs) <= quint64(ttlMs);
}

// Форматирование наработки устройства
inline QString uptimeString(quint32 ms) {
    const quint32 s = ms / 1000;
    const quint32 days = s / 86400;
    const quint32 hh = (s % 86400) / 3600;
    const quint32 mm = (s % 3600) / 60;
    const quint32 ss = s % 60;
    if (days > 0)
        return QString::number(days) + QStringLiteral("д ")
             + QString::asprintf("%02d:%02d:%02d", hh, mm, ss);
    return QString::asprintf("%02d:%02d:%02d", hh, mm, ss);
}

// Названия состояний FSM УТР (из utr_t::fsm_state_t)
inline QString fsmName(int s) {
    switch (s) {
        case 0: return QStringLiteral("stop");
        case 1: return QStringLiteral("init");
        case 2: return QStringLiteral("idle");
        case 3: return QStringLiteral("exch");
        case 4: return QStringLiteral("fsfb");
        case 5: return QStringLiteral("exec");
        case 6: return QStringLiteral("lock");
    }
    return QString::number(s);
}


} // namespace utr

Q_DECLARE_METATYPE(utr::UtrData)
