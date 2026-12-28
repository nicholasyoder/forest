// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELBUTTON_H
#define PANELBUTTON_H

#include <QFrame>
#include <QIcon>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionButton>

#include <qt6xdg/XdgIcon>

// Centres the icon in bounds. Unlike QStyle's button labels, picks the artwork for
// the size in device pixels, so it stays sharp on scaled screens.
void paintPanelIcon(QPainter *painter, const QIcon &icon, const QSize &size, const QRect &bounds);

class panelbutton : public QFrame
{
    Q_OBJECT
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)

public:
    enum Type { Custom, Icon, Text, IconAndText };

    // Fixed at construction: QSS [buttontype=...] rules are only matched at polish time.
    explicit panelbutton(Type type = Custom, QWidget *parent = nullptr)
        : QFrame(parent), bttype(type) {
        static const char *const names[] = {"Custom", "Icon", "Text", "IconAndText"};
        setObjectName("panelButton");
        setProperty("buttontype", names[type]);
    }

    QIcon geticon(const QString &icon) const {
        if (icon.startsWith('/'))
            return QIcon(icon);
        if (QIcon::hasThemeIcon(icon))
            return QIcon::fromTheme(icon);
        return XdgIcon::fromTheme(icon, QIcon::fromTheme("unknown"));
    }

    QString text() const { return bttext; }
    QIcon icon() const { return bticon; }
    QSize iconSize() const { return bticonsize; }
    bool isDown() const { return btdown; }
    bool isMouseOver() const { return btmouseover; }

    QSize sizeHint() const override {
        if (bttype == Text) {
            ensurePolished();
            QStyleOptionButton option;
            option.initFrom(this);
            option.text = bttext;
            return style()->sizeFromContents(QStyle::CT_PushButton, &option, textSizeHint(), this);
        }
        if (bttype == Icon) {
            ensurePolished();
            return bticonsize.grownBy(contentsMargins());
        }
        return QFrame::sizeHint();
    }

    QSize minimumSizeHint() const override {
        return (bttype == Text || bttype == Icon) ? sizeHint() : QFrame::minimumSizeHint();
    }

    void setText(const QString &text){
        if (text == bttext) return;
        const QSize oldSize = bttype == Text ? textSizeHint() : QSize();
        bttext = text;
        if (bttype == Text && textSizeHint() != oldSize)
            updateGeometry();
        update();
    }
    void setIcon(const QIcon &icon){ bticon = icon; update(); }
    void setIcon(const QString &icon){ bticon = geticon(icon); update(); }
    void setIconSize(const QSize &size){
        if (size == bticonsize) return;
        bticonsize = size;
        updateGeometry();
        update();
    }
    void setDown(bool down){ btdown = down; update(); }
    void setMouseOver(bool mouseover){ btmouseover = mouseover; update(); }

signals:
    void leftclicked();
    void rightclicked();
    void mouseReleased(QMouseEvent *event);
    void enterevent();
    void leaveevent();

protected:
    void changeEvent(QEvent *event) override {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            updateGeometry();
    }
    void enterEvent(QEnterEvent *) override { setMouseOver(true); emit enterevent(); }
    void leaveEvent(QEvent *) override { setMouseOver(false); emit leaveevent(); }
    void mousePressEvent(QMouseEvent *) override { setDown(true); }
    void mouseReleaseEvent(QMouseEvent *event) override {
        setDown(false);
        if (rect().contains(event->position().toPoint())) {
            if (event->button() == Qt::LeftButton) {
                emit leftclicked();
            } else if (event->button() == Qt::RightButton) {
                if (isSignalConnected(QMetaMethod::fromSignal(&panelbutton::rightclicked)))
                    emit rightclicked();
                else
                    event->ignore();
            }
        }

        emit mouseReleased(event);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        paintButton(&painter, icon());
    }

    void paintButton(QPainter *painter, const QIcon &icon) {
        QStyleOptionButton option;
        option.initFrom(this);
        if (isDown())
            option.state |= QStyle::State_Sunken;
        else if (isMouseOver())
            option.state |= QStyle::State_MouseOver;
        else
            option.state |= QStyle::State_Raised;

        if (!text().isEmpty() && !icon.isNull())
            option.text = option.fontMetrics.elidedText(text(), Qt::ElideRight, style()->subElementRect(QStyle::SE_PushButtonContents, &option, this).width() - iconSize().width() - 2);
        else
            option.text = text();

        option.icon = icon;
        option.iconSize = iconSize();

        style()->drawControl(QStyle::CE_PushButton, &option, painter, this);
    }

    // Override to reserve a stable maximum text size so ticks don't resize the panel.
    virtual QSize textSizeHint() const { return textSize(bttext); }

    QSize textSize(const QString &text) const {
        const QStringList lines = text.split(QLatin1Char('\n'));
        const QFontMetrics metrics = fontMetrics();
        int width = 0;
        for (const QString &line : lines)
            width = qMax(width, metrics.horizontalAdvance(line));
        return {width, metrics.height() + int(lines.size() - 1) * metrics.lineSpacing()};
    }

private:
    Type bttype;
    QString bttext;
    QIcon bticon;
    QSize bticonsize{16, 16};
    bool btdown = false;
    bool btmouseover = false;
};

#endif // PANELBUTTON_H
