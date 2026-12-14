# Plan: How kst Shows Its Own Errors, Warnings and Notices

Status: **design agreed, 2026-12-14** (decisions in §6). Nothing
implemented yet.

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
  Fixed by the expression check (§4.1).
- `foo(x)`: an unknown function name gets a null function pointer in
  `Equations::Function` and quietly evaluates to NaN; `collectObjects` does
  not report it. Also fixed by the expression check.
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

## 4. Design

### Principle: errors are events; the status bar says "look at the log"

Decided 2026-12-14. kst does not get a general error *state* for objects:
that would be a rework of the whole system for little gain. Instead:

- **Mistakes the user can make in a dialog are caught in the dialog**,
  before they are applied, with a clear message about what is wrong. That
  is where the user is looking, and it removes the most confusing case
  today (a bad equation is accepted and silently fails).
- **Everything else is an event**: logged once, shown in the status bar as
  "something bad happened — check the log", with a summary where one makes
  sense.
- **The log icon is always there** and is tinted while there is something
  unread.

### 4.1 Dialogs refuse what they can check

For each input a user *types* and kst can check without creating anything:

- **Equation dialog:** the expression is checked as the user types (after a
  short pause, ~300 ms). A line above the field (the completion list drops down over what is below it) says what is wrong, in red:
  *"Unknown object [NoSuchVector]"*, *"Unknown function foo"*,
  *"Syntax error: two operands are required"*. **OK and Apply are enabled
  only while the expression is valid** (decided 2026-12-14), as they are
  today only with an X vector. An empty expression is also refused.
- **Event monitor dialog:** the same check for its expression.
- Inputs chosen from lists (vectors, scalars, matrices) cannot be wrong
  in this way and need nothing new. Numeric fields already use validators.

The check is a new side-effect-free call in libkstmath, e.g.

```cpp
// Parses text against store without creating or changing anything.
// Returns true if usable; otherwise message says what is wrong.
static bool Equation::check(const QString &text, ObjectStore *store,
                            QString *message);
```

It runs the existing parser (under `Equations::mutex()`, on the GUI
thread), then `collectObjects`; `Function::collectObjects` gains a failure
when its name is unknown, so `foo(x)` is caught, and
`Equation::setEquation` uses the same result, so it no longer reports
`isValid()` true for missing objects (2.5). Parse messages are reworded
for people ("two operands are required" rather than a bare "syntax error"
where the parser knows more).

Equations created other ways (session load, command line, scripts) are
not checked by a dialog; their errors are events (4.2). Scripts already get
an error reply where the IPC layer validates.

### 4.2 Events are logged once, not on every update

Some errors only appear when an object computes (a plugin whose algorithm
fails on the data it gets, a PSD that cannot allocate, a data file that
stops being readable). These are events:

- Logged **when the problem starts or its text changes**, not on every
  update. The object keeps the text of its last logged problem (a private
  `QString`, no UI of its own); while it repeats it is not logged again;
  when the object works again the remembered text is cleared (and a Notice
  "X works again" is logged).
- Applies first to `BasicPlugin::internalUpdate` (today: an Error on every
  update, without the reason), whose message gains the plugin's
  `errorMessage()` and object name; then to the ASCII and SSDB read errors,
  which can also repeat.

No persistent problem state, indicator or Data Manager marks (dropped from
the first draft; see 4.9).

### 4.3 The status-bar message area

One **message area** (a `QLabel` added with `statusBar()->addWidget`, so it
sits left of the progress bar, memory widget and log icon; **not** the
status bar's temporary message, so the mouse-position readout cannot wipe
it). It shows the latest event:

| level | look | stays |
|---|---|---|
| Error | red background | 20 s |
| Warning | orange background | 20 s |
| Notice, Trace | not shown (log only) | — |

- Text: the message itself when there is one; a summary for a burst (4.4)
  or a session load; always ending so the user knows where to look, e.g.
  *"Equation E3 has unknown object [V9]"*.
- Click: opens the Debug Dialog on its Log tab, scrolled to the end.
  Hover: the full text (the label elides).
- A newer message replaces an older one of the same or higher level; a
  warning does not replace an error still on show (it is counted).
- When it times out the area is empty.

One widget and one API for kst's messages and phase 3's `session.notify`.
**Phase 3 built them** (branch `claude/ipc-phase3-c5b37e`, not yet merged
as of 2026-12-14):

- `src/libkstapp/notificationlabel.h/.cpp`: the coloured label in the
  status bar, separate from the mouse-position readout; info plain,
  warning orange, error red; one message at a time; a click dismisses it;
  timeout default 10 s, 0 = until replaced.
- `MainWindow::notify(message, level, timeoutMs)` and
  `MainWindow::notificationLabel()`, created in `createStatusBar`;
  warnings and errors are also logged, and `_notifiedError` keeps an error
  from being shown twice.
- `session.notify` (`ipcserver.cpp`) calls `MainWindow::notify`.

**Steps 3–5 wait until phase 3 is on master** (the user, 2026-12-14). Then
this branch is rebased onto it and steps 3–5 **extend `NotificationLabel`
and `MainWindow::notify`** (no second widget or API):

- `DebugDialog::event` sends logged Errors and Warnings to `notify`
  instead of `setStatusMessage` (without logging them a second time).
- Timeout 20 s for kst's own messages (§6); the client's `timeout_ms`
  stays as it is for `session.notify`.
- Changes to the label: clicking opens the Debug Dialog's Log tab (today
  it dismisses); coalescing and the "and N more" count (4.4); a warning
  does not replace an error still on show.

### 4.4 Bursts and session loads

- **Coalescing:** messages arriving within 1 s of the one on show are
  counted, not shown one by one: the area shows the worst so far plus
  *"and 23 more"*; colour by the worst level; the timeout restarts at the
  last one. Identical texts count once ("×12").
- **Session load:** while `Document::open` runs, messages go to the log
  only; at the end, if there were any, one summary:
  *"Session loaded with 2 errors and 31 warnings."*.
  The command-line start (`commandlineparser`) uses the same bracket.

### 4.5 Internal messages to Trace

Category F (§3) — messages that mean a kst bug, not a user mistake — are
logged at **Trace**: still in the log (the Debug Dialog's Trace filter,
off by default), never in the status bar, never tinting the log icon.

### 4.6 The log icon (DebugNotifier)

- **Always visible** (decided 2026-12-14), plain when there is nothing
  unread.
- **Tinted while there are unread warnings or errors:** orange for
  warnings, red if any error; blinks briefly when an error arrives (as it
  was meant to; today the images never load, 2.3).
- Tooltip: *"3 errors and 12 warnings since you last looked at the log"*,
  or *"Log"* when none.
- Click: opens the Debug Dialog on the Log tab and marks everything read
  (plain again). Clearing the log also does. It is never deleted.
- Fix the image paths (`:/kst_error_1.png`, `:/kst_error_2.png`); the
  plain state needs an icon (a neutral log icon, or the error icon
  desaturated).

### 4.7 The Debug Dialog

Stays the full record. Opening it from the message area or the log icon
selects the Log tab and scrolls to the newest entry. Its filter already
shows Error, Warning and Notice with Trace off by default; keep that.

### 4.8 Headless

Unchanged: warnings and errors go to stderr. Logging on change only (4.2)
means a failing plugin prints once, not on every update.

### 4.9 Not in this project

- **A persistent problem state on objects** (status-bar indicator "N
  objects have problems", marks in the Data Manager, a `problem` property
  over IPC). Considered and set aside 2026-12-14; revisit if events turn
  out not to be enough.
- Rewording the ~30 "Error creating X from Kst file." messages to name the
  object and the XML element.

## 5. Implementation steps

Each step is one commit; all ctest tests (including `nested_event_loops`)
pass after each; Qt 6.4.2 API only; no modal dialogs.

1. **Expression check:** `Equation::check`, unknown-function detection,
   `setEquation` validity fix; unit tests in `testeqparser`.
2. **Equation and event monitor dialogs** use it: inline message, OK/Apply
   disabled. Integration test: bad expression → OK disabled, message
   shown; fixed → enabled.
3. **Message area** + `MainWindow::notify`; `DebugDialog` routes Error and
   Warning to it; coalescing. Test: an error followed by
   `setStatusMessage("(1, 2)")` is still shown.
4. **Session-load summary.**
5. **Log icon:** always visible, tint on unread, click marks read.
6. **Log on change** for basic plugins (with the reason), then ASCII/SSDB.
7. **Category F to Trace.**

Steps 1–2 fix the case that prompted this. Steps 3–5 wait for phase 3 to
be merged and build on its `NotificationLabel` (4.3).

## 6. Decisions (2026-12-14)

1. **Durations:** 20 s for warnings and errors alike.
2. **Bad expression:** OK and Apply disabled.
3. **Checked as you type;** OK and Apply are enabled only while valid.
4. **Session-load summary** instead of individual messages: yes.
5. **Category F to Trace:** yes.
6. **Order / API:** the logging API does not change. Code keeps calling
   `Debug::self()->log(msg, level)` (and `Debug::error/warning/...`); only
   what happens to a logged message changes (it goes to the message area
   instead of `setStatusMessage`). `MainWindow::setStatusMessage` stays for
   the plain temporary text (mouse position, "copied to clipboard"). The one
   new call is `MainWindow::notify`, for messages that are shown but come
   from outside kst's log (`session.notify`). So the order of steps does not
   affect any caller; phase 3 depends only on `notify` existing.

## 7. Progress

- **Steps 1–2 done (2026-12-14):** `Equations::check` (enodes) and
  `Equation::check` (adds the atan2 spelling); `Node::checkNames` reports
  unknown objects, functions, names and wrong argument counts without
  logging. The Equation and Event Monitor dialogs use it through
  `ExpressionCheck` (libkstapp): a red line above the field (below it, the
  completion list covered it), always reserved so the dialog does not
  jump, filled after a 400 ms
  pause; OK/Apply enabled only while valid; an object list change
  re-checks. Tests: `testeqparser` (testCheck), `testexpressiondialogs`.
  Along the way:
  - `Equation::isValid()` is false when objects are missing.
  - An equation naming a missing object kept its text: it used to be
    rewritten without the name (`[Gone]*2` → `*2`), in the dialog and in
    the saved session.
  - `PLUGIN()` removed from the equation field's completion list: the
    parser has no such function, so it could never work.

- **Steps 3–5 done (2026-12-14), on phase 3's `NotificationLabel`:**
  - `Debug::LogMessage::announce`: false when the message was shown
    already (`MainWindow::notify`, replacing `_notifiedError`) or logged
    while announcements are held (`Debug::holdAnnouncements` /
    `releaseAnnouncements`, which count the warnings and errors).
  - `DebugDialog::messageLogged` for every message; `MainWindow` sends
    announced warnings and errors to `NotificationLabel::announce` (20 s,
    bursts counted "(and N more)", repeats "(×N)", a warning never
    replaces an error on show; the message is elided, never the counts;
    a pointing-hand cursor and the tooltip "Open log" say it is
    clickable). Scripts' `notify` still replaces.
  - Opening a session (`openSession`) and the command-line start hold
    announcements and show one summary: "Session loaded with 1 error and
    3 warnings." ("Session not loaded with …" when it failed).
  - Click on a warning or error, or on the log icon: the Debug Dialog on
    its Log tab, scrolled to the end (`DebugDialog::showLog`), and the
    message is cleared; a click on an info message only dismisses it.
  - Log icon (`DebugNotifier`): always visible, between the message and
    the memory readout; `svg_icons/text-x-log.svgz` is `new-log-event`
    without its plus, matching the other icons (the old PNG was pale grey).
    An orange or
    red mark while there are unread warnings or errors, blinks on an
    error, tooltip "Open log" (with the unread counts); opening the Debug Dialog or clearing
    the log marks it read. The old images never loaded, and the icon was
    deleted after one click.
  - Tests: `teststatusmessages`; handbook: Troubleshooting → The Debug
    Dialog.

- **Step 6 done (2026-12-14):** `BasicPlugin::internalUpdate` logs a
  failure when it starts or changes ("P1: the Fit algorithm failed: Input
  vector sizes do not match"), and a Notice when the plugin works again;
  it used to log an Error on every update, without the reason. ASCII
  already logs read errors once (`_haveWarned`), and the SSDB warnings come
  on connecting and registering, not on every update: left as they are.
  Test: `testbasicpluginlog`.
- **Step 7 done (2026-12-14):** category F to Trace: the 20 "Input/Output
  … for data object %1 is invalid" (`dataobject.cpp`, `relation.cpp`), the
  write-lock "not provider" error, "could not set focus", "edge counting
  error", PSD "wrong length", "Something is wrong with Kst" (×2), the
  equation's "failed to find its vectors when reparsing/saving", and
  `AsciiFileData` memory messages. Trace is in the log, filter off by
  default; not shown in the status bar, not printed when headless.

Follow-ups found (not fixed; separate decisions):
- ~~An indexed reference is rewritten as the whole vector~~ (fixed
  2026-12-14: `[V1[2]]+1` used to become `[V1]+1` once re-parsed or saved).
- ~~The constant `e` was 2.7128182846~~ (fixed 2026-12-14: now `M_E`).
- ~~`[=expr]` sub-expressions are not checked~~ (fixed 2026-12-14:
  `Equations::check` checks them, and vector indices `[V[expr]]`, after the
  outer parse: "In [=foo(2)]: Unknown function foo()."). Brackets inside an
  index (`[V[[S]+1]]`) never lexed; still so.
