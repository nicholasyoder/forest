// SPDX-License-Identifier: LGPL-3.0-or-later

#include "gpumetrics.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <libudev.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#if __has_include(<drm/xe_drm.h>)
#include <drm/xe_drm.h>
#define FOREST_HAS_XE_DRM 1
#endif

#if __has_include(<drm/i915_drm.h>)
#include <drm/i915_drm.h>
#define FOREST_HAS_I915_DRM 1
#endif

namespace gpumetrics {

namespace {

using UdevPtr = std::unique_ptr<udev, decltype(&udev_unref)>;
using UdevDevPtr = std::unique_ptr<udev_device, decltype(&udev_device_unref)>;
using Clock = std::chrono::steady_clock;

QByteArray readFileBytes(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

QString readTrimmed(const QString &path)
{
    return QString::fromUtf8(readFileBytes(path)).trimmed();
}

std::optional<quint64> readU64(const QString &path)
{
    const QString s = readTrimmed(path);
    if (s.isEmpty())
        return std::nullopt;
    bool ok = false;
    const quint64 v = s.toULongLong(&ok, 0);
    return ok ? std::optional<quint64>(v) : std::nullopt;
}

std::optional<qint64> readI64(const QString &path)
{
    const QString s = readTrimmed(path);
    if (s.isEmpty())
        return std::nullopt;
    bool ok = false;
    const qint64 v = s.toLongLong(&ok, 0);
    return ok ? std::optional<qint64>(v) : std::nullopt;
}

QString udevProp(udev_device *dev, const char *key)
{
    const char *v = udev_device_get_property_value(dev, key);
    return v ? QString::fromUtf8(v).trimmed() : QString();
}

bool isVirtualOnlyDriver(const QString &driver)
{
    static const QSet<QString> kIgnored = {
        QStringLiteral("vkms"),
        QStringLiteral("vgem"),
        QStringLiteral("evdi"),
        QStringLiteral("udl"),
        QStringLiteral("gud"),
        QStringLiteral("simple-framebuffer"),
        QStringLiteral("simpledrm"),
    };
    return kIgnored.contains(driver);
}

GpuBackend classifyBackend(const QString &driver, quint32 vendorId)
{
    if (driver == QLatin1String("amdgpu"))
        return GpuBackend::Amd;
    if (driver == QLatin1String("nvidia"))
        return GpuBackend::Nvidia;
    if (driver == QLatin1String("xe"))
        return GpuBackend::IntelXe;
    if (driver == QLatin1String("i915"))
        return GpuBackend::IntelI915;
    if (vendorId == 0x10de && driver.isEmpty())
        return GpuBackend::Nvidia;
    return GpuBackend::Generic;
}

int backendPriority(GpuBackend b)
{
    return b == GpuBackend::Generic ? 1 : 0;
}

QString findHwmonPath(const QString &sysfsDevice)
{
    if (sysfsDevice.isEmpty())
        return {};
    QDir hwmonDir(sysfsDevice + QStringLiteral("/hwmon"));
    const QStringList entries = hwmonDir.entryList({QStringLiteral("hwmon*")}, QDir::Dirs, QDir::Name);
    if (entries.isEmpty())
        return {};
    return hwmonDir.filePath(entries.first());
}

QString findRenderNode(const QString &sysfsDevice)
{
    if (sysfsDevice.isEmpty())
        return {};
    QDir drmDir(sysfsDevice + QStringLiteral("/drm"));
    const QStringList entries = drmDir.entryList({QStringLiteral("renderD*")}, QDir::Dirs | QDir::System, QDir::Name);
    if (entries.isEmpty())
        return {};
    return QStringLiteral("/dev/dri/") + entries.first();
}

void parseUevent(const QString &sysfsDevice, QString &driver, QString &pciSlot,
                 quint32 &vendorId, quint32 &deviceId, quint32 &pciClass)
{
    const QByteArray data = readFileBytes(sysfsDevice + QStringLiteral("/uevent"));
    for (const QByteArray &rawLine : data.split('\n')) {
        const qsizetype eq = rawLine.indexOf('=');
        if (eq <= 0)
            continue;
        const QByteArrayView key = QByteArrayView(rawLine).first(eq);
        const QByteArray val = rawLine.mid(eq + 1).trimmed();
        if (key == "DRIVER" && driver.isEmpty()) {
            driver = QString::fromUtf8(val);
        } else if (key == "PCI_SLOT_NAME" && pciSlot.isEmpty()) {
            pciSlot = QString::fromUtf8(val);
        } else if (key == "PCI_ID") {
            const qsizetype colon = val.indexOf(':');
            if (colon > 0) {
                bool ok1 = false, ok2 = false;
                const quint32 v = val.first(colon).toUInt(&ok1, 16);
                const quint32 d = val.mid(colon + 1).toUInt(&ok2, 16);
                if (ok1 && vendorId == 0) vendorId = v;
                if (ok2 && deviceId == 0) deviceId = d;
            }
        } else if (key == "PCI_CLASS") {
            bool ok = false;
            const quint32 c = val.toUInt(&ok, 16);
            if (ok && pciClass == 0) pciClass = c;
        }
    }
}

void populateDeviceIdentity(GpuDevice &gpu, udev *u, bool useUdev)
{
    quint32 pciClass = 0;
    parseUevent(gpu.sysfsDevice, gpu.driver, gpu.pciSlot, gpu.vendorId, gpu.deviceId, pciClass);

    if (gpu.driver.isEmpty()) {
        QFileInfo drvLink(gpu.sysfsDevice + QStringLiteral("/driver"));
        if (drvLink.exists())
            gpu.driver = QFileInfo(drvLink.canonicalFilePath()).fileName();
    }
    if (gpu.vendorId == 0) {
        if (auto v = readU64(gpu.sysfsDevice + QStringLiteral("/vendor")))
            gpu.vendorId = static_cast<quint32>(*v);
    }
    if (gpu.deviceId == 0) {
        if (auto d = readU64(gpu.sysfsDevice + QStringLiteral("/device")))
            gpu.deviceId = static_cast<quint32>(*d);
    }
    gpu.bootVga = (readTrimmed(gpu.sysfsDevice + QStringLiteral("/boot_vga")) == QLatin1String("1"));
    gpu.hwmonPath = findHwmonPath(gpu.sysfsDevice);
    if (gpu.renderNode.isEmpty())
        gpu.renderNode = findRenderNode(gpu.sysfsDevice);
    gpu.backend = classifyBackend(gpu.driver, gpu.vendorId);

    QString vendorName;
    QString modelName;
    if (useUdev && u && !gpu.sysfsDevice.isEmpty()) {
        UdevDevPtr dev(udev_device_new_from_syspath(u, gpu.sysfsDevice.toUtf8().constData()),
                       udev_device_unref);
        if (dev) {
            vendorName = udevProp(dev.get(), "ID_VENDOR_FROM_DATABASE");
            modelName = udevProp(dev.get(), "ID_MODEL_FROM_DATABASE");
            if (gpu.pciSlot.isEmpty())
                gpu.pciSlot = udevProp(dev.get(), "PCI_SLOT_NAME");
        }
    }
    if (gpu.pciSlot.isEmpty()) {
        const QString base = QFileInfo(gpu.sysfsDevice).fileName();
        static const QRegularExpression pciRe(QStringLiteral("^[0-9a-fA-F]{4}:[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\\.[0-7]$"));
        if (pciRe.match(base).hasMatch())
            gpu.pciSlot = base;
    }

    gpu.id = !gpu.pciSlot.isEmpty() ? gpu.pciSlot : gpu.cardName;
    gpu.name = formatGpuName(vendorName, modelName, gpu.driver, gpu.pciSlot);
}

// --- NVML dynamic loader (ABI-stable C entry points) ---

using nvmlReturn_t = int;
constexpr nvmlReturn_t NVML_SUCCESS = 0;
constexpr unsigned int NVML_TEMPERATURE_GPU = 0;
constexpr unsigned int NVML_CLOCK_GRAPHICS = 0;
constexpr unsigned int NVML_CLOCK_MEM = 2;

struct nvmlDevice_st;
using nvmlDevice_t = nvmlDevice_st *;

struct nvmlUtilization_t {
    unsigned int gpu;
    unsigned int memory;
};

struct nvmlMemory_t {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
};

struct NvmlApi {
    void *lib = nullptr;
    bool attempted = false;
    bool initialized = false;

    nvmlReturn_t (*init)() = nullptr;
    nvmlReturn_t (*shutdown)() = nullptr;
    nvmlReturn_t (*getHandleByPciBusId)(const char *, nvmlDevice_t *) = nullptr;
    nvmlReturn_t (*getHandleByIndex)(unsigned int, nvmlDevice_t *) = nullptr;
    nvmlReturn_t (*getUtilizationRates)(nvmlDevice_t, nvmlUtilization_t *) = nullptr;
    nvmlReturn_t (*getMemoryInfo)(nvmlDevice_t, nvmlMemory_t *) = nullptr;
    nvmlReturn_t (*getTemperature)(nvmlDevice_t, unsigned int, unsigned int *) = nullptr;
    nvmlReturn_t (*getClockInfo)(nvmlDevice_t, unsigned int, unsigned int *) = nullptr;
    nvmlReturn_t (*getPowerUsage)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*getEnforcedPowerLimit)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*getPowerManagementLimit)(nvmlDevice_t, unsigned int *) = nullptr;
    nvmlReturn_t (*getFanSpeed)(nvmlDevice_t, unsigned int *) = nullptr;

    template <typename Fn>
    void loadSym(Fn &out, const char *primary, const char *fallback = nullptr)
    {
        void *sym = dlsym(lib, primary);
        if (!sym && fallback)
            sym = dlsym(lib, fallback);
        out = reinterpret_cast<Fn>(sym);
    }

    bool ensureLoaded()
    {
        if (initialized)
            return true;
        if (attempted)
            return false;
        attempted = true;

        lib = dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib)
            lib = dlopen("libnvidia-ml.so", RTLD_LAZY | RTLD_LOCAL);
        if (!lib)
            return false;

        loadSym(init, "nvmlInit_v2", "nvmlInit");
        loadSym(shutdown, "nvmlShutdown");
        loadSym(getHandleByPciBusId, "nvmlDeviceGetHandleByPciBusId_v2", "nvmlDeviceGetHandleByPciBusId");
        loadSym(getHandleByIndex, "nvmlDeviceGetHandleByIndex_v2", "nvmlDeviceGetHandleByIndex");
        loadSym(getUtilizationRates, "nvmlDeviceGetUtilizationRates");
        loadSym(getMemoryInfo, "nvmlDeviceGetMemoryInfo");
        loadSym(getTemperature, "nvmlDeviceGetTemperature");
        loadSym(getClockInfo, "nvmlDeviceGetClockInfo");
        loadSym(getPowerUsage, "nvmlDeviceGetPowerUsage");
        loadSym(getEnforcedPowerLimit, "nvmlDeviceGetEnforcedPowerLimit");
        loadSym(getPowerManagementLimit, "nvmlDeviceGetPowerManagementLimit");
        loadSym(getFanSpeed, "nvmlDeviceGetFanSpeed");

        if (!init || !shutdown || init() != NVML_SUCCESS) {
            dlclose(lib);
            lib = nullptr;
            return false;
        }
        initialized = true;
        return true;
    }

    ~NvmlApi()
    {
        if (initialized && shutdown)
            shutdown();
        if (lib)
            dlclose(lib);
    }
};

struct EnergySnapshot {
    quint64 energyUj = 0;
    qint64 timestampNs = 0;
};

struct FdinfoSnapshot {
    QHash<QString, FdinfoRecord> clients;
    qint64 timestampNs = 0;
};

qint64 steadyNowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               Clock::now().time_since_epoch())
        .count();
}

void readHwmonDetails(const QString &hwmonPath, const QString &deviceId,
                      QHash<QString, EnergySnapshot> &prevEnergy, GpuSample &out)
{
    if (hwmonPath.isEmpty())
        return;

    QDir dir(hwmonPath);
    if (!dir.exists())
        return;

    // Temperatures (millidegrees C).
    std::optional<double> unlabeledTemp;
    for (int i = 1; i <= 8; ++i) {
        const auto raw = readI64(dir.filePath(QStringLiteral("temp%1_input").arg(i)));
        if (!raw)
            continue;
        const double degC = static_cast<double>(*raw) / 1000.0;
        const QString label = readTrimmed(dir.filePath(QStringLiteral("temp%1_label").arg(i))).toLower();
        if (label == QLatin1String("edge") || label == QLatin1String("gpu"))
            out.tempEdgeC = degC;
        else if (label == QLatin1String("junction") || label == QLatin1String("hotspot"))
            out.tempHotspotC = degC;
        else if (label == QLatin1String("mem") || label == QLatin1String("memory") || label == QLatin1String("vram"))
            out.tempMemoryC = degC;
        else if (!unlabeledTemp)
            unlabeledTemp = degC;
    }
    if (!out.tempEdgeC && unlabeledTemp)
        out.tempEdgeC = unlabeledTemp;

    // Power (microwatts), falling back to energy1_input (microjoules) delta on Intel hwmon.
    auto powerUw = readU64(dir.filePath(QStringLiteral("power1_average")));
    if (!powerUw)
        powerUw = readU64(dir.filePath(QStringLiteral("power1_input")));
    if (powerUw) {
        out.powerWatts = static_cast<double>(*powerUw) / 1e6;
    } else if (auto energyUj = readU64(dir.filePath(QStringLiteral("energy1_input")))) {
        const qint64 nowNs = steadyNowNs();
        auto it = prevEnergy.find(deviceId);
        if (it != prevEnergy.end() && nowNs > it->timestampNs && *energyUj >= it->energyUj) {
            const double dtNs = static_cast<double>(nowNs - it->timestampNs);
            out.powerWatts = static_cast<double>(*energyUj - it->energyUj) * 1e3 / dtNs;
        }
        prevEnergy.insert(deviceId, {*energyUj, nowNs});
    }

    auto capUw = readU64(dir.filePath(QStringLiteral("power1_cap")));
    if (!capUw)
        capUw = readU64(dir.filePath(QStringLiteral("power1_max")));
    if (capUw && *capUw > 0)
        out.powerCapWatts = static_cast<double>(*capUw) / 1e6;

    // Clocks exposed via hwmon (Hz); 0 Hz is valid when clock-gated at idle.
    for (int i = 1; i <= 4; ++i) {
        const auto hz = readU64(dir.filePath(QStringLiteral("freq%1_input").arg(i)));
        if (!hz)
            continue;
        const int mhz = static_cast<int>(qRound(static_cast<double>(*hz) / 1e6));
        const QString label = readTrimmed(dir.filePath(QStringLiteral("freq%1_label").arg(i))).toLower();
        if ((label == QLatin1String("sclk") || label == QLatin1String("gfx") || label.isEmpty()) && !out.graphicsClockMHz)
            out.graphicsClockMHz = mhz;
        else if ((label == QLatin1String("mclk") || label == QLatin1String("mem")) && !out.memoryClockMHz)
            out.memoryClockMHz = mhz;
    }

    // Fan speed (RPM and/or PWM %).
    if (auto rpm = readU64(dir.filePath(QStringLiteral("fan1_input"))))
        out.fanRpm = static_cast<int>(*rpm);
    if (auto pwm = readU64(dir.filePath(QStringLiteral("pwm1")))) {
        const quint64 maxPwm = readU64(dir.filePath(QStringLiteral("pwm1_max"))).value_or(255);
        if (maxPwm > 0)
            out.fanPercent = qBound(0, static_cast<int>(qRound(static_cast<double>(*pwm) * 100.0 / static_cast<double>(maxPwm))), 100);
    }
}

void sampleAmd(const GpuDevice &dev, bool includeDetails,
               QHash<QString, EnergySnapshot> &prevEnergy, GpuSample &out)
{
    if (dev.sysfsDevice.isEmpty())
        return;

    if (auto pct = readU64(dev.sysfsDevice + QStringLiteral("/gpu_busy_percent"))) {
        out.gpuUsage = qBound(0.0, static_cast<qreal>(*pct) / 100.0, 1.0);
        out.valid = true;
    }
    if (auto total = readU64(dev.sysfsDevice + QStringLiteral("/mem_info_vram_total"))) {
        out.vramTotalBytes = *total;
        out.valid = true;
    }
    if (auto used = readU64(dev.sysfsDevice + QStringLiteral("/mem_info_vram_used"))) {
        out.vramUsedBytes = *used;
        out.valid = true;
    }
    if (auto gttTotal = readU64(dev.sysfsDevice + QStringLiteral("/mem_info_gtt_total")))
        out.gttTotalBytes = *gttTotal;
    if (auto gttUsed = readU64(dev.sysfsDevice + QStringLiteral("/mem_info_gtt_used")))
        out.gttUsedBytes = *gttUsed;

    if (!includeDetails)
        return;

    if (auto memPct = readU64(dev.sysfsDevice + QStringLiteral("/mem_busy_percent")))
        out.memBusy = qBound(0.0, static_cast<qreal>(*memPct) / 100.0, 1.0);

    readHwmonDetails(dev.hwmonPath, dev.id, prevEnergy, out);

    if (!out.graphicsClockMHz)
        out.graphicsClockMHz = parseAmdPpDpmClockMHz(readFileBytes(dev.sysfsDevice + QStringLiteral("/pp_dpm_sclk")));
    if (!out.memoryClockMHz)
        out.memoryClockMHz = parseAmdPpDpmClockMHz(readFileBytes(dev.sysfsDevice + QStringLiteral("/pp_dpm_mclk")));
}

void sampleNvidia(const GpuDevice &dev, bool includeDetails, NvmlApi &nvml, GpuSample &out)
{
    if (!nvml.ensureLoaded())
        return;

    nvmlDevice_t handle = nullptr;
    if (!dev.pciSlot.isEmpty() && nvml.getHandleByPciBusId) {
        const QByteArray bdf = dev.pciSlot.toLatin1();
        if (nvml.getHandleByPciBusId(bdf.constData(), &handle) != NVML_SUCCESS)
            handle = nullptr;
    }
    if (!handle && dev.nvmlIndex >= 0 && nvml.getHandleByIndex) {
        if (nvml.getHandleByIndex(static_cast<unsigned int>(dev.nvmlIndex), &handle) != NVML_SUCCESS)
            handle = nullptr;
    }
    if (!handle)
        return;

    if (nvml.getUtilizationRates) {
        nvmlUtilization_t util{};
        if (nvml.getUtilizationRates(handle, &util) == NVML_SUCCESS) {
            out.gpuUsage = qBound(0.0, static_cast<qreal>(util.gpu) / 100.0, 1.0);
            out.memBusy = qBound(0.0, static_cast<qreal>(util.memory) / 100.0, 1.0);
            out.valid = true;
        }
    }
    if (nvml.getMemoryInfo) {
        nvmlMemory_t mem{};
        if (nvml.getMemoryInfo(handle, &mem) == NVML_SUCCESS) {
            out.vramTotalBytes = mem.total;
            out.vramUsedBytes = mem.used;
            out.valid = true;
        }
    }

    if (!includeDetails)
        return;

    if (nvml.getTemperature) {
        unsigned int tempC = 0;
        if (nvml.getTemperature(handle, NVML_TEMPERATURE_GPU, &tempC) == NVML_SUCCESS)
            out.tempEdgeC = static_cast<double>(tempC);
    }
    if (nvml.getClockInfo) {
        unsigned int clk = 0;
        if (nvml.getClockInfo(handle, NVML_CLOCK_GRAPHICS, &clk) == NVML_SUCCESS)
            out.graphicsClockMHz = static_cast<int>(clk);
        if (nvml.getClockInfo(handle, NVML_CLOCK_MEM, &clk) == NVML_SUCCESS)
            out.memoryClockMHz = static_cast<int>(clk);
    }
    if (nvml.getPowerUsage) {
        unsigned int mw = 0;
        if (nvml.getPowerUsage(handle, &mw) == NVML_SUCCESS)
            out.powerWatts = static_cast<double>(mw) / 1000.0;
    }
    unsigned int capMw = 0;
    if (nvml.getEnforcedPowerLimit && nvml.getEnforcedPowerLimit(handle, &capMw) == NVML_SUCCESS && capMw > 0) {
        out.powerCapWatts = static_cast<double>(capMw) / 1000.0;
    } else if (nvml.getPowerManagementLimit && nvml.getPowerManagementLimit(handle, &capMw) == NVML_SUCCESS && capMw > 0) {
        out.powerCapWatts = static_cast<double>(capMw) / 1000.0;
    }
    if (nvml.getFanSpeed) {
        unsigned int fanPct = 0;
        if (nvml.getFanSpeed(handle, &fanPct) == NVML_SUCCESS)
            out.fanPercent = static_cast<int>(fanPct);
    }
}

void queryIntelXeMemory(const GpuDevice &dev, GpuSample &out)
{
#ifdef FOREST_HAS_XE_DRM
    if (dev.renderNode.isEmpty())
        return;
    // Open transiently per active sample so we never hold a DRM fd that blocks runtime PM.
    const int fd = ::open(dev.renderNode.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;

    drm_xe_device_query q{};
    q.query = DRM_XE_DEVICE_QUERY_MEM_REGIONS;
    if (::ioctl(fd, DRM_IOCTL_XE_DEVICE_QUERY, &q) == 0 && q.size >= sizeof(drm_xe_query_mem_regions) && q.size <= 65536) {
        std::vector<char> buf(q.size, 0);
        q.data = reinterpret_cast<uintptr_t>(buf.data());
        if (::ioctl(fd, DRM_IOCTL_XE_DEVICE_QUERY, &q) == 0) {
            const auto *regions = reinterpret_cast<const drm_xe_query_mem_regions *>(buf.data());
            const size_t maxCount = (buf.size() - sizeof(drm_xe_query_mem_regions)) / sizeof(drm_xe_mem_region);
            const size_t count = std::min<size_t>(regions->num_mem_regions, maxCount);
            quint64 vramTotal = 0, vramUsed = 0;
            quint64 sysTotal = 0, sysUsed = 0;
            for (size_t i = 0; i < count; ++i) {
                const auto &r = regions->mem_regions[i];
                if (r.mem_class == DRM_XE_MEM_REGION_CLASS_VRAM) {
                    vramTotal += r.total_size;
                    vramUsed += r.used;
                } else if (r.mem_class == DRM_XE_MEM_REGION_CLASS_SYSMEM) {
                    sysTotal += r.total_size;
                    sysUsed += r.used;
                }
            }
            if (vramTotal > 0) {
                out.vramTotalBytes = vramTotal;
                out.vramUsedBytes = vramUsed;
                out.valid = true;
            }
            if (sysTotal > 0) {
                out.gttTotalBytes = sysTotal;
                if (sysUsed > 0)
                    out.gttUsedBytes = sysUsed;
                out.valid = true;
            }
        }
    }
    ::close(fd);
#else
    Q_UNUSED(dev);
    Q_UNUSED(out);
#endif
}

void queryIntelI915Memory(const GpuDevice &dev, GpuSample &out)
{
#ifdef FOREST_HAS_I915_DRM
    if (!dev.renderNode.isEmpty()) {
        const int fd = ::open(dev.renderNode.toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            drm_i915_query_item item{};
            item.query_id = DRM_I915_QUERY_MEMORY_REGIONS;
            drm_i915_query q{};
            q.num_items = 1;
            q.items_ptr = reinterpret_cast<uintptr_t>(&item);
            if (::ioctl(fd, DRM_IOCTL_I915_QUERY, &q) == 0 && item.length >= static_cast<__s32>(sizeof(drm_i915_query_memory_regions))
                && item.length <= 65536) {
                std::vector<char> buf(static_cast<size_t>(item.length), 0);
                item.data_ptr = reinterpret_cast<uintptr_t>(buf.data());
                if (::ioctl(fd, DRM_IOCTL_I915_QUERY, &q) == 0 && item.length > 0) {
                    const auto *regions = reinterpret_cast<const drm_i915_query_memory_regions *>(buf.data());
                    const size_t maxCount = (buf.size() - sizeof(drm_i915_query_memory_regions)) / sizeof(drm_i915_memory_region_info);
                    const size_t count = std::min<size_t>(regions->num_regions, maxCount);
                    quint64 vramTotal = 0, vramUsed = 0;
                    quint64 sysTotal = 0;
                    bool hasReliableUsed = false;
                    for (size_t i = 0; i < count; ++i) {
                        const auto &r = regions->regions[i];
                        if (r.region.memory_class == I915_MEMORY_CLASS_DEVICE) {
                            vramTotal += r.probed_size;
                            if (r.unallocated_size < r.probed_size) {
                                vramUsed += (r.probed_size - r.unallocated_size);
                                hasReliableUsed = true;
                            }
                        } else if (r.region.memory_class == I915_MEMORY_CLASS_SYSTEM) {
                            sysTotal += r.probed_size;
                        }
                    }
                    if (vramTotal > 0) {
                        out.vramTotalBytes = vramTotal;
                        if (hasReliableUsed)
                            out.vramUsedBytes = vramUsed;
                        out.valid = true;
                    }
                    if (sysTotal > 0) {
                        out.gttTotalBytes = sysTotal;
                        out.valid = true;
                    }
                }
            }
            ::close(fd);
        }
    }
#endif
    if (!out.vramTotalBytes && !dev.sysfsDevice.isEmpty()) {
        if (auto total = readU64(dev.sysfsDevice + QStringLiteral("/lmem_total_bytes"))) {
            out.vramTotalBytes = *total;
            out.valid = true;
            if (auto avail = readU64(dev.sysfsDevice + QStringLiteral("/lmem_avail_bytes")))
                out.vramUsedBytes = (*total >= *avail) ? (*total - *avail) : 0;
        }
    }
}

void sampleFdinfo(const GpuDevice &dev, const QString &procRoot, bool zeroWhenIdle,
                  QHash<QString, FdinfoSnapshot> &prevSnapshots, GpuSample &out)
{
    const bool isRealProc = (procRoot == QLatin1String("/proc"));
    const uid_t myUid = ::geteuid();
    QHash<QString, FdinfoRecord> clients;

    QDir procDir(procRoot);
    const QStringList pidEntries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &pidStr : pidEntries) {
        bool ok = false;
        pidStr.toUInt(&ok);
        if (!ok)
            continue;

        const QString pidPath = procDir.filePath(pidStr);
        if (isRealProc) {
            struct stat st{};
            if (::stat(pidPath.toLocal8Bit().constData(), &st) != 0 || st.st_uid != myUid)
                continue;
        }

        const QString fdinfoDirPath = pidPath + QStringLiteral("/fdinfo");
        QDir fdinfoDir(fdinfoDirPath);
        if (!fdinfoDir.exists())
            continue;

        const QString fdDirPath = pidPath + QStringLiteral("/fd");
        const QStringList fds = fdinfoDir.entryList(QDir::Files | QDir::System);
        for (const QString &fdName : fds) {
            if (isRealProc) {
                char target[128];
                const QByteArray linkPath = (fdDirPath + QLatin1Char('/') + fdName).toLocal8Bit();
                const ssize_t n = ::readlink(linkPath.constData(), target, sizeof(target) - 1);
                if (n <= 0)
                    continue;
                target[n] = '\0';
                if (std::strncmp(target, "/dev/dri/", 9) != 0)
                    continue;
            }

            const auto rec = parseFdinfo(readFileBytes(fdinfoDir.filePath(fdName)));
            if (!rec)
                continue;

            bool matches = false;
            if (!dev.pciSlot.isEmpty() && !rec->pdev.isEmpty())
                matches = (rec->pdev.compare(dev.pciSlot, Qt::CaseInsensitive) == 0);
            else if (!dev.driver.isEmpty() && !rec->driver.isEmpty())
                matches = (rec->driver == dev.driver);
            if (!matches)
                continue;

            const QString clientKey = !rec->clientId.isEmpty()
                                          ? rec->clientId
                                          : (pidStr + QLatin1Char(':') + fdName);
            if (!clients.contains(clientKey))
                clients.insert(clientKey, *rec);
        }
    }

    quint64 sumVram = 0, sumSys = 0;
    bool anyVram = false, anySys = false;
    for (auto it = clients.cbegin(); it != clients.cend(); ++it) {
        if (it->hasResidentVram) {
            sumVram += it->residentVramBytes;
            anyVram = true;
        }
        if (it->hasResidentSystem) {
            sumSys += it->residentSystemBytes;
            anySys = true;
        }
    }
    if (anyVram && (!out.vramUsedBytes || *out.vramUsedBytes == 0)) {
        out.vramUsedBytes = sumVram;
        out.valid = true;
    }
    if (anySys && (!out.gttUsedBytes || *out.gttUsedBytes == 0)) {
        out.gttUsedBytes = sumSys;
        out.valid = true;
    }

    const qint64 nowNs = steadyNowNs();
    auto prevIt = prevSnapshots.find(dev.id);
    if (prevIt != prevSnapshots.end()) {
        const qint64 elapsedNs = nowNs - prevIt->timestampNs;
        if (elapsedNs > 0) {
            QHash<QString, quint64> deltaCycles;
            QHash<QString, quint64> deltaTotalCycles;
            QHash<QString, quint64> deltaEngineNs;

            for (auto cit = clients.cbegin(); cit != clients.cend(); ++cit) {
                auto pit = prevIt->clients.constFind(cit.key());
                if (pit == prevIt->clients.constEnd())
                    continue;
                for (auto eit = cit->engineCycles.cbegin(); eit != cit->engineCycles.cend(); ++eit) {
                    const QString &eng = eit.key();
                    const quint64 prevCyc = pit->engineCycles.value(eng, 0);
                    const quint64 prevTot = pit->engineTotalCycles.value(eng, 0);
                    const quint64 curTot = cit->engineTotalCycles.value(eng, 0);
                    if (eit.value() >= prevCyc && curTot > prevTot) {
                        deltaCycles[eng] += (eit.value() - prevCyc);
                        deltaTotalCycles[eng] = std::max(deltaTotalCycles.value(eng, 0), curTot - prevTot);
                    }
                }
                for (auto eit = cit->engineNs.cbegin(); eit != cit->engineNs.cend(); ++eit) {
                    const quint64 prevNs = pit->engineNs.value(eit.key(), 0);
                    if (eit.value() >= prevNs)
                        deltaEngineNs[eit.key()] += (eit.value() - prevNs);
                }
            }

            qreal maxBusy = 0.0;
            for (auto it = deltaTotalCycles.cbegin(); it != deltaTotalCycles.cend(); ++it) {
                if (it.value() > 0) {
                    const qreal frac = static_cast<qreal>(deltaCycles.value(it.key(), 0)) / static_cast<qreal>(it.value());
                    maxBusy = std::max(maxBusy, frac);
                }
            }
            for (auto it = deltaEngineNs.cbegin(); it != deltaEngineNs.cend(); ++it) {
                const qreal frac = static_cast<qreal>(it.value()) / static_cast<qreal>(elapsedNs);
                maxBusy = std::max(maxBusy, frac);
            }
            out.gpuUsage = qBound(0.0, maxBusy, 1.0);
            out.valid = true;
        }
    } else if (zeroWhenIdle && clients.isEmpty()) {
        out.gpuUsage = 0.0;
        out.valid = true;
    }

    prevSnapshots.insert(dev.id, {std::move(clients), nowNs});
}

void sampleIntel(const GpuDevice &dev, bool includeDetails, const QString &procRoot,
                 QHash<QString, FdinfoSnapshot> &prevFdinfo,
                 QHash<QString, EnergySnapshot> &prevEnergy, GpuSample &out)
{
    if (dev.backend == GpuBackend::IntelXe)
        queryIntelXeMemory(dev, out);
    else
        queryIntelI915Memory(dev, out);

    sampleFdinfo(dev, procRoot, true, prevFdinfo, out);

    if (!includeDetails)
        return;

    if (dev.backend == GpuBackend::IntelXe && !dev.sysfsDevice.isEmpty()) {
        auto freq = readU64(dev.sysfsDevice + QStringLiteral("/tile0/gt0/freq0/act_freq"));
        if (!freq)
            freq = readU64(dev.sysfsDevice + QStringLiteral("/tile0/gt0/freq0/cur_freq"));
        if (freq)
            out.graphicsClockMHz = static_cast<int>(*freq);
    } else if (dev.backend == GpuBackend::IntelI915 && !dev.cardSysfsPath.isEmpty()) {
        auto freq = readU64(dev.cardSysfsPath + QStringLiteral("/gt_act_freq_mhz"));
        if (!freq)
            freq = readU64(dev.cardSysfsPath + QStringLiteral("/gt/gt0/rps_act_freq_mhz"));
        if (!freq)
            freq = readU64(dev.cardSysfsPath + QStringLiteral("/gt_cur_freq_mhz"));
        if (freq)
            out.graphicsClockMHz = static_cast<int>(*freq);
    }

    readHwmonDetails(dev.hwmonPath, dev.id, prevEnergy, out);
}

} // namespace

QString GpuDevice::displayLabel() const
{
    if (!pciSlot.isEmpty() && !name.isEmpty() && name != pciSlot)
        return QStringLiteral("%1 (%2)").arg(name, pciSlot);
    return !name.isEmpty() ? name : id;
}

QString formatGpuName(const QString &vendor, const QString &model,
                      const QString &driver, const QString &pciSlot)
{
    QString clean = model.trimmed();
    if (!clean.isEmpty()) {
        // PCI IDs entries like "Navi 44 [Radeon RX 9050 / 9060 XT]" or "AD103 [GeForce RTX 4080]".
        const qsizetype open = clean.indexOf(QLatin1Char('['));
        const qsizetype close = clean.lastIndexOf(QLatin1Char(']'));
        if (open >= 0 && close > open + 1) {
            const QString inside = clean.mid(open + 1, close - open - 1).trimmed();
            if (!inside.isEmpty())
                clean = inside;
        }

        const QString lower = clean.toLower();
        const bool hasBrand = lower.contains(QLatin1String("amd")) || lower.contains(QLatin1String("radeon"))
                              || lower.contains(QLatin1String("ati")) || lower.contains(QLatin1String("nvidia"))
                              || lower.contains(QLatin1String("geforce")) || lower.contains(QLatin1String("quadro"))
                              || lower.contains(QLatin1String("tesla")) || lower.contains(QLatin1String("intel"))
                              || lower.contains(QLatin1String("virtio"));
        if (!hasBrand) {
            if (vendor.contains(QLatin1String("AMD"), Qt::CaseInsensitive))
                return QStringLiteral("AMD ") + clean;
            if (vendor.contains(QLatin1String("NVIDIA"), Qt::CaseInsensitive))
                return QStringLiteral("NVIDIA ") + clean;
            if (vendor.contains(QLatin1String("Intel"), Qt::CaseInsensitive))
                return QStringLiteral("Intel ") + clean;
        }
        return clean;
    }

    if (!vendor.trimmed().isEmpty())
        return vendor.trimmed();
    if (!driver.trimmed().isEmpty())
        return driver.trimmed();
    return pciSlot;
}

QString formatBytes(quint64 bytes)
{
    if (bytes == 0)
        return QStringLiteral("0 MiB");
    const double d = static_cast<double>(bytes);
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * 1024.0;
    constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
    if (d >= kGiB)
        return QStringLiteral("%1 GiB").arg(d / kGiB, 0, 'f', 1);
    const double mib = d / kMiB;
    if (mib >= 10.0)
        return QStringLiteral("%1 MiB").arg(qRound(mib));
    if (mib >= 1.0)
        return QStringLiteral("%1 MiB").arg(mib, 0, 'f', 1);
    return QStringLiteral("%1 KiB").arg(qRound(d / kKiB));
}

QString formatClockMHz(int mhz)
{
    if (mhz < 0)
        return {};
    return QStringLiteral("%1 MHz").arg(mhz);
}

std::optional<int> parseAmdPpDpmClockMHz(const QByteArray &content)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)\\s*[Mm][Hh][Zz]"));
    for (const QByteArray &line : content.split('\n')) {
        if (!line.contains('*'))
            continue;
        const QRegularExpressionMatch m = re.match(QString::fromLatin1(line));
        if (m.hasMatch()) {
            bool ok = false;
            const int mhz = m.captured(1).toInt(&ok);
            if (ok && mhz >= 0)
                return mhz;
        }
    }
    return std::nullopt;
}

std::optional<quint64> parseFdinfoSizeBytes(QByteArrayView value)
{
    const QList<QByteArray> parts = value.toByteArray().simplified().split(' ');
    if (parts.isEmpty() || parts.first().isEmpty())
        return std::nullopt;
    bool ok = false;
    const quint64 num = parts.first().toULongLong(&ok);
    if (!ok)
        return std::nullopt;
    if (parts.size() < 2)
        return num;

    const QByteArray unit = parts[1].toLower();
    if (unit == "b" || unit == "bytes")
        return num;
    if (unit == "kib" || unit == "kb")
        return num * 1024ULL;
    if (unit == "mib" || unit == "mb")
        return num * 1024ULL * 1024ULL;
    if (unit == "gib" || unit == "gb")
        return num * 1024ULL * 1024ULL * 1024ULL;
    return std::nullopt;
}

std::optional<FdinfoRecord> parseFdinfo(const QByteArray &content)
{
    FdinfoRecord rec;
    bool sawDrm = false;

    for (const QByteArray &rawLine : content.split('\n')) {
        if (!rawLine.startsWith("drm-"))
            continue;
        const qsizetype colon = rawLine.indexOf(':');
        if (colon <= 4)
            continue;
        sawDrm = true;
        const QByteArray key = rawLine.first(colon).trimmed();
        const QByteArray val = rawLine.mid(colon + 1).trimmed();

        if (key == "drm-driver") {
            rec.driver = QString::fromLatin1(val);
        } else if (key == "drm-pdev") {
            rec.pdev = QString::fromLatin1(val);
        } else if (key == "drm-client-id") {
            rec.clientId = QString::fromLatin1(val);
        } else if (key.startsWith("drm-engine-")) {
            const QString engine = QString::fromLatin1(key.mid(11));
            const QList<QByteArray> parts = val.simplified().split(' ');
            if (!parts.isEmpty()) {
                bool ok = false;
                const quint64 ns = parts.first().toULongLong(&ok);
                if (ok && (parts.size() < 2 || parts[1] == "ns"))
                    rec.engineNs.insert(engine, ns);
            }
        } else if (key.startsWith("drm-cycles-")) {
            bool ok = false;
            const quint64 cyc = val.toULongLong(&ok);
            if (ok)
                rec.engineCycles.insert(QString::fromLatin1(key.mid(11)), cyc);
        } else if (key.startsWith("drm-total-cycles-")) {
            bool ok = false;
            const quint64 tot = val.toULongLong(&ok);
            if (ok)
                rec.engineTotalCycles.insert(QString::fromLatin1(key.mid(17)), tot);
        } else if (key.startsWith("drm-resident-")) {
            const QByteArray region = key.mid(13);
            const auto bytes = parseFdinfoSizeBytes(val);
            if (!bytes)
                continue;
            if (region.startsWith("vram") || region.startsWith("local")) {
                rec.residentVramBytes += *bytes;
                rec.hasResidentVram = true;
            } else if (region.startsWith("system") || region.startsWith("gtt")) {
                rec.residentSystemBytes += *bytes;
                rec.hasResidentSystem = true;
            }
        }
    }

    if (!sawDrm)
        return std::nullopt;
    return rec;
}

bool isRuntimeSuspended(const QString &sysfsDevicePath)
{
    if (sysfsDevicePath.isEmpty())
        return false;
    const QString status = readTrimmed(sysfsDevicePath + QStringLiteral("/power/runtime_status"));
    return status == QLatin1String("suspended") || status == QLatin1String("suspending");
}

QList<GpuDevice> enumerateDevices(const QString &sysRoot)
{
    const bool useUdev = (sysRoot == QLatin1String("/sys"));
    UdevPtr u(useUdev ? udev_new() : nullptr, udev_unref);

    QList<GpuDevice> devices;
    QSet<QString> seenSlots;
    QSet<QString> seenSysfs;

    // 1. Enumerate DRM cards.
    QDir drmDir(sysRoot + QStringLiteral("/class/drm"));
    const QStringList cardEntries = drmDir.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::System, QDir::Name);
    for (const QString &entry : cardEntries) {
        if (entry.contains(QLatin1Char('-')))
            continue;
        const QString devLinkPath = drmDir.filePath(entry + QStringLiteral("/device"));
        const QFileInfo devInfo(devLinkPath);
        if (!devInfo.exists())
            continue;
        const QString resolvedDev = devInfo.canonicalFilePath().isEmpty()
                                        ? devLinkPath
                                        : devInfo.canonicalFilePath();

        GpuDevice gpu;
        gpu.cardName = entry;
        gpu.cardSysfsPath = drmDir.filePath(entry);
        gpu.sysfsDevice = resolvedDev;
        populateDeviceIdentity(gpu, u.get(), useUdev);

        if (isVirtualOnlyDriver(gpu.driver))
            continue;
        if (!gpu.pciSlot.isEmpty() && seenSlots.contains(gpu.pciSlot))
            continue;
        if (seenSysfs.contains(resolvedDev))
            continue;

        if (!gpu.pciSlot.isEmpty())
            seenSlots.insert(gpu.pciSlot);
        seenSysfs.insert(resolvedDev);
        devices.append(gpu);
    }

    // 2. Also scan PCI display controllers (catches headless NVIDIA GPUs with no DRM card node).
    QDir pciDir(sysRoot + QStringLiteral("/bus/pci/devices"));
    const QStringList pciEntries = pciDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &slot : pciEntries) {
        if (seenSlots.contains(slot))
            continue;
        const QString devPath = pciDir.filePath(slot);
        const auto cls = readU64(devPath + QStringLiteral("/class"));
        if (!cls || ((*cls >> 16) & 0xff) != 0x03)
            continue;

        const QFileInfo devInfo(devPath);
        const QString resolvedDev = devInfo.canonicalFilePath().isEmpty()
                                        ? devPath
                                        : devInfo.canonicalFilePath();
        if (seenSysfs.contains(resolvedDev))
            continue;

        GpuDevice gpu;
        gpu.pciSlot = slot;
        gpu.sysfsDevice = resolvedDev;
        populateDeviceIdentity(gpu, u.get(), useUdev);

        if (isVirtualOnlyDriver(gpu.driver))
            continue;

        seenSlots.insert(slot);
        seenSysfs.insert(resolvedDev);
        devices.append(gpu);
    }

    std::stable_sort(devices.begin(), devices.end(), [](const GpuDevice &a, const GpuDevice &b) {
        const int pa = backendPriority(a.backend);
        const int pb = backendPriority(b.backend);
        if (pa != pb)
            return pa < pb;
        if (a.bootVga != b.bootVga)
            return a.bootVga;
        return a.id < b.id;
    });

    int nvmlIdx = 0;
    for (GpuDevice &gpu : devices) {
        if (gpu.backend == GpuBackend::Nvidia)
            gpu.nvmlIndex = nvmlIdx++;
    }

    return devices;
}

std::optional<GpuDevice> resolveDevice(const QList<GpuDevice> &devices, const QString &deviceId)
{
    if (devices.isEmpty())
        return std::nullopt;
    const QString trimmed = deviceId.trimmed();
    if (trimmed.isEmpty())
        return devices.first();
    for (const GpuDevice &dev : devices) {
        if (dev.id == trimmed || (!dev.cardName.isEmpty() && dev.cardName == trimmed))
            return dev;
    }
    return std::nullopt;
}

struct GpuProbe::State {
    NvmlApi nvml;
    QHash<QString, FdinfoSnapshot> prevFdinfo;
    QHash<QString, EnergySnapshot> prevEnergy;
    QHash<QString, quint64> cachedVramTotal;
};

GpuProbe::GpuProbe() : d(std::make_unique<State>()) {}
GpuProbe::~GpuProbe() = default;

QList<GpuDevice> GpuProbe::enumerate(const QString &sysRoot) const
{
    return enumerateDevices(sysRoot);
}

std::optional<GpuDevice> GpuProbe::resolve(const QString &deviceId, const QString &sysRoot) const
{
    return resolveDevice(enumerateDevices(sysRoot), deviceId);
}

void GpuProbe::resetState()
{
    d->prevFdinfo.clear();
    d->prevEnergy.clear();
    d->cachedVramTotal.clear();
}

GpuSample GpuProbe::sample(const GpuDevice &device, bool includeDetails, const QString &procRoot)
{
    GpuSample out;

    // Never touch GPU sysfs, hwmon, DRM ioctls, or NVML while runtime-PM suspended.
    if (isRuntimeSuspended(device.sysfsDevice)) {
        out.valid = true;
        out.suspended = true;
        out.gpuUsage = 0.0;
        if (d->cachedVramTotal.contains(device.id)) {
            out.vramTotalBytes = d->cachedVramTotal.value(device.id);
            out.vramUsedBytes = 0;
        }
        d->prevFdinfo.remove(device.id);
        d->prevEnergy.remove(device.id);
        return out;
    }

    switch (device.backend) {
    case GpuBackend::Amd:
        sampleAmd(device, includeDetails, d->prevEnergy, out);
        break;
    case GpuBackend::Nvidia:
        sampleNvidia(device, includeDetails, d->nvml, out);
        break;
    case GpuBackend::IntelXe:
    case GpuBackend::IntelI915:
        sampleIntel(device, includeDetails, procRoot, d->prevFdinfo, d->prevEnergy, out);
        break;
    case GpuBackend::Generic:
        sampleFdinfo(device, procRoot, false, d->prevFdinfo, out);
        if (includeDetails)
            readHwmonDetails(device.hwmonPath, device.id, d->prevEnergy, out);
        break;
    }

    if (out.vramTotalBytes && *out.vramTotalBytes > 0)
        d->cachedVramTotal.insert(device.id, *out.vramTotalBytes);

    return out;
}

} // namespace gpumetrics
