# Plan: How kst Shows Its Own Errors, Warnings and Notices

Status: **design for review, 2026-12-14.** Nothing implemented yet. The
decisions to make are collected in "Decisions for you" at the end; the
design states what I recommend for each.

Follow-up recorded in `ipc_plan.md` (phase 3, decided 2026-12-14). Phase 3's
`session.notify` (`ipc_protocol.md` §10.5) puts *client* messages in a
coloured part of the status bar; this project decides how kst's *own*
messages get there, and shares that part of the status bar with it.

## 1. How messages flow today

```
Debug::self()->log(msg, level)          any thread; mutex; appends to the log
  └─ postEvent(LogEvent) ─► DebugDialog::event()      GUI thread, next loop pass
        ├─ LogWidget::logAdded()                        the Debug Dialog's Log tab
        └─ level == Error only:
             ├─ notifyOfError() ─► DebugNotifier::reanimate()   log icon blinks
             └─ errorLogged()   ─► MainWindow::setStatusMessage("Error: …", 10 s)
```

- `MainWindow::setStatusMessage` is `QStatusBar::showMessage`: the status
  bar's single *temporary message*.
- Headless (non-interactive) kst also prints warnings and errors to stderr.
- `showMessageBox()` (`interactive.cpp`) logs instead of showing a box when
  non-interactive.

## 2. Where they get lost

Found by reading the code and confirmed with a throwaway probe (an
`Equation` with a bad expression in a running `MainWindow`, offscreen; the
probe is not committed). Probe output is in §2.6.

### 2.1 Mouse moves wipe the message (the main cause)

Every hover event over a plot calls `setStatusMessage(position, 0)`
(`plotrenderitem.cpp`: `hoverEnterEvent`; `hoverMoveEvent` through
`processHoverMoveEvent` / `highlightNearestDataPoint`; `hoverLeaveEvent`
sets it to empty). They share the one temporary-message slot, so an error lasts only
until the mouse next moves over a plot. After the user clicks OK in an
equation dialog the pointer usually lands on a plot at once, so the error is
gone before it can be read. `updateViewItems()` also re-shows whatever was
set last (`updateStatusMessage`), which is the mouse position by then.

### 2.2 Warnings never reach the status bar

Only `Debug::Error` is forwarded. A parse error in an equation is logged as
`Warning` ("Equation [1+*] failed to parse. Errors follow." plus one
"Parse Error:" line each), so a mistyped equation leaves no trace at all
outside the Debug Dialog. An unknown function, `foo(x)`, is worse: it logs
**nothing** and the equation reports itself valid (probe, §2.6).

### 2.3 The log icon is invisible, and dies after one click

`DebugNotifier` loads its two pixmaps from `"kst/pics/kst_error_1.png"`
(a relative *file* path, marked FIXME). The images are in the resource file
as `:/kst_error_1.png`, so both pixmaps are null and the icon is an empty
label: nothing blinks. It is also created at start-up rather than when an
error arrives, and `close()` (on a click, or when the log is cleared)
`deleteLater()`s it: from then on there is no notifier at all for the rest
of the session.

### 2.4 Repeating errors flood the log

Messages are logged every time the code runs, not when a state changes.
`BasicPlugin::internalUpdate` logs "There is an error in the %1 algorithm"
on **every update** while a plugin's inputs are bad (with streaming data,
several times a second); its actual reason (`errorMessage()`) is not in the
message. An equation logs its error each time `setEquation` runs (creation,
edit, load). Nothing records that an object is *currently* broken, so the UI
cannot show it while it lasts.

### 2.5 Minor

- `Equation::setEquation`: when objects are missing, `_pe` is kept (the code
  deletes `ParsedEquation`, which is already null), so `isValid()` returns
  **true** for `[NoSuchVector]+1` (probe, §2.6). It also logs a third,
  internal-sounding warning ("failed to find its vectors when reparsing").
  Separate bug; listed as a follow-up, as is `foo(x)` passing silently.
- Messages say "Error creating box object from Kst file." with no file, line
  or object name, so a burst of them is not actionable.
- The level is the only structure a message has: no source object, no
  category, so the UI cannot group or de-duplicate except by text.

### 2.6 Probe output

Offscreen `MainWindow`, each equation created as the Equation dialog does,
100 ms of event processing, then one `setStatusMessage("(1.5, 2.5)")` as a
plot hover does:

```
DebugNotifier visible true pixmap null true size QSize(7, 25)   <- empty label
[NoSuchVector]+1   isValid true
   status bar: Error: Equation [[NoSuchVector]+1] references non-existent objects.
   log Error   : Equation has unknown object [NoSuchVector].
   log Error   : Equation [[NoSuchVector]+1] references non-existent objects.
   log Warning : Equation [[NoSuchVector]+1] failed to find its vectors when reparsing.
 after one mouse move
   status bar: (1.5, 2.5)                                        <- error gone
1+*                isValid false
   status bar: (1.5, 2.5)                                        <- never shown
   log Warning : Equation [1+*] failed to parse.  Errors follow.
   log Warning : Parse Error: syntax error
   log Warning : Parse Error: Two operands are required.
foo(x)             isValid true
   status bar: (1.5, 2.5)
   (nothing logged)
```

So the error *is* logged, on the GUI thread, at Error level, and does reach
the status bar; it is the first mouse move over a plot that removes it.

## 3. Survey of the messages

About 16 `Error` and 75 `Warning` call sites in `src` (excluding the
Debug Dialog and event-monitor plumbing). By kind:

| kind | examples (file) | level now | when |
|---|---|---|---|
| **A. A data object is broken** (persists until fixed) | equation unknown object (`enodes.cpp`, `equation.cpp`); equation parse errors (`equation.cpp`); "error in the %1 algorithm" (`basicplugin.cpp`); PSD/spectrogram out of memory (`psd.cpp`, `csd.cpp`) | E, W | on create/edit/load; plugin: **every update** |
| **B. A data file/source problem** | "Data file for vector/scalar/string/matrix %1 was not opened" ×6 (`datavector.cpp`, `dataprimitive.cpp`, …); ASCII read errors (`asciisource.cpp`); SSDB connection/registration (`ssdbsource.cpp`); "Source opening: …" (`dialogsourceloader.cpp`, `datawizard.cpp`); data source skipped (`datasourcepluginfactory.cpp`) | E, W | on load; ASCII/SSDB can repeat on every update |
| **C. Session-file load** (bursts) | "Error creating <X> from Kst file." ×~30 factories (`*factory.cpp`, view items); "… Could not find xVector/yVector/Vector/matrix"; short names repaired (`document.cpp`, `objectstore.cpp`); "Updated references in …" | W | all at once while a session loads; one bad source can cause dozens |
| **D. Result of something the user just did** | "Matrix not created: its data file is still being validated." (`matrixdialog.cpp`); clipboard "copied" messages (`plotitem.cpp`, already plain status text); `showMessageBox` fallbacks when non-interactive (`interactive.cpp`) | W, E | one-off, right after a click |
| **E. Environment** | "Scripting is off: …" (`ipcserver.cpp`); IPC plugins left out (`ipcplugins.cpp`); "Non-interactive: … not shown" (`interactive.cpp`, `mainwindow.cpp`) | W | once at start-up or headless only |
| **F. Internal / for developers** | "Input/Output … for data object %1 is invalid" ×20 (`dataobject.cpp`, `relation.cpp`); writeLock "not provider … email kst@kde.org" (`dataobject.cpp`); "could not set focus" (`plotrenderitem.cpp`); "edge counting error" (`formatgridhelper.cpp`); "wrong length" (`psdcalculator.cpp`); "Something is wrong with Kst" (`datasourcepluginmanager.cpp`); "failed to find its vectors when reparsing/saving" (`equation.cpp`); "AsciiFileData: %1 MB used / failed to allocate" (`asciifiledata.cpp`) | W, E | rare; mean a kst bug, not a user mistake |

Notices (about 6) are start-up chatter: plugin search paths, plugins loaded,
available memory, "Kst found N curves". None of them need the status bar.

User-actionable: A, B, C, D (and E's "Scripting is off"). Internal: F.
Bursts: C always; B when a session names a missing file (one per vector);
A for plugins and B for ASCII/SSDB repeat at the update rate.

## 4. Proposed design

### 4.1 One message area, shared with `session.notify`

A **message area** (`StatusNotice`, a `QLabel` in the status bar, added with
`addWidget` so it sits left of the progress bar, memory widget and log icon)
shows one message at a time with a background by level:

| level | look |
|---|---|
| info | plain |
| warning | orange background |
| error | red background |

It is **not** the status bar's temporary message, so the mouse-position
readout no longer competes with it: the position keeps using
`showMessage` and stays visible to the left; the message area is its own
widget. (Fixes 2.1.)

One API, used by kst's own messages and by phase 3's `session.notify`:

```cpp
void MainWindow::notify(const QString &message, Debug::LogLevel level,
                        int timeoutMs = 10000);
```

Clicking the message area opens the Debug Dialog on its Log tab.
Hovering shows the full text (the label elides long messages).

**Coordination with phase 3:** phase 3 is not merged and has not written
its notification widget yet (only the spec, §10.5). Recommendation: this
project lands first and provides `MainWindow::notify`; phase 3's
`session.notify` then becomes a one-line call. If phase 3 lands first, this
project takes its widget over instead. Either way there is one widget. I
will leave a note for the phase 3 session once you have decided.

### 4.2 Which levels reach it

| level | status bar | log | log icon |
|---|---|---|---|
| Error | yes, red | yes | lit, red |
| Warning | yes, orange | yes | lit, orange |
| Notice | no | yes | no |
| Trace | no | yes | no |

…but category F (internal) messages are demoted to **Trace** (still in the
log, with the Debug Dialog's Trace filter, not in the status bar). They mean
a kst bug, and a user can do nothing about an orange "Output vector for data
object X is invalid."

### 4.3 How long a message stays

- **Warning:** 10 s.
- **Error:** 20 s, or until clicked.
- A newer message replaces an older one of the **same or higher** level;
  a warning never replaces an error that is still showing (it is counted
  instead, see 4.4).
- When a message times out the area goes empty (it does not fall back to
  an older message: the log has them all).
- `session.notify` keeps its own `timeout_ms` (default 10 s, 0 = until
  replaced).

### 4.4 Bursts

Two mechanisms:

1. **Coalescing (always on).** Messages that arrive within 1 s of the one
   on show do not replace it; they are counted. The area shows the worst
   one so far plus the count, e.g.
   *"Data file for vector X was not opened. (and 23 more — click for the
   log)"*. The colour is the worst level in the burst. The timeout restarts
   from the last message of the burst. Identical messages are counted
   ("×12") rather than listed.
2. **Session load summary.** While `Document::open` runs, messages go to
   the log only; at the end one summary is shown:
   *"Session loaded with 2 errors and 31 warnings — click for the log."*
   (orange or red by the worst). Nothing is shown when there were none.
   The same bracket can be used by the command-line start and by the data
   wizard creating many objects.

### 4.5 Objects that are broken: a persistent problem state

For category A (and B where it is tied to an object), a message that
flashes once is the wrong tool: the problem lasts until the user fixes it.

- `Kst::Object` gets a **problem** string: `setProblem(QString)`,
  `clearProblem()`, `problem()`. Empty = fine.
- The code that detects the problem sets it, and clears it when the object
  works again: `Equation::setEquation` (parse error, unknown object, unknown
  function), `BasicPlugin::internalUpdate` (with `errorMessage()` in the
  text), PSD/CSD allocation, `DataVector`/`DataScalar`/… with no data file.
- `setProblem` **logs only on a change** (new or different text), and
  clearing logs a Notice ("Equation E1 works again"). This ends the
  every-update flood (2.4).
- The status bar shows a **persistent problem indicator** (separate from
  the timed message area, to its right): a red label
  *"⚠ 2 objects have problems"*, present while any object in the store has
  a problem, gone when none do. Hover: the list (name: problem). Click: opens
  the Data Manager.
- The **Data Manager** shows an error icon on each object with a problem,
  and the problem text as its tooltip.
- When a problem first appears it is also sent to the message area (red,
  as in 4.3), so it is noticed at once; the indicator is what keeps it
  visible.
- The indicator is refreshed after each update cycle
  (`MainWindow::updateViewItems` already runs then) and after a dialog
  applies changes: a scan of the store for non-empty `problem()`. A few
  hundred objects; negligible.
- In scripts (later, IPC): `problem` can be a read-only property of every
  object, so a client can see that its equation is broken. Not part of this
  project; noted for phase 3+.

### 4.6 The log icon (DebugNotifier)

- Fix the pixmap paths (`:/kst_error_1.png`).
- Hidden while there is nothing unread. Appears when a warning or error is
  logged, tinted by the worst unread level; blinks a few times on an error
  (as now), not on a warning.
- Tooltip: *"3 errors and 12 warnings since you last opened the log."*
- Click: opens the Debug Dialog on the Log tab and marks everything read
  (icon hides). It is hidden, not deleted, so it comes back next time.
- Clearing the log also hides it.

### 4.7 The Debug Dialog

Stays the full record; small changes only:

- Opening it from the message area, the problem indicator or the log icon
  selects the Log tab and scrolls to the newest entry.
- Its filter already shows Error, Warning and Notice with Trace off by
  default; keep that, so demoted internal messages (4.2) stay out of sight
  but available.
- No "Problems" tab: the Data Manager is where objects are fixed. (Option:
  add one if you prefer; see decisions.)

### 4.8 Headless

Unchanged: warnings and errors go to stderr. `setProblem` logs on change
only, so a headless run with a broken plugin prints its error once, not on
every update.

### 4.9 Out of scope

- Rewriting the ~30 "Error creating X from Kst file." messages to name the
  object and the element (worth doing; separate).
- The `Equation::isValid()` bug in 2.5.
- IPC exposure of `problem`.

## 5. Implementation steps (after approval)

1. `StatusNotice` widget + `MainWindow::notify`; route Error/Warning from
   `DebugDialog::event` to it instead of `setStatusMessage`. Coalescing.
   Test: an error followed by `setStatusMessage("(1, 2)")` is still shown.
2. Log icon fixes (4.6).
3. Session-load summary (4.4.2).
4. `Object::problem` + equation, basic plugin, PSD/CSD, data primitives;
   problem indicator; Data Manager icon/tooltip.
5. Demote category F to Trace.

Each step is a commit; ctest (including `nested_event_loops`) passes after
each; builds on Qt 6.4.2 (no API newer than 6.4).

## 6. Decisions for you

1. **Warnings in the status bar?** Recommended: yes, orange, coalesced.
   Alternative: errors only, warnings only via the log icon.
2. **Durations:** warning 10 s, error 20 s or until clicked. Other numbers?
   Or errors stay until clicked?
3. **Session-load summary** instead of individual messages while a session
   loads? Recommended: yes.
4. **Persistent problem state on objects** (4.5), with a status-bar
   indicator and Data Manager marks? This is the biggest piece. Alternative:
   only the message area, with problems re-announced on every change.
5. **Demote internal messages (category F) to Trace?** Recommended: yes.
6. **Equation parse errors:** raise from Warning to Error (the equation does
   not work at all)? Recommended: yes, as part of its problem state.
7. **Log icon:** hidden until there is something unread (recommended), or
   always visible?
8. **Problems tab in the Debug Dialog**, or Data Manager only?
   Recommended: Data Manager only.
9. **Order with phase 3:** this project provides the widget first and phase
   3's `session.notify` uses it (recommended)?
