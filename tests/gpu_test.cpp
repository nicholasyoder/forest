// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/gpumetrics/gpumetrics.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cmath>
#include <thread>

namespace {

using namespace gpumetrics;

bool writeText(const QString &path, const QByteArray &content)
{
    const QFileInfo fi(path);
    if (!QDir().mkpath(fi.path()))
        return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(content) == content.size();
}

bool near(double a, double b, double eps = 1e-3)
{
    return std::fabs(a - b) <= eps;
}

void testFormattingAndParsing()
{
    EXPECT(formatGpuName("Advanced Micro Devices, Inc. [AMD/ATI]",
                         "Navi 44 [Radeon RX 9050 / 9060 XT]", "amdgpu", "0000:07:00.0")
               == "Radeon RX 9050 / 9060 XT",
           "extracts AMD marketing name from PCI brackets");
    EXPECT(formatGpuName("NVIDIA Corporation", "AD103 [GeForce RTX 4080]", "nvidia", "0000:01:00.0")
               == "GeForce RTX 4080",
           "extracts NVIDIA marketing name from PCI brackets");
    EXPECT(formatGpuName("Intel Corporation", "DG2 [Arc A770]", "xe", "0000:03:00.0")
               == "Intel Arc A770",
           "prefixes Intel when bracketed name lacks vendor");
    EXPECT(formatGpuName("", "", "amdgpu", "0000:07:00.0") == "amdgpu",
           "falls back to driver when model and vendor empty");

    EXPECT(formatBytes(0) == "0 MiB", "formats zero bytes");
    EXPECT(formatBytes(512 * 1024) == "512 KiB", "formats KiB");
    EXPECT(formatBytes(5ULL * 1024 * 1024) == "5.0 MiB", "formats small MiB");
    EXPECT(formatBytes(728ULL * 1024 * 1024) == "728 MiB", "formats large MiB");
    EXPECT(formatBytes(16ULL * 1024 * 1024 * 1024) == "16.0 GiB", "formats GiB");

    const QByteArray sclk = "S: 103Mhz *\n1: 500Mhz \n2: 2700Mhz \n";
    const auto parsedSclk = parseAmdPpDpmClockMHz(sclk);
    EXPECT(parsedSclk && *parsedSclk == 103, "parses active AMD sclk");

    const QByteArray mclk = "0: 96Mhz \n1: 456Mhz *\n2: 1258Mhz \n";
    const auto parsedMclk = parseAmdPpDpmClockMHz(mclk);
    EXPECT(parsedMclk && *parsedMclk == 456, "parses active AMD mclk");
    const auto zeroClk = parseAmdPpDpmClockMHz("0: 0Mhz *\n1: 500Mhz \n");
    EXPECT(zeroClk && *zeroClk == 0, "parses 0 MHz clock-gated AMD clock");
    EXPECT(formatClockMHz(0) == "0 MHz", "formats 0 MHz clock");
    EXPECT(!parseAmdPpDpmClockMHz("0: 96Mhz\n1: 456Mhz\n").has_value(),
           "returns nullopt when no clock line is active");

    EXPECT(parseFdinfoSizeBytes("256 MiB") == 256ULL * 1024 * 1024, "parses MiB");
    EXPECT(parseFdinfoSizeBytes("1024 KiB") == 1024ULL * 1024, "parses KiB");
    EXPECT(parseFdinfoSizeBytes("2 GiB") == 2ULL * 1024 * 1024 * 1024, "parses GiB");
    EXPECT(parseFdinfoSizeBytes("4096 B") == 4096ULL, "parses B");
    EXPECT(!parseFdinfoSizeBytes("invalid").has_value(), "rejects invalid size");
}

void testFdinfoParsing()
{
    const QByteArray xeFdinfo =
        "pos:\t0\n"
        "flags:\t02100002\n"
        "drm-driver:\txe\n"
        "drm-client-id:\t42\n"
        "drm-pdev:\t0000:03:00.0\n"
        "drm-cycles-rcs:\t1000000\n"
        "drm-total-cycles-rcs:\t4000000\n"
        "drm-resident-vram0:\t512 MiB\n"
        "drm-resident-system0:\t64 MiB\n";

    const auto xe = parseFdinfo(xeFdinfo);
    EXPECT(xe.has_value(), "parses xe fdinfo");
    EXPECT(xe->driver == "xe" && xe->pdev == "0000:03:00.0" && xe->clientId == "42",
           "extracts xe metadata");
    EXPECT(xe->engineCycles.value("rcs") == 1000000ULL, "extracts xe cycles");
    EXPECT(xe->engineTotalCycles.value("rcs") == 4000000ULL, "extracts xe total cycles");
    EXPECT(xe->hasResidentVram && xe->residentVramBytes == 512ULL * 1024 * 1024,
           "extracts xe resident VRAM");
    EXPECT(xe->hasResidentSystem && xe->residentSystemBytes == 64ULL * 1024 * 1024,
           "extracts xe resident system memory");

    const QByteArray i915Fdinfo =
        "drm-driver:\ti915\n"
        "drm-client-id:\t7\n"
        "drm-pdev:\t0000:00:02.0\n"
        "drm-engine-render:\t250000000 ns\n"
        "drm-resident-local0:\t128 MiB\n"
        "drm-resident-system0:\t32 MiB\n";
    const auto i915 = parseFdinfo(i915Fdinfo);
    EXPECT(i915.has_value(), "parses i915 fdinfo");
    EXPECT(i915->engineNs.value("render") == 250000000ULL, "extracts i915 engine ns");
    EXPECT(i915->residentVramBytes == 128ULL * 1024 * 1024, "extracts i915 local0 VRAM");

    EXPECT(!parseFdinfo("pos:\t0\nflags:\t0\n").has_value(), "ignores non-DRM fdinfo");
}

void testAmdSysfsAndRuntimePm()
{
    QTemporaryDir tmp;
    EXPECT(tmp.isValid(), "created temp sysfs root");
    const QString sys = tmp.path();
    const QString dev = sys + "/class/drm/card0/device";
    const QString hwmon = dev + "/hwmon/hwmon0";

    EXPECT(writeText(dev + "/uevent",
                     "DRIVER=amdgpu\nPCI_CLASS=30000\nPCI_ID=1002:7590\nPCI_SLOT_NAME=0000:07:00.0\n"),
           "wrote uevent");
    EXPECT(writeText(dev + "/boot_vga", "1\n"), "wrote boot_vga");
    EXPECT(writeText(dev + "/power/runtime_status", "active\n"), "wrote runtime_status");
    EXPECT(writeText(dev + "/gpu_busy_percent", "42\n"), "wrote gpu_busy_percent");
    EXPECT(writeText(dev + "/mem_busy_percent", "18\n"), "wrote mem_busy_percent");
    EXPECT(writeText(dev + "/mem_info_vram_total", "17179869184\n"), "wrote vram_total");
    EXPECT(writeText(dev + "/mem_info_vram_used", "4294967296\n"), "wrote vram_used");
    EXPECT(writeText(dev + "/mem_info_gtt_total", "34359738368\n"), "wrote gtt_total");
    EXPECT(writeText(dev + "/mem_info_gtt_used", "1073741824\n"), "wrote gtt_used");
    EXPECT(writeText(dev + "/pp_dpm_sclk", "0: 500Mhz \n1: 2100Mhz *\n"), "wrote pp_dpm_sclk");
    EXPECT(writeText(dev + "/pp_dpm_mclk", "0: 456Mhz \n1: 1258Mhz *\n"), "wrote pp_dpm_mclk");

    EXPECT(writeText(hwmon + "/temp1_label", "edge\n"), "wrote temp1_label");
    EXPECT(writeText(hwmon + "/temp1_input", "54000\n"), "wrote temp1_input");
    EXPECT(writeText(hwmon + "/temp2_label", "junction\n"), "wrote temp2_label");
    EXPECT(writeText(hwmon + "/temp2_input", "63000\n"), "wrote temp2_input");
    EXPECT(writeText(hwmon + "/temp3_label", "mem\n"), "wrote temp3_label");
    EXPECT(writeText(hwmon + "/temp3_input", "68000\n"), "wrote temp3_input");
    EXPECT(writeText(hwmon + "/power1_average", "85500000\n"), "wrote power1_average");
    EXPECT(writeText(hwmon + "/power1_cap", "170000000\n"), "wrote power1_cap");
    EXPECT(writeText(hwmon + "/fan1_input", "1450\n"), "wrote fan1_input");

    GpuProbe probe;
    const QList<GpuDevice> gpus = probe.enumerate(sys);
    EXPECT(gpus.size() == 1, "enumerates single AMD GPU");
    EXPECT(gpus.first().backend == GpuBackend::Amd, "classifies amdgpu backend");
    EXPECT(gpus.first().id == "0000:07:00.0", "uses PCI slot as stable ID");

    // Fast tick without details.
    const GpuSample fast = probe.sample(gpus.first(), false);
    EXPECT(fast.valid && !fast.suspended, "fast AMD sample valid");
    EXPECT(fast.gpuUsage && near(*fast.gpuUsage, 0.42), "reads AMD GPU usage");
    EXPECT(fast.vramTotalBytes == 17179869184ULL && fast.vramUsedBytes == 4294967296ULL,
           "reads AMD VRAM");
    EXPECT(!fast.tempEdgeC.has_value() && !fast.powerWatts.has_value(),
           "skips hwmon details when includeDetails=false");

    // Detailed tick with hwmon + pp_dpm fallback clocks.
    const GpuSample full = probe.sample(gpus.first(), true);
    EXPECT(full.valid && !full.suspended, "full AMD sample valid");
    EXPECT(full.memBusy && near(*full.memBusy, 0.18), "reads AMD mem_busy_percent");
    EXPECT(full.tempEdgeC && near(*full.tempEdgeC, 54.0), "reads edge temp");
    EXPECT(full.tempHotspotC && near(*full.tempHotspotC, 63.0), "reads junction temp");
    EXPECT(full.tempMemoryC && near(*full.tempMemoryC, 68.0), "reads mem temp");
    EXPECT(full.powerWatts && near(*full.powerWatts, 85.5), "reads power average");
    EXPECT(full.powerCapWatts && near(*full.powerCapWatts, 170.0), "reads power cap");
    EXPECT(full.graphicsClockMHz == 2100 && full.memoryClockMHz == 1258,
           "falls back to pp_dpm clocks when hwmon freq files absent");
    EXPECT(full.fanRpm == 1450, "reads fan RPM");

    // Idle clock-gated hwmon freq1_input = 0 Hz must report 0 MHz rather than disappearing.
    EXPECT(writeText(hwmon + "/freq1_label", "sclk\n"), "wrote freq1_label");
    EXPECT(writeText(hwmon + "/freq1_input", "0\n"), "wrote 0 Hz freq1_input");
    const GpuSample gated = probe.sample(gpus.first(), true);
    EXPECT(gated.graphicsClockMHz.has_value() && *gated.graphicsClockMHz == 0,
           "preserves 0 MHz when GPU core clock is gated at idle");

    // Runtime-PM suspended: must NOT read busy/hwmon files and must report suspended + 0%.
    EXPECT(writeText(dev + "/power/runtime_status", "suspended\n"), "set suspended");
    EXPECT(isRuntimeSuspended(dev), "detects runtime PM suspended");
    const GpuSample susp = probe.sample(gpus.first(), true);
    EXPECT(susp.valid && susp.suspended, "reports suspended sample");
    EXPECT(susp.gpuUsage && near(*susp.gpuUsage, 0.0), "reports 0% usage while suspended");
    EXPECT(susp.vramTotalBytes == 17179869184ULL && susp.vramUsedBytes == 0ULL,
           "retains cached VRAM total with 0 used while suspended");
    EXPECT(!susp.tempEdgeC.has_value() && !susp.graphicsClockMHz.has_value(),
           "does not read hwmon or clocks while suspended");
}

void testMultiGpuSelectionAndVirtualFiltering()
{
    QTemporaryDir tmp;
    EXPECT(tmp.isValid(), "created temp multi-GPU sysfs");
    const QString sys = tmp.path();

    // Virtual vkms device — should be ignored.
    EXPECT(writeText(sys + "/class/drm/card0/device/uevent", "DRIVER=vkms\n"), "wrote vkms");

    // Discrete NVIDIA GPU (boot_vga=0).
    const QString dgpu = sys + "/class/drm/card1/device";
    EXPECT(writeText(dgpu + "/uevent",
                     "DRIVER=nvidia\nPCI_CLASS=30000\nPCI_ID=10de:2704\nPCI_SLOT_NAME=0000:01:00.0\n"),
           "wrote dgpu uevent");
    EXPECT(writeText(dgpu + "/boot_vga", "0\n"), "wrote dgpu boot_vga");

    // Integrated Intel Xe GPU (boot_vga=1).
    const QString igpu = sys + "/class/drm/card2/device";
    EXPECT(writeText(igpu + "/uevent",
                     "DRIVER=xe\nPCI_CLASS=30000\nPCI_ID=8086:7d55\nPCI_SLOT_NAME=0000:00:02.0\n"),
           "wrote igpu uevent");
    EXPECT(writeText(igpu + "/boot_vga", "1\n"), "wrote igpu boot_vga");

    const QList<GpuDevice> gpus = enumerateDevices(sys);
    EXPECT(gpus.size() == 2, "filters out vkms and keeps both real GPUs");
    EXPECT(gpus[0].id == "0000:00:02.0" && gpus[0].backend == GpuBackend::IntelXe,
           "sorts boot_vga primary GPU first");
    EXPECT(gpus[1].id == "0000:01:00.0" && gpus[1].backend == GpuBackend::Nvidia,
           "includes secondary discrete GPU");

    const auto autoDev = resolveDevice(gpus, "");
    EXPECT(autoDev && autoDev->id == "0000:00:02.0", "Auto selects primary GPU");
    const auto explicitDev = resolveDevice(gpus, "0000:01:00.0");
    EXPECT(explicitDev && explicitDev->backend == GpuBackend::Nvidia,
           "explicit PCI slot selects discrete GPU");
    EXPECT(!resolveDevice(gpus, "0000:ff:00.0").has_value(),
           "unknown device ID returns nullopt");
}

void testIntelFdinfoDeltaAndEnergyPower()
{
    QTemporaryDir sysTmp;
    QTemporaryDir procTmp;
    EXPECT(sysTmp.isValid() && procTmp.isValid(), "created synthetic sysfs and procfs");

    const QString sys = sysTmp.path();
    const QString proc = procTmp.path();
    const QString dev = sys + "/class/drm/card0/device";
    const QString hwmon = dev + "/hwmon/hwmon0";

    EXPECT(writeText(dev + "/uevent",
                     "DRIVER=xe\nPCI_CLASS=30000\nPCI_ID=8086:56a0\nPCI_SLOT_NAME=0000:03:00.0\n"),
           "wrote xe uevent");
    EXPECT(writeText(dev + "/boot_vga", "1\n"), "wrote boot_vga");
    EXPECT(writeText(dev + "/tile0/gt0/freq0/act_freq", "1450\n"), "wrote xe act_freq");
    EXPECT(writeText(hwmon + "/energy1_input", "100000000\n"), "wrote initial energy1_input");
    EXPECT(writeText(hwmon + "/power1_max", "75000000\n"), "wrote power1_max");

    // Two fds pointing to the same drm-client-id (must deduplicate!), plus a second client.
    const QByteArray client1T1 =
        "drm-driver:\txe\n"
        "drm-pdev:\t0000:03:00.0\n"
        "drm-client-id:\t10\n"
        "drm-cycles-rcs:\t1000\n"
        "drm-total-cycles-rcs:\t10000\n"
        "drm-resident-vram0:\t256 MiB\n"
        "drm-resident-system0:\t32 MiB\n";
    const QByteArray client2T1 =
        "drm-driver:\txe\n"
        "drm-pdev:\t0000:03:00.0\n"
        "drm-client-id:\t20\n"
        "drm-cycles-rcs:\t500\n"
        "drm-total-cycles-rcs:\t10000\n"
        "drm-resident-vram0:\t128 MiB\n";

    EXPECT(writeText(proc + "/1001/fdinfo/3", client1T1), "wrote client1 fd3");
    EXPECT(writeText(proc + "/1001/fdinfo/4", client1T1), "wrote duplicate client1 fd4");
    EXPECT(writeText(proc + "/1002/fdinfo/5", client2T1), "wrote client2 fd5");

    GpuProbe probe;
    const QList<GpuDevice> gpus = probe.enumerate(sys);
    EXPECT(gpus.size() == 1, "enumerates synthetic xe GPU");

    // Tick 1: establishes baseline for fdinfo cycles and energy1_input; VRAM already deduplicated.
    const GpuSample s1 = probe.sample(gpus.first(), true, proc);
    EXPECT(s1.valid, "first xe sample valid");
    EXPECT(!s1.gpuUsage.has_value(), "first tick with clients establishes baseline");
    EXPECT(s1.vramUsedBytes == (256ULL + 128ULL) * 1024 * 1024,
           "deduplicates resident VRAM across duplicate client-id fds");
    EXPECT(s1.graphicsClockMHz == 1450, "reads xe GT clock");
    EXPECT(!s1.powerWatts.has_value(), "first tick establishes energy baseline");
    EXPECT(s1.powerCapWatts && near(*s1.powerCapWatts, 75.0), "reads power1_max cap");

    // Tick 2: client1 advances 500/2000 cycles (25%), client2 exits (must not underflow!), energy advances.
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    const QByteArray client1T2 =
        "drm-driver:\txe\n"
        "drm-pdev:\t0000:03:00.0\n"
        "drm-client-id:\t10\n"
        "drm-cycles-rcs:\t1500\n"
        "drm-total-cycles-rcs:\t12000\n"
        "drm-resident-vram0:\t256 MiB\n";
    EXPECT(writeText(proc + "/1001/fdinfo/3", client1T2), "updated client1 fd3");
    EXPECT(writeText(proc + "/1001/fdinfo/4", client1T2), "updated client1 fd4");
    QFile::remove(proc + "/1002/fdinfo/5");
    EXPECT(writeText(hwmon + "/energy1_input", "100300000\n"), "advanced energy1_input by 0.3 J");

    const GpuSample s2 = probe.sample(gpus.first(), true, proc);
    EXPECT(s2.valid, "second xe sample valid");
    EXPECT(s2.gpuUsage && near(*s2.gpuUsage, 0.25), "computes xe cycle delta usage cleanly");
    EXPECT(s2.vramUsedBytes == 256ULL * 1024 * 1024, "drops exited client VRAM");
    EXPECT(s2.powerWatts && *s2.powerWatts > 0.0, "computes delta power from energy1_input");
}

} // namespace

int main()
{
    testFormattingAndParsing();
    testFdinfoParsing();
    testAmdSysfsAndRuntimePm();
    testMultiGpuSelectionAndVirtualFiltering();
    testIntelFdinfoDeltaAndEnergyPower();
    return foresttest::finish("gpu_test");
}
