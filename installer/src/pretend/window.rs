//! The pretend headset for a program with a window: time passes on it as on a real one, and the page can tell the player and the headset what to do.
//!
//!   H3VR2_COOP_PRETEND   in which state the headset is at the beginning: one of STATES
//!   H3VR2_COOP_PACE      how many times faster than a real one it is; 1 if nothing is said
//!   H3VR2_COOP_SCREEN    the screen on which the window opens, "1920 1032 1.5": so many points of it are free, and its scale
//!   H3VR2_COOP_LANGUAGES the languages of the PC, "ja en-US": those of the real one are never asked for. Without it there are none
//!   H3VR2_COOP_ASIDE     the window opens beside the screen and does not take the keyboard from anybody, and neither a folder nor a page is opened
//!   H3VR2_COOP_STILL     he has stopped the animations at an earlier time
//!   H3VR2_COOP_AGAIN     he opens the program once more, at the same PC: what the last window has left there is there
//!   H3VR2_COOP_GITHUB    where the program lives, in place of the address in Cargo.toml: "http://127.0.0.1:4711/anybody/anything". Without it nobody is asked
//!                        for a newer version
//!   H3VR2_COOP_KEY       the public half of the key that signs the releases there, X and Y in hex. Then the version of this program is that of its own seal,
//!                        if it has one, so that one build can be several versions

use super::server::{NEWEST, Server};
use super::player::{FIRST_BYTES, SHA256_OF_LARGE_DATA, packed};
use super::{Connected, Deed, Fault, Moment, Pace, Pretend, a_save, apk, pc, saved, takes_no_room};
use crate::frame::{PAGE, Screen};
use crate::files::sha256_of;
use crate::game::{BUILD, DATA_FILE, DATA_SIZE};
use crate::job::{self, Job, Wanted};
use crate::paths::{DATA, DATA_COPY, LIBRARY, LOGS, MODDED_APK, OFF, SETTINGS};
use crate::places::Places;
use crate::release::{GitHub, judged};
use crate::report::{Event, Report};
use crate::setup::Setup;
use crate::source::{Exact, Right};
use crate::tailscale::{Get, Tailscale};
use crate::update::{Own, TAKES_OVER};
use crate::version::Version;
use std::fs::{self, File};
use std::io::Write;
use std::path::PathBuf;
use std::sync::atomic::Ordering;
use std::sync::{Arc, Mutex, OnceLock};
use tauri::Manager;
use windows_sys::Win32::Foundation::RECT;
use windows_sys::Win32::UI::WindowsAndMessaging::{SendMessageW, WM_DPICHANGED};

/// The data in the window are as large as the real ones.
fn data() -> Vec<(&'static str, Arc<Vec<u8>>, u64)> {
    vec![(DATA_FILE, Arc::new(FIRST_BYTES.to_vec()), DATA_SIZE)]
}

/// Each with what it is.
const STATES: [&str; 33] = [
    "store",         // the game from the store, with a save
    "no-save",       // the same, never played
    "other-build",   // another build of it
    "later-version", // the one that the store has by now, later than the one that the mod needs
    "later-save",    // the same, with a save that the one that the mod needs can't open
    "newest-save",   // the same, with a save as that version really leaves it: it goes along, without the presents that he has opened
    "newest-run",    // the same, and a run in it that he could still go on with
    "cant-be-read",  // the game from the store, and a part of the save that only the game can read
    "nothing-can-be-read", // the same, and that is all of the save
    "all-at-once",   // the version that the store has by now, with that run, that part, and two other accounts: the longest question that there is
    "never-opened",  // the mod is there, and on another account as well, where nobody has ever opened it
    "other-account", // two other accounts have it as well
    "store-no-data", // the game from the store, and its data are gone
    "open",          // it is open
    "full",          // the headset is nearly full
    "missing",       // it is not installed
    "only-others",   // not on this account, but on another one
    "foreign",       // a copy that somebody else has signed
    "foreign-new",   // the same, without a save
    "modded",        // the mod of this program is there
    "old-mod",       // an older version of it
    "newer-mod",     // a later one than that of this program
    "turned-off",    // the mod of this program is there, and somebody has turned it off in the game
    "no-data",       // the mod of this program is there, and the data of the game are gone
    "cut-off",       // an installation was cut off after the uninstall
    "cut-off-empty", // and what lay ready for it is gone
    "cut-off-no-data", // the new copy had come by then, and its data are gone
    "two-saves",     // and the game was installed from the store again since
    "two-saves-more", // and two other accounts have it as well, and it is another build
    "save-waits",    // the original game is back, without the save
    // The first one, and Tailscale is there:
    "old-tailscale",   // an older version of it
    "newest-tailscale",
    "other-tailscale", // an older one that somebody else has signed
];

/// And Meta, for the game in another version: "meta good", "meta pause" and so on, one of meta::STATES.
#[cfg(feature = "venture")]
static META: OnceLock<Arc<super::meta::Meta>> = OnceLock::new();

fn headset() -> &'static Arc<Pretend> {
    static IT: OnceLock<Arc<Pretend>> = OnceLock::new();
    IT.get_or_init(Pretend::new)
}

/// The languages of the PC, with blanks between them.
static LANGUAGES: Mutex<String> = Mutex::new(String::new());

/// Whether Tailscale's server can be reached.
static NO_NETWORK: Mutex<bool> = Mutex::new(false);

fn said(name: &str) -> Option<String> {
    std::env::var(name).ok().filter(|v| !v.is_empty())
}

pub fn version() -> Option<Version> {
    static IT: OnceLock<Option<Version>> = OnceLock::new();
    *IT.get_or_init(|| judged(&fs::read(std::env::current_exe().ok()?).ok()?, &said("H3VR2_COOP_KEY")?).ok())
}

/// The browser of the window before can still hold its own files for some seconds. Everything else goes all the same.
fn empties(folder: &std::path::Path) {
    for thing in fs::read_dir(folder).into_iter().flatten().flatten().map(|e| e.path()) {
        if thing.is_file() {
            let _ = fs::remove_file(thing);
        } else if fs::remove_dir_all(&thing).is_err() {
            empties(&thing);
        }
    }
}

pub fn setup() -> Setup {
    let h = headset();
    let state = said("H3VR2_COOP_PRETEND").unwrap_or_else(|| "store".into());
    if becomes(h, &state).is_none() {
        eprintln!("H3VR2_COOP_PRETEND: one of {}", STATES.join(", "));
        std::process::exit(2);
    }
    let faster: f64 = said("H3VR2_COOP_PACE").and_then(|p| p.parse().ok()).unwrap_or(1.0);
    *h.pace.lock().unwrap() = Some(Pace::of_a_real_one(faster));
    if let [width, height, scale] = said("H3VR2_COOP_SCREEN").unwrap_or_default().split(' ').filter_map(|n| n.parse().ok()).collect::<Vec<f64>>()[..] {
        AROUND.lock().unwrap().screen = Some(Screen::free(width, height, scale));
    }
    let folder = apk::folder().join("PC");
    // One that takes the place of another finds what that has on the PC. And one that is opened beside another leaves everything to that.
    if std::env::args().nth(1).as_deref() != Some(TAKES_OVER) && said("H3VR2_COOP_AGAIN").is_none() && Own::new(PathBuf::new()).is_the_only_one(&Places::below(&folder)) {
        empties(&folder);
    }
    let mut setup = pc(h, &folder);
    *LANGUAGES.lock().unwrap() = said("H3VR2_COOP_LANGUAGES").unwrap_or_default();
    setup.languages = Box::new(|| LANGUAGES.lock().unwrap().split_whitespace().map(String::from).collect());
    setup.own = Own::new(std::env::current_exe().expect("this program"));
    if said("H3VR2_COOP_STILL").is_some() && std::env::args().nth(1).as_deref() != Some(TAKES_OVER) {
        setup.places.let_the_window_move(false);
    }
    if let (Some(repository), Some(key)) = (said("H3VR2_COOP_GITHUB"), said("H3VR2_COOP_KEY")) {
        setup.github = Arc::new(GitHub::new(&repository, &key, "=http", setup.places.passing()));
    }
    let server = Server::of(NEWEST);
    let (all, whole) = (server.apk.clone(), server.opens());
    let get: Box<Get> = Box::new(move |name, to, most, size, r| {
        if *NO_NETWORK.lock().unwrap() {
            return Err("curl: (6) Could not resolve host: pkgs.tailscale.com".into());
        }
        // The app comes as slowly as 108 MB at 10 MB a second.
        for n in (1..=50).filter(|_| name.ends_with(".apk")) {
            r.go_on()?;
            size.store(all.len() as u64, Ordering::Relaxed);
            fs::write(to, &all[..all.len() * n / 50]).map_err(|e| e.to_string())?;
            std::thread::sleep(std::time::Duration::from_secs_f64(0.2 / faster));
        }
        whole(name, to, most, size, r)
    });
    setup.tailscale = Arc::new(Tailscale::new(setup.places.passing(), apk::tailscales_certificate(), get));
    setup.right = Right { apk: Exact { sha256: sha256_of(&apk::store(BUILD)), size: apk::store(BUILD).len() as u64 }, data: Exact { sha256: SHA256_OF_LARGE_DATA.into(), size: DATA_SIZE } };
    #[cfg(feature = "venture")]
    {
        setup.venture = Arc::new(META.get_or_init(|| super::meta::Meta::as_large_as_the_real_one(faster)).venture(&setup.places));
        setup.fetches = Some(setup.venture.clone());
    }
    setup
}

/// Brings the headset into this state, as if all of that had happened to it before, at another PC.
fn becomes(h: &Arc<Pretend>, state: &str) -> Option<()> {
    STATES.contains(&state).then_some(())?;
    let quick = Pretend::new();
    let build = match state {
        "other-build" | "two-saves-more" => 200733,
        "later-version" | "later-save" | "newest-save" | "newest-run" | "all-at-once" => apk::LATER,
        _ => BUILD,
    };
    quick.installs_with_data(build, data());
    quick.opens_and_quits();
    if !["no-save", "foreign-new"].contains(&state) {
        quick.inside().saves(&a_save());
    } else {
        quick.inside().storage.remove(crate::paths::FILES);
    }
    let elsewhere = apk::folder().join("another PC");
    let _ = fs::remove_dir_all(&elsewhere);
    let setup = pc(&quick, &elsewhere);
    let does = |what: Wanted, stops_at_the_wait: bool| {
        let own: Arc<Mutex<Option<Report>>> = Arc::default();
        let (inner, player) = (own.clone(), quick.clone());
        let r = Report::new(move |e| match (e, inner.lock().unwrap().as_ref()) {
            (Event::Ask { .. }, Some(r)) => r.answer(true),
            (Event::Wait { .. }, Some(r)) if stops_at_the_wait => r.stop(),
            (Event::Wait { .. }, _) => player.does_what_is_wanted(),
            _ => {}
        });
        *own.lock().unwrap() = Some(r.clone());
        job::run(&setup, &Job { what, name: "Ada".into(), typed: true, chosen: None, tailscale: false, folder: None, meta: false, goes_on: false, target: String::new() }, &r);
        *own.lock().unwrap() = None; // the two would hold each other for ever
    };
    match state {
        "later-save" => {
            let mut save = a_save();
            save.insert("SaveData/Profile0/footlong.base/Inventory.json.gz".into(), saved(1, "his stash", &[0]));
            quick.inside().saves(&save);
        }
        "newest-save" | "newest-run" | "all-at-once" => {
            let mut save = a_save();
            let run = if state != "newest-save" { serde_json::json!({ "seed": 7 }) } else { serde_json::Value::Null };
            save.insert("SaveData/Profile0/footlong.base/FacilityRunInProgress.json.gz".into(), packed(&serde_json::json!({ "Version": 1, "Data": { "run": run } })));
            save.insert("SaveData/Profile0/footlong.base/MeatmasGifts2026.json.gz".into(), saved(0, "opened", &[]));
            quick.inside().saves(&save);
            if state == "all-at-once" {
                quick.inside().keeps_a_part_for_itself();
                quick.inside().other_accounts = 2;
            }
        }
        "cant-be-read" => quick.inside().keeps_a_part_for_itself(),
        "nothing-can-be-read" => quick.inside().keeps_all_for_itself(),
        "other-account" => quick.inside().other_accounts = 2,
        "store-no-data" => _ = quick.inside().storage.remove(DATA),
        "open" => _ = quick.opens_the_game(),
        "full" => {
            let used = quick.inside().storage.used();
            quick.inside().capacity = used + (1500 << 20);
        }
        "missing" => quick.inside().takes_the_game_away(),
        "only-others" => {
            quick.inside().takes_the_game_away();
            quick.inside().other_accounts = 1;
        }
        "foreign" | "foreign-new" => quick.inside().lay(apk::foreign()),
        "old-tailscale" => quick.inside().lays_tailscale(apk::tailscale("1.104.7")),
        "newest-tailscale" => quick.inside().lays_tailscale(apk::tailscale(NEWEST)),
        "other-tailscale" => quick.inside().lays_tailscale(apk::tailscale_of_somebody_else("1.104.7")),
        "modded" | "old-mod" | "newer-mod" | "turned-off" | "no-data" | "save-waits" | "never-opened" => {
            does(Wanted::Install, false);
            quick.plays();
            let mut inside = quick.inside();
            inside.puts(&format!("{LOGS}/0001_2026-12-25_21-00.log"), b"co-op mod, pretended\ntold: Ada has joined.\n");
            inside.puts(SETTINGS, b"name=Ada\nlast_host=100.64.1.2\nown_body=off\n");
            if state == "old-mod" {
                inside.puts(LIBRARY, b"an older mod\x000.0.9\0");
            }
            if state == "newer-mod" {
                inside.puts(LIBRARY, b"a later mod\x009.8.7\0");
            }
            if state == "turned-off" {
                inside.puts(OFF, b"");
            }
            if state == "no-data" {
                inside.storage.remove(DATA);
            }
            if state == "never-opened" {
                inside.never_opened = 1;
            }
            drop(inside);
            if state == "save-waits" {
                does(Wanted::Restore, true);
            }
        }
        "cut-off-no-data" => {
            quick.goes_wrong("cp '/data/local/tmp", Fault::Refuse("the cable is out"));
            does(Wanted::Install, false);
            quick.inside().storage.remove(DATA_COPY);
        }
        "cut-off" | "cut-off-empty" | "two-saves" | "two-saves-more" => {
            quick.goes_wrong("pm install", Fault::None);
            quick.goes_wrong("pm install", Fault::Refuse("the cable is out"));
            does(Wanted::Install, false);
            if state == "cut-off-empty" {
                quick.inside().storage.remove(DATA_COPY);
                quick.inside().storage.remove(MODDED_APK);
            }
            if state.starts_with("two-saves") {
                quick.installs_with_data(build, data());
                quick.plays();
            }
            if state == "two-saves-more" {
                quick.inside().other_accounts = 2;
            }
        }
        _ => {}
    }
    let mut new = quick.inside().clone();
    new.forget_what_was();
    // The version that the mod needs can come from the PC. Then nobody has to keep its data on the headset, but for those of an exchange that goes on.
    if (new.build() != Some(BUILD) || state == "cut-off-no-data") && !new.storage.exists(DATA_COPY) {
        new.has_on_a_pc(SHA256_OF_LARGE_DATA);
    }
    let mut inside = h.inside();
    new.pcs = inside.pcs.clone();
    *inside = new;
    Some(())
}

/// Of both versions, one of which nobody knows the version, one from before an exchange, one that a new game has begun, one that he has called something himself, and one
/// that is not whole.
fn copies_of_the_save(saves: &std::path::Path) -> std::io::Result<usize> {
    let (old, new) = ("This save is from version 20261115D of the game, build 200522.\r\n", "This save is from version 20261221A of the game, build 200609.\r\n");
    let gone = "This is the save as it was when this program exchanged the game.\r\n";
    let new_game = "This was in the original game when it had been opened once, before your own save went back into it.\r\n";
    let missing = "The headset didn't let these parts of the save be read, so they are not in this copy:\r\nSaveData/Profile1/footlong.base/Stores.json.gz\r\n";
    let all = [
        ("2026-12-26 18.20.11 (20261115D)", old.to_string()),
        ("2026-12-26 17.31.55 (20261115D)", format!("{old}{new_game}")),
        ("2026-12-26 16.05.02 (20261221A)", format!("{new}{gone}")),
        ("2026-12-26 15.43.06", old.to_string()),
        ("2026-12-24 21.10.40 (20261221A)", format!("{new}{missing}")),
        ("2026-12-01 09.00.00", String::new()),
        ("before the big fight", old.to_string()),
    ];
    for (name, says) in &all {
        let folder = saves.join(name);
        for (file, bytes) in a_save().into_iter().take(if says.contains(new_game) { 1 } else { usize::MAX }) {
            fs::create_dir_all(folder.join(&file).parent().unwrap())?;
            fs::write(folder.join(&file), bytes)?;
        }
        if !says.is_empty() {
            fs::write(folder.join("game-version.txt"), says)?;
        }
    }
    Ok(all.len())
}

impl Pace {
    fn of_a_real_one(faster: f64) -> Self {
        Pace { call: 0.06 / faster, bytes_over_the_cable: 33e6 * faster, bytes_inside: 400e6 * faster }
    }
}

impl Screen {
    fn free(width: f64, height: f64, scale: f64) -> Self {
        Screen { left: 0, top: 0, width: width as u32, height: height as u32, scale }
    }
}

/// What stands around the window, when somebody has said something else about it than what is there.
#[derive(Default)]
struct Pretended {
    screen: Option<Screen>,
    /// In the page. Some(None): elsewhere.
    pointer: Option<Option<(f64, f64)>>,
    /// Which folder he picks the next time that he is asked for one.
    folder: Option<PathBuf>,
    /// What he has been asked for a folder with, and what would have been opened.
    noted: Vec<String>,
}

static AROUND: Mutex<Pretended> = Mutex::new(Pretended { screen: None, pointer: None, folder: None, noted: Vec::new() });

fn aside() -> bool {
    std::env::var_os("H3VR2_COOP_ASIDE").is_some()
}

pub fn screen() -> Option<Screen> {
    AROUND.lock().unwrap().screen
}

pub fn pointer() -> Option<Option<(f64, f64)>> {
    AROUND.lock().unwrap().pointer.or(aside().then_some(None))
}

/// Beside the screen no dialog opens. None: he is really asked.
pub fn picks(title: &str, begins: Option<&PathBuf>) -> Option<Option<PathBuf>> {
    let mut around = AROUND.lock().unwrap();
    around.noted.push(format!("asked: {title} {}", begins.map_or(String::new(), |b| b.display().to_string())));
    let picked = around.folder.take();
    drop(around);
    if aside() {
        std::thread::sleep(std::time::Duration::from_millis(250)); // until a real one is there it takes some time as well
    }
    (aside() || picked.is_some()).then_some(picked)
}

/// Beside the screen nothing opens either.
pub fn only_notes(what: &str) -> bool {
    AROUND.lock().unwrap().noted.push(format!("opened: {what}"));
    aside()
}

/// Goes into the page of a window that somebody tries by hand: a list, above the sheet, of what can be done to the headset.
pub const BY_HAND: &str = r#"addEventListener("DOMContentLoaded", async () => {
  const list = document.createElement("select"), { invoke } = window.__TAURI__.core, more = "unplug plug-in nothing asks silent several game-opens game-quits game-from-the-store copies no-network network report".split(" ");
  list.className = "hull"; list.ariaLabel = "The pretend headset";
  Object.assign(list.style, { left: "60px", top: "60px", zIndex: 99, pointerEvents: "auto" });
  for (const what of ["the pretend headset", ...more, ...(await invoke("pretend", { what: "" })).split(", ")]) list.add(new Option(what));
  list.onchange = async () => { console.log(list.title = await invoke("pretend", { what: list.value })); };
  document.body.append(list);
});"#;

/// What the page can tell the headset and the player in it. Returns what has come of it.
#[tauri::command(async)]
pub fn pretend(app: tauri::AppHandle, what: String) -> String {
    let h = headset();
    if becomes(h, &what).is_some() {
        return format!("the headset is in the state \"{what}\" now");
    }
    #[cfg(feature = "venture")]
    if what == "meta answers" {
        // The answer of its page has come, as far as the window has to do with that.
        app.state::<Arc<Setup>>().venture.is_wanted();
        return "the window comes to the front".into();
    }
    // "languages zh-TW ja": he has these on his PC from now on. "languages": none that matters.
    if let Some(all) = what.strip_prefix("languages") {
        *LANGUAGES.lock().unwrap() = all.into();
        return format!("the PC has the languages{all}");
    }
    // "mod-is C:\...": the library of an earlier version lies in this folder, and the coop.cfg that a player has with it. Both are on the headset from now on.
    if let Some(folder) = what.strip_prefix("mod-is ").map(PathBuf::from) {
        let laid = [("libh3vr2-coop.so", LIBRARY), ("coop.cfg", SETTINGS)].into_iter().try_for_each(|(file, to)| fs::read(folder.join(file)).map(|bytes| h.inside().puts(to, &bytes)));
        return laid.map_or_else(|e| e.to_string(), |_| "that mod is on the headset".into());
    }
    // "apk-in-a-folder later": only an APK, and which one: the store's of a later version ("later") or of the right one ("right"), that one damaged, half of it, one that is modded, one that somebody
    // else has signed, or that of another app. Returns where.
    if let Some(which) = what.strip_prefix("apk-in-a-folder ") {
        let right = || apk::store(BUILD);
        let bytes = match which {
            "later" => apk::store(apk::LATER),
            "right" => right(),
            "damaged" => right().iter().enumerate().map(|(n, b)| if n == 9_000 { b ^ 1 } else { *b }).collect(),
            "half" => right()[..right().len() / 2].to_vec(),
            "modded" => crate::game::modded(&right(), &apk::key()).expect("a modded one").apk,
            "foreign" => apk::foreign(),
            "another-app" => apk::other_app(),
            _ => return format!("nobody knows an APK \"{which}\""),
        };
        let folder = apk::folder().join("PC").join("Games").join(format!("APK {which}"));
        let made = fs::create_dir_all(&folder).and_then(|_| fs::write(folder.join("game.apk"), bytes));
        return made.map_or_else(|e| e.to_string(), |_| folder.display().to_string());
    }
    // "came 0.55": so much of the game has come at an earlier time.
    #[cfg(feature = "venture")]
    if let Some(part) = what.strip_prefix("came ").and_then(|p| p.parse().ok()) {
        META.get().inspect(|m| m.has_brought(part));
        return format!("{part} of the game is on the PC");
    }
    #[cfg(feature = "venture")]
    if let Some(state) = what.strip_prefix("meta ") {
        let is_one = META.get().and_then(|m| m.becomes(state)).is_some();
        return if is_one { format!("Meta is in the state \"{state}\" now") } else { format!("one of {}", super::meta::STATES.join(", ")) };
    }
    if let Some((what, more)) = what.split_once(' ') {
        let numbers: Vec<f64> = more.split(' ').filter_map(|n| n.parse().ok()).collect();
        match (what, &numbers[..]) {
            // How many points of it are free, and its scale.
            ("screen", &[width, height, scale]) => {
                AROUND.lock().unwrap().screen = Some(Screen::free(width, height, scale));
                app.get_webview_window("main").inspect(crate::frame::fit);
            }
            // What Windows says when the window comes to a screen with another scale. Nothing else says it here.
            ("comes-to-screen", &[width, height, scale]) => {
                AROUND.lock().unwrap().screen = Some(Screen::free(width, height, scale));
                let _ = app.get_webview_window("main").map(|w| {
                    let said_to = w.clone();
                    w.run_on_main_thread(move || {
                        let Ok(id) = said_to.hwnd() else { return };
                        let dpi = (96.0 * scale) as usize;
                        let place = RECT { left: -4000, top: 0, right: -4000 + (PAGE.0 * scale) as i32, bottom: (PAGE.1 * scale) as i32 };
                        unsafe { SendMessageW(id.0, WM_DPICHANGED, dpi | dpi << 16, &raw const place as isize) };
                    })
                });
            }
            // From now on so many times faster than a real one.
            ("pace", &[faster]) => *h.pace.lock().unwrap() = Some(Pace::of_a_real_one(faster)),
            ("pointer", &[x, y]) => AROUND.lock().unwrap().pointer = Some(Some((x, y))),
            ("picks", _) => AROUND.lock().unwrap().folder = Some(more.into()),
            _ => return format!("nobody knows \"{what}\""),
        }
        return format!("{what}: {more}");
    }
    let connected = |c: Connected| {
        let mut inside = h.inside();
        (inside.connected, inside.cable_is_out) = (c, false);
        format!("{c:?}")
    };
    match &what[..] {
        "unplug" => {
            h.inside().cable_is_out = true;
            "the cable is out".into()
        }
        // In the middle of whatever is said to the headset next.
        "unplug-at-the-next-call" => {
            let mut inside = h.inside();
            inside.pull_at = Some((inside.calls.len() + 1, Moment::Middle));
            "the cable comes out at the next call".into()
        }
        "plug-in" => {
            h.inside().pull_at = None;
            connected(Connected::Headset)
        }
        "nothing" => connected(Connected::Nothing),
        "asks" => connected(Connected::Unauthorized),
        "silent" => connected(Connected::Offline),
        "several" => connected(Connected::TwoHeadsets),
        "phone" => connected(Connected::PhoneOnly),
        "starting" => connected(Connected::Starting),
        "game-opens" => format!("{:?}", h.opens_the_game()),
        "game-quits" => {
            h.does(Deed::Quit);
            "the game is closed".into()
        }
        "game-plays" => format!("{:?}", h.plays()),
        "game-from-the-store" => {
            h.installs_with_data(BUILD, data());
            "the game is installed from the store".into()
        }
        // As somebody has it who has kept the store's files. Returns where.
        "game-in-a-folder" => {
            let folder = apk::folder().join("PC").join("Games").join("H3VR2");
            let data = folder.join("obb").join(DATA_FILE);
            let large = || {
                let mut file = File::create(&data)?;
                takes_no_room(&file);
                file.write_all(FIRST_BYTES).and_then(|_| file.set_len(DATA_SIZE))
            };
            let made = fs::create_dir_all(folder.join("obb")).and_then(|_| fs::write(folder.join("game.apk"), apk::store(BUILD))).and_then(|_| large());
            made.map_or_else(|e| e.to_string(), |_| folder.display().to_string())
        }
        // Some copies of his save on this PC, each with something else to say about it.
        "copies" => copies_of_the_save(&app.state::<Arc<Setup>>().places.saves()).map_or_else(|e| e.to_string(), |n| format!("{n} copies are on the PC")),
        "no-network" => {
            *NO_NETWORK.lock().unwrap() = true;
            "nothing can be fetched".into()
        }
        "network" => {
            *NO_NETWORK.lock().unwrap() = false;
            "everything can be fetched".into()
        }
        // For whoever wants to know how it has gone.
        "report" => {
            let inside = h.inside();
            format!("{} calls. What should not have happened: {:?}. Written into the game's folder: {:?}", inside.calls.len(), inside.wrong, inside.written_into_the_game)
        }
        // His save as a whole, in one sum, and his coop.cfg.
        "his" => {
            let inside = h.inside();
            let save: Vec<u8> = inside.save_bytes().iter().flat_map(|(name, bytes)| format!("{name} {}\n", sha256_of(bytes)).into_bytes()).collect();
            let settings = inside.storage.file(SETTINGS).map(|f| String::from_utf8_lossy(&f.bytes).into_owned());
            serde_json::json!({ "save": sha256_of(&save), "settings": settings }).to_string()
        }
        "noted" => std::mem::take(&mut AROUND.lock().unwrap().noted).join("\n"),
        "" => STATES.join(", "),
        _ => format!("the pretend headset does not know \"{what}\""),
    }
}
