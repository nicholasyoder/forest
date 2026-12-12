// SPDX-License-Identifier: LGPL-3.0-or-later

#include "toplevelcapture.h"

#include "extforeigntoplevelhandle.h"
#include "waylandutil.h"

#include <QTransform>
#include <QWaylandClientExtension>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandintegration_p.h>
#include <QtWaylandClient/private/qwaylandshm_p.h>

#include <climits>
#include <cstdint>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "qwayland-ext-image-capture-source-v1.h"
#include "qwayland-ext-image-copy-capture-v1.h"

namespace {

class SourceManager : public QWaylandClientExtensionTemplate<SourceManager,
                          &QtWayland::ext_foreign_toplevel_image_capture_source_manager_v1::destroy>,
                      public QtWayland::ext_foreign_toplevel_image_capture_source_manager_v1 {
public:
    SourceManager() : QWaylandClientExtensionTemplate(1) {}
};

class OutputSourceManager : public QWaylandClientExtensionTemplate<OutputSourceManager,
                                &QtWayland::ext_output_image_capture_source_manager_v1::destroy>,
                            public QtWayland::ext_output_image_capture_source_manager_v1 {
public:
    OutputSourceManager() : QWaylandClientExtensionTemplate(1) {}
};

class CopyManager : public QWaylandClientExtensionTemplate<CopyManager,
                        &QtWayland::ext_image_copy_capture_manager_v1::destroy>,
                    public QtWayland::ext_image_copy_capture_manager_v1 {
public:
    CopyManager() : QWaylandClientExtensionTemplate(1) {}
};

constexpr uint32_t WL_SHM_ARGB8888 = 0;
constexpr uint32_t WL_SHM_XRGB8888 = 1;
// wlroots may send the DRM fourcc instead of the wl_shm enum for ARGB/XRGB;
// its GL renderer natively offers only the ABGR/XBGR variants.
constexpr uint32_t FOURCC_ARGB8888 = 0x34325241;
constexpr uint32_t FOURCC_XRGB8888 = 0x34325258;
constexpr uint32_t FOURCC_ABGR8888 = 0x34324241;
constexpr uint32_t FOURCC_XBGR8888 = 0x34324258;

// Normalizes to the wl_shm format value; 0 if unsupported. Higher is preferred
// (alpha first, so shaped/translucent windows keep it).
int shmRank(uint32_t format, uint32_t *wlFormat) {
    switch (format) {
    case WL_SHM_ARGB8888: case FOURCC_ARGB8888: *wlFormat = WL_SHM_ARGB8888; return 4;
    case FOURCC_ABGR8888: *wlFormat = FOURCC_ABGR8888; return 3;
    case WL_SHM_XRGB8888: case FOURCC_XRGB8888: *wlFormat = WL_SHM_XRGB8888; return 2;
    case FOURCC_XBGR8888: *wlFormat = FOURCC_XBGR8888; return 1;
    }
    return 0;
}

QImage::Format imageFormat(uint32_t wlFormat) {
    switch (wlFormat) {
    case WL_SHM_ARGB8888: return QImage::Format_ARGB32_Premultiplied;
    case FOURCC_ABGR8888: return QImage::Format_RGBA8888_Premultiplied;
    case WL_SHM_XRGB8888: return QImage::Format_RGB32;
    default: return QImage::Format_RGBX8888;
    }
}

// Checked 4-bpp buffer size; 0 on overflow or outside wl_shm's int32 pool limit.
size_t checkedBufferBytes(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || width > uint32_t(INT_MAX) / 4 || height > uint32_t(INT_MAX))
        return 0;
    const uint64_t bytes = uint64_t(width) * 4 * uint64_t(height);
    return bytes <= uint64_t(INT_MAX) ? size_t(bytes) : 0;
}

// Undoes wl_output_transform (CCW rotation after optional horizontal flip) back to upright.
// When maxSize is valid, scales down before transforming to avoid copying full-res frames.
QImage transformAndScale(const QImage &src, uint32_t transform, const QSize &maxSize) {
    const bool swapsAxes = transform == WL_OUTPUT_TRANSFORM_90
        || transform == WL_OUTPUT_TRANSFORM_270
        || transform == WL_OUTPUT_TRANSFORM_FLIPPED_90
        || transform == WL_OUTPUT_TRANSFORM_FLIPPED_270;
    QImage base = src;
    if (maxSize.isValid()) {
        const QSize target = swapsAxes ? maxSize.transposed() : maxSize;
        if (src.width() > target.width() || src.height() > target.height())
            base = src.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    switch (transform) {
    case WL_OUTPUT_TRANSFORM_90: return base.transformed(QTransform().rotate(90));
    case WL_OUTPUT_TRANSFORM_180: return base.transformed(QTransform().rotate(180));
    case WL_OUTPUT_TRANSFORM_270: return base.transformed(QTransform().rotate(270));
    case WL_OUTPUT_TRANSFORM_FLIPPED: return base.flipped(Qt::Horizontal);
    case WL_OUTPUT_TRANSFORM_FLIPPED_90: return base.transformed(QTransform().rotate(90)).flipped(Qt::Horizontal);
    case WL_OUTPUT_TRANSFORM_FLIPPED_180: return base.flipped(Qt::Vertical);
    case WL_OUTPUT_TRANSFORM_FLIPPED_270: return base.transformed(QTransform().rotate(270)).flipped(Qt::Horizontal);
    default: return base;
    }
}

} // namespace

class CaptureSession;
class CaptureFrame;

struct ToplevelCaptureData {
    ToplevelCapture *q = nullptr;
    QPointer<ExtForeignToplevelHandle> handle;
    wl_output *output = nullptr;
    CaptureSession *session = nullptr;
    CaptureFrame *frame = nullptr;

    // Buffer constraints from the current session batch, applied on `done`.
    uint32_t pendingWidth = 0;
    uint32_t pendingHeight = 0;
    int pendingFormat = -1;
    bool hasPendingSize = false;

    bool started = false;
    bool constraintsDone = false;
    bool wantFrame = false;
    bool bufferNeedsFullDamage = true;
    bool hasDeliveredFrame = false;
    QSize maxSize;

    wl_buffer *buffer = nullptr;
    uchar *map = nullptr;
    size_t mapSize = 0;
    int width = 0;
    int height = 0;
    int format = -1;

    void freeBuffer();
    bool allocateBuffer();
    void fail();
    void issueFrame();
};

class CaptureSession : public QtWayland::ext_image_copy_capture_session_v1 {
public:
    CaptureSession(::ext_image_copy_capture_session_v1 *object, ToplevelCaptureData *data)
        : QtWayland::ext_image_copy_capture_session_v1(object), d(data) {}
    ~CaptureSession() override { destroy(); }

protected:
    void ext_image_copy_capture_session_v1_buffer_size(uint32_t width, uint32_t height) override {
        d->constraintsDone = false;
        d->pendingWidth = width;
        d->pendingHeight = height;
        d->hasPendingSize = true;
    }
    void ext_image_copy_capture_session_v1_shm_format(uint32_t format) override {
        d->constraintsDone = false;
        uint32_t wlFormat = 0;
        int rank = shmRank(format, &wlFormat);
        uint32_t best = 0;
        if (rank > 0 && (d->pendingFormat < 0 || rank > shmRank(uint32_t(d->pendingFormat), &best)))
            d->pendingFormat = int(wlFormat);
    }
    // Out of line: deleting the frame needs CaptureFrame's destructor.
    void ext_image_copy_capture_session_v1_done() override;
    void ext_image_copy_capture_session_v1_stopped() override { d->fail(); }

private:
    ToplevelCaptureData *d;
};

class CaptureFrame : public QtWayland::ext_image_copy_capture_frame_v1 {
public:
    CaptureFrame(::ext_image_copy_capture_frame_v1 *object, ToplevelCaptureData *data)
        : QtWayland::ext_image_copy_capture_frame_v1(object), d(data) {}
    ~CaptureFrame() override { destroy(); }

protected:
    void ext_image_copy_capture_frame_v1_transform(uint32_t transform) override {
        m_transform = transform;
    }
    void ext_image_copy_capture_frame_v1_damage(int32_t, int32_t, int32_t width, int32_t height) override {
        if (width > 0 && height > 0)
            m_hasDamage = true;
    }
    void ext_image_copy_capture_frame_v1_ready() override {
        ToplevelCaptureData *data = d;
        const bool unchanged = !m_hasDamage && data->hasDeliveredFrame && !data->bufferNeedsFullDamage;
        const uint32_t transform = m_transform;
        if (!data->map || data->width <= 0 || data->height <= 0) {
            delete data->frame; // `this`; nothing below touches members
            data->frame = nullptr;
            data->fail();
            return;
        }
        if (unchanged) {
            delete data->frame;
            data->frame = nullptr;
            emit data->q->frameUnchanged();
            return;
        }
        const QImage src(data->map, data->width, data->height, data->width * 4, imageFormat(uint32_t(data->format)));
        QImage image = transformAndScale(src, transform, data->maxSize);
        // Copy if no scaling/transform allocated a new image so we don't alias the mmap.
        if (image.constBits() == data->map)
            image = image.copy();
        delete data->frame; // `this`; nothing below touches members
        data->frame = nullptr;
        if (image.isNull()) {
            data->fail();
            return;
        }
        data->bufferNeedsFullDamage = false;
        data->hasDeliveredFrame = true;
        emit data->q->frameReady(image);
    }
    void ext_image_copy_capture_frame_v1_failed(uint32_t reason) override {
        ToplevelCaptureData *data = d;
        delete data->frame;
        data->frame = nullptr;
        data->bufferNeedsFullDamage = true;
        // buffer_constraints: fresh constraints + `done` follow, which re-issue the frame.
        if (reason == failure_reason_buffer_constraints) {
            data->wantFrame = true;
            data->constraintsDone = false;
            return;
        }
        data->fail();
    }

private:
    ToplevelCaptureData *d;
    uint32_t m_transform = WL_OUTPUT_TRANSFORM_NORMAL;
    bool m_hasDamage = false;
};

void CaptureSession::ext_image_copy_capture_session_v1_done() {
    const uint32_t newW = d->pendingWidth;
    const uint32_t newH = d->pendingHeight;
    const int newFmt = d->pendingFormat;
    const bool hasSize = d->hasPendingSize;
    d->pendingWidth = 0;
    d->pendingHeight = 0;
    d->pendingFormat = -1;
    d->hasPendingSize = false;

    if (!hasSize || newFmt < 0 || checkedBufferBytes(newW, newH) == 0) {
        d->fail();
        return;
    }
    const int w = int(newW);
    const int h = int(newH);
    if (d->buffer && d->width == w && d->height == h && d->format == newFmt) {
        d->constraintsDone = true;
    } else {
        // A frame in flight holds the old buffer; drop it and re-issue after reallocation.
        if (d->frame) {
            d->wantFrame = true;
            delete d->frame;
            d->frame = nullptr;
        }
        d->freeBuffer();
        d->width = w;
        d->height = h;
        d->format = newFmt;
        if (!d->allocateBuffer()) {
            d->fail();
            return;
        }
        d->constraintsDone = true;
    }
    if (d->wantFrame)
        d->issueFrame();
}

void ToplevelCaptureData::freeBuffer() {
    if (buffer)
        wl_buffer_destroy(buffer);
    if (map)
        munmap(map, mapSize);
    buffer = nullptr;
    map = nullptr;
    mapSize = 0;
}

bool ToplevelCaptureData::allocateBuffer() {
    auto *display = QtWaylandClient::QWaylandIntegration::instance()->display();
    if (!display || !display->shm() || width <= 0 || height <= 0)
        return false;

    const size_t bytes = checkedBufferBytes(uint32_t(width), uint32_t(height));
    if (bytes == 0)
        return false;
    const int stride = width * 4;
    int fd = memfd_create("forest-capture", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, off_t(bytes)) < 0) {
        if (fd >= 0)
            close(fd);
        return false;
    }
    void *m = mmap(nullptr, bytes, PROT_READ, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        close(fd);
        return false;
    }
    wl_shm_pool *pool = wl_shm_create_pool(display->shm()->object(), fd, int(bytes));
    close(fd);
    if (!pool) {
        munmap(m, bytes);
        return false;
    }
    wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, width, height, stride, uint32_t(format));
    wl_shm_pool_destroy(pool);
    if (!buf) {
        munmap(m, bytes);
        return false;
    }
    map = static_cast<uchar *>(m);
    mapSize = bytes;
    buffer = buf;
    bufferNeedsFullDamage = true;
    hasDeliveredFrame = false;
    return true;
}

void ToplevelCaptureData::issueFrame() {
    if (frame || !session || !constraintsDone || !buffer)
        return;
    wantFrame = false;
    frame = new CaptureFrame(session->create_frame(), this);
    frame->attach_buffer(buffer);
    // Only damage on the first capture of a fresh buffer; reused buffers stay valid.
    if (bufferNeedsFullDamage)
        frame->damage_buffer(0, 0, width, height);
    frame->capture();
}

void ToplevelCaptureData::fail() {
    q->stop();
    emit q->failed();
}

ToplevelCapture::ToplevelCapture(ExtForeignToplevelHandle *handle, QObject *parent)
    : QObject(parent), d(new ToplevelCaptureData) {
    d->q = this;
    d->handle = handle;
}

ToplevelCapture::~ToplevelCapture() {
    stop();
    delete d;
}

ToplevelCapture::ToplevelCapture(wl_output *output, QObject *parent)
    : QObject(parent), d(new ToplevelCaptureData) {
    d->q = this;
    d->output = output;
}

void ToplevelCapture::preload() {
    waylandutil::global<SourceManager>();
    waylandutil::global<OutputSourceManager>();
    waylandutil::global<CopyManager>();
}

bool ToplevelCapture::isSupported() {
    return waylandutil::global<SourceManager>()->isActive() && waylandutil::global<CopyManager>()->isActive();
}

bool ToplevelCapture::isOutputSupported() {
    return waylandutil::global<OutputSourceManager>()->isActive() && waylandutil::global<CopyManager>()->isActive();
}

void ToplevelCapture::start() {
    const bool forOutput = d->output != nullptr;
    if (d->started || !(forOutput ? isOutputSupported() : (d->handle && isSupported())))
        return;
    ::ext_image_capture_source_v1 *source = forOutput
        ? waylandutil::global<OutputSourceManager>()->create_source(d->output)
        : waylandutil::global<SourceManager>()->create_source(d->handle->object());
    if (!source) {
        emit failed();
        return;
    }
    d->started = true;
    d->session = new CaptureSession(waylandutil::global<CopyManager>()->create_session(source, 0), d);
    // The session keeps the source alive.
    ext_image_capture_source_v1_destroy(source);
}

void ToplevelCapture::stop() {
    d->started = false;
    d->constraintsDone = false;
    d->wantFrame = false;
    d->bufferNeedsFullDamage = true;
    d->hasDeliveredFrame = false;
    d->pendingWidth = 0;
    d->pendingHeight = 0;
    d->pendingFormat = -1;
    d->hasPendingSize = false;
    delete d->frame; // before the buffer it references
    d->frame = nullptr;
    delete d->session;
    d->session = nullptr;
    d->freeBuffer();
    d->width = d->height = 0;
    d->format = -1;
}

void ToplevelCapture::setMaxSize(const QSize &size) {
    d->maxSize = size;
}

void ToplevelCapture::requestFrame() {
    if (!d->started)
        return;
    d->wantFrame = true;
    d->issueFrame();
}
