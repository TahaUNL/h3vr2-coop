//! The window. It decides nothing itself: it hands on what the page asks for, and tells the page what the work says. What the two have agreed on is in the
//! README under "Between the page and the program".

use crate::copies::{self, Copy, Shown};
use crate::folder::{self, Shown as Game};
use crate::frame::{self, Frame};
use crate::job::{self, Job, Wanted};
use crate::look::{self, Seen};
use crate::mod_files;
use crate::parts::LICENCES;
use crate::release;
use crate::report::{Event, Report, without_his_name};
use crate::setup::Setup;
use crate::shapes::{InTheField, Judged, Shapes};
use crate::system;
use crate::update::Before;
use crate::{files, game};
use serde::Serialize;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::Duration;
use tauri::{AppHandle, Emitter, Manager, PhysicalPosition, RunEvent, State, WebviewUrl, WebviewWindow, WebviewWindowBuilder, WindowEvent};
use tauri_plugin_dialog::DialogExt;

#[derive(Default)]
struct Now {
    /// The work that is going on, if any.
    work: Mutex<Option<Report>>,
    /// The page looks at the headset.
    look: Mutex<Option<Report>>,
    /// The window goes when that has ended.
    leaving: AtomicBool,
    /// He is asked for a folder: a second dialog would lie on the first one, and ask him the same.
    picks: Mutex<()>,
    /// What the last work has made.
    result: Mutex<Option<PathBuf>>,
    /// What the program's own log says last about the first page.
    noted: Mutex<String>,
}

impl Now {
    /// The new version has the headset for itself. A look that is still going on is ended, and that takes a moment.
    fn looks_no_more(&self) {
        for _ in 0..200 {
            match &*self.look.lock().unwrap() {
                Some(r) => r.stop(),
                None => return,
            }
            thread::sleep(Duration::from_millis(50));
        }
    }
}

type Around<'a> = State<'a, Arc<Setup>>;

#[derive(Serialize)]
struct Start {
    version: String,
    /// The name that he has typed the last time. Empty: there is none.
    name: String,
    /// Where "Create files only" puts them.
    target: PathBuf,
    /// What the version before has handed over, when this one has just taken its place.
    before: Option<Before>,
    /// The version of the game that the mod needs.
    needs: &'static str,
    /// The version of the tool with which this program fetches the game from Meta. None: it can't.
    venture: Option<&'static str>,
    /// False: he has stopped the animations, at this start or at an earlier one.
    moves: bool,
}

#[tauri::command]
fn start(setup: Around, before: State<Option<Before>>) -> Start {
    Start { version: release::mine().to_string(), name: mod_files::typed_before(&setup.places), target: setup.places.target(), before: before.inner().clone(), needs: game::VERSION, venture: fetches_with(), moves: setup.places.window_moves() }
}

fn fetches_with() -> Option<&'static str> {
    #[cfg(feature = "venture")]
    return Some(crate::venture::TOOL);
    #[cfg(not(feature = "venture"))]
    None
}

/// The first time a large file has to come from the headset. How far that is comes as the event "reading".
#[derive(Serialize, Clone)]
struct Reading {
    part: f64,
    text: String,
}

#[tauri::command(async)]
fn look(app: AppHandle, setup: Around, now: State<Now>) -> Seen {
    let r = Report::looking(move |part, text| _ = app.emit("reading", Reading { part, text: format!("Reading the game, {text}") }));
    *now.look.lock().unwrap() = Some(r.clone());
    let seen = look::seen(&setup, &r);
    *now.look.lock().unwrap() = None;
    notes_what_is_seen(&setup, &now, &seen);
    if seen.headset == "there" {
        setup.tailscale.ask_once();
    }
    seen
}

/// The first page says something else than before: that is noted. His name in the game never is.
fn notes_what_is_seen(setup: &Setup, now: &Now, seen: &Seen) {
    setup.log.knows(&seen.name);
    let the_mod = seen.the_mod.as_ref().map_or("none".into(), |m| format!("{}{}{}", m.version, if m.current { "" } else { ", not ours" }, if m.off { ", turned off" } else { "" }));
    let build = seen.build.map_or("unknown".into(), |b| b.to_string());
    let line = match seen.headset {
        "there" => format!("the page: {}, game {}, build {build}, mod {the_mod}. {} {}", seen.model, seen.game, seen.says, seen.older.as_ref().map_or("", |o| &o.text)),
        other => format!("the page: headset {other}. {}", seen.says),
    };
    let mut last = now.noted.lock().unwrap();
    if *last != line {
        setup.log.line(line.trim_end());
        *last = line;
    }
}

/// What he copies out of the window goes to somebody else: it says as little about him as the program's own log.
#[tauri::command]
fn clean(setup: Around, text: String) -> String {
    setup.log.clean(&text)
}

/// What is known of the headset without asking it anything: at the end of a work what that has left there. None: the page has to look.
#[tauri::command]
fn known(setup: Around) -> Option<Seen> {
    setup.seen.lock().unwrap().clone()
}

/// The build of the game that is on the headset now, or was when somebody has looked last.
fn build_there(setup: &Setup) -> Option<u32> {
    setup.seen.lock().unwrap().as_ref().and_then(|s| s.build)
}

/// The copies of his save on this PC, the newest first.
#[tauri::command(async)]
fn copies(setup: Around) -> Vec<Copy> {
    copies::all(&setup.places.saves(), build_there(&setup))
}

/// Which copy he means with this folder, or why there is none.
#[tauri::command(async)]
fn copy_in(setup: Around, folder: String) -> Shown {
    copies::look_at(&folder_of(&folder), build_there(&setup))
}

/// `chosen`: whose shapes he has chosen by hand for the Chinese signs in it.
#[tauri::command]
fn judge_name(setup: Around, name: String, typed: bool, chosen: Option<Shapes>) -> Judged {
    mod_files::judged(&setup, &InTheField { name: &name, typed, chosen })
}

#[derive(Serialize)]
struct InFolder {
    fits: bool,
    /// It is the store's copy, but not what files can be made of: so the right version can come from Meta.
    is_shown: bool,
    says: String,
}

/// He can also name a file in it, or drop one onto the window.
fn folder_of(named: &str) -> PathBuf {
    let path = PathBuf::from(named.trim().trim_matches('"'));
    if path.is_file() { path.parent().map_or(path.clone(), Path::to_path_buf) } else { path }
}

/// `exact`: only the version that the mod needs will do, because it goes onto the headset.
#[tauri::command(async)]
fn look_in(setup: Around, folder: String, target: String, exact: Option<bool>) -> InFolder {
    let (path, mut is_shown) = (folder_of(&folder), false);
    let (fits, says) = if path.as_os_str().is_empty() {
        let any = exact != Some(true) && setup.fetches.is_some();
        (false, if any { "Choose the folder with the APK of the game that you have bought. Any version will do." } else { "Choose the folder with the APK and the data of the game that you have bought." }.into())
    } else if !path.is_absolute() || !path.is_dir() {
        (false, "There is no such folder.".into())
    } else if exact == Some(true) {
        match folder::exact(&path, Path::new(&target), &setup.maker, &setup.right) {
            Ok(_) => (true, format!("Version {} of the game is there.", game::VERSION)),
            Err(e) => (false, e),
        }
    } else {
        match folder::find(&path, Path::new(&target), &setup.maker) {
            Ok(Game::Whole(_)) => (true, "The game's APK and its data are there.".into()),
            Ok(Game::ButNotThat(says)) => {
                is_shown = true;
                (false, says)
            }
            Err(e) => (false, e),
        }
    };
    InFolder { fits, is_shown, says: without_his_name(&says) }
}

/// `into`: he picks where something goes, and gets the folder of this program inside the one that he has picked. `saves`: he picks a copy of his save, and
/// begins where they are.
#[tauri::command(async)]
fn pick(window: WebviewWindow, setup: Around, now: State<Now>, title: String, into: Option<bool>, saves: Option<bool>) -> Option<PathBuf> {
    let _only_one = now.picks.try_lock().ok()?;
    let begins = setup.places.saves();
    let folder = ask_for_a_folder(&window, &title, (saves == Some(true) && begins.is_dir()).then_some(&begins))?;
    Some(if into == Some(true) { setup.places.inside(&folder) } else { folder })
}

fn ask_for_a_folder(window: &WebviewWindow, title: &str, begins: Option<&PathBuf>) -> Option<PathBuf> {
    #[cfg(feature = "pretend")]
    if let Some(folder) = crate::pretend::window::picks(title, begins) {
        return folder;
    }
    let dialog = window.dialog().file().set_parent(window).set_title(title);
    let dialog = if let Some(folder) = begins { dialog.set_directory(folder) } else { dialog };
    dialog.blocking_pick_folder()?.into_path().ok()
}

/// Begins a work, unless something is wrong with it or another one is going on; then it says what.
#[tauri::command]
fn begin(app: AppHandle, setup: Around, now: State<Now>, mut job: Job) -> Option<String> {
    job.folder = job.folder.map(|f| folder_of(&f).display().to_string());
    if let Some(trouble) = job.trouble() {
        return Some(trouble.into());
    }
    let (teller, log) = (app.clone(), setup.log.clone());
    let report = Report::noted(move |event| _ = teller.emit("said", event), move |event| log.event(event));
    {
        let mut work = now.work.lock().unwrap();
        if work.is_some() {
            return Some("Something else is still being done.".into());
        }
        *work = Some(report.clone());
    }
    setup.log.knows(&job.name);
    let more = [(job.folder.is_some(), "out of a folder"), (job.meta, "from Meta"), (job.tailscale, "with Tailscale")];
    setup.log.line(&format!("begins: {:?} {}", job.what, more.iter().filter(|(is_so, _)| *is_so).map(|(_, what)| *what).collect::<Vec<_>>().join(", ")));
    let setup = setup.inner().clone();
    thread::spawn(move || {
        let now = app.state::<Now>();
        if job.what == Wanted::Update {
            now.looks_no_more();
        }
        let (end, result) = job::run_and_look(&setup, &job, &report);
        if setup.own.has_gone() {
            return app.exit(0); // the window of the new version stands
        }
        *now.result.lock().unwrap() = result;
        *now.work.lock().unwrap() = None;
        report.tell(end); // not before: the page can begin the next work at once
        if now.leaving.load(Ordering::Relaxed) {
            app.exit(0);
        }
    });
    None
}

fn to_the_work(now: &Now, what: impl FnOnce(&Report)) {
    if let Some(r) = &*now.work.lock().unwrap() {
        what(r);
    }
}

/// He has stopped the animations of the window, or wants to see them again.
#[tauri::command]
fn moves(setup: Around, on: bool) {
    setup.places.let_the_window_move(on);
}

/// What stands in the page while the program gets a newer version of itself: that one goes on with it.
#[tauri::command]
fn entered(setup: Around, all: serde_json::Value) {
    setup.own.hands_over.lock().unwrap().entered = all;
}

#[tauri::command]
fn answer(setup: Around, now: State<Now>, yes: bool) {
    setup.log.line(if yes { "answer: yes" } else { "answer: no" });
    to_the_work(&now, |r| r.answer(yes));
}

#[tauri::command]
fn stop(setup: Around, now: State<Now>) {
    setup.log.line("Stop was pressed");
    to_the_work(&now, Report::stop);
}

/// Stops the work, and closes the window when that has put away what is unfinished.
#[tauri::command]
fn leave(app: AppHandle, now: State<Now>) {
    now.leaving.store(true, Ordering::Relaxed);
    match &*now.work.lock().unwrap() {
        Some(r) => r.stop(),
        None => app.exit(0),
    }
}

// ---------------------------------------------------------------------------- the window itself

/// `close` is what the X of a window with a frame does: when something is being done the page is asked first (below, `CloseRequested`).
#[tauri::command]
fn window(window: WebviewWindow, setup: Around, frame: State<Arc<Frame>>, what: String) {
    let _ = match &what[..] {
        "ready" => {
            frame.show(&window);
            Ok(stands(window.app_handle()))
        }
        "minimise" => window.minimize(),
        "close" => window.close(),
        "whole" => Ok(frame::whole(&window, setup.places.window_moves())),
        _ => Ok(()),
    };
}

/// The window is there, with everything on it. Now the version before can go, if there is one, and whatever it has left; and GitHub is asked for the next one.
fn stands(app: &AppHandle) {
    let setup = app.state::<Arc<Setup>>().inner().clone();
    if !setup.own.stands(app.state::<Option<Before>>().is_some()) {
        return;
    }
    let teller = app.clone();
    setup.github.ask_once(move |version| _ = teller.emit("said", Event::News { version: version.to_string() }));
    thread::spawn(move || {
        // Its browser needs some seconds to end. What is still there then goes at the next start.
        for _ in 0..60 {
            if setup.own.clean_up(&setup.places) {
                break;
            }
            thread::sleep(Duration::from_millis(500));
        }
    });
}

#[tauri::command]
fn outline(frame: State<Arc<Frame>>, boxes: Vec<[f64; 4]>) {
    frame.outline(boxes);
}

/// Meta's own page about developer mode.
pub const DEVELOPER_MODE: &str = "https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/";

#[tauri::command]
fn open(setup: Around, now: State<Now>, what: String) {
    #[cfg(feature = "pretend")]
    if crate::pretend::window::only_notes(&what) {
        return;
    }
    match &what[..] {
        "saves" => {
            let folder = setup.places.saves();
            if fs::create_dir_all(&folder).is_ok() {
                system::open(folder);
            }
        }
        // A file is shown in its folder.
        "result" => match now.result.lock().unwrap().as_ref() {
            Some(file) if file.is_file() => system::show_in_folder(file),
            Some(folder) => system::open(folder),
            None => {}
        },
        "licences" => {
            if files::write(&setup.places.licences(), LICENCES.bytes()).is_ok() {
                system::open(setup.places.licences());
            }
        }
        "developer-mode" => system::open(DEVELOPER_MODE),
        "news" => system::open(setup.github.page()),
        "releases" => system::open(setup.github.all_releases()),
        #[cfg(feature = "venture")]
        "venture" => system::open(crate::venture::ITS_PAGE),
        _ => {}
    }
}

/// How the browser in the window is started. The page comes out of this program, so the browser needs nobody. By itself it would ask Microsoft for settings,
/// with a number that is always the same on one PC, and a minute later fetch newer parts of itself. It is told to leave both; and whatever a later one may
/// want finds no way to the network. The features are those that Tauri switches off when it is told nothing.
const BROWSER: &str = r#"--disable-features=msWebOOUI,msPdfOOUI,msSmartScreenProtection --disable-background-networking --disable-component-update --no-proxy-server --host-resolver-rules="MAP * ~NOTFOUND""#;

/// What the program works with, and whether the window has to keep out of everybody's way.
fn around() -> (Setup, bool) {
    #[cfg(feature = "pretend")]
    return (crate::pretend::window::setup(), std::env::var_os("H3VR2_COOP_ASIDE").is_some());
    #[cfg(not(feature = "pretend"))]
    (Setup::real(), false)
}

/// `before`: this one has been started in the place of an earlier version. That one waits until this window stands, and says itself what is wrong if it does not.
pub fn open_window(before: Option<Before>) {
    let (setup, aside) = around();
    let setup = Arc::new(setup);
    let (own, takes_over) = (setup.clone(), before.is_some());
    let say = move |text: &str| if aside || takes_over && !own.own.has_come() { eprintln!("{text}") } else { system::message(text) };
    if takes_over {
        let next = setup.clone();
        thread::spawn(move || next.own.is_next(&next.places));
    } else if !setup.own.is_the_only_one(&setup.places) {
        return say("This program is open already.");
    }
    let took_over = if takes_over { ", in the place of an earlier version" } else { "" };
    setup.log.begins(&setup.places.own_logs(), &format!("installer {}, mod in it {}{took_over}. WebView2 {}", release::mine(), crate::parts::MOD_VERSION, tauri::webview_version().unwrap_or("is missing".into())));
    setup.log.knows(&mod_files::typed_before(&setup.places));
    let _ = fs::remove_dir_all(setup.places.passing());
    #[cfg(feature = "venture")]
    setup.venture.begins();
    // The window comes with WebView2, which Windows 11 has and most of Windows 10. Without it nothing would be seen at all.
    if tauri::webview_version().is_err() {
        return say(
            "This program needs Microsoft Edge WebView2, and this PC doesn't have it.\n\nInstall it from Microsoft's page and open this program again:\nhttps://developer.microsoft.com/microsoft-edge/webview2/",
        );
    }
    // Tauri gives up with a panic when the window cannot be made, and that would be the end without a word.
    let log = setup.log.clone();
    std::panic::set_hook(Box::new(move |e| {
        eprintln!("{e}");
        log.line(&format!("a mistake of this program: {e}"));
        if thread::current().name() == Some("main") {
            say(&format!("The window could not be opened. Restart the PC and try again. If it stays like that, report it with a picture of this message.\n\n{e}"));
        }
    }));
    let browser = setup.places.browser();
    let app = tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .manage(Now::default())
        .manage(Arc::new(Frame::default()))
        .manage(setup.clone())
        .manage(before.clone())
        .invoke_handler(tauri::generate_handler![
            start,
            look,
            known,
            clean,
            copies,
            copy_in,
            judge_name,
            look_in,
            pick,
            begin,
            entered,
            moves,
            answer,
            stop,
            leave,
            open,
            window,
            outline,
            #[cfg(feature = "pretend")]
            crate::pretend::window::pretend
        ])
        .setup(move |app| {
            let w = WebviewWindowBuilder::new(app, "main", WebviewUrl::default())
                .title("H3VR2 Co-op")
                .data_directory(browser)
                .additional_browser_args(BROWSER)
                .initialization_script(format!("window.finest = {}", frame::finest(app.handle())))
                .decorations(false)
                .transparent(true)
                .shadow(false)
                .resizable(false)
                .maximizable(false)
                .theme(Some(tauri::Theme::Light))
                .visible(false);
            #[cfg(feature = "pretend")]
            let w = if aside { w.focusable(false).skip_taskbar(true) } else { w.initialization_script(crate::pretend::window::BY_HAND) };
            let w = w.build()?;
            frame::fit(&w);
            frame::icons(&w);
            if let Some((x, y)) = before.and_then(|b| b.at) {
                w.set_position(PhysicalPosition::new(x, y))?;
                frame::fit(&w); // that can be another screen
            } else if aside {
                w.set_position(PhysicalPosition::new(-4000, 0))?
            } else {
                frame::settle(&w)
            }
            frame::watch(&w, &app.state::<Arc<Frame>>());
            #[cfg(feature = "venture")]
            app.state::<Arc<Setup>>().venture.comes_to_the_front(move || _ = w.unminimize().and_then(|_| if aside { Ok(()) } else { w.set_focus() }));
            Ok(())
        })
        .on_window_event(|window, event| match event {
            WindowEvent::CloseRequested { api, .. } => {
                let work = window.state::<Now>().work.lock().unwrap().clone();
                if let Some(r) = work {
                    api.prevent_close();
                    let _ = window.emit("closing", job::if_he_leaves(&window.state::<Arc<Setup>>(), &r));
                }
            }
            // Minimised it is far away from every screen, and nobody has put it there.
            WindowEvent::Moved(at) if at.x > -32000 => window.state::<Arc<Setup>>().own.hands_over.lock().unwrap().at = Some((at.x, at.y)),
            WindowEvent::Resized(_) => _ = window.get_webview_window("main").map(|w| window.state::<Arc<Frame>>().rests(&w)),
            // It has been drawn over to another screen. When this has been said, the window library sets the size that it thinks right; ours comes after that.
            WindowEvent::ScaleFactorChanged { .. } => {
                let window = window.get_webview_window("main");
                thread::spawn(move || window.map(|w| frame::fit(&w)));
            }
            _ => {}
        })
        .build(tauri::generate_context!())
        .expect("the window could not be opened");
    app.run(move |_, event| {
        // The new version has the folder for itself by then, and has put away what was left in it.
        if let RunEvent::Exit = event {
            setup.log.line("the window is closed");
        }
        if let RunEvent::Exit = event
            && !setup.own.has_gone()
        {
            #[cfg(feature = "venture")]
            setup.venture.ends();
            setup.cable.adb.leave();
            let _ = fs::remove_dir_all(setup.places.passing());
        }
    });
}
