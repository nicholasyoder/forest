// SPDX-License-Identifier: LGPL-3.0-or-later

#include "datacontrolclient.h"

#include <QDebug>
#include <QHash>
#include <QStringList>

#include <wayland-client.h>
#include "wayland-ext-data-control-v1-client-protocol.h"
#include "wayland-wlr-data-control-unstable-v1-client-protocol.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <poll.h>
#include <signal.h>
#include <unistd.h>
#include <vector>

namespace {

constexpr const char *kSelfMarkerMime = "application/x-forest-clipboard-self";
constexpr const char *kPasswordHintMime = "x-kde-passwordManagerHint";
constexpr int kReadTimeoutMs = 3000;
constexpr int kWriteTimeoutMs = 5000;
constexpr qint64 kMaxHtmlBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxHintBytes = 256;

using SteadyClock = std::chrono::steady_clock;

qint64 nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               SteadyClock::now().time_since_epoch())
        .count();
}

void setNonBlocking(int fd) {
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0)
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

QString pickFirst(const QStringList &offered, const QStringList &candidates) {
    for (const QString &c : candidates)
        if (offered.contains(c))
            return c;
    return {};
}

struct OfferInfo {
    void *proxy = nullptr;
    QStringList mimes;
};

struct ActiveRead {
    int fd = -1;
    QString key;         // normalized key or raw mime
    qint64 maxBytes = 0;
    qint64 deadlineMs = 0;
    bool optional = false;
    bool failed = false;
    QByteArray data;
};

struct ActiveWrite {
    int fd = -1;
    std::shared_ptr<const QByteArray> data;
    qsizetype offset = 0;
    qint64 deadlineMs = 0;
};

struct SourcePayload {
    void *proxy = nullptr;
    bool isExt = false;
    QHash<QString, std::shared_ptr<const QByteArray>> mimeData;
    struct WorkerState *state = nullptr;
};

struct WorkerState {
    DataControlClient *owner = nullptr;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_seat *seat = nullptr;

    ext_data_control_manager_v1 *extManager = nullptr;
    ext_data_control_device_v1 *extDevice = nullptr;
    zwlr_data_control_manager_v1 *wlrManager = nullptr;
    zwlr_data_control_device_v1 *wlrDevice = nullptr;
    bool useExt = false;

    QHash<void *, OfferInfo *> pendingOffers;
    OfferInfo *currentSelectionOffer = nullptr;

    SourcePayload *activeSource = nullptr;
    quint64 selectionSeq = 0;
    bool suppressNextNull = false;
    bool stopRequested = false;

    // In-flight capture state
    bool checkingSecretHint = false;
    std::vector<ActiveRead> activeReads;
    std::vector<ActiveWrite> activeWrites;

    qint64 maxItemSize = 10 * 1024 * 1024;
    bool storeImages = true;

    void destroyOffer(OfferInfo *offer) {
        if (!offer)
            return;
        if (offer->proxy) {
            if (useExt)
                ext_data_control_offer_v1_destroy(static_cast<ext_data_control_offer_v1 *>(offer->proxy));
            else
                zwlr_data_control_offer_v1_destroy(static_cast<zwlr_data_control_offer_v1 *>(offer->proxy));
        }
        delete offer;
    }

    void cancelReads() {
        for (ActiveRead &r : activeReads) {
            if (r.fd >= 0)
                ::close(r.fd);
        }
        activeReads.clear();
        checkingSecretHint = false;
    }

    bool startRead(OfferInfo *offer, const QString &mime, const QString &key,
                   qint64 maxBytes, bool optional) {
        int fds[2];
        if (::pipe2(fds, O_CLOEXEC) < 0)
            return false;
        // Keep the write end blocking for external source clients; only our read end is O_NONBLOCK.
        setNonBlocking(fds[0]);
        const QByteArray mimeUtf8 = mime.toUtf8();
        if (useExt)
            ext_data_control_offer_v1_receive(static_cast<ext_data_control_offer_v1 *>(offer->proxy),
                                              mimeUtf8.constData(), fds[1]);
        else
            zwlr_data_control_offer_v1_receive(static_cast<zwlr_data_control_offer_v1 *>(offer->proxy),
                                               mimeUtf8.constData(), fds[1]);
        ::close(fds[1]);

        ActiveRead rd;
        rd.fd = fds[0];
        rd.key = key;
        rd.maxBytes = maxBytes;
        rd.deadlineMs = nowMs() + kReadTimeoutMs;
        rd.optional = optional;
        activeReads.push_back(std::move(rd));
        return true;
    }

    void beginPayloadReads(OfferInfo *offer) {
        if (!offer)
            return;
        const QStringList &mimes = offer->mimes;
        const qint64 limit = maxItemSize;

        if (mimes.contains(QStringLiteral("text/uri-list"))) {
            startRead(offer, QStringLiteral("text/uri-list"), QStringLiteral("text/uri-list"),
                      qMin(limit, kMaxHtmlBytes), false);
            const QString plain = pickFirst(mimes, {
                QStringLiteral("text/plain;charset=utf-8"),
                QStringLiteral("UTF8_STRING"),
                QStringLiteral("text/plain")
            });
            if (!plain.isEmpty())
                startRead(offer, plain, QStringLiteral("text/plain;charset=utf-8"), limit, true);
            wl_display_flush(display);
            return;
        }

        const QString plain = pickFirst(mimes, {
            QStringLiteral("text/plain;charset=utf-8"),
            QStringLiteral("UTF8_STRING"),
            QStringLiteral("text/plain"),
            QStringLiteral("STRING")
        });
        if (!plain.isEmpty()) {
            startRead(offer, plain, QStringLiteral("text/plain;charset=utf-8"), limit, false);
            if (mimes.contains(QStringLiteral("text/html")))
                startRead(offer, QStringLiteral("text/html"), QStringLiteral("text/html"),
                          qMin(limit, kMaxHtmlBytes), true);
            wl_display_flush(display);
            return;
        }

        if (storeImages) {
            const QString image = pickFirst(mimes, {
                QStringLiteral("image/png"),
                QStringLiteral("image/webp"),
                QStringLiteral("image/jpeg"),
                QStringLiteral("image/gif"),
                QStringLiteral("image/bmp")
            });
            if (!image.isEmpty()) {
                startRead(offer, image, image, limit, false);
                wl_display_flush(display);
            }
        }
    }

    void handleSelection(void *offerProxy) {
        cancelReads();
        destroyOffer(currentSelectionOffer);
        currentSelectionOffer = nullptr;
        const quint64 seq = ++selectionSeq;

        if (!offerProxy) {
            if (suppressNextNull) {
                suppressNextNull = false;
                return;
            }
            emit owner->selectionCleared(seq);
            return;
        }
        suppressNextNull = false;

        OfferInfo *offer = pendingOffers.take(offerProxy);
        if (!offer)
            return;
        currentSelectionOffer = offer;

        if (offer->mimes.contains(QLatin1String(kSelfMarkerMime)))
            return;

        emit owner->externalSelectionStarted();

        if (offer->mimes.contains(QLatin1String(kPasswordHintMime))) {
            checkingSecretHint = true;
            if (startRead(offer, QLatin1String(kPasswordHintMime),
                          QLatin1String(kPasswordHintMime), kMaxHintBytes, false)) {
                wl_display_flush(display);
                return;
            }
            checkingSecretHint = false;
        }

        beginPayloadReads(offer);
    }

    void handlePrimarySelection(void *offerProxy) {
        if (!offerProxy)
            return;
        OfferInfo *offer = pendingOffers.take(offerProxy);
        destroyOffer(offer);
    }

    void handleSourceSend(SourcePayload *src, const char *mimeType, int fd) {
        if (!src || !mimeType) {
            ::close(fd);
            return;
        }
        const auto it = src->mimeData.constFind(QString::fromUtf8(mimeType));
        if (it == src->mimeData.constEnd() || !*it || (*it)->isEmpty()) {
            ::close(fd);
            return;
        }
        setNonBlocking(fd);
        ActiveWrite wr;
        wr.fd = fd;
        wr.data = *it;
        wr.offset = 0;
        wr.deadlineMs = nowMs() + kWriteTimeoutMs;
        activeWrites.push_back(std::move(wr));
    }

    void handleSourceCancelled(SourcePayload *src) {
        if (!src)
            return;
        const bool wasActive = (activeSource == src);
        if (wasActive)
            activeSource = nullptr;
        if (src->proxy) {
            if (src->isExt)
                ext_data_control_source_v1_destroy(static_cast<ext_data_control_source_v1 *>(src->proxy));
            else
                zwlr_data_control_source_v1_destroy(static_cast<zwlr_data_control_source_v1 *>(src->proxy));
            src->proxy = nullptr;
        }
        delete src;
        if (wasActive)
            emit owner->selfSelectionCancelled();
    }

    void destroyActiveSourceQuietly() {
        if (!activeSource)
            return;
        SourcePayload *src = activeSource;
        activeSource = nullptr;
        if (src->proxy) {
            if (src->isExt)
                ext_data_control_source_v1_destroy(static_cast<ext_data_control_source_v1 *>(src->proxy));
            else
                zwlr_data_control_source_v1_destroy(static_cast<zwlr_data_control_source_v1 *>(src->proxy));
            src->proxy = nullptr;
        }
        delete src;
    }

    void applySetSelection(const QMap<QString, QByteArray> &mimeData);
    void applyClearSelection();
};

// --- ext-data-control-v1 listeners ---

void extOfferHandleOffer(void *data, ext_data_control_offer_v1 *, const char *mime) {
    auto *offer = static_cast<OfferInfo *>(data);
    if (offer && mime)
        offer->mimes.append(QString::fromUtf8(mime));
}

const ext_data_control_offer_v1_listener kExtOfferListener = {
    .offer = extOfferHandleOffer,
};

void extDeviceHandleDataOffer(void *data, ext_data_control_device_v1 *, ext_data_control_offer_v1 *id) {
    auto *state = static_cast<WorkerState *>(data);
    auto *offer = new OfferInfo{id, {}};
    state->pendingOffers.insert(id, offer);
    ext_data_control_offer_v1_add_listener(id, &kExtOfferListener, offer);
}

void extDeviceHandleSelection(void *data, ext_data_control_device_v1 *, ext_data_control_offer_v1 *id) {
    static_cast<WorkerState *>(data)->handleSelection(id);
}

void extDeviceHandleFinished(void *data, ext_data_control_device_v1 *) {
    auto *state = static_cast<WorkerState *>(data);
    state->stopRequested = true;
}

void extDeviceHandlePrimarySelection(void *data, ext_data_control_device_v1 *, ext_data_control_offer_v1 *id) {
    static_cast<WorkerState *>(data)->handlePrimarySelection(id);
}

const ext_data_control_device_v1_listener kExtDeviceListener = {
    .data_offer = extDeviceHandleDataOffer,
    .selection = extDeviceHandleSelection,
    .finished = extDeviceHandleFinished,
    .primary_selection = extDeviceHandlePrimarySelection,
};

void extSourceHandleSend(void *data, ext_data_control_source_v1 *, const char *mime, int32_t fd) {
    auto *src = static_cast<SourcePayload *>(data);
    src->state->handleSourceSend(src, mime, fd);
}

void extSourceHandleCancelled(void *data, ext_data_control_source_v1 *) {
    auto *src = static_cast<SourcePayload *>(data);
    src->state->handleSourceCancelled(src);
}

const ext_data_control_source_v1_listener kExtSourceListener = {
    .send = extSourceHandleSend,
    .cancelled = extSourceHandleCancelled,
};

// --- wlr-data-control-unstable-v1 listeners ---

void wlrOfferHandleOffer(void *data, zwlr_data_control_offer_v1 *, const char *mime) {
    auto *offer = static_cast<OfferInfo *>(data);
    if (offer && mime)
        offer->mimes.append(QString::fromUtf8(mime));
}

const zwlr_data_control_offer_v1_listener kWlrOfferListener = {
    .offer = wlrOfferHandleOffer,
};

void wlrDeviceHandleDataOffer(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *id) {
    auto *state = static_cast<WorkerState *>(data);
    auto *offer = new OfferInfo{id, {}};
    state->pendingOffers.insert(id, offer);
    zwlr_data_control_offer_v1_add_listener(id, &kWlrOfferListener, offer);
}

void wlrDeviceHandleSelection(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *id) {
    static_cast<WorkerState *>(data)->handleSelection(id);
}

void wlrDeviceHandleFinished(void *data, zwlr_data_control_device_v1 *) {
    auto *state = static_cast<WorkerState *>(data);
    state->stopRequested = true;
}

void wlrDeviceHandlePrimarySelection(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *id) {
    static_cast<WorkerState *>(data)->handlePrimarySelection(id);
}

const zwlr_data_control_device_v1_listener kWlrDeviceListener = {
    .data_offer = wlrDeviceHandleDataOffer,
    .selection = wlrDeviceHandleSelection,
    .finished = wlrDeviceHandleFinished,
    .primary_selection = wlrDeviceHandlePrimarySelection,
};

void wlrSourceHandleSend(void *data, zwlr_data_control_source_v1 *, const char *mime, int32_t fd) {
    auto *src = static_cast<SourcePayload *>(data);
    src->state->handleSourceSend(src, mime, fd);
}

void wlrSourceHandleCancelled(void *data, zwlr_data_control_source_v1 *) {
    auto *src = static_cast<SourcePayload *>(data);
    src->state->handleSourceCancelled(src);
}

const zwlr_data_control_source_v1_listener kWlrSourceListener = {
    .send = wlrSourceHandleSend,
    .cancelled = wlrSourceHandleCancelled,
};

void WorkerState::applySetSelection(const QMap<QString, QByteArray> &mimeData) {
    if (mimeData.isEmpty()) {
        applyClearSelection();
        return;
    }

    auto *src = new SourcePayload;
    src->isExt = useExt;
    src->state = this;
    for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it)
        src->mimeData.insert(it.key(), std::make_shared<const QByteArray>(it.value()));

    if (useExt) {
        auto *proxy = ext_data_control_manager_v1_create_data_source(extManager);
        src->proxy = proxy;
        ext_data_control_source_v1_add_listener(proxy, &kExtSourceListener, src);
        for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it)
            ext_data_control_source_v1_offer(proxy, it.key().toUtf8().constData());
        ext_data_control_source_v1_offer(proxy, kSelfMarkerMime);
        ext_data_control_device_v1_set_selection(extDevice, proxy);
    } else {
        auto *proxy = zwlr_data_control_manager_v1_create_data_source(wlrManager);
        src->proxy = proxy;
        zwlr_data_control_source_v1_add_listener(proxy, &kWlrSourceListener, src);
        for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it)
            zwlr_data_control_source_v1_offer(proxy, it.key().toUtf8().constData());
        zwlr_data_control_source_v1_offer(proxy, kSelfMarkerMime);
        zwlr_data_control_device_v1_set_selection(wlrDevice, proxy);
    }

    // Old source is superseded; clear activeSource before its cancelled event arrives.
    destroyActiveSourceQuietly();
    activeSource = src;
    suppressNextNull = false;
    wl_display_flush(display);
}

void WorkerState::applyClearSelection() {
    suppressNextNull = true;
    destroyActiveSourceQuietly();
    if (useExt)
        ext_data_control_device_v1_set_selection(extDevice, nullptr);
    else
        zwlr_data_control_device_v1_set_selection(wlrDevice, nullptr);
    wl_display_flush(display);
}

void registryHandleGlobal(void *data, wl_registry *registry, uint32_t name,
                          const char *interface, uint32_t version) {
    auto *state = static_cast<WorkerState *>(data);
    if (!state->seat && std::strcmp(interface, wl_seat_interface.name) == 0) {
        state->seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
    } else if (!state->extManager && std::strcmp(interface, ext_data_control_manager_v1_interface.name) == 0) {
        state->extManager = static_cast<ext_data_control_manager_v1 *>(
            wl_registry_bind(registry, name, &ext_data_control_manager_v1_interface, 1));
    } else if (!state->wlrManager && std::strcmp(interface, zwlr_data_control_manager_v1_interface.name) == 0) {
        const uint32_t v = version >= 2 ? 2 : 1;
        state->wlrManager = static_cast<zwlr_data_control_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_data_control_manager_v1_interface, v));
    }
}

void registryHandleGlobalRemove(void *, wl_registry *, uint32_t) {}

const wl_registry_listener kRegistryListener = {
    .global = registryHandleGlobal,
    .global_remove = registryHandleGlobalRemove,
};

} // namespace

class DataControlClient::WorkerThread : public QThread {
public:
    explicit WorkerThread(DataControlClient *owner) : QThread(owner), m_owner(owner) {}
protected:
    void run() override { m_owner->runLoop(); }
private:
    DataControlClient *m_owner;
};

DataControlClient::DataControlClient(QObject *parent) : QObject(parent) {
    if (::pipe2(m_wakePipe, O_CLOEXEC | O_NONBLOCK) < 0)
        m_wakePipe[0] = m_wakePipe[1] = -1;
}

DataControlClient::~DataControlClient() {
    stop();
    if (m_wakePipe[0] >= 0) ::close(m_wakePipe[0]);
    if (m_wakePipe[1] >= 0) ::close(m_wakePipe[1]);
}

void DataControlClient::start() {
    if (m_thread)
        return;
    m_thread = new WorkerThread(this);
    m_thread->start();
}

void DataControlClient::stop() {
    if (!m_thread)
        return;
    enqueue({Command::Stop, {}, 0});
    m_thread->wait(3000);
    if (m_thread->isRunning()) {
        m_thread->terminate();
        m_thread->wait(1000);
    }
    delete m_thread;
    m_thread = nullptr;
}

void DataControlClient::setLimits(qint64 maxItemSizeBytes, bool storeImages) {
    m_maxItemSize.store(maxItemSizeBytes);
    m_storeImages.store(storeImages);
    wakeWorker();
}

void DataControlClient::setSelection(const QMap<QString, QByteArray> &mimeData) {
    enqueue({Command::SetSelection, mimeData, 0});
}

void DataControlClient::restoreSelection(const QMap<QString, QByteArray> &mimeData, quint64 expectedSeq) {
    enqueue({Command::RestoreSelection, mimeData, expectedSeq});
}

void DataControlClient::clearSelection() {
    enqueue({Command::ClearSelection, {}, 0});
}

void DataControlClient::enqueue(Command cmd) {
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.push_back(std::move(cmd));
    }
    wakeWorker();
}

void DataControlClient::wakeWorker() {
    if (m_wakePipe[1] >= 0) {
        const char b = 1;
        const ssize_t ignored = ::write(m_wakePipe[1], &b, 1);
        Q_UNUSED(ignored);
    }
}

void DataControlClient::runLoop() {
    ::signal(SIGPIPE, SIG_IGN);

    WorkerState state;
    state.owner = this;
    state.maxItemSize = m_maxItemSize.load();
    state.storeImages = m_storeImages.load();

    state.display = wl_display_connect(nullptr);
    if (!state.display) {
        qWarning() << "Clipboard: failed to connect to Wayland display";
        emit availabilityChanged(false);
        return;
    }

    state.registry = wl_display_get_registry(state.display);
    wl_registry_add_listener(state.registry, &kRegistryListener, &state);
    wl_display_roundtrip(state.display);

    if (!state.seat || (!state.extManager && !state.wlrManager)) {
        qWarning() << "Clipboard: compositor does not advertise data-control protocol";
        if (state.extManager) ext_data_control_manager_v1_destroy(state.extManager);
        if (state.wlrManager) zwlr_data_control_manager_v1_destroy(state.wlrManager);
        if (state.seat) wl_seat_destroy(state.seat);
        wl_registry_destroy(state.registry);
        wl_display_disconnect(state.display);
        emit availabilityChanged(false);
        return;
    }

    if (state.extManager) {
        state.useExt = true;
        if (state.wlrManager) {
            zwlr_data_control_manager_v1_destroy(state.wlrManager);
            state.wlrManager = nullptr;
        }
        state.extDevice = ext_data_control_manager_v1_get_data_device(state.extManager, state.seat);
        ext_data_control_device_v1_add_listener(state.extDevice, &kExtDeviceListener, &state);
    } else {
        state.useExt = false;
        state.wlrDevice = zwlr_data_control_manager_v1_get_data_device(state.wlrManager, state.seat);
        zwlr_data_control_device_v1_add_listener(state.wlrDevice, &kWlrDeviceListener, &state);
    }

    m_available.store(true);
    emit availabilityChanged(true);

    const int wlFd = wl_display_get_fd(state.display);

    while (!state.stopRequested) {
        state.maxItemSize = m_maxItemSize.load();
        state.storeImages = m_storeImages.load();

        // Drain queued commands from the main thread.
        for (;;) {
            Command cmd;
            {
                QMutexLocker lock(&m_cmdMutex);
                if (m_commands.empty())
                    break;
                cmd = std::move(m_commands.front());
                m_commands.pop_front();
            }
            if (cmd.type == Command::Stop) {
                state.stopRequested = true;
                break;
            } else if (cmd.type == Command::SetSelection) {
                state.applySetSelection(cmd.mimeData);
            } else if (cmd.type == Command::RestoreSelection) {
                // Only restore if no newer selection arrived since the NULL event.
                if (state.currentSelectionOffer == nullptr && state.selectionSeq == cmd.expectedSeq)
                    state.applySetSelection(cmd.mimeData);
            } else if (cmd.type == Command::ClearSelection) {
                state.applyClearSelection();
            }
        }
        if (state.stopRequested)
            break;

        while (wl_display_prepare_read(state.display) != 0) {
            if (wl_display_dispatch_pending(state.display) < 0) {
                state.stopRequested = true;
                break;
            }
        }
        if (state.stopRequested) {
            wl_display_cancel_read(state.display);
            break;
        }
        short wlEvents = POLLIN;
        if (wl_display_flush(state.display) < 0) {
            if (errno == EAGAIN) {
                wlEvents |= POLLOUT;
            } else {
                wl_display_cancel_read(state.display);
                break;
            }
        }

        std::vector<pollfd> fds;
        fds.reserve(2 + state.activeReads.size() + state.activeWrites.size());
        fds.push_back({wlFd, wlEvents, 0});
        const size_t wakeIdx = fds.size();
        if (m_wakePipe[0] >= 0)
            fds.push_back({m_wakePipe[0], POLLIN, 0});

        const size_t readsStart = fds.size();
        for (const ActiveRead &rd : state.activeReads)
            fds.push_back({rd.fd, POLLIN, 0});

        const size_t writesStart = fds.size();
        for (const ActiveWrite &wr : state.activeWrites)
            fds.push_back({wr.fd, POLLOUT, 0});

        int timeoutMs = -1;
        const qint64 now = nowMs();
        for (const ActiveRead &rd : state.activeReads) {
            const int rem = static_cast<int>(qMax<qint64>(0, rd.deadlineMs - now));
            timeoutMs = (timeoutMs < 0) ? rem : qMin(timeoutMs, rem);
        }
        for (const ActiveWrite &wr : state.activeWrites) {
            const int rem = static_cast<int>(qMax<qint64>(0, wr.deadlineMs - now));
            timeoutMs = (timeoutMs < 0) ? rem : qMin(timeoutMs, rem);
        }

        const int ready = ::poll(fds.data(), fds.size(), timeoutMs);
        if (ready < 0) {
            wl_display_cancel_read(state.display);
            if (errno == EINTR)
                continue;
            break;
        }

        bool dispatchWl = false;
        if (fds[0].revents & (POLLIN | POLLERR | POLLHUP)) {
            if (wl_display_read_events(state.display) < 0)
                break;
            dispatchWl = true;
        } else {
            wl_display_cancel_read(state.display);
        }

        if (m_wakePipe[0] >= 0 && (fds[wakeIdx].revents & POLLIN)) {
            char drain[64];
            while (::read(m_wakePipe[0], drain, sizeof(drain)) > 0) {}
        }

        // Advance in-flight reads and writes before dispatching Wayland events (which may mutate both vectors).
        const qint64 tick = nowMs();
        bool anyReadDone = false;
        for (size_t i = 0; i < state.activeReads.size(); ++i) {
            ActiveRead &rd = state.activeReads[i];
            if (rd.fd < 0)
                continue;
            const short revents = fds[readsStart + i].revents;
            if (revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
                char buf[65536];
                for (;;) {
                    const ssize_t n = ::read(rd.fd, buf, sizeof(buf));
                    if (n > 0) {
                        if (rd.data.size() + n > rd.maxBytes) {
                            rd.failed = true;
                            ::close(rd.fd);
                            rd.fd = -1;
                            anyReadDone = true;
                            break;
                        }
                        rd.data.append(buf, n);
                    } else if (n == 0) {
                        ::close(rd.fd);
                        rd.fd = -1;
                        anyReadDone = true;
                        break;
                    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break;
                    } else if (errno == EINTR) {
                        continue;
                    } else {
                        rd.failed = true;
                        ::close(rd.fd);
                        rd.fd = -1;
                        anyReadDone = true;
                        break;
                    }
                }
            } else if (tick >= rd.deadlineMs) {
                rd.failed = true;
                ::close(rd.fd);
                rd.fd = -1;
                anyReadDone = true;
            }
        }

        if (anyReadDone && !state.activeReads.empty()) {
            bool allFinished = true;
            for (const ActiveRead &rd : state.activeReads) {
                if (rd.fd >= 0) {
                    allFinished = false;
                    break;
                }
            }
            if (allFinished) {
                if (state.checkingSecretHint) {
                    const QByteArray hint = state.activeReads.front().data.trimmed();
                    const bool isSecret = !state.activeReads.front().failed && hint == "secret";
                    state.activeReads.clear();
                    state.checkingSecretHint = false;
                    if (isSecret)
                        emit secretSelectionObserved();
                    else
                        state.beginPayloadReads(state.currentSelectionOffer);
                } else {
                    QMap<QString, QByteArray> result;
                    bool primaryOk = true;
                    for (const ActiveRead &rd : state.activeReads) {
                        if (rd.failed) {
                            if (!rd.optional)
                                primaryOk = false;
                            continue;
                        }
                        if (!rd.data.isEmpty())
                            result.insert(rd.key, rd.data);
                    }
                    state.activeReads.clear();
                    if (primaryOk && !result.isEmpty())
                        emit selectionCaptured(result);
                }
            }
        }

        // Advance in-flight writes.
        for (size_t i = state.activeWrites.size(); i-- > 0;) {
            ActiveWrite &wr = state.activeWrites[i];
            const short revents = fds[writesStart + i].revents;
            bool done = false;
            if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
                done = true;
            } else if (revents & POLLOUT) {
                while (wr.offset < wr.data->size()) {
                    const ssize_t n = ::write(wr.fd, wr.data->constData() + wr.offset,
                                              static_cast<size_t>(wr.data->size() - wr.offset));
                    if (n > 0) {
                        wr.offset += n;
                    } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                        break;
                    } else if (n < 0 && errno == EINTR) {
                        continue;
                    } else {
                        done = true;
                        break;
                    }
                }
                if (wr.offset >= wr.data->size())
                    done = true;
            } else if (tick >= wr.deadlineMs) {
                done = true;
            }
            if (done) {
                ::close(wr.fd);
                state.activeWrites.erase(state.activeWrites.begin() + static_cast<ptrdiff_t>(i));
            }
        }

        if (dispatchWl && wl_display_dispatch_pending(state.display) < 0)
            break;
    }

    // Teardown.
    state.cancelReads();
    for (ActiveWrite &wr : state.activeWrites)
        ::close(wr.fd);
    state.activeWrites.clear();
    state.destroyActiveSourceQuietly();
    state.destroyOffer(state.currentSelectionOffer);
    state.currentSelectionOffer = nullptr;
    for (OfferInfo *offer : std::as_const(state.pendingOffers))
        state.destroyOffer(offer);
    state.pendingOffers.clear();

    if (state.extDevice) ext_data_control_device_v1_destroy(state.extDevice);
    if (state.wlrDevice) zwlr_data_control_device_v1_destroy(state.wlrDevice);
    if (state.extManager) ext_data_control_manager_v1_destroy(state.extManager);
    if (state.wlrManager) zwlr_data_control_manager_v1_destroy(state.wlrManager);
    if (state.seat) wl_seat_destroy(state.seat);
    if (state.registry) wl_registry_destroy(state.registry);
    wl_display_disconnect(state.display);

    m_available.store(false);
    emit availabilityChanged(false);
}
