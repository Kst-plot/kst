# How kst Shows Its Own Errors, Warnings and Notices

Implemented 2026-12-14. This note records the design and the reasons for
it; the code comments refer to its sections.

## 1. Principle: errors are events

kst has no general error *state* for objects; adding one would mean
reworking the whole system for little gain. Instead:

- **Mistakes the user can make in a dialog are caught in the dialog**,
  before they are applied, with a message saying what is wrong (§2).
- **Everything else is an event:** logged once (§3) and announced in the
  status bar, which says "something went wrong, look at the log" (§4).
- **The log icon is always there**, marked while something is unread (§6).

Code logs as it always has, with `Debug::self()->log(msg, level)` or
`Debug::error/warning/notice/trace`; only what happens to a logged message
changed. `MainWindow::setStatusMessage` remains for plain temporary text
(mouse position, "copied to clipboard").

## 2. Dialogs refuse what they can check

- `Equations::check(store, text, &message)` (`enodes.cpp`) parses an
  expression without creating, changing or logging anything, and says what
  is wrong: syntax ("Two operands are required."), unknown objects,
  functions and names, wrong argument counts. `[=…]` sub-expressions and
  vector indices (`[V[…]]`), which are parsed only when evaluated, are
  checked after the outer parse ("In [=foo(2)]: Unknown function foo().").
  `Equation::check` adds the `atan2` spelling.
- The Equation and Event Monitor dialogs use it through `ExpressionCheck`
  (`libkstapp`): checked as you type, after a 400 ms pause; the message is
  shown in red on a line **above** the field (the completion list covers
  what is below) that is always reserved, so the dialog does not jump;
  **OK and Apply are enabled only while the expression is valid**; an
  empty expression is refused.
- Inputs chosen from lists cannot be wrong this way; numeric fields use
  validators.
- Equations created otherwise (session load, command line, scripts) are not
  checked by a dialog; their errors are events.

## 3. Events are logged once, not on every update

An object whose computation fails logs **when the problem starts or its
text changes**, not on every update, and logs a Notice when it works again.
`BasicPlugin` does so, with the reason: "P1: the Fit algorithm failed:
Input vector sizes do not match" (it used to log an Error on every update,
without the reason). The ASCII source already logs read errors once.

## 4. The status-bar message

Phase 3's `NotificationLabel`, shared with scripts' `session.notify`
(`MainWindow::notify`). It is not the status bar's temporary message, so
the mouse-position readout over a plot cannot wipe it (it used to, at once).

| level | look | stays |
|---|---|---|
| Error | red background | 20 s |
| Warning | orange background | 20 s |
| Notice, Trace | not shown (log only) | — |

- Logged warnings and errors reach it through `DebugDialog::messageLogged`
  unless `LogMessage::announce` is false: the message was shown already
  (`MainWindow::notify` logs with `announce` false) or announcements were
  held (§5).
- A click on a warning or error, or on the log icon, opens the Debug Dialog
  on its Log tab, scrolled to the end (`DebugDialog::showLog`), and clears
  the message. A pointing-hand cursor and the tooltip "Open log" say so. A
  click on an info message only dismisses it.
- The message is elided, never its counts; the tooltip has the full text.
- Scripts' `notify` replaces whatever is shown, with the client's timeout.

## 5. Bursts and session loads

- Messages within 1 s of the one on show are counted, not shown one by one:
  "… (and 23 more)"; the same text again counts as "(×12)". A warning never
  replaces an error on show; a worse message takes over and counts the rest.
- Opening a session and the command-line start hold announcements
  (`Debug::holdAnnouncements` / `releaseAnnouncements`) and then show one
  summary: "Session loaded with 2 errors and 31 warnings." ("Session not
  loaded with …" when it failed).

## 6. The log icon (`DebugNotifier`)

- Always visible, between the message and the memory readout.
  `svg_icons/text-x-log.svgz` is `new-log-event` without its plus, in the
  style of the other icons.
- An orange mark while there are unread warnings, red if any error; blinks
  briefly when an error arrives. Tooltip "Open log", with the unread counts.
- Opening the Debug Dialog, or clearing the log, marks everything read.

## 7. Internal messages are Trace

Messages that mean a kst bug rather than a user mistake ("Input vector for
data object X is invalid", "Something is wrong with Kst", …) are logged at
Trace: in the log (Trace filter, off by default), never in the status bar,
never marking the log icon, not printed when headless. Headless kst prints
warnings and errors to stderr, as before.

## 8. Not done

- A persistent problem state on objects (an indicator "N objects have
  problems", marks in the Data Manager, a property over IPC). Set aside;
  revisit if events turn out not to be enough.
- The ~30 "Error creating X from Kst file." messages do not name the object
  or the XML element.
- Brackets inside a vector index (`[V[[S]+1]]`) never lexed; the dialog
  reports them as an unknown object.
