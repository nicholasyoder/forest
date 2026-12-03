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

const QStringList kPlainMimes = {
    QStringLiteral("text/plain;charset=utf-8"),
    QStringLiteral("UTF8_STRING"),
    QStringLiteral("text/plain"),
    QStringLiteral("STRING")
};

const QStringList kImageMimes = {
    QStringLiteral("image/png"),
    QStringLiteral("image/webp"),
    QStringLiteral("image/jpeg"),
    QStringLiteral("image/gif"),
    QStringLiteral("image/bmp")
};

qint64 nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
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

struct WorkerState;

struct OfferInfo {
    void *proxy = nullptr;
    QStringList mimes;
};

struct ActiveRead {
    int fd = -1;
    QString key;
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
    QHash<QString, std::shared_ptr<const QByteArray>> mimeData;
    WorkerState *state = nullptr;
};

struct ProtocolOps {
    void *(*createDevice)(void *mgr, wl_seat *seat, WorkerState *state);
    void (*destroyDevice)(void *dev);
    void (*destroyManager)(void *mgr);
    void (*setSelection)(void *dev, void *src);
    void (*receiveOffer)(void *offer, const char *mime, int fd);
    void (*destroyOffer)(void *offer);
    void *(*createSource)(void *mgr, SourcePayload *src);
    void (*offerSource)(void *src, const char *mime);
    void (*destroySource)(void *src);
};

struct WorkerState {
    DataControlClient *owner = nullptr;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_seat *seat = nullptr;

    // Populated during registry bind; whichever wins becomes manager/ops and the other is destroyed.
    ext_data_control_manager_v1 *extManager = nullptr;
    zwlr_data_control_manager_v1 *wlrManager = nullptr;
    const ProtocolOps *ops = nullptr;
    void *manager = nullptr;
    void *device = nullptr;

    QHash<void *, OfferInfo *> pendingOffers;
    OfferInfo *currentSelectionOffer = nullptr;

    SourcePayload *activeSource = nullptr;
    quint64 selectionSeq = 0;
    bool suppressNextNull = false;
    bool stopRequested = false;

    bool checkingSecretHint = false;
    std::vector<ActiveRead> activeReads;
    std::vector<ActiveWrite> activeWrites;

    qint64 maxItemSize = 10 * 1024 * 1024;
    bool storeImages = true;

    void destroyOffer(OfferInfo *offer) {
        if (!offer)
            return;
        if (offer->proxy && ops)
            ops->destroyOffer(offer->proxy);
        delete offer;
    }

    void destroySource(SourcePayload *src) {
        if (!src)
            return;
        if (src->proxy && ops)
            ops->destroySource(src->proxy);
        delete src;
    }

    void destroyActiveSourceQuietly() {
        SourcePayload *src = activeSource;
        activeSource = nullptr;
        destroySource(src);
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
        // Keep write end blocking for external sources; only our read end is O_NONBLOCK.
        setNonBlocking(fds[0]);
        ops->receiveOffer(offer->proxy, mime.toUtf8().constData(), fds[1]);
        ::close(fds[1]);

        activeReads.push_back({fds[0], key, maxBytes, nowMs() + kReadTimeoutMs, optional, false, {}});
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
            const QString plain = pickFirst(mimes, kPlainMimes);
            if (!plain.isEmpty())
                startRead(offer, plain, QStringLiteral("text/plain;charset=utf-8"), limit, true);
            wl_display_flush(display);
            return;
        }

        const QString plain = pickFirst(mimes, kPlainMimes);
        if (!plain.isEmpty()) {
            startRead(offer, plain, QStringLiteral("text/plain;charset=utf-8"), limit, false);
            if (mimes.contains(QStringLiteral("text/html")))
                startRead(offer, QStringLiteral("text/html"), QStringLiteral("text/html"),
                          qMin(limit, kMaxHtmlBytes), true);
            wl_display_flush(display);
            return;
        }

        if (storeImages) {
            const QString image = pickFirst(mimes, kImageMimes);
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
        if (offerProxy)
            destroyOffer(pendingOffers.take(offerProxy));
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
        activeWrites.push_back({fd, *it, 0, nowMs() + kWriteTimeoutMs});
    }

    void handleSourceCancelled(SourcePayload *src) {
        if (!src)
            return;
        if (activeSource == src)
            activeSource = nullptr;
        destroySource(src);
    }

    void applySetSelection(const QMap<QString, QByteArray> &mimeData) {
        if (mimeData.isEmpty()) {
            applyClearSelection();
            return;
        }

        auto *src = new SourcePayload;
        src->state = this;
        for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it)
            src->mimeData.insert(it.key(), std::make_shared<const QByteArray>(it.value()));

        src->proxy = ops->createSource(manager, src);
        for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it)
            ops->offerSource(src->proxy, it.key().toUtf8().constData());
        ops->offerSource(src->proxy, kSelfMarkerMime);
        ops->setSelection(device, src->proxy);

        // Old source is superseded; clear activeSource before its cancelled event arrives.
        destroyActiveSourceQuietly();
        activeSource = src;
        suppressNextNull = false;
        wl_display_flush(display);
    }

    void applyClearSelection() {
        suppressNextNull = true;
        destroyActiveSourceQuietly();
        ops->setSelection(device, nullptr);
        wl_display_flush(display);
    }

    void advanceReads(const std::vector<pollfd> &fds, size_t readsStart, qint64 tick) {
        bool anyDone = false;
        auto closeRead = [&](ActiveRead &rd, bool failed) {
            rd.failed = failed;
            ::close(rd.fd);
            rd.fd = -1;
            anyDone = true;
        };

        for (size_t i = 0; i < activeReads.size(); ++i) {
            ActiveRead &rd = activeReads[i];
            if (rd.fd < 0)
                continue;
            const short revents = fds[readsStart + i].revents;
            if (revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
                char buf[65536];
                for (;;) {
                    const ssize_t n = ::read(rd.fd, buf, sizeof(buf));
                    if (n > 0) {
                        if (rd.data.size() + n > rd.maxBytes) {
                            closeRead(rd, true);
                            break;
                        }
                        rd.data.append(buf, n);
                    } else if (n == 0) {
                        closeRead(rd, false);
                        break;
                    } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break;
                    } else if (errno == EINTR) {
                        continue;
                    } else {
                        closeRead(rd, true);
                        break;
                    }
                }
            } else if (tick >= rd.deadlineMs) {
                closeRead(rd, true);
            }
        }

        if (!anyDone || activeReads.empty())
            return;
        for (const ActiveRead &rd : activeReads) {
            if (rd.fd >= 0)
                return;
        }

        if (checkingSecretHint) {
            const bool isSecret = !activeReads.front().failed
                && activeReads.front().data.trimmed() == "secret";
            activeReads.clear();
            checkingSecretHint = false;
            if (isSecret)
                emit owner->secretSelectionObserved();
            else
                beginPayloadReads(currentSelectionOffer);
            return;
        }

        QMap<QString, QByteArray> result;
        bool primaryOk = true;
        for (const ActiveRead &rd : activeReads) {
            if (rd.failed) {
                if (!rd.optional)
                    primaryOk = false;
                continue;
            }
            if (!rd.data.isEmpty())
                result.insert(rd.key, rd.data);
        }
        activeReads.clear();
        if (primaryOk && !result.isEmpty())
            emit owner->selectionCaptured(result);
    }

    void advanceWrites(const std::vector<pollfd> &fds, size_t writesStart, qint64 tick) {
        for (size_t i = activeWrites.size(); i-- > 0;) {
            ActiveWrite &wr = activeWrites[i];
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
                activeWrites.erase(activeWrites.begin() + static_cast<ptrdiff_t>(i));
            }
        }
    }

    void cleanup() {
        cancelReads();
        for (ActiveWrite &wr : activeWrites)
            ::close(wr.fd);
        activeWrites.clear();
        destroyActiveSourceQuietly();
        destroyOffer(currentSelectionOffer);
        currentSelectionOffer = nullptr;
        for (OfferInfo *offer : std::as_const(pendingOffers))
            destroyOffer(offer);
        pendingOffers.clear();

        if (device && ops) ops->destroyDevice(device);
        if (manager && ops) ops->destroyManager(manager);
        if (extManager && extManager != manager) ext_data_control_manager_v1_destroy(extManager);
        if (wlrManager && wlrManager != manager) zwlr_data_control_manager_v1_destroy(wlrManager);
        if (seat) wl_seat_destroy(seat);
        if (registry) wl_registry_destroy(registry);
        if (display) wl_display_disconnect(display);
    }
};

// Parameterizes ext-data-control-v1 and wlr-data-control-unstable-v1 (identical interfaces).
template <typename T>
struct ProtocolBinding {
    static void onOffer(void *data, typename T::Offer *, const char *mime) {
        if (auto *offer = static_cast<OfferInfo *>(data); offer && mime)
            offer->mimes.append(QString::fromUtf8(mime));
    }
    static void onDataOffer(void *data, typename T::Device *, typename T::Offer *id) {
        auto *state = static_cast<WorkerState *>(data);
        auto *offer = new OfferInfo{id, {}};
        state->pendingOffers.insert(id, offer);
        T::addOfferListener(id, &kOfferListener, offer);
    }
    static void onSelection(void *data, typename T::Device *, typename T::Offer *id) {
        static_cast<WorkerState *>(data)->handleSelection(id);
    }
    static void onFinished(void *data, typename T::Device *) {
        static_cast<WorkerState *>(data)->stopRequested = true;
    }
    static void onPrimarySelection(void *data, typename T::Device *, typename T::Offer *id) {
        static_cast<WorkerState *>(data)->handlePrimarySelection(id);
    }
    static void onSourceSend(void *data, typename T::Source *, const char *mime, int32_t fd) {
        auto *src = static_cast<SourcePayload *>(data);
        src->state->handleSourceSend(src, mime, fd);
    }
    static void onSourceCancelled(void *data, typename T::Source *) {
        auto *src = static_cast<SourcePayload *>(data);
        src->state->handleSourceCancelled(src);
    }

    inline static constexpr typename T::OfferListener kOfferListener{onOffer};
    inline static constexpr typename T::DeviceListener kDeviceListener{
        onDataOffer, onSelection, onFinished, onPrimarySelection
    };
    inline static constexpr typename T::SourceListener kSourceListener{onSourceSend, onSourceCancelled};

    static const ProtocolOps &ops() {
        static const ProtocolOps table = {
            .createDevice = [](void *mgr, wl_seat *seat, WorkerState *state) -> void * {
                auto *dev = T::getDevice(static_cast<typename T::Manager *>(mgr), seat);
                T::addDeviceListener(dev, &kDeviceListener, state);
                return dev;
            },
            .destroyDevice = [](void *dev) { T::destroyDevice(static_cast<typename T::Device *>(dev)); },
            .destroyManager = [](void *mgr) { T::destroyManager(static_cast<typename T::Manager *>(mgr)); },
            .setSelection = [](void *dev, void *src) {
                T::setSelection(static_cast<typename T::Device *>(dev), static_cast<typename T::Source *>(src));
            },
            .receiveOffer = [](void *offer, const char *mime, int fd) {
                T::receiveOffer(static_cast<typename T::Offer *>(offer), mime, fd);
            },
            .destroyOffer = [](void *offer) { T::destroyOffer(static_cast<typename T::Offer *>(offer)); },
            .createSource = [](void *mgr, SourcePayload *src) -> void * {
                auto *proxy = T::createSource(static_cast<typename T::Manager *>(mgr));
                T::addSourceListener(proxy, &kSourceListener, src);
                return proxy;
            },
            .offerSource = [](void *src, const char *mime) {
                T::offerSource(static_cast<typename T::Source *>(src), mime);
            },
            .destroySource = [](void *src) { T::destroySource(static_cast<typename T::Source *>(src)); },
        };
        return table;
    }
};

#define DEFINE_DATA_CONTROL_TRAITS(Name, P)                                                                 \
struct Name {                                                                                               \
    using Manager = P##_data_control_manager_v1;                                                            \
    using Device = P##_data_control_device_v1;                                                              \
    using Offer = P##_data_control_offer_v1;                                                                \
    using Source = P##_data_control_source_v1;                                                              \
    using OfferListener = P##_data_control_offer_v1_listener;                                               \
    using DeviceListener = P##_data_control_device_v1_listener;                                             \
    using SourceListener = P##_data_control_source_v1_listener;                                             \
    static Device *getDevice(Manager *m, wl_seat *s) { return P##_data_control_manager_v1_get_data_device(m, s); } \
    static void addDeviceListener(Device *d, const DeviceListener *l, void *p) { P##_data_control_device_v1_add_listener(d, l, p); } \
    static void destroyDevice(Device *d) { P##_data_control_device_v1_destroy(d); }                         \
    static void destroyManager(Manager *m) { P##_data_control_manager_v1_destroy(m); }                      \
    static void setSelection(Device *d, Source *s) { P##_data_control_device_v1_set_selection(d, s); }      \
    static void addOfferListener(Offer *o, const OfferListener *l, void *p) { P##_data_control_offer_v1_add_listener(o, l, p); } \
    static void receiveOffer(Offer *o, const char *m, int fd) { P##_data_control_offer_v1_receive(o, m, fd); } \
    static void destroyOffer(Offer *o) { P##_data_control_offer_v1_destroy(o); }                            \
    static Source *createSource(Manager *m) { return P##_data_control_manager_v1_create_data_source(m); }   \
    static void addSourceListener(Source *s, const SourceListener *l, void *p) { P##_data_control_source_v1_add_listener(s, l, p); } \
    static void offerSource(Source *s, const char *m) { P##_data_control_source_v1_offer(s, m); }           \
    static void destroySource(Source *s) { P##_data_control_source_v1_destroy(s); }                         \
};

DEFINE_DATA_CONTROL_TRAITS(ExtTraits, ext)
DEFINE_DATA_CONTROL_TRAITS(WlrTraits, zwlr)
#undef DEFINE_DATA_CONTROL_TRAITS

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
        state.cleanup();
        emit availabilityChanged(false);
        return;
    }

    if (state.extManager) {
        state.ops = &ProtocolBinding<ExtTraits>::ops();
        state.manager = state.extManager;
        if (state.wlrManager) {
            zwlr_data_control_manager_v1_destroy(state.wlrManager);
            state.wlrManager = nullptr;
        }
    } else {
        state.ops = &ProtocolBinding<WlrTraits>::ops();
        state.manager = state.wlrManager;
    }
    state.device = state.ops->createDevice(state.manager, state.seat, &state);

    m_available.store(true);
    emit availabilityChanged(true);

    const int wlFd = wl_display_get_fd(state.display);

    while (!state.stopRequested) {
        state.maxItemSize = m_maxItemSize.load();
        state.storeImages = m_storeImages.load();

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
        auto clampTimeout = [&](qint64 deadline) {
            const int rem = static_cast<int>(qMax<qint64>(0, deadline - now));
            timeoutMs = (timeoutMs < 0) ? rem : qMin(timeoutMs, rem);
        };
        for (const ActiveRead &rd : state.activeReads)
            if (rd.fd >= 0)
                clampTimeout(rd.deadlineMs);
        for (const ActiveWrite &wr : state.activeWrites)
            clampTimeout(wr.deadlineMs);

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

        // Advance pipe I/O before dispatching Wayland events (which may mutate both vectors).
        const qint64 tick = nowMs();
        state.advanceReads(fds, readsStart, tick);
        state.advanceWrites(fds, writesStart, tick);

        if (dispatchWl && wl_display_dispatch_pending(state.display) < 0)
            break;
    }

    state.cleanup();
    m_available.store(false);
    emit availabilityChanged(false);
}
