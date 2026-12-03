// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDSERVICE_H
#define CLIPBOARDSERVICE_H

#include "clipboarditem.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QTimer>

class DataControlClient;

class ClipboardService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.clipboard")

public:
    explicit ClipboardService(QObject *parent = nullptr);
    ~ClipboardService() override;

    void setup();

public slots:
    Q_SCRIPTABLE QString listItems() const;
    Q_SCRIPTABLE QString searchItems(const QString &query) const;
    Q_SCRIPTABLE bool isPaused() const { return m_paused; }
    Q_SCRIPTABLE bool isAvailable() const;

    Q_SCRIPTABLE void selectItem(const QString &id);
    Q_SCRIPTABLE void removeItem(const QString &id);
    Q_SCRIPTABLE void setPinned(const QString &id, bool pinned);
    Q_SCRIPTABLE void clear();
    Q_SCRIPTABLE void clearAll();
    Q_SCRIPTABLE void setPaused(bool paused);
    Q_SCRIPTABLE void reloadSettings();

signals:
    Q_SCRIPTABLE void historyChanged();
    Q_SCRIPTABLE void pausedChanged(bool paused);
    Q_SCRIPTABLE void availabilityChanged(bool available);

private slots:
    void onAvailabilityChanged(bool available);
    void onExternalSelectionStarted();
    void onSelectionCaptured(const QMap<QString, QByteArray> &mimeData);
    void onSecretSelectionObserved();
    void onSelectionCleared(quint64 selectionSeq);
    void onRestoreTimeout();

private:
    struct Entry {
        clipboard::ClipboardItem meta;
        QString hash;
        QString text;          // inline UTF-8 text (empty if stored in textBlob)
        QString textBlob;      // relative filename under blobs/ for large text
        QString htmlBlob;      // relative filename under blobs/ for optional text/html
        QString imageBlob;     // relative filename under blobs/ for PNG bytes
        QString thumbFile;     // relative filename under thumbs/
        QByteArray uriList;    // raw text/uri-list for files entries
        QString plainPaths;    // newline-separated paths/URIs for files entries
    };

    void loadSettings();
    void loadHistory();
    void saveHistory();
    void pruneOrphanFiles();
    void migrateStorageDir(const QString &oldDir, const QString &newDir);
    void deleteEntryFiles(const Entry &entry, const QString &baseDir);
    void clearEntries(bool includePinned);
    void enforceLimit();
    void clearActiveFlags();
    void resetActiveSelection();
    bool captureFiles(const QMap<QString, QByteArray> &mimeData, Entry &entry) const;
    bool captureText(const QMap<QString, QByteArray> &mimeData, const QString &base, Entry &entry, bool &ignored) const;
    bool captureImage(const QMap<QString, QByteArray> &mimeData, const QString &base, Entry &entry) const;
    int findIndexById(const QString &id) const;
    int findIndexByHash(const QString &hash) const;
    QString entryFullText(const Entry &entry) const;
    QMap<QString, QByteArray> buildSelectionPayload(const Entry &entry) const;

    QString activeStorageDir() const;
    static QString persistentStorageDir();
    static QString runtimeStorageDir();

    DataControlClient *m_client = nullptr;
    QList<Entry> m_entries;
    QString m_lastActiveId;
    QTimer m_restoreTimer;
    quint64 m_pendingRestoreSeq = 0;
    bool m_lastWasSecret = false;
    bool m_paused = false;

    int m_maxItems = clipboardconfig::max_items_default;
    bool m_persistOnExit = clipboardconfig::persist_on_exit_default;
    bool m_saveHistory = clipboardconfig::save_history_default;
    bool m_storeImages = clipboardconfig::store_images_default;
    int m_maxItemSizeMb = clipboardconfig::max_item_size_mb_default;
    bool m_ignoreWhitespace = clipboardconfig::ignore_whitespace_default;
};

#endif // CLIPBOARDSERVICE_H
