// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NOTIFYPOPUP_H
#define NOTIFYPOPUP_H

#include <QWidget>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QIcon>
#include <QFile>
#include <QTimer>
#include <QDebug>
#include <QPushButton>
#include <QPainter>
#include <QSettings>
#include <QApplication>
#include <QScreen>
#include <QPainterPath>
#include <QPaintEvent>
#include <QRegularExpression>
#include <QVariantAnimation>
#include <QVariantMap>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>

#include <qt6xdg/XdgIcon>

class XdgDesktopFile;
namespace LayerShellQt { class Window; }


class ProgressIndicator : public QWidget {
    Q_OBJECT
public:
    explicit ProgressIndicator(qreal value=1){
        _value = value;

        QVBoxLayout * baselayout = new QVBoxLayout(this);
        baselayout->setContentsMargins(QMargins(0,0,0,0));
        baselayout->setSpacing(0);
        style_sheet_target = new QFrame(this);
        style_sheet_target->setObjectName("notifyProgressIndicator");
        style_sheet_target->setVisible(false);
        baselayout->addWidget(style_sheet_target);

        read_radii();
    }

    int get_radius(QString key, QHash<QString, QString> style_sheet){
        QString radius1 = style_sheet.value(key, "0px");
        return radius1.remove("px").toInt();
    }

public slots:
    void setValue(qreal value){_value = value; update();}

protected:
    void changeEvent(QEvent *event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::StyleChange) {
            read_radii();
            full_bar = QPixmap();
            update();
        }
    }

    /* Paints a progress bar that can have a border radius. Only the static corners show the radius, i.e. the corners of the bar in the center when its at 50% will still be square. */
    void paintEvent(QPaintEvent *){
        if (full_bar.size() != size())
            rebuild_full_bar();
        QPainter painter(this);
        QRect painted_rect = full_bar.rect();
        painted_rect.setWidth(width() * _value);
        painter.drawPixmap(painted_rect, full_bar, painted_rect);
    }

private:
    qreal _value;
    int top_left_radius = 0;
    int top_right_radius = 0;
    int bottom_left_radius = 0;
    int bottom_right_radius = 0;
    QFrame *style_sheet_target = nullptr;
    QPixmap full_bar; // rounded, fully filled bar; cached so ticks only blit

    void read_radii(){
        QHash<QString, QString> style_sheet = get_stylesheet_for_object(style_sheet_target->objectName());
        top_left_radius = get_radius("border-top-left-radius", style_sheet);
        top_right_radius = get_radius("border-top-right-radius", style_sheet);
        bottom_left_radius = get_radius("border-bottom-left-radius", style_sheet);
        bottom_right_radius = get_radius("border-bottom-right-radius", style_sheet);
    }

    void rebuild_full_bar(){
        full_bar = QPixmap(size());
        full_bar.fill(Qt::transparent);
        QPainter pix_painter(&full_bar);
        pix_painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        QRectF rect = full_bar.rect();
        path.moveTo(rect.left() + top_left_radius, rect.top());
        path.lineTo(rect.right() - top_right_radius, rect.top());
        path.arcTo(rect.right() - 2*top_right_radius, rect.top(), 2*top_right_radius, 2*top_right_radius, 90, -90);
        path.lineTo(rect.right(), rect.bottom() - bottom_right_radius);
        path.arcTo(rect.right() - 2*bottom_right_radius, rect.bottom() - 2*bottom_right_radius, 2*bottom_right_radius, 2*bottom_right_radius, 0, -90);
        path.lineTo(rect.left() + bottom_left_radius, rect.bottom());
        path.arcTo(rect.left(), rect.bottom() - 2*bottom_left_radius, 2*bottom_left_radius, 2*bottom_left_radius, 270, -90);
        path.lineTo(rect.left(), rect.top() + top_left_radius);
        path.arcTo(rect.left(), rect.top(), 2*top_left_radius, 2*top_left_radius, 180, -90);
        path.closeSubpath();
        pix_painter.setClipPath(path);
        style_sheet_target->render(&pix_painter);
    }

    QHash<QString, QString> get_stylesheet_for_object(QString object_name){
        QHash<QString, QString> style_options;

        // Pattern to match the object and its style block
        QRegularExpression re("#" + QRegularExpression::escape(object_name) + "\\s*\\{([^}]*)\\}");

        QString stylesheet = qApp->styleSheet();
        QRegularExpressionMatchIterator it = re.globalMatch(stylesheet);

        while (it.hasNext()) {
            QRegularExpressionMatch match = it.next();
            QString styleBlock = match.captured(1); // Get content between braces

            // Split by semicolon to get individual style declarations
            QStringList declarations = styleBlock.split(';', Qt::SkipEmptyParts);

            foreach(QString declaration, declarations){
                declaration = declaration.trimmed();
                if(declaration.isEmpty()) continue;

                // Split by first colon only
                int colonIndex = declaration.indexOf(':');
                if(colonIndex == -1) continue;

                QString key = declaration.left(colonIndex).trimmed();
                QString value = declaration.mid(colonIndex + 1).trimmed();

                if(!key.isEmpty() && !value.isEmpty()){
                    style_options.insert(key, value);
                }
            }
        }

        return style_options;
    }
};


class NonSegmentedProgressBar : public QFrame {
    Q_OBJECT
public:
    explicit NonSegmentedProgressBar(qreal value=1){
        _value = value;
        setObjectName("notifyProgressBar");

        base_layout = new QHBoxLayout(this);
        base_layout->setContentsMargins(QMargins(0,0,0,0));
        base_layout->setSpacing(0);
        progress_indicator = new ProgressIndicator(value);
        progress_indicator->setObjectName("notifyProgressIndicator");
        base_layout->addWidget(progress_indicator, 1);
        spacer_item = new QSpacerItem(0, 1);
        base_layout->addSpacerItem(spacer_item);

        update_indicator();
    }

public slots:
    void setValue(qreal value){
        //_value = value; update_indicator();
        progress_indicator->setValue(value);
    }

private:
    qreal _value;
    ProgressIndicator *progress_indicator = nullptr;
    QSpacerItem *spacer_item = nullptr;
    QHBoxLayout *base_layout = nullptr;

    void update_indicator(){
        qreal width = qreal(this->width());
        spacer_item->changeSize(width - width * _value, 1);
        base_layout->invalidate();
    }
};


class FadingLabel : public QLabel
{
    Q_OBJECT

public:
    explicit FadingLabel(QString text) : QLabel(text) {}
    bool is_clipped(){
        QTextDocument doc; layout_doc(doc); return doc.size().height() > height();
    }

protected:
    /* Paint text with a fade out at the bottom if it runs off the widget */
    void paintEvent(QPaintEvent *event) override {
        if (!is_clipped()) { // No clipping, just draw normally
            QLabel::paintEvent(event);
            return;
        }
        // Create a pixmap (for some reason the transparency with the mask makes it fade to black
        // instead of the background if this is painted directly on the widget. :/
        QPixmap pixmap(size());
        pixmap.fill(Qt::transparent);
        QPainter pixmap_painter(&pixmap);
        pixmap_painter.setRenderHint(QPainter::Antialiasing);
        pixmap_painter.translate(contentsRect().topLeft());
        QTextDocument doc;
        layout_doc(doc);
        QAbstractTextDocumentLayout::PaintContext ctx;
        ctx.palette = palette();
        ctx.palette.setColor(QPalette::Text, palette().color(foregroundRole()));
        doc.documentLayout()->draw(&pixmap_painter, ctx);
        pixmap_painter.resetTransform();
        // Create a gradient mask
        QFontMetrics fm(font());
        int height = pixmap.height();
        QLinearGradient gradient(0, 0, 0, height);
        gradient.setColorAt(0, Qt::black);
        gradient.setColorAt(1 - qreal(fm.height()) / qreal(height), Qt::black);
        gradient.setColorAt(1, Qt::transparent);
        // Paint as a mask using DestinationIn
        pixmap_painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        pixmap_painter.fillRect(pixmap.rect(), gradient);
        pixmap_painter.end();
        // Paint pixmap to widget
        QPainter painter(this);
        painter.drawPixmap(rect(), pixmap);
        painter.end();
    }

private:
    // The text is sanitized rich text; lay it out at the label's width.
    void layout_doc(QTextDocument &doc) const {
        doc.setDefaultFont(font());
        doc.setDocumentMargin(0);
        doc.setHtml(text());
        doc.setTextWidth(contentsRect().width());
    }
};


class notifypopup : public QWidget
{
    Q_OBJECT

public:
    enum class Urgency : uchar { Low = 0, Normal = 1, Critical = 2 };

    notifypopup(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                const QStringList &actions, const QVariantMap &hints, int timeout, uint id);

    // Distance from the anchored screen edge, used to stack popups.
    void set_stack_offset(int offset);
    // QSS margin on the side facing the next popup in the stack.
    int stack_overlap() const { return overlap; }

    // Replace the content of a live popup (notification replaces_id) and restart its timeout.
    void update_content(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                        const QStringList &actions, const QVariantMap &hints, int timeout);
    bool resident() const { return resident_; }
    bool transient() const { return transient_; }

signals:
    void heightChanged();
    void readyToClose(uint id, uint reason);
    void actionInvoked(uint id, const QString &action_key);

private slots:
    void closepopup(uint reason){ timeout_anim->stop(); emit readyToClose(popupid, reason); }

protected:
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void apply_content(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                       const QStringList &actions, const QVariantMap &hints, int timeout);
    QPixmap resolve_icon(const QString &app_icon, const QString &app_name, const QVariantMap &hints,
                         const XdgDesktopFile *desktop, const QString &category) const;
    void set_actions(const QStringList &actions);
    void apply_timeout(int timeout);
    void apply_style_properties(const QString &urgency_name, const QString &category);
    int read_stack_overlap() const;

    uint popupid;
    bool resident_ = false;
    bool transient_ = false;
    Urgency urgency_ = Urgency::Normal;
    int overlap = 0;
    int min_timeout = 0, max_timeout = 0, default_timeout = 0; // ms; 0 default = never expire
    bool has_default_action = false;
    QFrame *popup_frame = nullptr;
    QLabel *iconlabel = nullptr;
    QLabel *summarylabel = nullptr;
    QLabel *appnamelabel = nullptr;
    QFrame *actionsbox = nullptr;
    QHBoxLayout *actionslayout = nullptr;
    QString body_html; // sanitized body-markup
    QString summary_text;
    FadingLabel *bodylabel = nullptr;
    NonSegmentedProgressBar *timeout_bar = nullptr;
    QVariantAnimation *timeout_anim = nullptr; // bar value 1 -> 0 over full_timeout
    int full_timeout = 0; // ms; 0 = never expires
    bool started = false;
    bool anchor_top = false;
    bool anchor_left = false;
    LayerShellQt::Window *layer_window = nullptr;
};


#endif // NOTIFYPOPUP_H
