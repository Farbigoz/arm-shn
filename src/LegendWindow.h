#pragma once

// Окно «Легенда обозначений мнемосхемы»: ДЕТАЛЬНОЕ описание всех элементов
// мнемосхемы — то, что на самой схеме показано минимально.
//
// Окно можно уменьшать: содержимое прокручивается в обе стороны (полосы
// прокрутки), поэтому при любом размере окна вся легенда доступна.
//
// Разделы:
//   * мнемографический элемент «УТР» — состав индикации корпуса;
//   * строка канала УТР — что изображено внутри каждого канала,
//     со всеми состояниями (полярность +/−/×, направление, ток, шунт,
//     балласт);
//   * линии ВОЛС, порты и оптический кросс О/В;
//   * цветовые ступени тока и пороги АЦП;
//   * отказы и предупреждения (TTL, 2 CPU, FSFB/2);
//   * управление: мышь и горячие клавиши.

#include "Theme.h"

#include <QDialog>

class QCloseEvent;
class QPainter;
class QWidget;

// Содержимое окна: вся легенда рисуется в paintEvent с фиксированной
// компоновкой (не зависит от масштаба просмотра мнемосхемы).
class LegendCanvas : public QWidget {
public:
    explicit LegendCanvas(QWidget *parent = nullptr);

    QSize minimumSizeHint() const override { return { 980, 1780 }; }

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    void paintUtrSection(QPainter &p, qreal y);
    void paintChannelSection(QPainter &p, qreal y);
    void paintFiberSection(QPainter &p, qreal y);
    void paintCurrentSection(QPainter &p, qreal y);
    void paintFailSection(QPainter &p, qreal y);
    void paintControlsSection(QPainter &p, qreal y);
};

// Немодальное окно легенды (один экземпляр в MainWindow).
// Окно ПРОИЗВОЛЬНОГО РАЗМЕРА: содержимое прокручивается, поэтому
// окно можно уменьшать — при этом вся легенда остаётся доступной.
class SchemeLegendWindow : public QDialog {
    Q_OBJECT
public:
    explicit SchemeLegendWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *ev) override;
};
