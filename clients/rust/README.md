# kstrs

Script the [kst](https://kst-plot.kde.org/) plotting program from Rust.

kstrs talks to a running kst over a local socket, using kst's scripting
protocol (`devel-docs/ipc_protocol.md` in the kst sources; kst 3.3 or later,
protocol 0.3). It is a blocking client with generic object calls, binary
arrays and export; typed helpers and data streaming come later. Every object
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

`Client::describe()` lists the types, their properties and methods. Batches
(`Client::batch`, `Client::send_batch`) send several requests in one round
trip; a request can use the handle an earlier one creates.

Tests run against a headless kst: `KST_BINARY=/path/to/kst cargo test`
(or `ctest -L clients` in kst's build directory).
