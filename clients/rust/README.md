# kstrs

Script the [kst](https://kst-plot.kde.org/) plotting program from Rust.

kstrs talks to a running kst over a local socket, using kst's
[scripting protocol](https://invent.kde.org/graphics/kst-plot/-/blob/master/devel-docs/ipc_protocol.md) (kst 3.3.0 or later, protocol 1.x). It is a blocking client with generic object calls, binary
arrays, export and data streaming, and a few typed helpers. Every object
type, fits and filters included, is created with the generic calls
(`k.create("gaussian_fit", json!({"x": x, "y": y}))`); a number may be given
for a scalar input, `{"value": "..."}` for a string input.

```rust
use kstrs::{json, Client, StartOptions};

let mut k = Client::connect_or_start(None, StartOptions::default())?; // the running kst, or a new window
// let mut k = Client::connect()?;                    // only a kst that is already running

let ds = k.create("data_source", json!({"file": kstrs::path("data.dat")}))?;
let x = k.create("data_vector", json!({"data_source": ds, "field": "Column 1"}))?;
let y = k.create("data_vector", json!({"data_source": ds, "field": "Column 2"}))?;
let c = k.create("curve", json!({"x": x, "y": y, "color": "red"}))?;
let p = k.create("plot", json!({"title": "y against x"}))?;
k.call(&p, "add", json!({"object": c}))?;
k.set(&p, json!({"y_log": true}))?;
k.wait_for_data()?;
println!("{}", k.get_prop(&y, "length")?);
```

`Client::start` starts a new kst. `StartOptions` has two switches:
`headless` (default `false`: with a window) and `keep` (default `true`: kst
outlives the program, as an ordinary session that `Client::connect` finds
and that stays until it is quit). A batch job uses
`StartOptions { headless: true, keep: false, ..Default::default() }`: a
private kst without a window that exits when the client is dropped.
`Client::connect_or_start(name, options)` connects to a running session and
starts one with `options` only if none is running, so running the program
again updates the same kst window instead of opening another.

Arrays travel as binary attachments. `Client::editable_vector(&[T])`,
`editable_matrix(&[T], height, width)`, `set_values` and `set_matrix_values`
take slices of any numeric type (`f64`, `f32`, `u16`, ...); matrices are
`height` rows of `width` values with row 0 at the bottom. `Client::values`
reads any vector's or matrix's values as an `Array` (`to_f64()`, `shape()`).
For other calls, `Attachments` and `Client::request_attached` send arrays
with any request, and `Batch::attach` with a batch.

```rust
let m = k.editable_matrix(&pixels, 480, 640)?;           // pixels: Vec<u16>
let im = k.create("image", json!({"matrix": m, "palette": "grayscale"}))?;
k.set_matrix_values(&m, &next_frame, 480, 640)?;

let png = k.export(&ExportOptions { size: Some((800.0, 600.0)), ..Default::default() })?;
k.export_to_file("report.pdf", &ExportOptions { tabs: Some(vec![0, 1]), ..Default::default() })?;
```

`Client::export` returns the rendered files' bytes; `export_to_file` writes
them (on kst's machine). A kst older than 3.3 cannot be scripted:
`Client::start` then fails with `Error::KstTooOld`, naming the version it
found.

## Streaming data into kst

A program such as a simulation sends its data to kst as an IPC data source,
`IPC:<name>`, which kst shows like a data file growing on disk
([protocol](https://invent.kde.org/graphics/kst-plot/-/blob/master/devel-docs/ipc_protocol.md), section 11). The layout is fixed when the
stream opens: vector fields with a dtype and samples per frame, matrix
fields (one matrix per frame, of any size), quantity and units for labels,
static scalars and strings, and how many frames (or bytes) kst keeps. Then
each `push(n)` sends `n` complete frames, every field every time.

```rust
use kstrs::{Client, Dtype, StartOptions};

let mut k = Client::connect_or_start(Some("sim"), StartOptions::default())?;
let mut s = k.stream("sim1")
    .field("t").units("Time", "s")
    .field_spf("x", 10, Dtype::F4).units("Position", "m")
    .matrix("camera", Dtype::U2).geometry(0.0, 0.0, 0.1, 0.1)
    .scalar("gain", 2.5).string("config", "fast")
    .buffer_frames(1_000_000)
    .open()?;
k.open(std::path::Path::new("sim_layout.kst"))?; // a layout that uses IPC:sim1
loop {
    step(&mut t, &mut x, &mut img);                                // 33 frames
    s.push(33).values("t", &t).values("x", &x).matrix("camera", &img, 480, 640).send()?;
}
s.close()?; // or drop it: the data stays in kst
```

- The stream has a connection of its own, so `k` stays free for control
  calls while the stream sends.
- `send()` does not wait for kst's answer: up to 8 groups are in flight, and
  an error in one comes back from a later `send()` or from `flush()`. If kst
  cannot keep up, `send()` blocks; nothing is dropped. kst stores the data
  whatever its GUI is doing (a busy plot, a dialog, paused).
- Values are converted to the field's dtype (copied as they are when the
  types match). Groups over 16 MiB go as several messages of whole frames.
- kst keeps the newest frames; dropped frames read as NaN. Opening the
  stream again starts a new run (frames from 0). The data stays in kst
  after the producer exits, until nothing in kst uses it, or
  `Client::delete_stream`. A `.kst` file can refer to `IPC:sim1` before
  any producer has opened it; it fills in when one does.

`examples/simulation.rs` streams six 1 kHz signals with plots, and measures
how kst keeps up (`cargo run --release --example simulation`; its first
lines list the options: `--rate`, `--hz`, `--camera`, `--flat-out`, ...). On a
desktop machine kst takes six 1 kHz signals at 30 groups a second with
`send()` taking about 0.1 ms, and flat out about 300 MB/s, with its window
staying responsive.

## Menus, clicks and zooms

A program can add entries to kst's menus and toolbar, and hear about the
user's clicks and zooms ([protocol](https://invent.kde.org/graphics/kst-plot/-/blob/master/devel-docs/ipc_protocol.md), section 12). kstrs has
no reader thread, so there are no callbacks: the program asks for the next
event.

```rust
use kstrs::{ActionOptions, Icon, ViewEvent, Where};

k.add_action("fit", "Fit Lorentzian", Where::Curve)?;           // a curve's context menu
k.add_action_with("run", "Start run", Where::Toolbar, &ActionOptions {
    checkable: true,
    icon: Some(Icon::Theme("media-playback-start".into())),     // or Icon::Image(png_bytes)
    ..Default::default()
})?;
k.watch_view(true, true)?;                                      // clicks, zooms
loop {
    match k.next_event(None)? {
        Some(ViewEvent::Action(a)) if a.id == "fit" => {
            let d = k.curve_data(a.curve.as_deref().unwrap(), a.x_range, None, false)?;
            // fit d.x, d.y; draw the fit back with CreateOptions { replace: true, .. }
        }
        Some(ViewEvent::Action(a)) if a.id == "run" => println!("running: {:?}", a.checked),
        Some(ViewEvent::Click(c)) => println!("click at {:?} on {:?}", c.point, c.curve),
        Some(ViewEvent::Range(r)) => println!("{:?} shows x {:?}", r.plot, r.x_range),
        _ => {}
    }
}
```

- `Where::Plot`, `Curve` and `Image` put the entry at the top of a plot's
  context menu (acting on the curve or image under the cursor, else one from
  a submenu); `Toolbar` and `Menu`, in kst's Scripts toolbar and menu.
  `set_action` changes the text, tooltip, `enabled` or `checked`;
  `remove_action` removes it. Entries go away when the client disconnects
  and are never saved.
- Action and click events are each delivered, in order. Zooms are merged
  per plot, in kst and again in kstrs, so a script that falls behind gets
  each plot's newest range once. `next_event` also returns data/ui notifications
  (`ViewEvent::Notification`); `next_notification` returns only those and
  leaves the rest for `next_event`. An event from before the session was
  replaced has `stale: true` and no handles.
- `curve_data` returns a curve's samples inside an x and/or y range, selected
  in kst.
- `examples/visible_stats.rs` uses all of these: a curve menu entry that
  draws the mean of the samples in view, a checkable *Follow zoom* toolbar
  entry with an icon that redraws it at each zoom, and a *Clear mean* menu
  entry (`cargo run --example visible_stats`).
- kst calls the client by the program's file name (in tooltips, its log and
  `ping`); `kstrs::set_client_name` changes it.

A session can start programs when it is opened (*File → Session
Scripts...*; `set_session_scripts`, `session_scripts`). kst asks the user
first; a headless kst runs them only if started with
`StartOptions { run_session_scripts: true, .. }`. They find their kst through
`$KST_SESSION`, which `Client::connect` uses.
`examples/wave_session.rs` makes such a session: `cargo run --example
wave_session -- DIRECTORY` writes `DIRECTORY/wave.kst`, which starts a copy of
the example that streams a signal into kst, with a *Pause* toggle on the
Scripts toolbar and *Next frequency* in the Scripts menu.

## Labels, legends and other view items

Labels, legends, boxes, circles, ellipses, lines, arrows, pictures, SVG
drawings and shared-axis boxes are object types like any other. `pos` and
`size` are fractions of the tab; an item is inside a plot or another item
only when given a `parent`, and inside a plot `data_pos` pins it to the data
(section 13 of the protocol). `label`, `legend` and `shared_axis_box` are
short forms of `create`:

```rust
let l = k.label("T_{max} = [V3:Max]")?;
k.set(&l, json!({"parent": p, "data_pos": [1.57, 0.9], "font_size": 14}))?;
let legend = k.legend(&p)?;                              // the plot's legend, made if needed
let b = k.shared_axis_box(&[&top, &bottom])?;            // zoom one, zoom both
k.create("ascii_source", json!({"file": kstrs::path("run.txt"), "data_line": 3}))?;
k.data_range(kstrs::DataRange::Forward, None)?;          // the Range menu
```

## When kst goes away

If kst quits or crashes, calls return `Error::ConnectionClosed` and
`connected()` is `false`. `Client::reconnect(timeout, restart)` waits for kst
to be back and connects again, finding it as it was found the first time;
with `restart: true` a kst this client started is started again. What the
client watches and its actions are restored. Handles from before belong to
the old session, and streams are reopened by the program with
`Stream::reopen(&client)`, which starts a new run. kstrs never reconnects
by itself.

kstrs is blocking. A program on an async runtime calls it from a blocking
task (`tokio::task::spawn_blocking`).

`Client::describe()` lists the types, their properties and methods. Batches
(`Client::batch`, `Client::send_batch`) send several requests in one round
trip; a request can use the handle an earlier one creates.

Tests run against a headless kst: `KST_BINARY=/path/to/kst cargo test`
(or `ctest -L clients` in kst's build directory).
