// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARBUTTON_H
#define TASKBARBUTTON_H

#include "taskbarwindow.h"

#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QPointer>
#include <QString>
#include <QVariant>

#include <initializer_list>
#include <utility>

class QGridLayout;
class QProgressBar;

class TaskbarIcon : public QFrame
{
    Q_OBJECT

public:
    explicit TaskbarIcon(QWidget *parent = nullptr);

    QIcon icon() const { return m_icon; }
    void setIcon(const QIcon &icon);
    QSize iconSize() const { return m_size; }
    void setIconSize(const QSize &size);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon m_icon;
    QSize m_size{22, 22};
};

// Elides, and never asks for any width of its own.
class TaskbarTitle : public QLabel
{
    Q_OBJECT

public:
    explicit TaskbarTitle(QWidget *parent = nullptr);

    QString title() const { return m_title; }
    void setTitle(const QString &title);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void elide();

    QString m_title;
};

// Sets dynamic properties, repolishing the widget and its children if any changed.
void setStyleProperties(QWidget *widget, std::initializer_list<std::pair<const char *, QVariant>> properties);

// As long as its side of the button, unless QSS gives it a maximum. QSS has to
// set the thickness.
class TaskbarIndicator : public QFrame
{
    Q_OBJECT

public:
    explicit TaskbarIndicator(QWidget *parent = nullptr);

    QSize sizeHint() const override { return maximumSize(); }
};

struct TaskbarButtonState
{
    bool pinned = false;
    bool running = false;
    bool active = false;
    bool minimized = false;
    bool elsewhere = false;
    bool urgent = false;
    int windows = 0;
    int count = 0;     // badge; hidden at 0
    int progress = -1; // percent; hidden below 0
};

// All looks come from QSS: state is exposed as properties on this widget and
// its children are plain widgets. See docs/panel-overhaul-notes.md, "Styling".
class TaskbarButton : public QFrame
{
    Q_OBJECT
    // QWidget's own `minimized` is read-only, so this has to shadow it. The
    // other states are dynamic properties.
    Q_PROPERTY(bool minimized MEMBER m_minimized DESIGNABLE false)
    // For themes only: a repolish overrides whatever C++ sets.
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)
    Q_PROPERTY(Qt::Edge indicatorSide READ indicatorSide WRITE setIndicatorSide)
    Q_PROPERTY(Qt::Corner badgeCorner READ badgeCorner WRITE setBadgeCorner)

public:
    explicit TaskbarButton(QWidget *parent = nullptr);

    // Model key of the app.
    QString key() const { return m_key; }
    void setKey(const QString &key) { m_key = key; }

    // The windows here that it stands for; at most one unless grouped.
    const QList<TaskbarWindow *> &windows() const { return m_windows; }
    void setWindows(const QList<TaskbarWindow *> &windows) { m_windows = windows; }

    // The window a click activates; null launches the app.
    TaskbarWindow *target() const { return m_target; }
    void setTarget(TaskbarWindow *window);

    // Has windows here, so the target isn't one elsewhere.
    bool isRunning() const { return property("running").toBool(); }

    QIcon icon() const { return m_icon->icon(); }
    void setIcon(const QIcon &icon) { m_icon->setIcon(icon); }
    void setState(const TaskbarButtonState &state);
    void setEdge(Qt::Edge edge);
    // Icon only.
    void setGrouped(bool grouped);
    void setMaximumTitledWidth(int width);

    QSize iconSize() const { return m_icon->iconSize(); }
    void setIconSize(const QSize &size) { m_icon->setIconSize(size); }
    Qt::Edge indicatorSide() const { return m_indicatorSide; }
    void setIndicatorSide(Qt::Edge side);
    Qt::Corner badgeCorner() const { return m_badgeCorner; }
    void setBadgeCorner(Qt::Corner corner);

    QSize sizeHint() const override;

signals:
    void clicked();
    void middleClicked();
    // Only while running; otherwise the panel gets the right click.
    void menuRequested();
    void entered();
    void left();
    // While dragged with the left button; pos is in the parent's coordinates.
    void dragMoved(const QPoint &pos);
    // dropped: released, rather than interrupted.
    void dragEnded(bool dropped);

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    enum class Drag { None, Armed, Active, Cancelled };

    void cancelDrag();
    void updateTitle();
    void updateTitleVisible();

    QString m_key;
    QList<TaskbarWindow *> m_windows;
    QPointer<TaskbarWindow> m_target;
    bool m_minimized = false;
    Drag m_drag = Drag::None;
    QPoint m_pressPos;
    int m_maximumTitledWidth = QWIDGETSIZE_MAX;
    Qt::Edge m_indicatorSide = Qt::BottomEdge;
    Qt::Corner m_badgeCorner = Qt::TopRightCorner;

    QGridLayout *m_layout;
    TaskbarIcon *m_icon;
    TaskbarTitle *m_title;
    TaskbarIndicator *m_indicator;
    QProgressBar *m_progress;
    QLabel *m_badge;
};

#endif // TASKBARBUTTON_H
