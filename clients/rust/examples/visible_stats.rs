//! Statistics of what you see: an interactive kstrs example (protocol 0.6, spec section 12).
//!
//! Plots a noisy signal with a few steps, then adds:
//! - **Mean of visible samples** to curves' context menus (`Where::Curve`): the mean and
//!   standard deviation of that curve's samples inside the plot's x range, computed here
//!   from `curve_data`, drawn as a red line and shown in kst's status bar;
//! - **Follow zoom**, a checkable entry with an icon on kst's Scripts toolbar
//!   (`Where::Toolbar`): while it is checked, each zoom of the plot redraws the line for the
//!   new range (range events, merged per plot, so a slow script never lags behind);
//! - **Clear mean** in kst's Scripts menu (`Where::Menu`).
//!
//! It also prints each click on a plot. The entries go away when the program ends.
//!
//! ```text
//! cargo run --example visible_stats
//! ```

use std::time::Duration;

use kstrs::{json, ActionOptions, Client, Icon, StartOptions, ViewEvent, Where};

/// The signal: steps at x = 300, 550 and 800, with noise.
fn signal(n: usize) -> (Vec<f64>, Vec<f64>) {
    let mut seed: u64 = 12345;
    let mut noise = move || {
        // A small linear congruential generator, so the example needs no crates.
        seed = seed.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
        ((seed >> 11) as f64 / (1u64 << 53) as f64 - 0.5) * 2.0
    };
    let x: Vec<f64> = (0..n).map(|i| i as f64).collect();
    let y = x
        .iter()
        .map(|&x| {
            let level = if x < 300.0 { 1.0 } else if x < 550.0 { 3.0 } else if x < 800.0 { 2.0 } else { 4.0 };
            level + 0.4 * noise()
        })
        .collect();
    (x, y)
}

/// The mean line, made the first time it is needed.
struct MeanLine {
    x: String,
    y: String,
    curve: Option<String>,
    /// The curve and plot the line was last drawn for, which Follow zoom redraws.
    target: Option<(String, String)>,
}

impl MeanLine {
    fn draw(&mut self, k: &mut Client, curve: &str, plot: &str, x_range: (f64, f64)) -> kstrs::Result<()> {
        let d = k.curve_data(curve, Some(x_range), None, false)?;
        self.target = Some((curve.to_string(), plot.to_string()));
        if d.y.len() < 2 {
            k.notify_user("Too few samples in view", "warning", Some(3000))?;
            return Ok(());
        }
        let n = d.y.len() as f64;
        let mean = d.y.iter().sum::<f64>() / n;
        let sd = (d.y.iter().map(|v| (v - mean).powi(2)).sum::<f64>() / (n - 1.0)).sqrt();
        let (x0, x1) = (d.x[0], d.x[d.x.len() - 1]);
        k.set_values(&self.x, &[x0, x1])?;
        k.set_values(&self.y, &[mean, mean])?;
        if self.curve.is_none() {
            let c = k.create("curve", json!({"x": self.x, "y": self.y, "color": "red", "line_width": 3}))?;
            k.call(plot, "add", json!({"object": c}))?;
            self.curve = Some(c);
        }
        k.notify_user(&format!("{} samples from x = {} to {}: mean {:.3}, sd {:.3}", d.y.len(), x0, x1, mean, sd), "info", None)?;
        Ok(())
    }

    fn clear(&mut self, k: &mut Client) -> kstrs::Result<()> {
        if let Some(c) = self.curve.take() {
            k.delete(&c, false)?;
        }
        self.target = None;
        Ok(())
    }
}

fn main() -> kstrs::Result<()> {
    let mut k = Client::connect_or_start(None, StartOptions::default())?;

    let (x, y) = signal(1000);
    let xv = k.editable_vector(&x)?;
    let yv = k.editable_vector(&y)?;
    let data = k.create("curve", json!({"x": xv, "y": yv, "color": "black"}))?;
    let plot = k.create("plot", json!({"title": "Zoom in, then right-click the curve: Mean of visible samples"}))?;
    k.call(&plot, "add", json!({"object": data}))?;
    k.wait_for_data()?;

    let mut line = MeanLine { x: k.editable_vector(&[0.0, 0.0])?, y: k.editable_vector(&[0.0, 0.0])?, curve: None, target: None };

    k.add_action_with("mean", "Mean of visible samples", Where::Curve, &ActionOptions {
        tooltip: Some("Mean and standard deviation of the samples in view".into()),
        ..Default::default()
    })?;
    k.add_action_with("follow", "Follow zoom", Where::Toolbar, &ActionOptions {
        checkable: true,
        tooltip: Some("Redraw the mean line at each zoom".into()),
        icon: Some(Icon::Theme("view-refresh".into())),
        ..Default::default()
    })?;
    k.add_action("clear", "Clear mean", Where::Menu)?;
    k.watch_view(true, true)?;
    println!("Right-click the curve in kst; Ctrl-C ends this program.");

    let mut follow = false;
    loop {
        let Some(event) = k.next_event(Some(Duration::from_secs(1)))? else { continue };
        match event {
            ViewEvent::Action(a) if a.id == "mean" => {
                if let (Some(c), Some(p), Some(r)) = (&a.curve, &a.plot, a.x_range) {
                    line.draw(&mut k, c, p, r)?;
                }
            }
            ViewEvent::Action(a) if a.id == "follow" => {
                follow = a.checked.unwrap_or(false);
                println!("Follow zoom: {}", if follow { "on" } else { "off" });
            }
            ViewEvent::Action(a) if a.id == "clear" => line.clear(&mut k)?,
            ViewEvent::Range(r) => {
                println!("{:?} now shows x {:?}, y {:?}", r.plot, r.x_range, r.y_range);
                if let (true, Some((c, p))) = (follow, line.target.clone()) {
                    if r.plot.as_deref() == Some(p.as_str()) {
                        line.draw(&mut k, &c, &p, r.x_range)?;
                    }
                }
            }
            ViewEvent::Click(c) => {
                println!("Click on {:?} at {:?} (curve {:?}, modifiers {:?})", c.plot, c.point, c.curve, c.modifiers);
            }
            _ => {}
        }
    }
}
