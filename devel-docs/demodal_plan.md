# Plan: Remove the Easy Nested Event Loops (De-modal, Phase 0)

Status: **done 2026-12-05** (all six steps; see "Progress" at the end). A
small preliminary project to do **before** the IPC work in
`devel-docs/ipc_plan.md`.

## Why

1. **Headless kst** (IPC use case iv, and the existing `--png` / `--print`
   command-line export) must never show a modal dialog: nobody can close it,
   so the process hangs forever.
2. **The IPC's interim execution gate** (ipc_plan.md, "Modal dialogs and
   nested event loops") has less to handle, and script commands run inside
   fewer nested loops.
3. It is better for interactive users: errors that come up during updates stop
   interrupting them, and file dialogs stop running a nested event loop.

## Principle

The problem is **nested event loops** (`exec()`, the static
`QMessageBox::warning(...)` / `QFileDialog::get…()` / `QInputDialog::get…()`
calls, and `processEvents()`), not modality. A dialog shown with
`dialog->open()` and answered through a signal (`finished`, `fileSelected`,
`intValueSelected`, …) can still block clicks on its window, but control
returns to the main event loop at once. Keep window-modality where the UI
wants it; remove the nested loop.

Two kinds of dialog:
- **Unprompted:** comes up by itself during an operation, such as a read
  error or a session load. **These are what break headless kst.**
- **User-initiated:** comes up because the user clicked something (file
  dialogs, validation errors in a dialog, confirmations). Headless kst never
  shows these, since nobody clicks, but they matter to the IPC gate.

How errors are reported, by kind:
- **Unprompted error** → `Debug::self()->log(msg, Debug::Error/Warning)` plus
  a status-bar message (`MainWindow::setStatusMessage`). The existing
  `DebugNotifier` in the status bar already draws attention to new log errors.
- **Error caused by the user's own action** (the file didn't open, a field is
  invalid) → stays visible as a box, but non-blocking (`QMessageBox` with
  `open()`), or an inline error label in the dialog.
- **Non-interactive mode** (below) → everything goes to the log and stderr;
  questions take their default answer.

## Existing infrastructure to reuse
- `Debug::self()->log(...)` — used in about 130 places; viewable in Help →
  Debug Dialog → Log.
- `DebugNotifier` (`libkstapp/debugnotifier.{h,cpp}`) — animated status-bar
  icon that opens the debug log.
- `MainWindow::setStatusMessage(msg, timeout)` — status-bar text.

## New: non-interactive mode
A single application-wide flag (e.g. `kstApp->isInteractive()`, or in
`ApplicationSettings`), false when:
- kst runs headless (set by the future IPC `start(headless=True)`), or
- kst runs a command-line export that exits afterwards (`--png`, `--print`),
  or with `QT_QPA_PLATFORM=offscreen`.

When it is false, no code path may show a dialog: errors go to log and stderr,
and questions take the defaults in the table below.

---

## Inventory (surveyed 2026-12-05)

### A. Unprompted dialogs — fix all (headless-critical)

| Site | What | Interactive | Non-interactive |
|---|---|---|---|
| `datasources/ascii/asciisource.cpp:373` | "file was read only partially" warning during read | log + status message | log/stderr |
| `datasources/ascii/asciisource.cpp:384` | "file could not be opened" warning during read | log + status message | log/stderr |
| `libkstapp/datasourcepluginfactory.cpp:104` | `BadDatasourceDialog` loop while loading a session with a missing or bad data source | **keep for now** (needs resumable loading; ipc_plan step g) | skip that data source (as the dialog's "Skip" already does) + log error naming the file |
| `libkstapp/mainwindow.cpp:633` | "Error opening document" after a session load fails | non-blocking box (`open()`) — the user asked for the file | log/stderr; the caller (CLI or IPC) gets the error |
| `libkstapp/mainwindow.cpp:256` | "Save changes?" prompt on close/quit (`promptSaveDone`) | keep modal for now (`closeEvent` needs the answer now; converting means ignoring the close event and closing again after `open()` — medium) | Discard; never prompt |
| `libkstapp/commandlineparser.cpp:919` | "Plot all N curves?" question when the CLI finds >36 curves | `open()`, or keep (rare) | default button: **Yes** (plot all) |
| `libkst/primitive.cpp:167` | `fatalError` Abort/Ignore on out-of-memory (`datavector.cpp:556,605`, `matrix.cpp:467`, `datamatrix.cpp:291`) | keep (rare, catastrophic; called deep in reads, so the answer can't wait) | log to stderr, then abort (`exit(-2)`) — deterministic |
| `libkstapp/datawizard.cpp:1099`, `libkstapp/changedatasampledialog.cpp:494` | "Insufficient memory" after the user asks for too much data | non-blocking box | n/a (user-initiated) |

### B. User-initiated message boxes — make non-blocking

All of these are feedback inside dialogs → `QMessageBox` + `open()`, or an
inline error label where that reads better.

| Site | What |
|---|---|
| `libkstapp/changedatasampledialog.cpp:646` | warning |
| `libkstapp/changefiledialog.cpp:314` | file could not be loaded |
| `libkstapp/changefiledialog.cpp:493,495` | fields not defined in the new file |
| `libkstapp/filterfitdialog.cpp:215` | plugin error message |
| `libkstapp/basicplugindialog.cpp:89` | plugin error message |
| `libkstapp/filtermultipledialog.cpp:254` | plugin error message |
| `libkstapp/markerstab.cpp:219,222` | duplicate / invalid marker value (an inline label is better) |
| `widgets/datasourceselectordialog.cpp:77` | file can't be used |
| `datasources/ascii/asciiconfigwidget.cpp:431` | inconsistent parameters |

### C. User-initiated questions and confirmations — `open()` + signal

| Site | What |
|---|---|
| `libkstapp/mainwindow.cpp:2530` | "Clear all settings and defaults?" |
| `libkstapp/mainwindow.cpp:2552` | "Clear datasource settings?" |
| `libkstapp/mainwindow.cpp:921` | `QPrintDialog` → `open()` + `accepted` |

### D. File and input dialogs — `open()` + signal

| Site | What |
|---|---|
| `libkstapp/mainwindow.cpp:303` | Save session as |
| `libkstapp/mainwindow.cpp:373` | Open session |
| `libkstapp/pictureitem.cpp:81` | choose image |
| `libkstapp/svgitem.cpp:90` | choose SVG |
| `widgets/filerequester.cpp:107,109,111` | file / directory / save requester widget (used inside many dialogs) |
| `libkstapp/view.cpp:363` | column layout (`getInt`) |
| `libkstapp/viewitem.cpp:1095` | column layout (`getInt`) |
| `libkstapp/tabwidget.cpp:180` | rename tab (`getText`) |

Watch: native file dialogs on Linux (GTK / xdg portal) with `open()` — check
that each still behaves (default directory, filters, remembered path).

### E. Easy `processEvents()` — remove

| Site | What | Fix |
|---|---|---|
| `libkstapp/datamanager.cpp:101` | header resize trick in `showEvent` | `QTimer::singleShot(0, …)` to switch the resize mode back |
| `libkstapp/viewprimitivedialog.cpp:54` | same trick | same |
| `libkstapp/vectordialog.cpp:703` | `waitForValidation()` busy-waits (`Sleep::ms(10)` + `processEvents()`) | continue when the validation-finished signal fires |
| `libkstapp/matrixdialog.cpp:815` | same busy-wait | same |

---

## Out of scope (later; covered by the IPC gate meanwhile)
- **Modal edit dialogs via `exec()`** (ipc_plan step f):
  `libkstapp/dialoglaunchergui.cpp:59,72,85,98,111`,
  `libkstapp/datawizard.cpp:189`, `libkstapp/vectordialog.cpp:315`,
  `libkstapp/scalardialog.cpp:242`, `libkstapp/stringdialog.cpp:238`,
  `libkstapp/matrixdialog.cpp:607`, `libkstapp/changefiledialog.cpp:95`,
  `libkstapp/datasourcedialog.cpp:43`, `libkstapp/baddatasourcedialog.cpp:46`,
  `libkstapp/labelitem.cpp:304` (`LabelCreator`), `widgets/scalarselector.cpp:290`,
  `widgets/datasourceselector.cpp:131`.
- **Interactive `BadDatasourceDialog` during load** (step g): needs resumable
  loading or "collect problems, ask afterwards".
- **ascii loader `processEvents()`** (`asciisource.cpp:253,268,599`; step h):
  needs threaded loading or chunked loading. Also a prerequisite for the future
  threading project.
- **Edit dialogs handling their object being changed or deleted** (step e).
- `QMenu::exec`, `QDrag::exec`: short-lived; leave.
- `libkstapp/commandlineparser.cpp:147` (`printText` box): Windows only.

## Order of work
Each step is a separate commit that builds and runs on its own:
1. **Non-interactive flag**, plus the headless-critical table A. Test with the
   acceptance test below. **This alone makes headless and CLI export safe.**
2. Table E (`processEvents()` removals).
3. Table B (non-blocking message boxes).
4. Table C (questions/confirmations).
5. Table D (file and input dialogs) — the most testing, because native dialogs
   are involved.
6. **CI check:** fail the build on new static `QMessageBox::*` / `QFileDialog::get*`
   / `QInputDialog::get*` calls or new `processEvents()`. Keep an allowlist of
   the known out-of-scope sites; it gets shorter as later steps land.

## Acceptance tests
- `QT_QPA_PLATFORM=offscreen kst broken.kst --png out.png` (session referring
  to a missing data file) **exits** with an error on stderr naming the missing
  file. Today it is expected to hang on `BadDatasourceDialog` (to confirm
  before starting).
- Same with an ascii file that becomes unreadable during an update: logged,
  no dialog.
- `--png` on a session with unsaved changes and on quit: no save prompt.
- Interactive spot-check of every converted site: the dialog appears, the
  answer is acted on, and no input reaches the main window behind a
  window-modal box.
- `grep` check (step 6) passes.

## Defaults (adopted 2026-12-05; amend if they turn out wrong)
- The non-interactive flag lives on the application object (`kstApp`). It is
  set by `--png` / `--print`, by `QT_QPA_PLATFORM=offscreen`, and later by the
  IPC's headless start.
- `fatalError` in non-interactive mode: log to stderr, then abort.
- `DebugNotifier` plus a status-bar message is good enough for unprompted
  errors for now; revisit only if errors get missed.

## Progress
- **Step 0 (confirm the hang), 2026-12-05:** confirmed. With
  `tests/data/sessions/current-2.1.0.kst` copied to a directory without its
  data files, `QT_QPA_PLATFORM=offscreen kst broken.kst --png out.png` never
  exits (killed by `timeout 20`, exit 124), no png is written; the only
  output is HDF5's probing noise on stderr. It is stuck in
  `BadDatasourceDialog::exec()` from `datasourcepluginfactory.cpp`. The same
  session next to its data files exports `out_<tab>.png`, one per tab, and
  exits 0.
- **Step 1 (flag + table A), 2026-12-05:** done. `src/libkst/interactive.{h,cpp}`
  holds the flag (a property of the application object, so that libkst and
  the data-source plugins can read it; `Application::isInteractive()` wraps
  it) and the non-blocking helpers used by the later steps. In
  non-interactive mode `Debug::log` also writes warnings and errors to
  stderr, and `kst --png/--print` exits 1 when an error was logged. In
  interactive mode every logged error is also shown in the status bar for
  10 s (`DebugDialog::errorLogged`). Acceptance test: exits 1 at once,
  stderr names each missing file, png written with the remaining plots.
  `commandlineparser.cpp` "plot all N curves?" stays a blocking question in
  interactive mode: it runs from `main()` before the main event loop starts,
  so no script command can reach it. Tests: `testdatasource`
  (`testAsciiUnreadableIsLogged`) and the new `testnonblockingdialogs`.
- **Step 2 (table E), 2026-12-05:** done. The header trick uses
  `QTimer::singleShot(0, …)`. The plan was wrong about
  `VectorDialog::waitForValidation()`: nothing called it (it and the base
  `Dialog::waitForValidation()` were removed). `MatrixDialog` called its
  own from `createNewDataMatrix`; instead of continuing on a signal, OK and
  Apply are now disabled while the file is being validated, so the case
  can't arise from the dialog (if it does, the matrix isn't created and a
  warning is logged).
- **Step 3 (table B), 2026-12-05:** done, all through `showMessageBox()`
  (no inline labels; the markers tab got a box too, to keep the change
  small). Found on the way: `Dialog` and several other dialogs call
  `apply()` and then close on OK, and `Dialog` deletes itself on close, so a
  box parented to the dialog would vanish with it. `showMessageBox()`
  therefore creates the box once control is back in the event loop, on the
  dialog if it is still shown, else on the window the dialog belongs to.
- **Step 4 (table C), 2026-12-05:** done. The two "clear settings"
  confirmations use `askQuestion()`; non-interactively they refuse (the
  question's default, Ok, would wipe the settings nobody asked to clear)
  instead of taking the default. The print dialog is opened with `open()`;
  the `QPrinter` is on the heap and deleted with the dialog. The test that
  accepts the print dialog points `CUPS_SERVER` at nothing and skips if a
  printer is still reachable: a first version sent a job to the default
  printer.
- **Step 5 (table D), 2026-12-05:** done, through `openFileDialog()`,
  `saveFileDialog()`, `directoryDialog()`, `askInt()` and `askText()`. The
  helpers pass the start path to `QFileDialog`'s
  `(parent, caption, directory, filter)` constructor, which handles it as
  the static functions do (a file in it is preselected; empty means the
  directory last visited). Checked on Plasma 6 / Wayland with a probe
  program: the helper and the static call show the same native KDE dialog,
  with the same directory, preselected file and filter, for open and save.
  Things the plan missed:
  - **Save prompt + Save As:** "Save" in the (still blocking) save prompt
    on a document that has never been saved called the blocking Save As.
    Now Save As is asynchronous, so `promptSaveDone(retry)` returns false
    (the action stops), and once the file is saved `retry` runs the action
    again (close, New, Open, drop of a .kst file).
  - Qt's own non-native `QFileDialog` asks "file exists, replace?" with a
    nested `exec()` of its own on accept. That's inside Qt, and the static
    `getSaveFileName()` did the same; the native KDE dialog asks in its own
    process. Left alone; set `DontConfirmOverwrite` and ask with
    `askQuestion()` if it matters for the IPC.
  - The column-layout input in `ViewItem::createCustomLayout` now calls
    itself again with the answer; the tab-rename dialog renames the tab that
    was current when it was opened.
- **Step 6 (check), 2026-12-05:** done. `tests/check_nested_event_loops.sh`,
  run by ctest as `nested_event_loops` (label `lint`), fails on a static
  `QMessageBox::warning/critical/question/information/about(...)`,
  `QFileDialog::get…()`, `QInputDialog::get…()` or `processEvents()` call in
  `src/` that isn't in `tests/nested_event_loops.allow` (matched by file and
  line text, not line number), and on allowlist lines that no longer match.
  Still allowed: the ascii loader's three `processEvents()`, the save
  prompt, "plot all N curves?" and `fatalError`. It doesn't look at
  `exec()`; the out-of-scope modal edit dialogs use that.

Verified: everything by automated tests in the offscreen platform
(`testnonblockingdialogs`: each converted kind of site opens its dialog
and returns at once, the answer is acted on, and nothing is shown
non-interactively; `testdatasource`: ascii read errors are logged), the
CLI acceptance tests by hand, and the native file dialogs on Plasma 6 /
Wayland with a probe program and screenshots. Not clicked through by hand
in the real GUI: in particular, whether a window-modal box really blocks
input to the window behind it on Wayland (offscreen tests check the
modality flag only).


---

## Steps e and f (with IPC phase 3, started 2026-12-14)

### Step e: edit dialogs cope with their object changing or being deleted
Decided by the user 2026-12-14:
- **One dialog per object.** Opening the edit dialog of an object whose
  dialog is already open raises the existing dialog instead of making a
  second one.
- **Changed elsewhere** (by a script, another dialog, the data manager):
  fields the user has not edited in the dialog refresh silently to the new
  values. Only if a field the user *has* edited was also changed elsewhere
  does the dialog show a bar naming those fields, with *Reload* (take the
  new values) and *Keep my edits*. Apply writes only the fields the user
  edited, so changes made elsewhere to other fields survive.
- **Deleted elsewhere:** the bar says the object no longer exists; OK and
  Apply are disabled; Cancel closes.

### Step f: "create new ..." dialogs from selectors become non-modal
The `exec()` sites listed under "Out of scope" above: the selector opens
the dialog with `show()`/`open()` and is told when the object has been
created (a signal), instead of waiting in a nested loop.

### Progress (steps e and f)
- **Step e, 2026-12-14:** done, generically in `Dialog` (`dialog.cpp`), so every
  edit dialog (data objects, primitives, plugins, plots, labels, legends,
  lines, arrows, circles, boxes) has it. A dialog keeps the "base": each input
  widget's value when the user first touched the dialog, or at the last Apply
  or check (touch = key, mouse or wheel input in its window; before that,
  fields that fill in late, such as a data source's field list, don't count as
  edits). When something may have changed (`UpdateServer::objectListsChanged`,
  which dialogs and the IPC already request after edits; undo-stack changes;
  the dialog's window being activated; and always just before Apply) and the
  object's state differs (`Object::editCount()`, new, counts
  `registerChange()`; a view item's saved XML), the dialog reloads itself from
  the object (each dialog's existing configure code) and compares widget by
  widget. Untouched fields keep the new values, edited ones are put back, and
  those also changed elsewhere are named in a bar (*Reload* / *Keep my edits*).
  A conflict found only at Apply stops that Apply and shows the bar; Apply
  again keeps the user's values. A deleted object (no longer in the store;
  for view items, hidden or gone) disables the dialog with a bar.
  One dialog per object: `Dialog::editorFor()` / `raiseEditorFor()`; the
  dialog launcher and the view items' `edit()` raise an open one.
  Not covered: a script's change that bypasses `registerChange()` (rare) is
  only noticed if the dialog's other checks find it; edit-multiple mode does
  no checking.
- **Step f, 2026-12-14:** done. `DialogLauncher::show{Vector,Matrix,Scalar,String}Dialog`
  lost the `modal` flag and the in/out name; callers pass an `AppliedFn`
  callback, called with the object after the dialog created or changed it
  (selectors select the new object, the equation line edit inserts its name).
  `DataSourceConfigureDialog` (from the vector, scalar, string, matrix, change
  file, bad data source and data source dialogs, and the data wizard),
  the scalar list selector and the data source file chooser use `open()` +
  `accepted`; the label creator builds the label when its dialog is accepted.
  The `nested_event_loops` check now also fails on a dialog's `exec()` (with no
  arguments, so menus and drags pass); allowed: the application's own loop,
  `BadDatasourceDialog` during a load (step g), and the Windows-only text box.
  With no modal edit dialog left, the IPC gate's modal-dialog case no longer
  arises (spec section 6.3); its nested-loop case remains.
  Tests: `testeditdialogs` (integration).
