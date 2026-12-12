/***************************************************************************
 *                                                                         *
 *   copyright : (C) 2026 The Kst Team                                     *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "cleanuplayoutsolver.h"

#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Kst {

namespace {

constexpr qreal kMinTolerance = 0.01;
constexpr qreal kMaxTolerance = 0.15;
constexpr qreal kMinNormalizedSize = 0.05;
constexpr qreal kInsetContainmentThreshold = 0.80;
constexpr qreal kTieEps = 1e-12;
constexpr qreal kOrderEps = 1e-5;

struct EdgeEntry {
  qreal coord;
  int itemIndex;
  bool isEnd;
};

struct Cluster {
  std::vector<int> members; // indices into sorted edges
  qreal minVal = 0.0;
  qreal maxVal = 0.0;
  qreal sum = 0.0;

  qreal mean() const {
    return members.empty() ? 0.0 : sum / static_cast<qreal>(members.size());
  }
};

struct SpanEntry {
  qreal length;
  int itemIndex;
};

struct SpanCluster {
  std::vector<int> items;
  qreal minVal = 0.0;
  qreal maxVal = 0.0;
};

bool solveLinearSystem(std::vector<std::vector<double>> &A, std::vector<double> &b, std::vector<double> &x) {
  const int n = static_cast<int>(b.size());
  x.assign(n, 0.0);
  if (n == 0) {
    return true;
  }

  for (int col = 0; col < n; ++col) {
    int pivotRow = col;
    double maxAbs = std::abs(A[col][col]);
    for (int row = col + 1; row < n; ++row) {
      const double v = std::abs(A[row][col]);
      if (v > maxAbs) {
        maxAbs = v;
        pivotRow = row;
      }
    }
    if (maxAbs < 1e-15 || !std::isfinite(maxAbs)) {
      return false;
    }
    if (pivotRow != col) {
      std::swap(A[col], A[pivotRow]);
      std::swap(b[col], b[pivotRow]);
    }

    const double pivot = A[col][col];
    for (int row = col + 1; row < n; ++row) {
      const double factor = A[row][col] / pivot;
      if (factor == 0.0) {
        continue;
      }
      A[row][col] = 0.0;
      for (int k = col + 1; k < n; ++k) {
        A[row][k] -= factor * A[col][k];
      }
      b[row] -= factor * b[col];
    }
  }

  for (int row = n - 1; row >= 0; --row) {
    double sum = b[row];
    for (int k = row + 1; k < n; ++k) {
      sum -= A[row][k] * x[k];
    }
    const double val = sum / A[row][row];
    if (!std::isfinite(val)) {
      return false;
    }
    x[row] = val;
  }
  return true;
}

void assignRailsFromClusters(const std::vector<Cluster> &clusters,
                             const std::vector<EdgeEntry> &edges,
                             std::vector<int> &railStart,
                             std::vector<int> &railEnd) {
  const int R = static_cast<int>(clusters.size());
  for (int r = 0; r < R; ++r) {
    for (int edgeIdx : clusters[r].members) {
      const EdgeEntry &e = edges[edgeIdx];
      if (e.isEnd) {
        railEnd[e.itemIndex] = r;
      } else {
        railStart[e.itemIndex] = r;
      }
    }
  }
}

bool wouldCollapseAnyItem(int rLeft,
                          int rRight,
                          const std::vector<int> &railStart,
                          const std::vector<int> &railEnd) {
  const int n = static_cast<int>(railStart.size());
  for (int i = 0; i < n; ++i) {
    const int s = (railStart[i] == rRight) ? rLeft : railStart[i];
    const int e = (railEnd[i] == rRight) ? rLeft : railEnd[i];
    if (s >= e) {
      return true;
    }
  }
  return false;
}

void applyOuterPinning(std::vector<qreal> &pos,
                       std::vector<bool> &pinned,
                       qreal minBound,
                       qreal maxBound,
                       qreal marginTol) {
  const int R = static_cast<int>(pos.size());
  pinned.assign(R, false);
  if (R < 2) {
    return;
  }
  if (pos[0] <= minBound + marginTol) {
    pos[0] = minBound;
    pinned[0] = true;
  }
  if (pos[R - 1] >= maxBound - marginTol) {
    pos[R - 1] = maxBound;
    pinned[R - 1] = true;
  }
}

void solveAxis(const std::vector<qreal> &starts,
               const std::vector<qreal> &ends,
               qreal gutter,
               qreal tolerance,
               std::vector<qreal> &outStarts,
               std::vector<qreal> &outEnds) {
  const int n = static_cast<int>(starts.size());
  outStarts = starts;
  outEnds = ends;
  if (n == 0) {
    return;
  }

  const qreal edgeTol = tolerance;
  const qreal marginTol = 1.25 * tolerance;
  const qreal sizeTol = 2.5 * tolerance;
  const qreal minSpan = kMinNormalizedSize + gutter;
  const qreal halfGutter = 0.5 * gutter;
  const qreal minBound = -halfGutter;
  const qreal maxBound = 1.0 + halfGutter;

  // Stage 1: Edge extraction into virtual rail space.
  std::vector<EdgeEntry> edges;
  edges.reserve(static_cast<size_t>(2 * n));
  for (int i = 0; i < n; ++i) {
    edges.push_back({starts[i] - halfGutter, i, false});
    edges.push_back({ends[i] + halfGutter, i, true});
  }

  std::sort(edges.begin(), edges.end(), [](const EdgeEntry &a, const EdgeEntry &b) {
    if (std::abs(a.coord - b.coord) > kTieEps) {
      return a.coord < b.coord;
    }
    if (a.isEnd != b.isEnd) {
      return !a.isEnd;
    }
    return a.itemIndex < b.itemIndex;
  });

  // Stage 2: Order-independent 1D complete-linkage clustering with diameter cap edgeTol.
  std::vector<Cluster> clusters;
  clusters.reserve(edges.size());
  for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
    Cluster c;
    c.members.push_back(i);
    c.minVal = edges[i].coord;
    c.maxVal = edges[i].coord;
    c.sum = edges[i].coord;
    clusters.push_back(std::move(c));
  }

  while (clusters.size() > 1) {
    int bestIdx = -1;
    qreal bestDiam = std::numeric_limits<qreal>::max();
    qreal bestGap = std::numeric_limits<qreal>::max();

    for (int k = 0; k + 1 < static_cast<int>(clusters.size()); ++k) {
      const qreal diam = clusters[k + 1].maxVal - clusters[k].minVal;
      if (diam <= edgeTol + kTieEps) {
        const qreal gap = clusters[k + 1].minVal - clusters[k].maxVal;
        if (diam < bestDiam - kTieEps ||
            (std::abs(diam - bestDiam) <= kTieEps && gap < bestGap - kTieEps)) {
          bestDiam = diam;
          bestGap = gap;
          bestIdx = k;
        }
      }
    }

    if (bestIdx < 0) {
      break;
    }

    Cluster &left = clusters[bestIdx];
    const Cluster &right = clusters[bestIdx + 1];
    left.members.insert(left.members.end(), right.members.begin(), right.members.end());
    left.maxVal = right.maxVal;
    left.sum += right.sum;
    clusters.erase(clusters.begin() + bestIdx + 1);
  }

  // Anti-collapse check: ensure no item has Start and End in the same cluster.
  std::vector<int> railStart(n, 0);
  std::vector<int> railEnd(n, 0);
  for (;;) {
    assignRailsFromClusters(clusters, edges, railStart, railEnd);

    int collapsedCluster = -1;
    for (int i = 0; i < n; ++i) {
      if (railStart[i] == railEnd[i]) {
        collapsedCluster = railStart[i];
        break;
      }
    }
    if (collapsedCluster < 0) {
      break;
    }

    Cluster &c = clusters[collapsedCluster];
    if (c.members.size() < 2) {
      break;
    }

    // Split at the largest internal gap between consecutive sorted member coordinates.
    int splitAfter = 0;
    qreal largestGap = -1.0;
    for (int m = 0; m + 1 < static_cast<int>(c.members.size()); ++m) {
      const qreal gap = edges[c.members[m + 1]].coord - edges[c.members[m]].coord;
      if (gap > largestGap + kTieEps) {
        largestGap = gap;
        splitAfter = m;
      }
    }

    Cluster left;
    Cluster right;
    for (int m = 0; m < static_cast<int>(c.members.size()); ++m) {
      const int idx = c.members[m];
      const qreal coord = edges[idx].coord;
      Cluster &target = (m <= splitAfter) ? left : right;
      if (target.members.empty()) {
        target.minVal = coord;
      }
      target.maxVal = coord;
      target.sum += coord;
      target.members.push_back(idx);
    }

    clusters[collapsedCluster] = std::move(left);
    clusters.insert(clusters.begin() + collapsedCluster + 1, std::move(right));
  }

  // Post-mean idempotency consolidation: if two adjacent rail means ended up within
  // edgeTol of each other and merging them does not collapse any item, merge them so
  // a second pass sees identical rails.
  for (;;) {
    assignRailsFromClusters(clusters, edges, railStart, railEnd);
    int bestIdx = -1;
    qreal bestDist = std::numeric_limits<qreal>::max();
    for (int k = 0; k + 1 < static_cast<int>(clusters.size()); ++k) {
      const qreal dist = clusters[k + 1].mean() - clusters[k].mean();
      if (dist <= edgeTol + kTieEps && !wouldCollapseAnyItem(k, k + 1, railStart, railEnd)) {
        if (dist < bestDist - kTieEps) {
          bestDist = dist;
          bestIdx = k;
        }
      }
    }
    if (bestIdx < 0) {
      break;
    }
    Cluster &left = clusters[bestIdx];
    const Cluster &right = clusters[bestIdx + 1];
    left.members.insert(left.members.end(), right.members.begin(), right.members.end());
    left.maxVal = right.maxVal;
    left.sum += right.sum;
    clusters.erase(clusters.begin() + bestIdx + 1);
  }

  assignRailsFromClusters(clusters, edges, railStart, railEnd);

  const int R = static_cast<int>(clusters.size());
  std::vector<qreal> initialPos(R, 0.0);
  for (int r = 0; r < R; ++r) {
    initialPos[r] = clusters[r].mean();
  }

  std::vector<qreal> pos = initialPos;
  std::vector<bool> pinned;
  applyOuterPinning(pos, pinned, minBound, maxBound, marginTol);
  initialPos = pos;

  // Stage 3: Span-based size equalization.
  std::vector<SpanEntry> spans;
  spans.reserve(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    const qreal len = pos[railEnd[i]] - pos[railStart[i]];
    spans.push_back({len, i});
  }

  std::sort(spans.begin(), spans.end(), [](const SpanEntry &a, const SpanEntry &b) {
    if (std::abs(a.length - b.length) > kTieEps) {
      return a.length < b.length;
    }
    return a.itemIndex < b.itemIndex;
  });

  std::vector<SpanCluster> spanClusters;
  spanClusters.reserve(spans.size());
  for (const SpanEntry &se : spans) {
    SpanCluster sc;
    sc.items.push_back(se.itemIndex);
    sc.minVal = se.length;
    sc.maxVal = se.length;
    spanClusters.push_back(std::move(sc));
  }

  while (spanClusters.size() > 1) {
    int bestIdx = -1;
    qreal bestRelDiff = std::numeric_limits<qreal>::max();

    for (int k = 0; k + 1 < static_cast<int>(spanClusters.size()); ++k) {
      const qreal maxL = spanClusters[k + 1].maxVal;
      const qreal minL = spanClusters[k].minVal;
      if (maxL <= 0.0) {
        continue;
      }
      const qreal relDiff = (maxL - minL) / maxL;
      if (relDiff <= sizeTol + kTieEps && relDiff < bestRelDiff - kTieEps) {
        bestRelDiff = relDiff;
        bestIdx = k;
      }
    }

    if (bestIdx < 0) {
      break;
    }

    SpanCluster &left = spanClusters[bestIdx];
    const SpanCluster &right = spanClusters[bestIdx + 1];
    left.items.insert(left.items.end(), right.items.begin(), right.items.end());
    left.maxVal = right.maxVal;
    spanClusters.erase(spanClusters.begin() + bestIdx + 1);
  }

  std::vector<int> itemGroup(n, -1);
  std::vector<double> groupTarget;
  for (const SpanCluster &sc : spanClusters) {
    if (sc.items.size() >= 2) {
      double sumLen = 0.0;
      for (int itemIdx : sc.items) {
        itemGroup[itemIdx] = static_cast<int>(groupTarget.size());
        sumLen += pos[railEnd[itemIdx]] - pos[railStart[itemIdx]];
      }
      groupTarget.push_back(sumLen / static_cast<double>(sc.items.size()));
    }
  }
  const int numEqGroups = static_cast<int>(groupTarget.size());

  // Solve small SPD normal equations over unpinned rails with fixed group targets T_g.
  std::vector<int> railToVar(R, -1);
  std::vector<int> unpinnedRails;
  for (int r = 0; r < R; ++r) {
    if (!pinned[r]) {
      railToVar[r] = static_cast<int>(unpinnedRails.size());
      unpinnedRails.push_back(r);
    }
  }

  const int U = static_cast<int>(unpinnedRails.size());
  const int M = U + numEqGroups;

  if (U > 0 && numEqGroups > 0) {
    constexpr double wEq = 100.0;
    constexpr double wTarget = 0.01;
    constexpr double wStay = 1e-4;

    std::vector<std::vector<double>> H(M, std::vector<double>(M, 0.0));
    std::vector<double> rhs(M, 0.0);

    // Anchor term keeping unpinned/floating rails near their initial positions.
    for (int u = 0; u < U; ++u) {
      H[u][u] += wStay;
      rhs[u] += wStay * initialPos[unpinnedRails[u]];
    }

    // Anchor each group target T_g to its initial mean length so unpinned groups never collapse.
    for (int g = 0; g < numEqGroups; ++g) {
      H[U + g][U + g] += wTarget;
      rhs[U + g] += wTarget * groupTarget[g];
    }

    // Equalization terms: (pos[e_i] - pos[s_i] - T_g)^2.
    for (int i = 0; i < n; ++i) {
      const int g = itemGroup[i];
      if (g < 0) {
        continue;
      }
      const int rs = railStart[i];
      const int re = railEnd[i];

      int idxs[3];
      double coefs[3];
      int count = 0;
      double constTerm = 0.0;

      if (pinned[re]) {
        constTerm += pos[re];
      } else {
        idxs[count] = railToVar[re];
        coefs[count] = 1.0;
        ++count;
      }
      if (pinned[rs]) {
        constTerm -= pos[rs];
      } else {
        idxs[count] = railToVar[rs];
        coefs[count] = -1.0;
        ++count;
      }
      idxs[count] = U + g;
      coefs[count] = -1.0;
      ++count;

      for (int a = 0; a < count; ++a) {
        rhs[idxs[a]] += wEq * (-constTerm) * coefs[a];
        for (int b = 0; b < count; ++b) {
          H[idxs[a]][idxs[b]] += wEq * coefs[a] * coefs[b];
        }
      }
    }

    std::vector<double> sol;
    if (solveLinearSystem(H, rhs, sol)) {
      for (int u = 0; u < U; ++u) {
        pos[unpinnedRails[u]] = sol[u];
      }
    }
  }

  // Enforce hard constraints: pinned rails fixed, strict ordering pos[r] < pos[r+1],
  // and minimum item span pos[e_i] - pos[s_i] >= minSpan.
  for (int iter = 0; iter < 50; ++iter) {
    bool violated = false;

    for (int i = 0; i < n; ++i) {
      const int rs = railStart[i];
      const int re = railEnd[i];
      const qreal span = pos[re] - pos[rs];
      if (span < minSpan - 1e-9) {
        violated = true;
        const qreal deficit = minSpan - span;
        if (!pinned[rs] && !pinned[re]) {
          pos[rs] -= 0.5 * deficit;
          pos[re] += 0.5 * deficit;
        } else if (!pinned[rs]) {
          pos[rs] = pos[re] - minSpan;
        } else if (!pinned[re]) {
          pos[re] = pos[rs] + minSpan;
        }
      }
    }

    for (int r = 0; r + 1 < R; ++r) {
      const qreal gap = pos[r + 1] - pos[r];
      if (gap < kOrderEps) {
        violated = true;
        const qreal deficit = kOrderEps - gap;
        if (!pinned[r] && !pinned[r + 1]) {
          pos[r] -= 0.5 * deficit;
          pos[r + 1] += 0.5 * deficit;
        } else if (!pinned[r]) {
          pos[r] = pos[r + 1] - kOrderEps;
        } else if (!pinned[r + 1]) {
          pos[r + 1] = pos[r] + kOrderEps;
        }
      }
    }

    // Keep unpinned rails within outer bounds if outer rails are pinned.
    if (R >= 2) {
      if (pinned[0]) {
        pos[0] = minBound;
      }
      if (pinned[R - 1]) {
        pos[R - 1] = maxBound;
      }
    }

    if (!violated) {
      break;
    }
  }

  // Stage 4: Reconstruct normalized coordinates.
  for (int i = 0; i < n; ++i) {
    outStarts[i] = pos[railStart[i]] + halfGutter;
    outEnds[i] = pos[railEnd[i]] - halfGutter;
  }
}

} // namespace

CleanupLayoutResult solveCleanupLayout(const QVector<QRectF> &inputRects,
                                       const QRectF &viewBounds,
                                       const QSizeF &margins,
                                       const QSizeF &spacing,
                                       qreal tolerance) {
  const int count = inputRects.size();
  CleanupLayoutResult result;
  result.rects = inputRects;
  result.modified.fill(false, count);

  if (count == 0) {
    return result;
  }

  const qreal usableLeft = viewBounds.left() + margins.width();
  const qreal usableTop = viewBounds.top() + margins.height();
  const qreal usableWidth = viewBounds.width() - 2.0 * margins.width();
  const qreal usableHeight = viewBounds.height() - 2.0 * margins.height();

  if (usableWidth <= 0.0 || usableHeight <= 0.0) {
    return result;
  }

  const qreal clampedTol = qBound(kMinTolerance, tolerance, kMaxTolerance);

  // Pre-filter: exclude degenerate rects and >80% contained inset rects.
  QVector<qreal> areas(count, 0.0);
  for (int i = 0; i < count; ++i) {
    const QRectF r = inputRects[i].normalized();
    if (r.width() > 0.0 && r.height() > 0.0) {
      areas[i] = r.width() * r.height();
    }
  }

  QVector<int> activeIndices;
  activeIndices.reserve(count);
  for (int i = 0; i < count; ++i) {
    if (areas[i] <= 0.0) {
      continue;
    }
    const QRectF ri = inputRects[i].normalized();
    bool isInset = false;
    for (int j = 0; j < count; ++j) {
      if (i == j || areas[j] <= areas[i]) {
        continue;
      }
      const QRectF rj = inputRects[j].normalized();
      const QRectF inter = ri.intersected(rj);
      if (inter.width() > 0.0 && inter.height() > 0.0) {
        const qreal ratio = (inter.width() * inter.height()) / areas[i];
        if (ratio > kInsetContainmentThreshold) {
          isInset = true;
          break;
        }
      }
    }
    if (!isInset) {
      activeIndices.append(i);
    }
  }

  const int nActive = activeIndices.size();
  if (nActive == 0) {
    return result;
  }

  const qreal gutterX = qMax<qreal>(0.0, spacing.width() / usableWidth);
  const qreal gutterY = qMax<qreal>(0.0, spacing.height() / usableHeight);

  std::vector<qreal> xStarts(nActive);
  std::vector<qreal> xEnds(nActive);
  std::vector<qreal> yStarts(nActive);
  std::vector<qreal> yEnds(nActive);

  for (int k = 0; k < nActive; ++k) {
    const QRectF r = inputRects[activeIndices[k]].normalized();
    xStarts[k] = (r.left() - usableLeft) / usableWidth;
    xEnds[k] = (r.right() - usableLeft) / usableWidth;
    yStarts[k] = (r.top() - usableTop) / usableHeight;
    yEnds[k] = (r.bottom() - usableTop) / usableHeight;
  }

  std::vector<qreal> outXStarts, outXEnds;
  std::vector<qreal> outYStarts, outYEnds;

  solveAxis(xStarts, xEnds, gutterX, clampedTol, outXStarts, outXEnds);
  solveAxis(yStarts, yEnds, gutterY, clampedTol, outYStarts, outYEnds);

  for (int k = 0; k < nActive; ++k) {
    const int origIdx = activeIndices[k];
    const qreal left = usableLeft + outXStarts[k] * usableWidth;
    const qreal right = usableLeft + outXEnds[k] * usableWidth;
    const qreal top = usableTop + outYStarts[k] * usableHeight;
    const qreal bottom = usableTop + outYEnds[k] * usableHeight;
    result.rects[origIdx] = QRectF(QPointF(left, top), QPointF(right, bottom));
    result.modified[origIdx] = true;
  }

  return result;
}

} // namespace Kst
