// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARBUTTON_H
#define TASKBARBUTTON_H

#include "styleproperties.h"
#include "taskbarwindow.h"

#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QPointer>
#include <QString>

#include <array>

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

struct TaskbarButtonState
{
    bool pinned = false;
    bool running = false;
    bool active = false;
    bool minimized = false;
    bool elsewhere = false;
    bool urgent = false;
    bool gap = true;   // room after it, so two highlighted buttons can't touch
    int windows = 0;
    int count = 0;     // badge; hidden at 0
    int progress = -1; // percent; hidden below 0
};

// All looks come from QSS: state is exposed as properties on this widget and
// its children are plain widgets. This one is only the space they share: the
// card is #taskbarFace, with up to two #taskbarStack behind it for more windows.
// See docs/panel-overhaul-notes.md, "Styling".
class TaskbarButton : public QFrame
{
    Q_OBJECT
    // QWidget's own `minimized` is read-only, so this has to shadow it. The
    // other states are dynamic properties.
    Q_PROPERTY(bool minimized MEMBER m_minimized DESIGNABLE false)
    // For themes only: a repolish overrides whatever C++ sets.
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)
    Q_PROPERTY(int stackOffset READ stackOffset WRITE setStackOffset)
    Q_PROPERTY(Qt::Edge progressSide READ progressSide WRITE setProgressSide)
    Q_PROPERTY(Qt::Corner badgeCorner READ badgeCorner WRITE setBadgeCorner)

public:
    explicit TaskbarButton(QWidget *parent = nullptr);

    // Model key of the app.
    QString key() const { return m_key; }
    void setKey(const QString &key) { m_key = key; }
    // TaskbarGroup::id
    QString groupId() const { return m_groupId; }
    void setGroupId(const QString &id) { m_groupId = id; }

    // The windows here that it stands for; at most one unless grouped.
    const QList<TaskbarWindow *> &windows() const { return m_windows; }
    void setWindows(const QList<TaskbarWindow *> &windows) { m_windows = windows; }

    // The last used window, which may be elsewhere; null if there's none.
    TaskbarWindow *target() const { return m_target; }
    void setTarget(TaskbarWindow *window);

    // Has windows here, so the target isn't one elsewhere.
    bool isRunning() const { return property("running").toBool(); }

    QIcon icon() const { return m_icon->icon(); }
    void setIcon(const QIcon &icon) { m_icon->setIcon(icon); }
    // The tooltip while there's no window here.
    void setAppName(const QString &name);
    // Whether windows have their title as a tooltip, as they get no preview.
    void setTitleInToolTip(bool enabled);
    void setState(const TaskbarButtonState &state);
    void setEdge(Qt::Edge edge);
    // Icon only, with a square card.
    void setGrouped(bool grouped);
    void setMaximumTitledWidth(int width);

    QSize iconSize() const { return m_icon->iconSize(); }
    void setIconSize(const QSize &size) { m_icon->setIconSize(size); }
    // How far each card behind the front one sticks out, along the panel.
    int stackOffset() const { return m_stackOffset; }
    void setStackOffset(int offset);
    Qt::Edge progressSide() const { return m_progressSide; }
    void setProgressSide(Qt::Edge side);
    Qt::Corner badgeCorner() const { return m_badgeCorner; }
    void setBadgeCorner(Qt::Corner corner);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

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
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    enum class Drag { None, Armed, Active, Cancelled };

    bool isGrouped() const { return property("layout") == QLatin1String("grouped"); }
    bool isVertical() const;
    QSize squareHint() const;
    void updateStack();
    void placeStack();
    void cancelDrag();
    void updateTitle();
    void updateToolTip();
    void updateTitleVisible();

    QString m_key;
    QString m_groupId;
    QString m_appName;
    bool m_titleInToolTip = false;
    QList<TaskbarWindow *> m_windows;
    QPointer<TaskbarWindow> m_target;
    bool m_minimized = false;
    Drag m_drag = Drag::None;
    QPoint m_pressPos;
    int m_stackCount = 0; // cards behind the front one
    int m_stackOffset = 0;
    int m_maximumTitledWidth = QWIDGETSIZE_MAX;
    Qt::Edge m_progressSide = Qt::BottomEdge;
    Qt::Corner m_badgeCorner = Qt::TopRightCorner;

    QGridLayout *m_layout;
    std::array<QFrame *, 2> m_stack; // nearest first
    QFrame *m_back; // hides them behind the face, whose fill may be translucent
    QFrame *m_face;
    TaskbarIcon *m_icon;
    TaskbarTitle *m_title;
    QProgressBar *m_progress;
    QLabel *m_badge;
};

#endif // TASKBARBUTTON_H
