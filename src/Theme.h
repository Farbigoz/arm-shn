#pragma once

// Цветовая тема АРМ-ШН: тёмная («тёмный пульт») и светлая. Переключение
// на лету — меню «Вид → Тема»: мнемосхема, графики и панели перекрашиваются
// немедленно, выбор сохраняется в настройках приложения.
//
// Семейство шрифта выбирается явно из установленных в системе, чтобы
// кириллица и служебные символы (№, ±, —, ·) гарантированно отображались
// на любой платформе (Windows/Qt5/Qt6) без «кракозябр».
#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QString>
#include <QStringList>

namespace Theme {

// Текущая тема (меню «Вид → Тема»)
inline bool s_light = false;
inline bool isLight() { return s_light; }

// Фон и панели
inline QColor Bg, Panel, PanelHi, Frame, Grid, BlockBg, LegendBg, PlotBg;
// Текст
inline QColor Text, TextDim, TextDark;
// Сигнальные цвета
inline QColor Ok, Fiber, Magenta, Err, Info, Brown, Line, Muted, Warn;
// Элементы мнемографики
inline QColor ChanBg, CellBg, CrossBg, ArmWire, ArmBoxBg, UnconfigFrame,
               PortEdge, PortGlow, IconOff;

// Задать тему (вызывать до первого использования цветов).
inline void setLight(bool on)
{
    s_light = on;
    if (!on) {
        // Тёмная тема (исходная, «пультовая»)
        Bg       = QColor(0x13, 0x17, 0x1c); // фон сцены
        Panel    = QColor(0x1e, 0x25, 0x30); // корпус устройств
        PanelHi  = QColor(0x24, 0x2e, 0x3b); // подсветка заголовков
        Frame    = QColor(0x3f, 0x4c, 0x5e); // обычная рамка
        Grid     = QColor(0x1a, 0x20, 0x28); // сетка сцены
        BlockBg  = QColor(0x1a, 0x20, 0x28); // кубики схем направления
        LegendBg = QColor(0x1a, 0x20, 0x28, 210); // легенда
        PlotBg   = QColor(0x18, 0x1d, 0x24); // поле графика
        Text     = QColor(0xd8, 0xde, 0xe6);
        TextDim  = QColor(0x8f, 0xa0, 0xb3);
        TextDark = QColor(0x0e, 0x12, 0x16); // текст на цветных подложках
        Ok      = QColor(0x46, 0xb4, 0x50); // норма
        Fiber   = QColor(0xe8, 0xc4, 0x37); // ВОЛС (жёлтый)
        Magenta = QColor(0xe0, 0x40, 0xfb); // нет данных / TTL
        Err     = QColor(0xef, 0x53, 0x50); // ошибка/неисправность
        Info    = QColor(0x4a, 0x9e, 0xff); // малый ток (синий)
        Brown   = QColor(0xd2, 0x8a, 0x4a); // большой ток (коричневый)
        Line    = QColor(0x64, 0x74, 0x88); // вспомогательные линии
        Muted   = QColor(0x55, 0x5f, 0x6d); // признак «отсутствует»
        Warn    = QColor(0xe8, 0xc4, 0x37); // предупреждение (жёлтый)
        ChanBg      = QColor(0x1a, 0x21, 0x2a); // фон строки канала
        CellBg      = QColor(0x22, 0x2a, 0x34); // фон ячейки канала
        CrossBg     = QColor(0x24, 0x26, 0x1c); // оптический кросс О/В
        ArmWire     = QColor(0xb0, 0x9a, 0x3a); // спуск к ответвителю
        ArmBoxBg    = QColor(0x1e, 0x25, 0x30); // колонна АРМ
        UnconfigFrame = QColor(0x8a, 0x74, 0x38);
        PortEdge = QColor(0xff, 0xe9, 0x7a);     // кромка живого порта
        PortGlow = QColor(255, 233, 122, 80);     // свечение порта
        IconOff  = QColor(0x5b, 0x66, 0x72);     // погашенные шунт/балласт
    } else {
        // Светлая тема
        Bg       = QColor(0xee, 0xf1, 0xf4);
        Panel    = QColor(0xdf, 0xe4, 0xea);
        PanelHi  = QColor(0xd2, 0xda, 0xe2);
        Frame    = QColor(0x9a, 0xa7, 0xb5);
        Grid     = QColor(0xdc, 0xe1, 0xe7);
        BlockBg  = QColor(0xe3, 0xe8, 0xed);
        LegendBg = QColor(0xff, 0xff, 0xff, 216);
        PlotBg   = QColor(0xf7, 0xf9, 0xfb);
        Text     = QColor(0x1a, 0x24, 0x30);
        TextDim  = QColor(0x5b, 0x6b, 0x7c);
        TextDark = QColor(0x10, 0x16, 0x1c);
        Ok      = QColor(0x2e, 0x7d, 0x32);
        Fiber   = QColor(0xc8, 0xa1, 0x00);
        Magenta = QColor(0xc0, 0x26, 0xd3);
        Err     = QColor(0xd3, 0x2f, 0x2f);
        Info    = QColor(0x15, 0x65, 0xc0);
        Brown   = QColor(0xa0, 0x5f, 0x22);
        Line    = QColor(0x8f, 0xa0, 0xb3);
        Muted   = QColor(0x9a, 0xa3, 0xad);
        Warn    = QColor(0xb0, 0x8a, 0x1a); // предупреждение (жёлтый)
        ChanBg      = QColor(0xe7, 0xeb, 0xf0);
        CellBg      = QColor(0xd6, 0xdc, 0xe3);
        CrossBg     = QColor(0xf3, 0xec, 0xc8);
        ArmWire     = QColor(0x8a, 0x74, 0x34);
        ArmBoxBg    = QColor(0xdf, 0xe4, 0xea);
        UnconfigFrame = QColor(0xb0, 0x8a, 0x3a);
        PortEdge = QColor(0x8a, 0x74, 0x00);
        PortGlow = QColor(230, 190, 20, 90);
        IconOff  = QColor(0x9a, 0xa3, 0xad);
    }
}

// Палитра приложения (стиль Fusion) для выбранной темы.
inline QPalette appPalette(bool light)
{
    QPalette p;
    if (!light) {
        const QColor window(0x1a, 0x1f, 0x26);
        const QColor base(0x13, 0x17, 0x1c);
        const QColor text(0xd8, 0xde, 0xe6);
        const QColor highlight(0x2a, 0x4a, 0x6e);
        const QColor disabled(0x6a, 0x74, 0x80);
        p.setColor(QPalette::Window, window);
        p.setColor(QPalette::WindowText, text);
        p.setColor(QPalette::Base, base);
        p.setColor(QPalette::AlternateBase, window);
        p.setColor(QPalette::ToolTipBase, window);
        p.setColor(QPalette::ToolTipText, text);
        p.setColor(QPalette::Text, text);
        p.setColor(QPalette::Button, window);
        p.setColor(QPalette::ButtonText, text);
        p.setColor(QPalette::BrightText, Qt::red);
        p.setColor(QPalette::Link, Theme::Info);
        p.setColor(QPalette::Highlight, highlight);
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::Disabled, QPalette::Text, disabled);
        p.setColor(QPalette::Disabled, QPalette::ButtonText, disabled);
    } else {
        const QColor window(0xf0, 0xf2, 0xf5);
        const QColor base(0xff, 0xff, 0xff);
        const QColor text(0x1a, 0x24, 0x30);
        const QColor highlight(0x2a, 0x4a, 0x6e);
        const QColor disabled(0x9a, 0xa3, 0xad);
        p.setColor(QPalette::Window, window);
        p.setColor(QPalette::WindowText, text);
        p.setColor(QPalette::Base, base);
        p.setColor(QPalette::AlternateBase, window);
        p.setColor(QPalette::ToolTipBase, QColor(0xff, 0xfd, 0xe0));
        p.setColor(QPalette::ToolTipText, text);
        p.setColor(QPalette::Text, text);
        p.setColor(QPalette::Button, QColor(0xe3, 0xe7, 0xec));
        p.setColor(QPalette::ButtonText, text);
        p.setColor(QPalette::BrightText, Qt::red);
        p.setColor(QPalette::Link, Theme::Info);
        p.setColor(QPalette::Highlight, highlight);
        p.setColor(QPalette::HighlightedText, Qt::white);
        p.setColor(QPalette::Disabled, QPalette::Text, disabled);
        p.setColor(QPalette::Disabled, QPalette::ButtonText, disabled);
    }
    return p;
}

// Гарантированное семейство с кириллицей (вызывается после создания
// QApplication; результат кэшируется).
inline QString uiFamily()
{
    static QString cached;
    if (!cached.isEmpty())
        return cached;
    const QStringList candidates{
        QStringLiteral("Segoe UI"), QStringLiteral("Noto Sans"),
        QStringLiteral("DejaVu Sans"), QStringLiteral("Ubuntu"),
        QStringLiteral("Tahoma"), QStringLiteral("Arial")};
    QStringList installed;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    installed = QFontDatabase::families();
#else
    installed = QFontDatabase().families();
#endif
    for (const QString &c : candidates)
        if (installed.contains(c, Qt::CaseInsensitive)) {
            cached = c;
            return cached;
        }
    cached = QStringLiteral("DejaVu Sans");
    return cached;
}

// Шрифты мнемосхемы (крупные: схема рассчитана на просмотр «По размеру»
// в двухрядной компоновке).
inline QFont fontTitle()  { QFont f(uiFamily()); f.setPixelSize(26); f.setBold(true);  return f; }
inline QFont fontBig()    { QFont f(uiFamily()); f.setPixelSize(20); f.setBold(true);  return f; }
inline QFont fontNorm()   { QFont f(uiFamily()); f.setPixelSize(15);                    return f; }
inline QFont fontSmall()  { QFont f(uiFamily()); f.setPixelSize(12);                    return f; }
inline QFont fontTiny()   { QFont f(uiFamily()); f.setPixelSize(10);                    return f; }
inline QFont fontMono()   { QFont f(QStringLiteral("DejaVu Sans Mono"));
                            f.setPixelSize(13); f.setBold(true);  return f; }

} // namespace Theme
