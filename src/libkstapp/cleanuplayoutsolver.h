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

#ifndef CLEANUPLAYOUTSOLVER_H
#define CLEANUPLAYOUTSOLVER_H

#include <QRectF>
#include <QSizeF>
#include <QVector>

namespace Kst {

struct CleanupLayoutResult {
  QVector<QRectF> rects;
  QVector<bool> modified;
};

/**
 * Deterministic, order-independent 1D rail-clustering and span-equalization
 * cleanup layout solver.
 *
 * Operates strictly on outer bounding rectangles in scene/view coordinates:
 * - Excludes rects >80% contained inside a strictly larger rect (insets).
 * - Respects view margins and inter-item spacing (gutters).
 * - Runs independent 1D rail clustering, outer margin pinning, anti-collapse,
 *   and span-based size equalization along X and Y.
 *
 * @param inputRects  Outer bounding rectangles of structural top-level items.
 * @param viewBounds  Scene/view bounding rectangle.
 * @param margins     Outer view margins (width = horizontal, height = vertical).
 * @param spacing     Inter-item gutters (width = horizontal, height = vertical).
 * @param tolerance   Snap tolerance as fraction of view dimension (clamped to [0.01, 0.15]).
 */
CleanupLayoutResult solveCleanupLayout(const QVector<QRectF> &inputRects,
                                       const QRectF &viewBounds,
                                       const QSizeF &margins,
                                       const QSizeF &spacing,
                                       qreal tolerance = 0.04);

}

#endif // CLEANUPLAYOUTSOLVER_H
