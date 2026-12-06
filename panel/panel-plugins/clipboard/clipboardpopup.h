// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDPOPUP_H
#define CLIPBOARDPOPUP_H

#include "clipboarditem.h"

#include <QList>
#include <QTimer>
#include <QWidget>

class ClipboardDelegate;
class ClipboardListModel;
class QLabel;
class QLineEdit;
class QListView;
class QToolButton;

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
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void setSelectedRow(int row);
    void updateListHeight();
    bool handleNavigationKey(QKeyEvent *event);

    QLineEdit *m_searchEdit = nullptr;
    QTimer m_searchTimer;
    QToolButton *m_pauseBtn = nullptr;
    QToolButton *m_clearBtn = nullptr;
    QLabel *m_pausedBanner = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QListView *m_listView = nullptr;
    ClipboardListModel *m_model = nullptr;
    ClipboardDelegate *m_delegate = nullptr;

    int m_selectedRow = -1;
};

#endif // CLIPBOARDPOPUP_H
