//! Interaction (protocol section 12): this client's actions in kst's menus and
//! toolbar, the user's clicks and zooms as events, and `curve.data`.

use std::collections::VecDeque;
use std::sync::Mutex;
use std::time::{Duration, Instant};

use serde_json::{json, Value};

use crate::{as_f64, float, Array, Attachments, Client, Error, Notification, Result};

/// Where an action is offered.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Where {
    /// A plot's context menu.
    Plot,
    /// A plot's context menu, acting on the curve under the cursor (else one chosen from a
    /// submenu of the plot's curves).
    Curve,
    /// Likewise for images.
    Image,
    /// kst's Scripts toolbar.
    Toolbar,
    /// kst's Scripts menu.
    Menu,
}

impl Where {
    pub fn as_str(self) -> &'static str {
        match self {
            Where::Plot => "plot",
            Where::Curve => "curve",
            Where::Image => "image",
            Where::Toolbar => "toolbar",
            Where::Menu => "menu",
        }
    }
}

/// An action's icon.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Icon {
    /// A name from the desktop's icon theme, e.g. `"media-playback-start"`.
    Theme(String),
    /// An image file's bytes (PNG, SVG, ...; at most 1 MiB).
    Image(Vec<u8>),
}

/// The largest icon image kst takes.
pub const MAX_ICON_BYTES: usize = 1 << 20;

/// More about an action for [`Client::add_action_with`]. The default: enabled, not
/// checkable, no tooltip, no icon.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ActionOptions {
    pub tooltip: Option<String>,
    /// A check box (menus) or toggle button (toolbar); its state is in each event.
    pub checkable: bool,
    pub checked: bool,
    pub enabled: bool,
    pub icon: Option<Icon>,
}

impl Default for ActionOptions {
    fn default() -> Self {
        ActionOptions { tooltip: None, checkable: false, checked: false, enabled: true, icon: None }
    }
}

/// The user chose one of this client's actions.
#[derive(Debug, Clone, PartialEq)]
pub struct ActionEvent {
    pub id: String,
    /// The plot it acts on: the one whose context menu it was chosen from; for the toolbar
    /// and the Scripts menu, the plot under the mouse, else the plot last clicked or zoomed
    /// on the current tab, else `None`.
    pub plot: Option<String>,
    /// For [`Where::Curve`]: the curve it acts on.
    pub curve: Option<String>,
    /// For [`Where::Image`]: the image it acts on.
    pub image: Option<String>,
    /// What the plot shows.
    pub x_range: Option<(f64, f64)>,
    pub y_range: Option<(f64, f64)>,
    /// Where the context menu was opened, in data coordinates.
    pub point: Option<(f64, f64)>,
    /// A checkable action's new state.
    pub checked: Option<bool>,
    pub tab: Option<i64>,
    pub generation: i64,
    /// The session was replaced since: the handles are gone (and are `None` here).
    pub stale: bool,
    /// Events kst dropped before this one because the client did not read them.
    pub dropped: i64,
}

/// The element of an image a click hit.
#[derive(Debug, Clone, PartialEq)]
pub struct ImageHit {
    pub image: Option<String>,
    pub matrix: Option<String>,
    /// `(column, row)` in the matrix.
    pub index: (i64, i64),
    pub value: f64,
}

/// A left click (without a drag) in a plot.
#[derive(Debug, Clone, PartialEq)]
pub struct ClickEvent {
    pub plot: Option<String>,
    /// In data coordinates.
    pub point: (f64, f64),
    /// In pixels from the top left of the plot's data area.
    pub pixel: (i64, i64),
    /// Some of `"shift"`, `"ctrl"`, `"alt"`, `"meta"`.
    pub modifiers: Vec<String>,
    /// The curve within a few pixels of the click, if any.
    pub curve: Option<String>,
    pub image: Option<ImageHit>,
    pub tab: Option<i64>,
    pub generation: i64,
    pub stale: bool,
    pub dropped: i64,
}

/// A plot was zoomed (by the user, a script or a tied plot; not autoscaling that follows
/// new data). One per plot.
#[derive(Debug, Clone, PartialEq)]
pub struct RangeEvent {
    pub plot: Option<String>,
    pub x_range: (f64, f64),
    pub y_range: (f64, f64),
    pub x_zoom_mode: String,
    pub y_zoom_mode: String,
    pub tab: Option<i64>,
    pub generation: i64,
    pub stale: bool,
    pub dropped: i64,
}

/// What [`Client::next_event`] returns.
#[derive(Debug, Clone, PartialEq)]
pub enum ViewEvent {
    Action(ActionEvent),
    Click(ClickEvent),
    Range(RangeEvent),
    /// `data` and `ui` notifications (merged, as from [`Client::next_notification`]).
    Notification(Notification),
}

/// A curve's samples from [`Client::curve_data`].
#[derive(Debug, Clone, PartialEq, Default)]
pub struct CurveData {
    pub x: Vec<f64>,
    pub y: Vec<f64>,
    /// Each sample's position in the curve.
    pub index: Vec<i64>,
    /// With `errors`: the error vectors the curve has.
    pub x_error: Option<Vec<f64>>,
    pub y_error: Option<Vec<f64>>,
    pub x_minus_error: Option<Vec<f64>>,
    pub y_minus_error: Option<Vec<f64>>,
}

static CLIENT_NAME: Mutex<Option<String>> = Mutex::new(None);

/// Sets what kst calls the clients this program connects from now on (in its toolbar's
/// tooltips, its log and `ping`). Default: the program's file name.
pub fn set_client_name(name: &str) {
    *CLIENT_NAME.lock().unwrap() = Some(name.to_string());
}

pub(crate) fn client_name() -> String {
    if let Some(n) = CLIENT_NAME.lock().unwrap().clone() {
        return n;
    }
    std::env::args_os()
        .next()
        .and_then(|a| std::path::Path::new(&a).file_name().map(|f| f.to_string_lossy().into_owned()))
        .filter(|n| !n.is_empty())
        .unwrap_or_else(|| "kstrs".to_string())
}

fn range(v: &Value) -> Option<(f64, f64)> {
    let a = v.as_array()?;
    Some((as_f64(a.first()?)?, as_f64(a.get(1)?)?))
}

fn handle(v: &Value, stale: bool) -> Option<String> {
    if stale {
        None
    } else {
        v.as_str().filter(|s| !s.is_empty()).map(str::to_string)
    }
}

pub(crate) fn icon_value(icon: &Option<Icon>, att: &mut Attachments) -> Result<Value> {
    Ok(match icon {
        None => Value::Null,
        Some(Icon::Theme(name)) => json!(name),
        Some(Icon::Image(bytes)) => {
            if bytes.len() > MAX_ICON_BYTES {
                return Err(Error::InvalidArgument(format!(
                    "an icon image may have at most {} bytes, not {}",
                    MAX_ICON_BYTES,
                    bytes.len()
                )));
            }
            att.add(Array::from_slice(bytes))
        }
    })
}

impl Client {
    // ---- actions (12.1) ------------------------------------------------------

    /// Adds an entry to kst's menus or toolbar. `id` names it in events and in
    /// [`Client::set_action`]; adding an id again replaces that action. It goes away when the
    /// client disconnects, and it is never saved with the session.
    pub fn add_action(&mut self, id: &str, text: &str, place: Where) -> Result<()> {
        self.add_action_with(id, text, place, &ActionOptions::default())
    }

    /// [`Client::add_action`] with a tooltip, check box, icon, ...
    pub fn add_action_with(&mut self, id: &str, text: &str, place: Where, options: &ActionOptions) -> Result<()> {
        let mut att = Attachments::new();
        let mut params = json!({"id": id, "text": text, "where": place.as_str()});
        if let Some(t) = &options.tooltip {
            params["tooltip"] = json!(t);
        }
        if options.checkable {
            params["checkable"] = json!(true);
            params["checked"] = json!(options.checked);
        }
        if !options.enabled {
            params["enabled"] = json!(false);
        }
        let plain = params.clone();
        if options.icon.is_some() {
            params["icon"] = icon_value(&options.icon, &mut att)?;
        }
        self.request_attached("action.add", params, att)?;
        self.actions.retain(|a| a.0 != id);
        self.actions.push((id.to_string(), plain, options.icon.clone()));
        Ok(())
    }

    /// Changes an action: any of `text`, `tooltip`, `enabled`, `checked` (e.g.
    /// `json!({"enabled": false})`). Icons: [`Client::set_action_icon`].
    pub fn set_action(&mut self, id: &str, changes: Value) -> Result<()> {
        let mut params = match changes {
            Value::Object(m) => Value::Object(m),
            Value::Null => json!({}),
            _ => return Err(Error::InvalidArgument("set_action: changes must be a JSON object".into())),
        };
        params["id"] = json!(id);
        self.request("action.set", params.clone())?;
        if let Some(a) = self.actions.iter_mut().find(|a| a.0 == id) {
            for (k, v) in params.as_object().into_iter().flatten() {
                if k != "id" {
                    a.1[k] = v.clone();
                }
            }
        }
        Ok(())
    }

    /// Sets or (with `None`) removes an action's icon.
    pub fn set_action_icon(&mut self, id: &str, icon: Option<Icon>) -> Result<()> {
        let mut att = Attachments::new();
        let value = icon_value(&icon, &mut att)?;
        self.request_attached("action.set", json!({"id": id, "icon": value}), att)?;
        if let Some(a) = self.actions.iter_mut().find(|a| a.0 == id) {
            a.2 = icon;
        }
        Ok(())
    }

    pub fn remove_action(&mut self, id: &str) -> Result<()> {
        self.request("action.remove", json!({"id": id}))?;
        self.actions.retain(|a| a.0 != id);
        Ok(())
    }

    /// This client's actions, as kst has them (`action.list`).
    pub fn list_actions(&mut self) -> Result<Vec<Value>> {
        let r = self.request("action.list", json!({}))?;
        Ok(r["actions"].as_array().cloned().unwrap_or_default())
    }

    // ---- view events (12.2) ----------------------------------------------------

    /// Turns click and range (zoom) events on or off; returns the session generation.
    /// Action events need no asking: they come once the client has actions.
    pub fn watch_view(&mut self, clicks: bool, ranges: bool) -> Result<i64> {
        let r = self.request("session.watch", json!({"clicks": clicks, "ranges": ranges}))?;
        self.watched.insert("clicks".into(), json!(clicks));
        self.watched.insert("ranges".into(), json!(ranges));
        let generation = r["generation"].as_i64().unwrap_or(0);
        if self.generation.is_none() {
            self.generation = Some(generation);
        }
        Ok(generation)
    }

    /// The next event (an action chosen, a click, a zoom, or a data/ui notification),
    /// waiting up to `timeout` (`None`: as long as it takes); `Ok(None)` on timeout. Action
    /// and click events are each delivered, in order; data and ui notifications are merged,
    /// and so are range events per plot: a script that falls behind gets each plot's newest
    /// range once, in the place of its first waiting event.
    pub fn next_event(&mut self, timeout: Option<Duration>) -> Result<Option<ViewEvent>> {
        let deadline = timeout.map(|t| Instant::now() + t);
        loop {
            // What has already arrived first, so range events can be merged (take_view_event).
            while self.read_message(Some(Instant::now()))?.is_some() {}
            if let Some(e) = self.take_view_event() {
                return Ok(Some(e));
            }
            if deadline.is_some_and(|d| Instant::now() >= d) {
                return Ok(None);
            }
            let wake = Instant::now() + Duration::from_millis(200);
            let until = deadline.map_or(wake, |d| d.min(wake));
            let _ = self.read_message(Some(until))?;
        }
    }

    /// The events that have arrived, without waiting.
    pub fn poll_events(&mut self) -> Result<Vec<ViewEvent>> {
        while self.read_message(Some(Instant::now()))?.is_some() {}
        let mut out = Vec::new();
        while let Some(e) = self.take_view_event() {
            out.push(e);
        }
        Ok(out)
    }

    fn take_view_event(&mut self) -> Option<ViewEvent> {
        if let Some(e) = self.view_events.pop_front() {
            return Some(match e {
                ViewEvent::Range(r) => ViewEvent::Range(self.newest_range(r)),
                e => e,
            });
        }
        let position = self.events.iter().position(|e| {
            matches!(
                e.method.as_str(),
                "action.triggered" | "view.clicked" | "view.range_changed" | "data.changed" | "ui.changed"
            )
        })?;
        let method = self.events[position].method.clone();
        if method == "data.changed" || method == "ui.changed" {
            return self.take_notification().map(ViewEvent::Notification);
        }
        let event = self.events.remove(position)?;
        let params = event.params;
        let generation = params["generation"].as_i64().unwrap_or(0);
        if self.generation.map_or(true, |g| generation > g) {
            self.generation = Some(generation);
        }
        let stale = self.generation.is_some_and(|g| generation < g);
        let dropped = params["dropped"].as_i64().unwrap_or(0);
        let tab = params["tab"].as_i64();
        let mut out: VecDeque<ViewEvent> = VecDeque::new();
        match method.as_str() {
            "action.triggered" => out.push_back(ViewEvent::Action(ActionEvent {
                id: params["id"].as_str().unwrap_or("").to_string(),
                plot: handle(&params["plot"], stale),
                curve: handle(&params["curve"], stale),
                image: handle(&params["image"], stale),
                x_range: range(&params["x_range"]),
                y_range: range(&params["y_range"]),
                point: range(&params["point"]),
                checked: params["checked"].as_bool(),
                tab,
                generation,
                stale,
                dropped,
            })),
            "view.clicked" => {
                let im = &params["image"];
                let image = im.as_object().map(|_| ImageHit {
                    image: handle(&im["handle"], stale),
                    matrix: handle(&im["matrix"], stale),
                    index: (im["index"][0].as_i64().unwrap_or(0), im["index"][1].as_i64().unwrap_or(0)),
                    value: as_f64(&im["value"]).unwrap_or(f64::NAN),
                });
                out.push_back(ViewEvent::Click(ClickEvent {
                    plot: handle(&params["plot"], stale),
                    point: range(&params["point"]).unwrap_or((f64::NAN, f64::NAN)),
                    pixel: (params["pixel"][0].as_i64().unwrap_or(0), params["pixel"][1].as_i64().unwrap_or(0)),
                    modifiers: params["modifiers"]
                        .as_array()
                        .map(|a| a.iter().filter_map(|m| m.as_str().map(str::to_string)).collect())
                        .unwrap_or_default(),
                    curve: handle(&params["curve"], stale),
                    image,
                    tab,
                    generation,
                    stale,
                    dropped,
                }));
            }
            _ => {
                let mut dropped = dropped;
                for p in params["plots"].as_array().cloned().unwrap_or_default() {
                    out.push_back(ViewEvent::Range(RangeEvent {
                        plot: handle(&p["plot"], stale),
                        x_range: range(&p["x_range"]).unwrap_or((f64::NAN, f64::NAN)),
                        y_range: range(&p["y_range"]).unwrap_or((f64::NAN, f64::NAN)),
                        x_zoom_mode: p["x_zoom_mode"].as_str().unwrap_or("").to_string(),
                        y_zoom_mode: p["y_zoom_mode"].as_str().unwrap_or("").to_string(),
                        tab: p["tab"].as_i64(),
                        generation,
                        stale,
                        dropped,
                    }));
                    dropped = 0;
                }
                if let Some(ViewEvent::Range(r)) = out.pop_front() {
                    out.push_front(ViewEvent::Range(self.newest_range(r)));
                }
            }
        }
        let first = out.pop_front();
        self.view_events.extend(out);
        first.or_else(|| self.take_view_event())
    }

    /// Range events are merged per plot, as kst does while they wait in its queue: when a newer
    /// range for the same plot is already waiting, `r` takes its content (and the count of events
    /// dropped meanwhile), keeping its own place, and the newer one is removed from the waiting
    /// messages. A script that falls behind sees each plot's current range once, not every step.
    fn newest_range(&mut self, mut r: RangeEvent) -> RangeEvent {
        let Some(plot) = r.plot.clone() else { return r };
        let mut i = 0;
        while i < self.events.len() {
            let e = &mut self.events[i];
            let same_generation = e.params["generation"].as_i64().unwrap_or(0) == r.generation;
            if e.method != "view.range_changed" || !same_generation {
                i += 1;
                continue;
            }
            let dropped = e.params["dropped"].as_i64().unwrap_or(0);
            let plots = e.params["plots"].as_array_mut();
            let found = plots
                .as_ref()
                .and_then(|ps| ps.iter().position(|p| p["plot"].as_str() == Some(plot.as_str())));
            if let (Some(ps), Some(k)) = (plots, found) {
                let p = ps.remove(k);
                r.x_range = range(&p["x_range"]).unwrap_or((f64::NAN, f64::NAN));
                r.y_range = range(&p["y_range"]).unwrap_or((f64::NAN, f64::NAN));
                r.x_zoom_mode = p["x_zoom_mode"].as_str().unwrap_or("").to_string();
                r.y_zoom_mode = p["y_zoom_mode"].as_str().unwrap_or("").to_string();
                r.tab = p["tab"].as_i64();
                r.dropped += dropped;
                let empty = ps.is_empty();
                e.params["dropped"] = json!(0);
                if empty {
                    self.events.remove(i);
                    continue;
                }
            }
            i += 1;
        }
        // Split events already waiting for this plot are older than this one.
        self.view_events.retain(|v| !matches!(v, ViewEvent::Range(o) if o.plot.as_deref() == Some(plot.as_str())));
        r
    }

    // ---- curve.data (12.3) -------------------------------------------------------

    /// A curve's samples inside `x_range` and/or `y_range` (all of them without either), in
    /// their order. Selected in kst, so only those are sent. `errors`: also the error vectors
    /// the curve has.
    pub fn curve_data(
        &mut self,
        curve: &str,
        x_range: Option<(f64, f64)>,
        y_range: Option<(f64, f64)>,
        errors: bool,
    ) -> Result<CurveData> {
        let mut args = json!({});
        if let Some((a, b)) = x_range {
            args["x_range"] = json!([float(a), float(b)]);
        }
        if let Some((a, b)) = y_range {
            args["y_range"] = json!([float(a), float(b)]);
        }
        if errors {
            args["errors"] = json!(true);
        }
        let reply = self.request_attached(
            "object.call",
            json!({"handle": curve, "method": "data", "args": args}),
            Attachments::new(),
        )?;
        let value = &reply.result["value"];
        let f = |name: &str| reply.array(&value[name]).map(|a| a.to_f64());
        let index = reply
            .array(&value["index"])
            .map(|a| a.bytes().chunks_exact(8).map(|c| i64::from_le_bytes(c.try_into().unwrap())).collect())
            .unwrap_or_default();
        Ok(CurveData {
            x: f("x").ok_or_else(|| Error::Protocol("curve.data: no x in the reply".into()))?,
            y: f("y").ok_or_else(|| Error::Protocol("curve.data: no y in the reply".into()))?,
            index,
            x_error: f("x_error"),
            y_error: f("y_error"),
            x_minus_error: f("x_minus_error"),
            y_minus_error: f("y_minus_error"),
        })
    }

    // ---- session scripts (12.4) ----------------------------------------------------

    /// The session's scripts and their state (`session.scripts`): an object per script with
    /// `command`, `restart`, `state`, `pid`, `exit_code`, `restarts`, `trusted` and `error`.
    pub fn session_scripts(&mut self) -> Result<Vec<Value>> {
        let r = self.request("session.scripts", json!({}))?;
        Ok(r["scripts"].as_array().cloned().unwrap_or_default())
    }

    /// Sets the session's scripts (run when the session is opened, once trusted; saved with
    /// it): `(command, restart_on_crash)` pairs.
    pub fn set_session_scripts(&mut self, scripts: &[(&str, bool)]) -> Result<()> {
        let list: Vec<Value> = scripts
            .iter()
            .map(|(c, r)| json!({"command": c, "restart": if *r { "on_crash" } else { "never" }}))
            .collect();
        self.request("session.set", json!({"props": {"scripts": list}}))?;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::Event;
    use std::os::unix::net::UnixStream;

    fn offline_client() -> Client {
        let (a, _b) = UnixStream::pair().unwrap();
        Client {
            stream: a,
            socket: "offline".into(),
            next_id: 0,
            buffer: Vec::new(),
            events: VecDeque::new(),
            view_events: VecDeque::new(),
            closing: None,
            closed: false,
            hello: Value::Null,
            started: None,
            generation: Some(3),
            how: crate::How::Path("offline".into()),
            watched: serde_json::Map::new(),
            actions: Vec::new(),
        }
    }

    fn push(k: &mut Client, method: &str, params: Value) {
        k.events.push_back(Event { method: method.into(), params });
    }

    #[test]
    fn events_are_decoded_in_order() {
        let mut k = offline_client();
        push(&mut k, "view.clicked", json!({"generation": 3, "tab": 0, "plot": "P1", "point": [1.5, 2],
            "pixel": [10, 20], "modifiers": ["shift"], "curve": "C1",
            "image": {"handle": "I1", "matrix": "M1", "index": [2, 1], "value": 12}}));
        push(&mut k, "data.changed", json!({"generation": 3, "serial": 7}));
        push(&mut k, "data.changed", json!({"generation": 3, "serial": 8}));
        push(&mut k, "action.triggered", json!({"generation": 3, "id": "fit", "plot": "P1", "curve": "C1",
            "x_range": [0, 10], "y_range": [0, 100], "point": [5, 50], "checked": null, "tab": 0, "dropped": 2}));
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [
            {"plot": "P1", "tab": 0, "x_range": [1, 2], "y_range": [3, 4], "x_zoom_mode": "fixed", "y_zoom_mode": "auto"},
            {"plot": "P2", "tab": 0, "x_range": [5, 6], "y_range": [7, 8], "x_zoom_mode": "fixed", "y_zoom_mode": "fixed"}]}));
        push(&mut k, "view.clicked", json!({"generation": 2, "plot": "P1", "point": [0, 0], "pixel": [0, 0],
            "modifiers": [], "curve": "C1", "image": null}));

        let ViewEvent::Click(c) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!(c.plot.as_deref(), Some("P1"));
        assert_eq!(c.point, (1.5, 2.0));
        assert_eq!(c.pixel, (10, 20));
        assert_eq!(c.modifiers, vec!["shift"]);
        assert_eq!(c.curve.as_deref(), Some("C1"));
        let hit = c.image.unwrap();
        assert_eq!((hit.image.as_deref(), hit.matrix.as_deref(), hit.index, hit.value),
                   (Some("I1"), Some("M1"), (2, 1), 12.0));
        // The two data notifications are merged.
        let ViewEvent::Notification(n) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!(n.serial, Some(8));
        let ViewEvent::Action(a) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!((a.id.as_str(), a.curve.as_deref(), a.x_range, a.checked, a.dropped), ("fit", Some("C1"), Some((0.0, 10.0)), None, 2));
        // One range event per plot.
        let ViewEvent::Range(r1) = k.take_view_event().unwrap() else { panic!() };
        let ViewEvent::Range(r2) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!((r1.plot.as_deref(), r1.x_range, r1.y_zoom_mode.as_str()), (Some("P1"), (1.0, 2.0), "auto"));
        assert_eq!((r2.plot.as_deref(), r2.y_range), (Some("P2"), (7.0, 8.0)));
        // From an older generation: stale, no handles.
        let ViewEvent::Click(old) = k.take_view_event().unwrap() else { panic!() };
        assert!(old.stale);
        assert_eq!(old.plot, None);
        assert_eq!(old.curve, None);
        assert!(k.take_view_event().is_none());
    }

    #[test]
    fn range_events_are_merged_per_plot() {
        let mut k = offline_client();
        let range = |x: f64| json!({"plot": "P1", "tab": 0, "x_range": [x, x + 1.0], "y_range": [0, 1],
                                    "x_zoom_mode": "fixed", "y_zoom_mode": "auto"});
        let other = json!({"plot": "P2", "tab": 0, "x_range": [9, 10], "y_range": [0, 1],
                           "x_zoom_mode": "fixed", "y_zoom_mode": "auto"});
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [range(1.0), other]}));
        push(&mut k, "view.clicked", json!({"generation": 3, "plot": "P1", "point": [0, 0], "pixel": [0, 0],
            "modifiers": [], "curve": null, "image": null}));
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [range(2.0)], "dropped": 1}));
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [range(3.0)]}));
        push(&mut k, "view.range_changed", json!({"generation": 4, "plots": [range(4.0)]}));

        // P1 in its first place, with its newest range of generation 3.
        let ViewEvent::Range(r) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!((r.plot.as_deref(), r.x_range, r.dropped), (Some("P1"), (3.0, 4.0), 1));
        let ViewEvent::Range(r) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!(r.plot.as_deref(), Some("P2"));
        assert!(matches!(k.take_view_event(), Some(ViewEvent::Click(_))));
        // A new session's plot P1 is another plot.
        let ViewEvent::Range(r) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!((r.generation, r.x_range), (4, (4.0, 5.0)));
        assert!(k.take_view_event().is_none());
    }

    #[test]
    fn a_newer_range_replaces_a_split_one() {
        let mut k = offline_client();
        let range = |plot: &str, x: f64| json!({"plot": plot, "tab": 0, "x_range": [x, x + 1.0], "y_range": [0, 1],
                                                "x_zoom_mode": "fixed", "y_zoom_mode": "auto"});
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [range("P1", 1.0), range("P2", 1.0)]}));
        let ViewEvent::Range(r) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!(r.plot.as_deref(), Some("P1"));
        // P2 waits, split from the first message; a newer P2 arrives.
        push(&mut k, "view.range_changed", json!({"generation": 3, "plots": [range("P2", 5.0)]}));
        let ViewEvent::Range(r) = k.take_view_event().unwrap() else { panic!() };
        assert_eq!((r.plot.as_deref(), r.x_range), (Some("P2"), (5.0, 6.0)));
        assert!(k.take_view_event().is_none());
    }

    #[test]
    fn poll_events_reads_what_has_arrived() {
        use std::io::Write;
        let (a, mut b) = UnixStream::pair().unwrap();
        let mut k = offline_client();
        k.stream = a;
        let message = json!({"method": "action.triggered", "params": {"generation": 3, "id": "pause", "checked": true}});
        let body = serde_json::to_vec(&message).unwrap();
        let mut frame = Vec::new();
        frame.extend_from_slice(&(body.len() as u32 + 4).to_le_bytes());
        frame.extend_from_slice(&(body.len() as u32).to_le_bytes());
        frame.extend_from_slice(&body);
        b.write_all(&frame).unwrap();
        let events = k.poll_events().unwrap();
        assert_eq!(events.len(), 1);
        let ViewEvent::Action(e) = &events[0] else { panic!() };
        assert_eq!((e.id.as_str(), e.checked), ("pause", Some(true)));
        // Nothing more: returns at once.
        assert!(k.poll_events().unwrap().is_empty());
    }

    #[test]
    fn icons_are_checked() {
        let mut att = Attachments::new();
        assert_eq!(icon_value(&Some(Icon::Theme("x".into())), &mut att).unwrap(), json!("x"));
        assert!(icon_value(&Some(Icon::Image(vec![0; MAX_ICON_BYTES + 1])), &mut att).is_err());
        assert_eq!(icon_value(&Some(Icon::Image(vec![1, 2, 3])), &mut att).unwrap()["dtype"], json!("u1"));
        assert_eq!(att.len(), 1);
    }
}
