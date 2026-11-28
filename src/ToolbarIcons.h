#pragma once

// Иконки тулбара АРМ-ШН: рисуются кодом (QPainter) в текущей теме —
// +, домик («по размеру»), −, диагностика УТР (чип с осциллограммой),
// журнал событий (лист с строками), архив (коробка с ▶).
// Иконки пересоздаются при смене темы (MainWindow::restyleUi).

#include "Theme.h"

#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>

namespace tbicons {

inline QIcon make(void (*draw)(QPainter &, const QColor &))
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    draw(p, Theme::Text);
    p.end();
    return QIcon(pm);
}

// «+» — приблизить
inline void drawZoomIn(QPainter &p, const QColor &c)
{
    QPen pen(c, 6, Qt::SolidLine, Qt::RoundCap);
    p.setPen(pen);
    p.drawLine(24, 12, 24, 36);
    p.drawLine(12, 24, 36, 24);
}

// «−» — отдалить
inline void drawZoomOut(QPainter &p, const QColor &c)
{
    QPen pen(c, 6, Qt::SolidLine, Qt::RoundCap);
    p.setPen(pen);
    p.drawLine(12, 24, 36, 24);
}

// Домик — «по размеру» (уместить схему в окно)
inline void drawHome(QPainter &p, const QColor &c)
{
    QPen pen(c, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    // крыша
    p.drawLine(10, 24, 24, 11);
    p.drawLine(24, 11, 38, 24);
    // стены
    QPainterPath walls;
    walls.moveTo(14, 23);
    walls.lineTo(14, 37);
    walls.lineTo(34, 37);
    walls.lineTo(34, 23);
    p.drawPath(walls);
    // дверь
    p.drawLine(24, 37, 24, 30);
}

// Диагностика УТР — чип с осциллограммой
inline void drawUtrDiag(QPainter &p, const QColor &c)
{
    QPen pen(c, 3.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    // корпус чипа
    p.drawRoundedRect(12, 14, 24, 20, 3, 3);
    // выводы слева/справа
    for (int i = 0; i < 3; ++i) {
        const double y = 19 + i * 5;
        p.drawLine(6, y, 12, y);
        p.drawLine(36, y, 42, y);
    }
    // выводы сверху/снизу
    for (int i = 0; i < 3; ++i) {
        const double x = 19 + i * 5;
        p.drawLine(x, 8, x, 14);
        p.drawLine(x, 34, x, 40);
    }
    // осциллограмма внутри
    QPolygonF wave;
    wave << QPointF(16, 24) << QPointF(20, 24) << QPointF(23, 19)
         << QPointF(26, 29) << QPointF(29, 24) << QPointF(32, 24);
    pen.setWidthF(2.2);
    p.setPen(pen);
    p.drawPolyline(wave);
}

// Журнал событий — лист с заголовком и строками
inline void drawJournal(QPainter &p, const QColor &c)
{
    QPen pen(c, 3.2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(11, 8, 26, 32, 3, 3);
    // заголовочная строка
    pen.setWidthF(3.2);
    p.setPen(pen);
    p.drawLine(17, 17, 31, 17);
    // строки
    pen.setWidthF(2.4);
    p.setPen(pen);
    p.drawLine(17, 24, 31, 24);
    p.drawLine(17, 30, 31, 30);
    p.drawLine(17, 36, 26, 36);
}

// Архив — коробка с крышкой и ▶
inline void drawArchive(QPainter &p, const QColor &c)
{
    QPen pen(c, 3.2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen);
    // корпус
    p.drawRoundedRect(10, 16, 28, 22, 3, 3);
    // крышка
    p.drawLine(7, 16, 41, 16);
    p.drawLine(7, 10, 41, 10);
    p.drawLine(7, 10, 7, 16);
    p.drawLine(41, 10, 41, 16);
    // знак воспроизведения
    pen.setWidthF(2.4);
    p.setPen(pen);
    QPolygonF tri;
    tri << QPointF(21, 23) << QPointF(30, 27) << QPointF(21, 31);
    p.drawPolygon(tri);
}

// «Скрыть подключение» — звено цепи (подключение) с чертой
inline void drawHideBlocks(QPainter &p, const QColor &c)
{
    QPen pen(c, 3.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    // два звена цепи
    p.drawEllipse(12, 16, 16, 16);
    p.drawEllipse(22, 16, 16, 16);
    // черта «скрыть»
    pen.setWidthF(4.2);
    p.setPen(pen);
    p.drawLine(8, 40, 40, 8);
}

// «Полная / упрощенная мнемосхема» — большой корпус УТР (полная)
// и две мини-карточки (упрощенная): переключатель видов
inline void drawViewKind(QPainter &p, const QColor &c)
{
    QPen pen(c, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setBrush(Qt::NoBrush);
    p.setPen(pen);
    // большой корпус — полная мнемосхема (слева)
    p.drawRoundedRect(6, 10, 22, 30, 3, 3);
    // строки диагностики внутри корпуса
    pen.setWidthF(2.2);
    p.setPen(pen);
    p.drawLine(11, 18, 22, 18);
    p.drawLine(11, 24, 22, 24);
    p.drawLine(11, 30, 22, 30);
    // мини-карточки — упрощенная (справа, чуть выше)
    pen.setWidthF(3.0);
    p.setPen(pen);
    p.drawRoundedRect(28, 12, 14, 10, 2, 2);
    p.drawRoundedRect(28, 26, 14, 10, 2, 2);
}

// — Управление воспроизведением (панель архива) —
// все кнопки однотипные, с рисованными глифами (не текстовыми
// символами: их начертание зависит от шрифта операционной системы)

inline void drawPlay(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    QPolygonF tri;
    tri << QPointF(17, 12) << QPointF(36, 24) << QPointF(17, 36);
    p.drawPolygon(tri);
}

inline void drawPause(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRect(15, 12, 7, 24);
    p.drawRect(27, 12, 7, 24);
}

inline void drawStop(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(15, 15, 18, 18, 2, 2);
}

// «В начало текущего файла» — вертикальная черта + треугольник влево
inline void drawToStart(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    QPolygonF tri;
    tri << QPointF(36, 12) << QPointF(17, 24) << QPointF(36, 36);
    p.drawPolygon(tri);
    p.drawRect(12, 12, 5, 24);
}

// Предыдущий файл — два треугольника влево
inline void drawPrevFile(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    QPolygonF t1;
    t1 << QPointF(40, 13) << QPointF(25, 24) << QPointF(40, 35);
    p.drawPolygon(t1);
    QPolygonF t2;
    t2 << QPointF(24, 13) << QPointF(9, 24) << QPointF(24, 35);
    p.drawPolygon(t2);
}

// Следующий файл — два треугольника вправо
inline void drawNextFile(QPainter &p, const QColor &c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    QPolygonF t1;
    t1 << QPointF(8, 13) << QPointF(23, 24) << QPointF(8, 35);
    p.drawPolygon(t1);
    QPolygonF t2;
    t2 << QPointF(24, 13) << QPointF(39, 24) << QPointF(24, 35);
    p.drawPolygon(t2);
}

inline QIcon zoomInIcon()     { return make(&drawZoomIn); }
inline QIcon zoomOutIcon()    { return make(&drawZoomOut); }
inline QIcon homeIcon()       { return make(&drawHome); }
inline QIcon utrDiagIcon()    { return make(&drawUtrDiag); }
inline QIcon journalIcon()    { return make(&drawJournal); }
inline QIcon archiveIcon()    { return make(&drawArchive); }
inline QIcon hideBlocksIcon() { return make(&drawHideBlocks); }
inline QIcon viewKindIcon()  { return make(&drawViewKind); }
inline QIcon playIcon()       { return make(&drawPlay); }
inline QIcon pauseIcon()      { return make(&drawPause); }
inline QIcon stopIcon()       { return make(&drawStop); }
inline QIcon toStartIcon()    { return make(&drawToStart); }
inline QIcon prevFileIcon()   { return make(&drawPrevFile); }
inline QIcon nextFileIcon()   { return make(&drawNextFile); }

} // namespace tbicons
