// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SHAREPICKER_H
#define SHAREPICKER_H

#include <QDialog>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QString>

class ExtForeignToplevelHandle;
class ExtForeignToplevelList;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QTabWidget;

struct ShareEntry {
    enum class Kind { Monitor, Window, Other };
    Kind kind = Kind::Other;
    QString rawLine;
    // Monitor: output name + description. Window: title + ext-foreign-toplevel identifier.
    QString name;
    QString detail;
};

QList<ShareEntry> parseShareEntries(const QByteArray &input);

class SharePicker : public QDialog {
    Q_OBJECT

public:
    explicit SharePicker(const QList<ShareEntry> &entries, QWidget *parent = nullptr);
    ~SharePicker() override;

    QString selectedLine() const;

private:
    QListWidget *createListWidget();
    QListWidget *activeList() const;
    void populateThumbnails();
    void grabWindowThumbnail(const QString &identifier, ExtForeignToplevelHandle *handle);
    void setThumbnail(QListWidgetItem *item, const QImage &image, ShareEntry::Kind kind);
    void updateShareButton();

    QTabWidget *m_tabs = nullptr;
    QListWidget *m_monitorList = nullptr;
    QListWidget *m_windowList = nullptr;
    QPushButton *m_shareButton = nullptr;

    ExtForeignToplevelList *m_extList = nullptr;
    QHash<QString, QListWidgetItem *> m_monitorItems;
    QHash<QString, QListWidgetItem *> m_windowItems;
    QHash<QString, QPointer<ExtForeignToplevelHandle>> m_handlesById;
    bool m_captureReady = false;
};

#endif // SHAREPICKER_H
