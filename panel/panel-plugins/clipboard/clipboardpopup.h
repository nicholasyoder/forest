// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDPOPUP_H
#define CLIPBOARDPOPUP_H

#include "clipboarditem.h"

#include <QList>
#include <QTimer>
#include <QWidget>

class ClipboardRow;
class QLabel;
class QLineEdit;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

class ClipboardPopup : public QWidget {
    Q_OBJECT

public:
    explicit ClipboardPopup(QWidget *parent = nullptr);

    void setItems(const QList<clipboard::ClipboardItem> &items, bool serviceAvailable);
    void setPaused(bool paused);
    void resetForShow();
    void focusSearch();
    QString searchQuery() const;

signals:
    void searchChanged(const QString &query);
    void selectRequested(const QString &id);
    void pinRequested(const QString &id, bool pinned);
    void removeRequested(const QString &id);
    void clearRequested();
    void pauseToggled(bool paused);
    void closeRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void addSectionHeader(const QString &title);
    void addRow(const clipboard::ClipboardItem &item);
    void setSelectedIndex(int index);
    bool handleNavigationKey(QKeyEvent *event);

    QLineEdit *m_searchEdit = nullptr;
    QTimer m_searchTimer;
    QToolButton *m_pauseBtn = nullptr;
    QToolButton *m_clearBtn = nullptr;
    QLabel *m_pausedBanner = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_listContainer = nullptr;
    QVBoxLayout *m_listLayout = nullptr;

    QList<ClipboardRow *> m_rows;
    int m_selectedIndex = -1;
};

#endif // CLIPBOARDPOPUP_H
