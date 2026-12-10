// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GPUMETRICS_H
#define GPUMETRICS_H

#include <QHash>
#include <QList>
#include <QString>
#include <QByteArrayView>

#include <memory>
#include <optional>

namespace gpumetrics {

enum class GpuBackend {
    Amd,
    Nvidia,
    IntelXe,
    IntelI915,
    Generic,
};

struct GpuDevice {
    QString id;           // Stable config key: PCI slot ("0000:07:00.0") or DRM card name.
    QString name;         // Human-friendly GPU name.
    QString driver;       // Kernel driver name ("amdgpu", "nvidia", "xe", "i915", ...).
    QString cardName;     // DRM card entry ("card1"), empty for headless GPUs.
    QString cardSysfsPath;// "/sys/class/drm/card1", if DRM-backed.
    QString renderNode;   // Render node path ("/dev/dri/renderD128"), if present.
    QString sysfsDevice;  // PCI/device sysfs directory, if present.
    QString hwmonPath;    // First hwmon directory under sysfsDevice, if present.
    QString pciSlot;      // PCI BDF ("0000:07:00.0"), if PCI-backed.
    quint32 vendorId = 0;
    quint32 deviceId = 0;
    bool bootVga = false;
    GpuBackend backend = GpuBackend::Generic;
    int nvmlIndex = -1;

    QString displayLabel() const;
};

struct GpuSample {
    bool valid = false;
    bool suspended = false; // Runtime PM suspended; device was not woken.

    std::optional<qreal> gpuUsage;      // 0.0..1.0
    std::optional<qreal> memBusy;       // 0.0..1.0

    std::optional<quint64> vramUsedBytes;
    std::optional<quint64> vramTotalBytes;
    std::optional<quint64> gttUsedBytes;
    std::optional<quint64> gttTotalBytes;

    std::optional<double> tempEdgeC;
    std::optional<double> tempHotspotC;
    std::optional<double> tempMemoryC;
    std::optional<int> graphicsClockMHz;
    std::optional<int> memoryClockMHz;
    std::optional<double> powerWatts;
    std::optional<double> powerCapWatts;
    std::optional<int> fanRpm;
    std::optional<int> fanPercent;
};

struct FdinfoRecord {
    QString driver;
    QString pdev;
    QString clientId;
    QHash<QString, quint64> engineNs;
    QHash<QString, quint64> engineCycles;
    QHash<QString, quint64> engineTotalCycles;
    quint64 residentVramBytes = 0;
    quint64 residentSystemBytes = 0;
    bool hasResidentVram = false;
    bool hasResidentSystem = false;
};

QList<GpuDevice> enumerateDevices(const QString &sysRoot = QStringLiteral("/sys"));
std::optional<GpuDevice> resolveDevice(const QList<GpuDevice> &devices, const QString &deviceId);
bool isRuntimeSuspended(const QString &sysfsDevicePath);

QString formatGpuName(const QString &vendor, const QString &model,
                      const QString &driver, const QString &pciSlot);
QString formatBytes(quint64 bytes);
QString formatClockMHz(int mhz);

std::optional<int> parseAmdPpDpmClockMHz(const QByteArray &content);
std::optional<quint64> parseFdinfoSizeBytes(QByteArrayView value);
std::optional<FdinfoRecord> parseFdinfo(const QByteArray &content);

class GpuProbe {
public:
    GpuProbe();
    ~GpuProbe();

    GpuProbe(const GpuProbe &) = delete;
    GpuProbe &operator=(const GpuProbe &) = delete;

    QList<GpuDevice> enumerate(const QString &sysRoot = QStringLiteral("/sys")) const;
    std::optional<GpuDevice> resolve(const QString &deviceId,
                                     const QString &sysRoot = QStringLiteral("/sys")) const;

    // Pass includeDetails=true only when detail UI is visible to avoid unnecessary sysfs/NVML reads.
    GpuSample sample(const GpuDevice &device, bool includeDetails = false,
                     const QString &procRoot = QStringLiteral("/proc"));

    void resetState();

private:
    struct State;
    std::unique_ptr<State> d;
};

} // namespace gpumetrics

#endif // GPUMETRICS_H
