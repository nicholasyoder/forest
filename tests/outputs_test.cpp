// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/outputs/displayprofiles.h"
#include "library/outputs/layoutedit.h"
#include "library/outputs/nightlightmath.h"
#include "library/outputs/outputtypes.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QTemporaryDir>

#include <cmath>
#include <vector>

namespace {

OutputConfig makeOutput(const QString &conn, const QString &key, QSize size, int refresh,
                        QPoint pos, double scale = 1.0, int transform = 0, bool enabled = true) {
    OutputConfig c;
    c.connector = conn;
    c.key = key;
    c.enabled = enabled;
    c.size = size;
    c.refresh = refresh;
    c.pos = pos;
    c.scale = scale;
    c.transform = transform;
    return c;
}

OutputHeadInfo makeHead(const QString &name, const QString &make, const QString &model, const QString &serial,
                        QSize modeSize, int refresh, QPoint pos, bool enabled = true) {
    OutputHeadInfo h;
    h.name = name;
    h.make = make;
    h.model = model;
    h.serial = serial;
    h.enabled = enabled;
    h.pos = pos;
    h.scale = 1.0;
    h.currentMode = enabled ? 0 : -1;
    h.modes.append({modeSize, refresh, true});
    h.modes.append({QSize(1280, 720), 60000, false});
    return h;
}

} // namespace

int main(int argc, char **argv) {
    QTemporaryDir cfgDir;
    EXPECT(cfgDir.isValid(), "temp config dir created");
    qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());

    QCoreApplication app(argc, argv);

    // --- outputtypes: mode/transform/size/connectivity/json ---
    {
        QSize s;
        int r = 0;
        EXPECT(outputs::modeFromString("1920x1080@60000", &s, &r) && s == QSize(1920, 1080) && r == 60000,
            "modeFromString valid");
        EXPECT(!outputs::modeFromString("bad-mode", &s, &r), "modeFromString rejects malformed");
        EXPECT(outputs::modeToString(QSize(2560, 1440), 144000) == "2560x1440@144000", "modeToString formats");

        EXPECT(outputs::transformFromString("90") == 1 && outputs::transformToString(1) == "90", "transform 90");
        EXPECT(outputs::transformFromString("flipped-270") == 7, "transform flipped-270");
        EXPECT(outputs::transformFromString("bogus") == 0, "unknown transform defaults to normal");

        const OutputConfig rotated = makeOutput("DP-1", "k1", QSize(3840, 2160), 60000, {0, 0}, 1.5, 1);
        EXPECT(outputs::effectiveSize(rotated) == QSize(1440, 2560), "effectiveSize transposes and scales");

        const OutputLayout jsonIn = {
            makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {0, 0}, 1.0, 0, true),
            makeOutput("HDMI-A-1", "k2", QSize(2560, 1440), 144000, {1920, 0}, 1.25, 1, true),
        };
        const QString json = outputs::layoutToJson(jsonIn, "DP-1");
        OutputLayout jsonOut;
        QString primary;
        EXPECT(outputs::layoutFromJson(json, &jsonOut, &primary), "layoutFromJson round-trip");
        EXPECT(primary == "DP-1" && jsonOut.size() == 2 && jsonOut[1].transform == 1, "layout JSON preserves fields");
        EXPECT(!outputs::layoutFromJson("{bad", &jsonOut, &primary), "layoutFromJson rejects invalid JSON");
        EXPECT(!outputs::layoutFromJson("{\"outputs\":[{\"connector\":\"DP-1\",\"mode\":\"1920x1080@60000\",\"scale\":0}]}", &jsonOut, &primary),
            "layoutFromJson rejects scale <= 0");
    }

    // --- layoutedit: attach / snap / normalize / resize / enable ---
    {
        // Two monitors with a 500px horizontal gap -> snapped together and normalized to (0, 0).
        OutputLayout gap = {
            makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {100, 50}),
            makeOutput("DP-2", "k2", QSize(1920, 1080), 60000, {2520, 50}),
        };
        EXPECT(!outputs::isConnected(gap), "gapped monitors are disconnected");
        OutputLayout attached = layoutedit::attach(gap, "DP-1");
        EXPECT(outputs::isConnected(attached), "attach() connects gapped monitors");
        EXPECT(attached[0].pos == QPoint(0, 0) && attached[1].pos == QPoint(1920, 0),
            "attach() snaps right edge and normalizes origin");

        // Corner-touching monitors are NOT edge-connected -> attach() slides into positive shared edge.
        OutputLayout corner = {
            makeOutput("DP-1", "k1", QSize(1000, 1000), 60000, {0, 0}),
            makeOutput("DP-2", "k2", QSize(1000, 1000), 60000, {1000, 1000}),
        };
        EXPECT(!outputs::isConnected(corner), "corner-only touch is disconnected");
        OutputLayout fixedCorner = layoutedit::attach(corner, "DP-1");
        EXPECT(outputs::isConnected(fixedCorner), "attach() fixes corner-only contact");

        // Resizing left monitor shifts right monitor cleanly without gap or overlap.
        OutputLayout sideBySide = {
            makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {0, 0}),
            makeOutput("DP-2", "k2", QSize(1920, 1080), 60000, {1920, 0}),
        };
        const QRect before = outputs::layoutRect(sideBySide[0]);
        sideBySide[0].size = QSize(2560, 1440);
        OutputLayout afterResize = layoutedit::resized(sideBySide, "DP-1", before);
        EXPECT(outputs::isConnected(afterResize), "resized() keeps monitors connected");
        EXPECT(afterResize[1].pos == QPoint(2560, 0), "resized() shifts right neighbor by dw");

        // Enabling a disabled monitor places it adjacent on the right.
        OutputLayout withDisabled = {
            makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {0, 0}, 1.0, 0, true),
            makeOutput("DP-2", "k2", QSize(1280, 720), 60000, {0, 0}, 1.0, 0, false),
        };
        OutputLayout enabled = layoutedit::enable(withDisabled, "DP-2");
        EXPECT(enabled[1].enabled && enabled[1].pos == QPoint(1920, 0) && outputs::isConnected(enabled),
            "enable() places output adjacent to rightmost");

        auto hasAnyOverlap = [](const OutputLayout &l) {
            for (int i = 0; i < l.size(); ++i) {
                if (!l[i].enabled) continue;
                const QRect a = outputs::layoutRect(l[i]);
                for (int j = i + 1; j < l.size(); ++j) {
                    if (!l[j].enabled) continue;
                    if (a.intersects(outputs::layoutRect(l[j]))) return true;
                }
            }
            return false;
        };

        // Bottom-aligned side-by-side: scaling left monitor preserves bottom edge alignment.
        {
            OutputLayout lay = {
                makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {0, 360}),
                makeOutput("DP-2", "k2", QSize(2560, 1440), 60000, {1920, 0}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "DP-1", before);
            const QRect r0 = outputs::layoutRect(res[0]);
            const QRect r1 = outputs::layoutRect(res[1]);
            EXPECT(outputs::isConnected(res) && !hasAnyOverlap(res), "bottom-aligned scale stays connected without overlap");
            EXPECT(r0.x() + r0.width() == r1.x() && r0.y() + r0.height() == r1.y() + r1.height(),
                "bottom-aligned scale preserves facing edge and bottom alignment");
        }

        // Bottom-aligned side-by-side: rotating left monitor to 90 deg keeps bottom alignment.
        {
            OutputLayout lay = {
                makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {0, 360}),
                makeOutput("DP-2", "k2", QSize(2560, 1440), 60000, {1920, 0}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].transform = 1; // 1080x1920
            const OutputLayout res = layoutedit::resized(lay, "DP-1", before);
            const QRect r0 = outputs::layoutRect(res[0]);
            const QRect r1 = outputs::layoutRect(res[1]);
            EXPECT(r0 == QRect(0, 0, 1080, 1920) && r1 == QRect(1080, 480, 2560, 1440),
                "rotating bottom-aligned monitor preserves facing edge and bottom alignment");
        }

        // Center-aligned side-by-side: scaling right monitor keeps vertical center alignment.
        {
            OutputLayout lay = {
                makeOutput("DP-1", "k1", QSize(2560, 1440), 60000, {0, 0}),
                makeOutput("DP-2", "k2", QSize(1920, 1080), 60000, {2560, 180}),
            };
            const QRect before = outputs::layoutRect(lay[1]);
            lay[1].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "DP-2", before);
            EXPECT(res[0].pos == QPoint(0, 0) && res[1].pos == QPoint(2560, 360),
                "scaling center-aligned monitor preserves center alignment");
        }

        // Right-aligned stacked with fractional scale (wlroots truncated width 2560/1.5 = 1706).
        {
            OutputLayout lay = {
                makeOutput("DP-1", "k1", QSize(1920, 1080), 60000, {640, 0}),
                makeOutput("DP-2", "k2", QSize(2560, 1440), 60000, {0, 1080}),
            };
            const QRect before = outputs::layoutRect(lay[1]);
            lay[1].scale = 1.5; // 1706x960
            const OutputLayout res = layoutedit::resized(lay, "DP-2", before);
            const QRect r0 = outputs::layoutRect(res[0]);
            const QRect r1 = outputs::layoutRect(res[1]);
            EXPECT(r0 == QRect(0, 0, 1920, 1080) && r1 == QRect(214, 1080, 1706, 960),
                "fractional-scale stacked resize preserves right edge with truncated width");
        }

        // L-shape (A above B, C right of B): shrinking/growing A must not overlap or detach C.
        {
            OutputLayout lay = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {0, 1080}),
                makeOutput("C", "kc", QSize(1920, 1080), 60000, {1920, 1080}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout shrunk = layoutedit::resized(lay, "A", before);
            EXPECT(outputs::isConnected(shrunk) && !hasAnyOverlap(shrunk), "L-shape shrink has no overlap");
            EXPECT(shrunk[0].pos == QPoint(0, 0) && shrunk[1].pos == QPoint(0, 720) && shrunk[2].pos == QPoint(1920, 720),
                "L-shape shrink moves B and C together without overlapping B");

            OutputLayout lay2 = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {0, 1080}),
                makeOutput("C", "kc", QSize(1920, 1080), 60000, {1920, 1080}),
            };
            lay2[0].size = QSize(2560, 1440);
            const OutputLayout grown = layoutedit::resized(lay2, "A", before);
            EXPECT(outputs::isConnected(grown) && !hasAnyOverlap(grown), "L-shape grow has no overlap");
            EXPECT(grown[1].pos == QPoint(0, 1440) && grown[2].pos == QPoint(1920, 1440),
                "L-shape grow keeps B and C touching");
        }

        // T-shape (A + B on top, C below both): shrinking A keeps C below B with no overlap.
        {
            OutputLayout lay = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {1920, 0}),
                makeOutput("C", "kc", QSize(1920, 1080), 60000, {960, 1080}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "A", before);
            EXPECT(outputs::isConnected(res) && !hasAnyOverlap(res), "T-shape shrink stays connected without overlap");
            EXPECT(res[1].pos == QPoint(1280, 0) && res[2].pos.y() == 1080,
                "T-shape shrink keeps B touching A and C flush below B");
        }

        // 2x2 grid: shrinking A preserves all 4 facing edges without overlap.
        {
            OutputLayout lay = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {1920, 0}),
                makeOutput("C", "kc", QSize(1920, 1080), 60000, {0, 1080}),
                makeOutput("D", "kd", QSize(1920, 1080), 60000, {1920, 1080}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "A", before);
            EXPECT(outputs::isConnected(res) && !hasAnyOverlap(res), "2x2 grid shrink stays connected without overlap");
            const QRect rA = outputs::layoutRect(res[0]);
            const QRect rB = outputs::layoutRect(res[1]);
            const QRect rC = outputs::layoutRect(res[2]);
            const QRect rD = outputs::layoutRect(res[3]);
            EXPECT(rA.x() + rA.width() == rB.x() && rA.y() + rA.height() == rC.y()
                   && rB.y() + rB.height() == rD.y() && rC.x() + rC.width() == rD.x(),
                "2x2 grid shrink preserves all four facing edges");
        }

        // Staggered neighbor whose top drops below resized bottom keeps its overlap depth (no 1px snap).
        {
            OutputLayout lay = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {1920, 800}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "A", before);
            EXPECT(res[0].pos == QPoint(0, 0) && res[1].pos == QPoint(1280, 440),
                "staggered shrink preserves 280px overlap instead of 1px edge snap");
        }

        // Mirrored pair + third monitor: shrinking one mirror must not crush third onto the other mirror.
        {
            OutputLayout lay = {
                makeOutput("A", "ka", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("B", "kb", QSize(1920, 1080), 60000, {0, 0}),
                makeOutput("C", "kc", QSize(1920, 1080), 60000, {1920, 0}),
            };
            const QRect before = outputs::layoutRect(lay[0]);
            lay[0].scale = 1.5; // 1280x720
            const OutputLayout res = layoutedit::resized(lay, "A", before);
            EXPECT(outputs::isConnected(res) && res[0].pos == QPoint(0, 0) && res[1].pos == QPoint(0, 0)
                   && res[2].pos == QPoint(1920, 0),
                "shrinking one mirrored output keeps mirror at origin and C clear of B");
        }

        // Disabled heads omit unchanged scale/transform/position/adaptiveSync until explicitly edited.
        {
            OutputState st;
            st.heads << makeHead("DP-1", "Dell", "U2720Q", "SN1", QSize(1920, 1080), 60000, {0, 0}, true);
            st.heads << makeHead("DP-2", "LG", "27GL850", "SN2", QSize(3840, 2160), 60000, {0, 0}, false);
            OutputLayout cur = outputs::currentLayout(st);
            EXPECT(cur[0].setPosition && cur[0].setScale && cur[0].setTransform && cur[0].setAdaptiveSync,
                "enabled head keeps explicit setter flags");
            EXPECT(!cur[1].setPosition && !cur[1].setScale && !cur[1].setTransform && !cur[1].setAdaptiveSync,
                "disabled head clears setter flags so compositor restores remembered state");

            OutputLayout re = layoutedit::enable(cur, "DP-2");
            EXPECT(re[1].enabled && !re[1].setPosition && !re[1].setScale && !re[1].setTransform && !re[1].setAdaptiveSync,
                "layoutedit::enable() preserves omitted setter flags");
            re[1].setScale = true;
            re[1].scale = 2.0;

            const QString json = outputs::layoutToJson(re, "DP-1");
            EXPECT(!json.contains("omit_scale") && json.contains("omit_position")
                   && json.contains("omit_transform") && json.contains("omit_adaptive_sync"),
                "layoutToJson emits omit_* only for omitted fields");
            OutputLayout parsed;
            QString prim;
            EXPECT(outputs::layoutFromJson(json, &parsed, &prim) && parsed.size() == 2,
                "layoutFromJson parses omit_* flags");
            EXPECT(parsed[0].setPosition && parsed[0].setScale && parsed[0].setTransform && parsed[0].setAdaptiveSync,
                "enabled head stays explicit after JSON round-trip");
            EXPECT(!parsed[1].setPosition && parsed[1].setScale && !parsed[1].setTransform && !parsed[1].setAdaptiveSync,
                "re-enabled head preserves partial omit_* flags across JSON round-trip");
        }
    }

    // --- nightlightmath: temperatureToRgb / fillGammaTable / evaluateSchedule ---
    {
        const auto id = nightlightmath::temperatureToRgb(nightlightconfig::max_temp);
        EXPECT(id.r == 1.0 && id.g == 1.0 && id.b == 1.0, "6500K maps to identity RGB");
        const auto over = nightlightmath::temperatureToRgb(10000);
        EXPECT(over.r == 1.0 && over.g == 1.0 && over.b == 1.0, "above max_temp clamps to identity");

        const auto warm = nightlightmath::temperatureToRgb(3500);
        const auto warmer = nightlightmath::temperatureToRgb(2000);
        EXPECT(warm.r >= warm.g && warm.g >= warm.b && warm.b > 0.0, "3500K has r >= g >= b > 0");
        EXPECT(warmer.b < warm.b && warmer.g < warm.g, "2000K is warmer than 3500K");

        // fillGammaTable: null/zero safe, monotonic, endpoints match temperatureToRgb.
        nightlightmath::fillGammaTable(nullptr, 256, 3500);
        std::vector<uint16_t> lut(3 * 256, 0);
        nightlightmath::fillGammaTable(lut.data(), 256, 3500);
        EXPECT(lut[0] == 0 && lut[256] == 0 && lut[512] == 0, "gamma table starts at 0");
        EXPECT(lut[255] == 65535, "warm red peak reaches 65535");
        EXPECT(lut[511] < lut[255] && lut[767] < lut[511], "warm green/blue peaks attenuated");
        bool monotonic = true;
        for (int ch = 0; ch < 3; ++ch) {
            for (int i = 1; i < 256; ++i)
                if (lut[ch * 256 + i] < lut[ch * 256 + i - 1]) monotonic = false;
        }
        EXPECT(monotonic, "gamma table channels are non-decreasing");

        // evaluateSchedule: off, always-on, and midnight wrap-around (22:00 -> 06:00, 30m transition).
        NightLightConfig cfg;
        cfg.enabled = false;
        EXPECT(nightlightmath::evaluateSchedule(cfg, QTime(23, 0)).phase == nightlightmath::Phase::Off, "disabled -> Off");

        cfg.enabled = true;
        cfg.mode = QLatin1String(nightlightconfig::mode_always);
        cfg.nightTemp = 3400;
        const auto always = nightlightmath::evaluateSchedule(cfg, QTime(12, 0));
        EXPECT(always.phase == nightlightmath::Phase::AlwaysOn && always.temperature == 3400, "always-on mode");

        cfg.mode = QLatin1String(nightlightconfig::mode_schedule);
        cfg.dayTemp = 6500;
        cfg.nightTemp = 3500;
        cfg.startTime = QTime(22, 0);
        cfg.endTime = QTime(6, 0);
        cfg.transitionMinutes = 30;

        const auto midDay = nightlightmath::evaluateSchedule(cfg, QTime(14, 0));
        EXPECT(midDay.phase == nightlightmath::Phase::Day && midDay.temperature == 6500, "14:00 is Day");

        const auto eveMid = nightlightmath::evaluateSchedule(cfg, QTime(22, 15));
        EXPECT(eveMid.phase == nightlightmath::Phase::TransitionToNight && eveMid.temperature == 5000,
            "22:15 is halfway through evening transition");

        const auto afterMidnight = nightlightmath::evaluateSchedule(cfg, QTime(1, 30));
        EXPECT(afterMidnight.phase == nightlightmath::Phase::Night && afterMidnight.temperature == 3500,
            "01:30 across midnight is Night");

        const auto mornMid = nightlightmath::evaluateSchedule(cfg, QTime(6, 15));
        EXPECT(mornMid.phase == nightlightmath::Phase::TransitionToDay && mornMid.temperature == 5000,
            "06:15 is halfway through morning transition");

        // Transition wrapping across midnight itself (start 23:45, 30m transition -> 00:00 is halfway).
        cfg.startTime = QTime(23, 45);
        cfg.endTime = QTime(5, 0);
        const auto midnightMid = nightlightmath::evaluateSchedule(cfg, QTime(0, 0));
        EXPECT(midnightMid.phase == nightlightmath::Phase::TransitionToNight && midnightMid.temperature == 5000,
            "transition wrapping across midnight evaluates halfway at 00:00");
    }

    // --- displayprofiles: matching, sorting, resolve, save/load ---
    {
        OutputState state;
        state.heads << makeHead("DP-1", "Dell", "U2720Q", "SN123", QSize(3840, 2160), 60000, {0, 0});
        state.heads << makeHead("HDMI-A-1", "LG", "27GL850", "SN456", QSize(2560, 1440), 144000, {3840, 0});

        const QHash<QString, QString> keys = outputs::identityKeys(state);
        EXPECT(keys["DP-1"] == "Dell|U2720Q|SN123", "unique serial forms identity key");

        DisplayProfile pOld;
        pOld.id = "p-old";
        pOld.name = "Older";
        pOld.lastUsed = QDateTime::fromSecsSinceEpoch(1000);
        pOld.primary = "HDMI-A-1";
        pOld.outputs << makeOutput("DP-9", keys["DP-1"], QSize(3840, 2160), 60000, {0, 0});
        pOld.outputs << makeOutput("HDMI-A-1", keys["HDMI-A-1"], QSize(1920, 1080), 60000, {3840, 0}); // missing mode -> fallback

        DisplayProfile pNew = pOld;
        pNew.id = "p-new";
        pNew.name = "Newer";
        pNew.lastUsed = QDateTime::fromSecsSinceEpoch(2000);

        DisplayProfiles profiles;
        profiles.add(pOld);
        profiles.add(pNew);
        profiles.setActive("p-new");
        profiles.save();

        DisplayProfiles reloaded;
        reloaded.load();
        EXPECT(reloaded.active() == "p-new" && reloaded.profiles().size() == 2, "DisplayProfiles save/load round-trip");

        const QList<DisplayProfile> matches = reloaded.matching(state);
        EXPECT(matches.size() == 2 && matches[0].id == "p-new", "matching() orders most-recently-used first");

        const OutputLayout resolved = DisplayProfiles::resolve(pOld, state);
        EXPECT(resolved.size() == 2, "resolve() maps both heads");
        EXPECT(resolved[0].connector == "DP-1", "resolve() remaps renamed connector via identity key");
        EXPECT(resolved[1].size == QSize(2560, 1440), "resolve() falls back to preferred mode when saved mode missing");
        EXPECT(DisplayProfiles::resolvePrimary(pOld, resolved) == "HDMI-A-1", "resolvePrimary() resolves by key");
        EXPECT(DisplayProfiles::disconnected(pOld, state).isEmpty(), "disconnected() empty when all connected");
    }

    return foresttest::finish("outputs");
}
