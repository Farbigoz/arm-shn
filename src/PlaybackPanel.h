#pragma once

// Панель «Воспроизведение архива»: дерево часовых файлов по датам,
// play/pause/стоп, скорость ×0.25…×50, ползунок и переход к произвольному
// времени, быстрое переключение на предыдущий/следующий файл и
// автоматический переход на следующий файл по достижении конца текущего.
// Закрытие панели (крестик) или кнопка «Стоп» возвращают приложение
// в оперативный (онлайн) режим.
//
// Все кнопки управления — однотипные QToolButton с рисованными иконками
// (одинаково выглядят в любой операционной системе). Воспроизведение и
// пауза — ОДНА кнопка-переключатель: иконка и подсказка меняются по
// состоянию. Время архива — строкой сразу под ползунком. Содержимое
// панели прокручивается, поэтому дерево файлов остаётся видимым даже
// в низком доке (внизу окна).
//
// Ползунок позиции (PosSlider):
//   * щелчок в произвольном месте дорожки — переход в эту позицию
//     (не «страничный шаг», а точный переход с последующим
//     перетаскиванием);
//   * в подсказке ползунка отображается время архива, соответствующее
//     позиции курсора — и при наведении, и при перетаскивании.

#include "AppState.h"

#include <QDockWidget>
#include <QSlider>

#include <functional>

class QCloseEvent;
class QComboBox;
class QDateTimeEdit;
class QLabel;
class QPushButton;
class QScrollArea;
class QToolButton;
class QTreeWidget;

// Ползунок позиции: щелчок по дорожке = переход в точку щелчка;
// подсказка со временем, соответствующим позиции курсора.
class PosSlider : public QSlider {
    Q_OBJECT
public:
    explicit PosSlider(Qt::Orientation orient, QWidget *parent = nullptr);

    // Формат подсказки: значение ползунка → текст (время архива)
    void setValueFormatter(std::function<QString(int)> f) { m_fmt = f; }

    // Значение, соответствующее точке виджета (учитывает ширину рукоятки)
    int valueAtPos(const QPoint &pos) const;

protected:
    void mousePressEvent(QMouseEvent *ev) override;
    void mouseMoveEvent(QMouseEvent *ev) override;

private:
    std::function<QString(int)> m_fmt;
};

class PlaybackPanel : public QDockWidget {
    Q_OBJECT
public:
    explicit PlaybackPanel(AppState *state, QWidget *parent = nullptr);

    void refreshTree();
    void retheme();   // обновить оформление после смены темы

signals:
    void playbackEnded(); // выход в оперативный режим

protected:
    // Крестик док-панели = закрыть архив и вернуться в режим «Онлайн»
    void closeEvent(QCloseEvent *ev) override;

private slots:
    void onOpenFile();
    void onTreeActivated(int col);
    void onPlayPause();   // одна кнопка: воспроизведение ↔ пауза
    void onStop();
    void onPrevFile();
    void onNextFile();
    void onSliderMoved(int value);
    void onSpeedChanged(int idx);
    void onJump();
    void onPosition(quint64 wallMs);
    void onStarted();
    void onStoppedByDriver();
    void onReachedEnd();
    // v1.0.4: фоновая подготовка больших файлов
    void onBusy(const QString &stage, double fraction);
    void onReady(const QString &path);
    void onOpenFailed(const QString &path, const QString &error);

private:
    void updateButtons();
    void fillRangeLabel();   // v1.0.4: подпись диапазона готового файла
    // v1.0.4: отложенный переход «Перейти»: файл открывается асинхронно,
    // seek применяется по ready() (до того — файл не готов, seek был бы
    // ограничен пустым диапазоном)
    qint64 m_pendingJumpMs = -1;
    void resetLabels();
    void syncTreeToCurrent();
    void advanceFile(int delta);
    // Открыть и запустить воспроизведение. Если другой файл уже открыт —
    // переключение БЕСШОВНОЕ (тихое закрытие прежнего файла внутри
    // PlaybackDriver::open: без выхода в оперативный режим).
    void openAndPlay(const QString &path);
    QString formatSliderValue(int value) const;  // время для подсказки
    // Индекс часового файла архива, к которому относится время
    // (по имени <корень>/ГГГГ-ММ-ДД/ЧЧч.utrar); -1 — файлов нет.
    // Если время попадает в «дыру» между файлами — последний файл,
    // начавшийся раньше: показывается состояние на этот момент.
    int fileIndexForTime(qint64 wallMs) const;

    AppState *m_state;
    QScrollArea *m_scroll = nullptr;     // прокрутка содержимого панели
    QTreeWidget *m_tree = nullptr;
    QPushButton *m_btnOpen = nullptr;
    QToolButton *m_btnPrevFile = nullptr;   // предыдущий файл
    QToolButton *m_btnToStart = nullptr;    // в начало файла
    QToolButton *m_btnPlayPause = nullptr; // воспроизведение/пауза (одна)
    QToolButton *m_btnStop = nullptr;       // стоп + выход в онлайн
    QToolButton *m_btnNextFile = nullptr;   // следующий файл
    QPushButton *m_btnJump = nullptr;
    QComboBox *m_speed = nullptr;
    PosSlider *m_slider = nullptr;
    QDateTimeEdit *m_jumpTime = nullptr;
    QLabel *m_range = nullptr;
    QLabel *m_pos = nullptr;

    QStringList m_files;      // плоский список файлов архива по порядку
    QVector<qint64> m_fileStart;  // начало каждого файла (мс от 1970), по времени
    int m_curFile = -1;       // индекс открытого файла в m_files
    bool m_dragging = false;  // пользователь тянет ползунок
};
