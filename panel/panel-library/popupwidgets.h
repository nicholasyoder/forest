// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef POPUPWIDGETS_H
#define POPUPWIDGETS_H

#include <QFrame>
#include <QIcon>
#include <QLabel>
#include <QScrollArea>
#include <QSize>
#include <QString>

// Single-line label that elides to its available width without forcing its parent wider.
class ElidedLabel : public QLabel
{
    Q_OBJECT

public:
    explicit ElidedLabel(const QString &fullText = QString(),
                         Qt::TextElideMode mode = Qt::ElideRight,
                         QWidget *parent = nullptr);

    QString fullText() const { return m_fullText; }
    void setFullText(const QString &fullText, const QString &customToolTip = QString());
    void setAutoToolTip(bool enable);
    QString elidedText() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateToolTip();

    QString m_fullText;
    QString m_customToolTip;
    Qt::TextElideMode m_mode;
    bool m_autoToolTip = true;
};

// Theme-sized icon widget (set via QSS `qproperty-iconSize`) painted sharp at device DPR.
class PopupIcon : public QFrame
{
    Q_OBJECT
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)

public:
    explicit PopupIcon(QWidget *parent = nullptr);

    void setIcon(const QIcon &icon);
    QSize iconSize() const { return m_iconSize; }
    void setIconSize(const QSize &size);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon m_icon;
    QSize m_iconSize{24, 24};
};

// Vertical scroll area whose height tracks its content up to its QSS `max-height`.
class PopupScrollArea : public QScrollArea
{
    Q_OBJECT

public:
    explicit PopupScrollArea(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;
};

#endif // POPUPWIDGETS_H
