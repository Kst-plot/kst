# Specification: Replace Kst Auto-Cleanup Layout

## 1. Objective

Replace Kst's existing automatic cleanup layout algorithm with a deterministic, geometry-based **1D Rail-Clustering and Span-Equalization** algorithm. The goal is to tidy manually arranged layouts—including irregular mosaics, spanning items, and sub-columns—into crisp, aligned layouts without forcing a rigid grid or crushing items.

## 2. Scope & Item Classification

Operate **only on top-level `ViewItem`s** (direct children of the `View`). Kst's existing parent-child hierarchy already handles items nested inside plots or `SharedAxisBox`es.

* **Structural items (layout drivers):** `PlotItem`, `SharedAxisBoxItem`, and container `BoxItem`s. These participate in rail creation, snapping, and resizing.
* **Untouched items:** Loose `LabelItem`s, `LineItem`s, `ArrowItem`s, and other non-structural annotations placed directly on the view must be left completely unmodified.
* **Bounding boxes only:** Operate strictly on outer view-item bounding rectangles (`QRectF`). Kst's existing plot-region alignment handles inner plot axes once outer bounding boxes align.

## 3. Configuration & Settings

Respect Kst's existing layout margin and spacing settings (view outer margins and inter-item horizontal/vertical gutters).

Add one new user-configurable Kst setting alongside the existing layout margin/spacing settings:

* **Setting:** `Layout Snap Tolerance` (percentage of view dimension)
* **Default:** `4.0%` (`0.04`)
* **Range:** `1.0%` to `15.0%`

**Derived internal thresholds** (expressed as fractions of view width/height):

* `edge_tol = tolerance` (default `0.04`): Max distance to merge two item edges onto a shared rail.
* `margin_tol = 1.25 * tolerance` (default `0.05`): Max distance to snap an outer edge to the view's inner margin boundary.
* `size_tol = 2.5 * tolerance` (default `0.10`): Max relative difference (`|w1 - w2| / max(w1, w2)`) to equalize two item widths or heights.
* `min_size = 0.05`: Minimum allowed normalized width or height (5% of view dimension) to prevent collapsing items.

## 4. Core Algorithm (Run Independently for X and Y)

Convert all structural item bounding rects into normalized coordinates `[0.0, 1.0]` relative to the view's usable area (inside outer view margins). Let `gutter` be Kst's configured horizontal/vertical spacing normalized by view width/height.

Run the following 4-stage pipeline once for the **X-axis** (left/right edges, widths) and once for the **Y-axis** (top/bottom edges, heights):

### Stage 1: Edge Extraction & Margin Pinning

For each structural item `i`, extract two directed edges:

* `Start` edge (Left / Top) at coordinate `s_i`
* `End` edge (Right / Bottom) at coordinate `e_i`

Adjust edge coordinates into a **virtual rail space** so that abutting opposite edges align at the same coordinate:

* For `Start` edges: `rail_pos = s_i - gutter / 2`
* For `End` edges: `rail_pos = e_i + gutter / 2`
* *(Note: View outer boundaries sit at `0.0 - gutter / 2` and `1.0 + gutter / 2` in virtual rail space.)*

### Stage 2: 1D Rail Clustering (Order-Independent)

Cluster all virtual edge coordinates into discrete rails:

1. Sort all virtual edge coordinates ascending.
2. Group coordinates using **complete-linkage** (or single-linkage with diameter cap `edge_tol`) so that the clustering result does not depend on item Z-order or list order.
3. Compute each rail's initial position as the **mean** of its member coordinates.
4. **Outer margin pinning:** If a rail is within `margin_tol` of the left/top view boundary, pin it to `0.0 - gutter / 2`. If within `margin_tol` of the right/bottom boundary, pin it to `1.0 + gutter / 2`.
5. **Anti-collapse check:** Verify that no item has both its `Start` and `End` edges assigned to the same rail (or to rails closer than `min_size + gutter`). If a merge would collapse an item, split that cluster at the largest internal gap.

### Stage 3: Span-Based Size Equalization

Each structural item `i` now maps to a rail span `(rail_start[i], rail_end[i])` with span length `L_i = pos[rail_end[i]] - pos[rail_start[i]]`.

1. Group all spans whose lengths are within `size_tol` of each other (again using order-independent sorted clustering).
2. For each group `g` with 2 or more spans, compute a target span length `T_g` (mean of the group's lengths).
3. Solve for the final unpinned rail coordinates `pos[r]` by minimizing a small 1D weighted least-squares objective (or running 20–50 iterations of damped relaxation):
* **Equalization term (high weight, e.g., `10.0`):** `(pos[rail_end[i]] - pos[rail_start[i]] - T_g)^2` for each item in an equalized group.
* **Minimal movement term (low weight, e.g., `1.0`):** `(pos[r] - initial_pos[r])^2` for each unpinned rail.
* **Hard constraints:** Pinned outer margin rails remain fixed; rail ordering `pos[r] < pos[r+1]` and `pos[rail_end[i]] - pos[rail_start[i]] >= min_size + gutter` are preserved.



### Stage 4: Reconstruct Bounding Boxes

Convert each item's final rail positions back to normalized view coordinates:

* `new_start = pos[rail_start[i]] + gutter / 2`
* `new_end = pos[rail_end[i]] - gutter / 2`

Convert normalized coordinates back to view pixel/scene coordinates and apply the new geometries via Kst's existing undo/redo command stack so the entire cleanup is a single undoable action.

## 5. Required Invariants

* **Idempotency:** Running cleanup twice in a row must produce identical coordinates (within floating-point epsilon).
* **Order independence:** Shuffling the input list of `ViewItem`s must produce identical output.
* **Mosaic preservation:** Non-aligned splits (e.g., 3 rows on the left vs. 4 rows on the right, or a sub-column splitting one column in half) must remain distinct when separated by more than `edge_tol`.
* **No accidental overlap:** Adjacent items whose edges were slightly overlapping (within `edge_tol`) are cleanly separated by `gutter`.

## 6. Implementation & Verification Plan for Copilot

1. **Locate existing cleanup code:** Find the current auto-cleanup layout implementation and settings dialog for layout margins/spacing in the Kst codebase.
2. **Add the setting:** Add `Layout Snap Tolerance` to Kst's application settings and the layout settings UI (default `4.0%`).
3. **Implement pure geometry solver:** Write the 1D rail-clustering and equalization solver as a standalone, Qt-lightweight class/function (taking `QVector<QRectF>`, view bounds, margins, gutters, and tolerance) so it can be unit-tested without spinning up a full GUI.
4. **Wire into Kst:** Filter top-level structural items (excluding loose labels and >80% contained insets), call the solver, and apply the resulting `QRectF`s in a single undoable command.
5. **Add unit tests covering:**
* **Messy 3-column mosaic:** Uneven widths (~31% / 49% / 17%), 2 rows in cols 1–2, 1 full-height plot in col 3, slightly sunken top edge (~3.5% from margin), slight vertical overlap in col 1 → verifies margin snapping, overlap resolution, and preservation of distinct column widths.
* **Nested mosaic with sub-columns:** 4 columns where cols 1 & 3 span full lower height, col 2 splits into a top plot + 2 half-width bottom plots, col 4 splits into 2 rows → verifies vertical spanning, cross-column horizontal alignment, and sub-column width equalization.
* **Idempotency & permutation:** Running twice produces identical rects; reversing/shuffling input order produces identical rects.
* **Exclusions:** Loose labels and >80% contained inset plots remain completely unchanged.
