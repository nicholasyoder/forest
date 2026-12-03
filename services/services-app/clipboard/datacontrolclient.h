// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DATACONTROLCLIENT_H
#define DATACONTROLCLIENT_H

#include <QByteArray>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>

#include <atomic>
#include <deque>

// Runs ext-data-control-v1 (falling back to wlr-data-control-unstable-v1) on its own
// wl_display connection in a worker thread so pasting into forest itself never deadlocks.
class DataControlClient : public QObject {
    Q_OBJECT

public:
    explicit DataControlClient(QObject *parent = nullptr);
    ~DataControlClient() override;

    void start();
    void stop();

    bool isAvailable() const { return m_available.load(); }

    void setLimits(qint64 maxItemSizeBytes, bool storeImages);
    void setSelection(const QMap<QString, QByteArray> &mimeData);
    void restoreSelection(const QMap<QString, QByteArray> &mimeData, quint64 expectedSeq);
    void clearSelection();

signals:
    void availabilityChanged(bool available);
    void externalSelectionStarted();
    void selectionCaptured(const QMap<QString, QByteArray> &mimeData);
    void secretSelectionObserved();
    void selectionCleared(quint64 selectionSeq);
    void selfSelectionCancelled();

private:
    struct Command {
        enum Type { SetSelection, RestoreSelection, ClearSelection, Stop } type;
        QMap<QString, QByteArray> mimeData;
        quint64 expectedSeq = 0;
    };

    class WorkerThread;

    void enqueue(Command cmd);
    void wakeWorker();
    void runLoop();

    WorkerThread *m_thread = nullptr;
    int m_wakePipe[2] = {-1, -1};
    QMutex m_cmdMutex;
    std::deque<Command> m_commands;
    std::atomic<bool> m_available{false};
    std::atomic<qint64> m_maxItemSize{10 * 1024 * 1024};
    std::atomic<bool> m_storeImages{true};
};

#endif // DATACONTROLCLIENT_H
