# kstrs

Script the [kst](https://kst-plot.kde.org/) plotting program from Rust.

kstrs talks to a running kst over a local socket, using kst's scripting
protocol (`devel-docs/ipc_protocol.md` in the kst sources; kst 3.2 or later,
protocol 0.1). This first version is a blocking client with generic object
calls; typed helpers and data streaming come later.

```rust
use kstrs::{json, Client, StartOptions};

let mut k = Client::connect()?;                        // the running kst session
// let mut k = Client::start(StartOptions::default())?; // or a headless kst of your own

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

`Client::start` runs a private kst that exits when the client is dropped;
with `StartOptions { keep: true, headless: false, .. }` the kst window stays
open afterwards, as an ordinary session that `Client::connect` finds.

`Client::describe()` lists the types, their properties and methods. Batches
(`Client::batch`, `Client::send_batch`) send several requests in one round
trip; a request can use the handle an earlier one creates.

Tests run against a headless kst: `KST_BINARY=/path/to/kst cargo test`
(or `ctest -L clients` in kst's build directory).
