// SPDX-License-Identifier: LGPL-3.0-or-later

#include "layoutedit.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <optional>

namespace {

int indexOf(const OutputLayout &layout, const QString &connector){
    for (int i = 0; i < layout.size(); i++)
        if (layout[i].connector == connector) return i;
    return -1;
}

int overlapW(const QRect &a, const QRect &b){
    return std::min(a.x() + a.width(), b.x() + b.width()) - std::max(a.x(), b.x());
}

int overlapH(const QRect &a, const QRect &b){
    return std::min(a.y() + a.height(), b.y() + b.height()) - std::max(a.y(), b.y());
}

bool overlaps(const QRect &a, const QRect &b){
    return overlapW(a, b) > 0 && overlapH(a, b) > 0;
}

enum class Side { Right, Left, Bottom, Top };
enum class Align { Start, End, Center, Offset };

struct FacingEdge {
    Side side;
    Align align;
    int offset = 0;
    int oldOverlap = 0;
};

Align detectAlign(int uLo, int uLen, int vLo, int vLen){
    if (vLo == uLo) return Align::Start;
    if (vLo + vLen == uLo + uLen) return Align::End;
    if (std::abs((2 * vLo + vLen) - (2 * uLo + uLen)) <= 1) return Align::Center;
    return Align::Offset;
}

std::optional<FacingEdge> detectFacing(const QRect &u, const QRect &v){
    if (overlaps(u, v)) return std::nullopt;
    const int ow = overlapW(u, v);
    const int oh = overlapH(u, v);
    if (oh > 0 && v.x() == u.x() + u.width())
        return FacingEdge{Side::Right, detectAlign(u.y(), u.height(), v.y(), v.height()), v.y() - u.y(), oh};
    if (oh > 0 && v.x() + v.width() == u.x())
        return FacingEdge{Side::Left, detectAlign(u.y(), u.height(), v.y(), v.height()), v.y() - u.y(), oh};
    if (ow > 0 && v.y() == u.y() + u.height())
        return FacingEdge{Side::Bottom, detectAlign(u.x(), u.width(), v.x(), v.width()), v.x() - u.x(), ow};
    if (ow > 0 && v.y() + v.height() == u.y())
        return FacingEdge{Side::Top, detectAlign(u.x(), u.width(), v.x(), v.width()), v.x() - u.x(), ow};
    return std::nullopt;
}

QPoint placeFacing(const QRect &u, QSize vSize, const FacingEdge &edge){
    const bool horiz = edge.side == Side::Right || edge.side == Side::Left;
    const int uLo = horiz ? u.y() : u.x();
    const int uLen = horiz ? u.height() : u.width();
    const int vLen = horiz ? vSize.height() : vSize.width();

    int vLo = uLo;
    switch (edge.align){
    case Align::Start:
        vLo = uLo;
        break;
    case Align::End:
        vLo = uLo + uLen - vLen;
        break;
    case Align::Center:
        vLo = uLo + (uLen - vLen) / 2;
        break;
    case Align::Offset:
        vLo = uLo + edge.offset;
        if (vLo >= uLo + uLen){
            const int ov = std::max(1, std::min({edge.oldOverlap, uLen, vLen}));
            vLo = uLo + uLen - ov;
        }
        else if (vLo + vLen <= uLo){
            const int ov = std::max(1, std::min({edge.oldOverlap, uLen, vLen}));
            vLo = uLo - vLen + ov;
        }
        break;
    }

    switch (edge.side){
    case Side::Right:  return {u.x() + u.width(), vLo};
    case Side::Left:   return {u.x() - vSize.width(), vLo};
    case Side::Bottom: return {vLo, u.y() + u.height()};
    case Side::Top:    return {vLo, u.y() - vSize.height()};
    }
    return u.topLeft();
}

int manhattan(QPoint a, QPoint b){
    return std::abs(a.x() - b.x()) + std::abs(a.y() - b.y());
}

// Indices of the enabled outputs edge-connected to `start` (Biome's rule).
QList<int> group(const OutputLayout &layout, int start){
    QList<int> result = {start};
    for (int i = 0; i < result.size(); i++){
        for (int j = 0; j < layout.size(); j++){
            if (!layout[j].enabled || result.contains(j)) continue;
            if (outputs::isConnected({layout[result[i]], layout[j]})) result << j;
        }
    }
    return result;
}

}

namespace layoutedit {

OutputLayout attach(OutputLayout layout, const QString &anchor){
    int start = indexOf(layout, anchor);
    if (start < 0 || !layout[start].enabled){
        start = -1;
        for (int i = 0; i < layout.size() && start < 0; i++)
            if (layout[i].enabled) start = i;
        if (start < 0) return layout;
    }

    for (int round = 0; round < layout.size(); round++){
        const QList<int> attached = group(layout, start);
        QList<QRect> groupRects;
        for (int i : attached) groupRects << outputs::layoutRect(layout[i]);

        int bestIndex = -1, bestDistance = INT_MAX;
        QPoint bestPos;
        for (int i = 0; i < layout.size(); i++){
            if (!layout[i].enabled || attached.contains(i)) continue;
            const QRect o = outputs::layoutRect(layout[i]);
            for (const QRect &g : std::as_const(groupRects)){
                // Touch one of g's sides, keeping a positive shared edge.
                const int y = std::clamp(o.y(), g.y() - o.height() + 1, g.y() + g.height() - 1);
                const int x = std::clamp(o.x(), g.x() - o.width() + 1, g.x() + g.width() - 1);
                const QList<QPoint> candidates = {
                    {g.x() + g.width(), y}, {g.x() - o.width(), y},
                    {x, g.y() + g.height()}, {x, g.y() - o.height()},
                };
                for (const QPoint &pos : candidates){
                    const QRect moved(pos, o.size());
                    bool clash = false;
                    for (const QRect &other : std::as_const(groupRects))
                        if (moved.intersects(other)) clash = true; // positive-area overlap only
                    // Prefer spots that don't cover another output.
                    const int distance = std::abs(pos.x() - o.x()) + std::abs(pos.y() - o.y()) + (clash ? INT_MAX / 4 : 0);
                    if (distance < bestDistance){
                        bestDistance = distance;
                        bestIndex = i;
                        bestPos = pos;
                    }
                }
            }
        }
        if (bestIndex < 0) break;
        layout[bestIndex].pos = bestPos;
    }
    return outputs::normalized(layout);
}

OutputLayout resized(OutputLayout layout, const QString &connector, const QRect &before){
    const int index = indexOf(layout, connector);
    if (index < 0 || !layout[index].enabled) return layout;

    const int n = layout.size();
    QList<QRect> beforeRects(n);
    QList<QSize> afterSizes(n);
    for (int i = 0; i < n; i++){
        if (!layout[i].enabled) continue;
        afterSizes[i] = outputs::effectiveSize(layout[i]);
        beforeRects[i] = i == index ? before : QRect(layout[i].pos, afterSizes[i]);
    }
    if (afterSizes[index] == before.size()) return outputs::normalized(layout);

    QList<QRect> placed(n);
    QList<bool> isPlaced(n, false);
    placed[index] = QRect(before.topLeft(), afterSizes[index]);
    isPlaced[index] = true;

    // Ignore overlap with outputs that already overlapped `v` (e.g. mirrored pairs).
    auto clashes = [&](int v, const QRect &rect){
        for (int w = 0; w < n; w++){
            if (!isPlaced[w] || w == v) continue;
            if (overlaps(rect, placed[w]) && !overlaps(beforeRects[v], beforeRects[w]))
                return true;
        }
        return false;
    };

    QList<int> queue = {index};
    for (int q = 0; q < queue.size(); q++){
        const int u = queue[q];

        // Place pre-existing overlaps first so mirrored displays move together.
        for (int v = 0; v < n; v++){
            if (isPlaced[v] || !layout[v].enabled) continue;
            if (!overlaps(beforeRects[u], beforeRects[v])) continue;
            const QPoint pos = placed[u].topLeft() + (beforeRects[v].topLeft() - beforeRects[u].topLeft());
            placed[v] = QRect(pos, afterSizes[v]);
            isPlaced[v] = true;
            queue << v;
        }

        for (int v = 0; v < n; v++){
            if (isPlaced[v] || !layout[v].enabled) continue;
            const auto edge = detectFacing(beforeRects[u], beforeRects[v]);
            if (!edge) continue;

            const QPoint ideal = placeFacing(placed[u], afterSizes[v], *edge);
            QRect chosen(ideal, afterSizes[v]);
            bool ok = !clashes(v, chosen);

            // Try other already-placed original neighbors before sliding along `u`'s edge.
            if (!ok){
                int bestDist = INT_MAX;
                for (int p = 0; p < n; p++){
                    if (!isPlaced[p] || p == u) continue;
                    const auto alt = detectFacing(beforeRects[p], beforeRects[v]);
                    if (!alt) continue;
                    const QPoint pos = placeFacing(placed[p], afterSizes[v], *alt);
                    const QRect cand(pos, afterSizes[v]);
                    if (clashes(v, cand)) continue;
                    const int dist = manhattan(pos, ideal);
                    if (dist < bestDist){
                        bestDist = dist;
                        chosen = cand;
                        ok = true;
                    }
                }
            }

            if (!ok){
                const bool horiz = edge->side == Side::Right || edge->side == Side::Left;
                const QRect &ur = placed[u];
                const QSize vs = afterSizes[v];
                QList<int> coords;
                if (horiz){
                    coords << ur.y() << ur.y() + ur.height() - vs.height()
                           << ur.y() + (ur.height() - vs.height()) / 2;
                    for (int w = 0; w < n; w++)
                        if (isPlaced[w]) coords << placed[w].y() - vs.height() << placed[w].y() + placed[w].height();
                }
                else {
                    coords << ur.x() << ur.x() + ur.width() - vs.width()
                           << ur.x() + (ur.width() - vs.width()) / 2;
                    for (int w = 0; w < n; w++)
                        if (isPlaced[w]) coords << placed[w].x() - vs.width() << placed[w].x() + placed[w].width();
                }

                int bestDist = INT_MAX;
                for (int coord : std::as_const(coords)){
                    const QPoint pos = horiz ? QPoint(ideal.x(), coord) : QPoint(coord, ideal.y());
                    const QRect cand(pos, vs);
                    const int shared = horiz ? overlapH(cand, ur) : overlapW(cand, ur);
                    if (shared <= 0 || clashes(v, cand)) continue;
                    const int dist = manhattan(pos, ideal);
                    if (dist < bestDist){
                        bestDist = dist;
                        chosen = cand;
                        ok = true;
                    }
                }
            }

            if (ok){
                placed[v] = chosen;
                isPlaced[v] = true;
                queue << v;
            }
        }
    }

    bool anyUnplaced = false;
    for (int i = 0; i < n; i++){
        if (!layout[i].enabled) continue;
        if (isPlaced[i]) layout[i].pos = placed[i].topLeft();
        else anyUnplaced = true;
    }
    return anyUnplaced ? attach(layout, connector) : outputs::normalized(layout);
}

OutputLayout enable(OutputLayout layout, const QString &connector){
    const int index = indexOf(layout, connector);
    if (index < 0) return layout;
    int right = 0, top = INT_MAX;
    bool any = false;
    for (const OutputConfig &config : std::as_const(layout)){
        if (!config.enabled) continue;
        const QRect r = outputs::layoutRect(config);
        if (!any || r.x() + r.width() > right){
            right = r.x() + r.width();
            top = r.y();
        }
        any = true;
    }
    layout[index].enabled = true;
    layout[index].pos = any ? QPoint(right, top) : QPoint(0, 0);
    return attach(layout, connector);
}

}
