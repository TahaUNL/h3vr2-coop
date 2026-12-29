//! The whole way with Venture's own tool, a real link, and real files: from the page to the two files of the game. Only Meta is made up: a server on this PC
//! (tests/meta.py), and a build of the tool that finds nobody but that one. Instead of a browser something here answers, and Windows brings that back.
//!
//! VENTURE_CLI_TEST: that build of the tool, and VENTURE_TESTS: the folder of its tests; both are made in venture/tests. `tests\unpackaged.ps1 real_tool`
//! runs them, one after the other. Minutes pass here in seconds, but only for this program: the tool waits as long as it does everywhere. Those whose names
//! begin with `long` take minutes because of that.

use super::the_link::{Made, behind, once_more, wait};
use super::what_he_reads::judge;
use super::{Folder, Told};
use crate::files;
use crate::game::{self, APP, APP_BUILD, DATA_FILE, PACKAGE};
use crate::pretend::apk;
use crate::report::{Event, Report, Stop};
use crate::venture::tool::{FRONT, NAME, Program, Running, Tool, VentureCli};
use crate::venture::{Clock, FETCH, HANGS, Parts, SIGN_IN, Venture, Wanted, words};
use serde_json::{Value, json};
use std::collections::HashSet;
use std::ffi::{OsStr, OsString};
use std::fs;
use std::io::{BufRead, BufReader, Lines, Write};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};

/// A minute in less than half a second, for the stories with long pauses. Not less: the page would expire before Windows has brought the answer.
const IN_SECONDS: f64 = 150.0;

const NEEDS: &str = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1";

fn said(name: &str) -> PathBuf {
    std::env::var_os(name).unwrap_or_else(|| panic!("{NEEDS}")).into()
}

/// The made-up Meta, in a process of its own.
struct Server {
    child: Child,
    talk: Mutex<(ChildStdin, Lines<BufReader<ChildStdout>>)>,
    port: u64,
    root: String,
    secrets: Vec<String>,
}

impl Server {
    fn with(apk: &Path, data: &Path) -> Arc<Self> {
        let here = Path::new(env!("CARGO_MANIFEST_DIR"));
        // Made anew by each run, and good for nothing but this server.
        let (script, certificates) = (here.join("tests/meta.py"), here.join("target").join(format!("certificates-{}", std::process::id())));
        let mut child = Command::new("python").arg(script).arg(said("VENTURE_TESTS")).arg(certificates).args([apk, data]).args([APP, APP_BUILD]).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
        let (input, mut lines) = (child.stdin.take().unwrap(), BufReader::new(child.stdout.take().unwrap()).lines());
        let first: Value = serde_json::from_str(&lines.next().unwrap().unwrap()).unwrap();
        let secrets = first["secrets"].as_array().unwrap().iter().map(|s| s.as_str().unwrap().to_string()).collect();
        Arc::new(Server { child, talk: Mutex::new((input, lines)), port: first["port"].as_u64().unwrap(), root: first["root"].as_str().unwrap().into(), secrets })
    }

    fn asks(&self, what: Value) -> Value {
        let mut talk = self.talk.lock().unwrap_or_else(|e| e.into_inner());
        writeln!(talk.0, "{what}").unwrap();
        talk.0.flush().unwrap();
        serde_json::from_str(&talk.1.next().unwrap().unwrap()).unwrap()
    }

    fn is(&self, what: Value) {
        self.asks(json!({ "set": what }));
    }

    /// What goes wrong with each kind of request: the next ones in their order, or "always".
    fn faults(&self, faults: Value) {
        self.asks(json!({ "set": { "faults": faults }, "forget": true }));
    }

    fn asked(&self) -> Vec<String> {
        let all = self.asks(json!({}));
        assert_eq!(all["unknown"], json!([]), "it was asked for something that nobody knows");
        all["asked"].as_array().unwrap().iter().map(|a| a.as_str().unwrap().to_string()).collect()
    }

    fn count(&self, kind: &str) -> usize {
        self.asked().iter().filter(|a| a.split(" from ").next() == Some(kind)).count()
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

/// What he does with the page, the how-manieth it is.
type Does = Box<dyn Fn(&Browser, &str, usize) + Send + Sync>;

struct Browser {
    server: Arc<Server>,
    scheme: String,
    does: Does,
    pages: Mutex<Vec<String>>,
}

impl Browser {
    fn opens(self: &Arc<Self>, page: &str) {
        let n = {
            let mut pages = self.pages.lock().unwrap();
            pages.push(page.into());
            pages.len()
        };
        let (it, page) = (self.clone(), page.to_string());
        thread::spawn(move || (it.does)(&it, &page, n));
    }

    fn right(&self, page: &str, size: usize) -> String {
        self.server.asks(json!({ "callback": page, "scheme": self.scheme, "size": size }))["address"].as_str().unwrap().into()
    }

    fn comes_back(&self, address: &str) {
        assert!(crate::tests::the_link::opens(address), "Windows does not know the link");
    }
}

/// The tool, and somebody who writes down what it is told.
struct Noting(VentureCli, Commands);
type Commands = Arc<Mutex<Vec<String>>>;

impl Tool for Noting {
    fn start(&self, words: &[&OsStr]) -> Result<Box<dyn Running>, Stop> {
        self.1.lock().unwrap().push(words.iter().map(|w| w.to_string_lossy()).collect::<Vec<_>>().join(" "));
        self.0.start(words)
    }

    fn close(&self) {
        self.0.close();
    }
}

struct World {
    server: Arc<Server>,
    commands: Commands,
    browser: Arc<Browser>,
    link: Made,
    before: (String, [Option<crate::venture::registry::Value>; 3]),
    his: super::the_link::Owner,
    offline: Arc<AtomicBool>,
    files: [PathBuf; 2],
    faster: f64,
    folder: Folder,
}

/// The APK and data, as the server hands them out.
fn small_files(folder: &Path) -> [PathBuf; 2] {
    let (apk, data) = (folder.join("game.apk"), folder.join("game.data"));
    fs::write(&apk, apk::store(game::BUILD)).unwrap();
    fs::write(&data, (0..9_000_000u32).map(|n| (n * 7 / 3) as u8).collect::<Vec<_>>()).unwrap();
    [apk, data]
}

fn he_signs_in() -> Does {
    Box::new(|b, page, _| b.comes_back(&b.right(page, 700)))
}

impl World {
    fn new() -> Self {
        Self::with(he_signs_in())
    }

    fn with(does: Does) -> Self {
        let folder = Folder::new();
        let files = small_files(&folder.0);
        Self::of(folder, files, does)
    }

    fn of(folder: Folder, files: [PathBuf; 2], does: Does) -> Self {
        let (server, link) = (Server::with(&files[0], &files[1]), Made::up());
        let his = link.owner("his");
        link.settles(&his, windows_sys::Win32::System::Registry::REG_SZ);
        let browser = Arc::new(Browser { server: server.clone(), scheme: link.scheme.clone(), does, pages: Mutex::default() });
        World { before: link.all(), server, commands: Commands::default(), browser, link, his, offline: Arc::default(), files, faster: 20.0, folder }
    }

    /// The names of players stand in the way to it, and no old alphabet of Windows has all of these letters.
    fn fetch(&self) -> PathBuf {
        self.folder.0.join("Çağrı Řehoř 名's").join("fetch")
    }

    fn venture(&self) -> Arc<Venture> {
        let (browser, offline) = (self.browser.clone(), self.offline.clone());
        venture(&self.fetch(), &self.link.scheme, self.server.port, &self.server.root, &self.files, self.faster, Box::new(move |page| browser.opens(page)), Box::new(move || !offline.load(Ordering::Relaxed)), self.commands.clone())
    }

    fn gets(&self) -> Told {
        self.gets_with(&self.venture(), |_, _| ())
    }

    /// `then` hears everything that he is told.
    fn gets_with(&self, v: &Venture, then: impl Fn(&Event, &Report) + Send + Sync + 'static) -> Told {
        let events = Arc::new(Mutex::new(Vec::new()));
        let own: Arc<Mutex<Option<Report>>> = Arc::default();
        let (heard, me) = (events.clone(), own.clone());
        let r = Report::new(move |e| {
            if let Some(r) = &*me.lock().unwrap() {
                then(&e, r);
            }
            heard.lock().unwrap().push(e);
        });
        *own.lock().unwrap() = Some(r.clone());
        r.plan(&[SIGN_IN, FETCH]);
        let come = v.get(&r);
        *own.lock().unwrap() = None;
        r.tell(match &come {
            Ok(_) => Event::Done { title: String::new(), next: vec![], open: None },
            Err(Stop::Say(text)) => Event::Failed { text: text.clone(), again: true },
            Err(Stop::Final(text)) => Event::Failed { text: text.clone(), again: false },
            Err(_) => Event::Stopped { text: "Stopped.".into(), again: false },
        });
        let told = Told { events: events.lock().unwrap().clone(), calls: vec![], result: come.ok() };
        assert!(judge(&told.events).is_empty(), "{:?}\n{}", judge(&told.events), told.story());
        told
    }

    /// The link as before, no account, no process, and nothing of it in what he reads or in what stays.
    fn nothing_is_left(&self, told: &Told) {
        assert!(wait(10, || running(&self.folder.0).is_empty()), "still running: {:?}", running(&self.folder.0));
        assert_eq!(self.link.all(), self.before, "the link");
        let left = files::below(&self.fetch()).unwrap_or_default();
        assert!(left.iter().all(|f| f.starts_with("game")), "{left:?}");
        let all = told.all();
        assert!(!all.to_lowercase().contains("paste") && !all.contains("oculus:"), "how to do it by hand: {}", told.story());
        for secret in &self.server.secrets {
            assert!(!all.contains(secret), "{secret}: {}", told.story());
            for f in &left {
                let bytes = fs::read(self.fetch().join(f)).unwrap();
                assert!(!bytes.windows(secret.len()).any(|w| w == secret.as_bytes()), "{secret} in {}", f.display());
            }
        }
        self.server.asked();
        assert!(!self.folder.0.join("never").exists());
    }

    fn has_the_game(&self, told: &Told) {
        told.is_done();
        let folder = self.fetch().join("game");
        let there = files::below(&folder).unwrap();
        for (name, right) in [(format!("{PACKAGE}.apk"), &self.files[0]), (DATA_FILE.to_string(), &self.files[1])] {
            let file = there.iter().find(|f| f.ends_with(&name)).unwrap();
            let sum = |f: &Path| files::sha256(f, &mut |_| Ok(())).unwrap();
            assert_eq!(sum(&folder.join(file)), sum(right));
        }
        self.nothing_is_left(told);
    }

    fn says(&self, told: &Told, begins: &str, again: bool) {
        assert!(told.sentence().starts_with(begins), "{begins}\n{}", told.story());
        assert_eq!(matches!(told.events.last(), Some(Event::Failed { again: true, .. })), again);
        self.nothing_is_left(told);
    }
}

#[allow(clippy::too_many_arguments)]
fn venture(fetch: &Path, scheme: &str, port: u64, root: &str, files: &[PathBuf; 2], faster: f64, browser: Box<dyn Fn(&str) + Send + Sync>, internet: Box<dyn Fn() -> bool + Send + Sync>, commands: Commands) -> Arc<Venture> {
    let exe = said("VENTURE_CLI_TEST");
    let sum = |f: &Path| files::sha256(f, &mut |_| Ok(())).unwrap();
    let wanted = |name: &str, f: &Path| Wanted { name: name.into(), size: fs::metadata(f).unwrap().len(), sha256: sum(f) };
    // The server of this run, and whatever would lead it elsewhere leads nowhere.
    let no_names = Path::new(root).with_file_name("no-names");
    let mut around: Vec<(OsString, OsString)> = [("COOP_TEST_PORT", &port.to_string()[..]), ("COOP_TEST_CA", root), ("COOP_TEST_NO_NAMES", &no_names.to_string_lossy())].map(|(n, v)| (n.into(), v.into())).into();
    around.extend(["HTTPS_PROXY", "HTTP_PROXY", "ALL_PROXY"].map(|n| (n.into(), "http://127.0.0.1:9".into())));
    let program = Program { sha256: sum(&exe), bytes: Box::new(move || fs::read(&exe).unwrap()), front: FRONT.map(String::from).into(), text: None, around };
    let parts = Parts {
        tool: Box::new(Noting(VentureCli::new(program, fetch.join("tool"), fetch.join("account")), commands)),
        way: Box::new(Made::of(scheme, fetch)),
        browser,
        internet,
        clock: Arc::new(Clock::faster(faster)),
        // Of this PC: the tool is not any faster here.
        hangs: HANGS.mul_f64(faster),
        files: [wanted(&format!("{PACKAGE}.apk"), &files[0]), wanted(DATA_FILE, &files[1])],
        maker: if files[0].ends_with("game.apk") { apk::certificate() } else { game::MAKER.into() },
        disk: files::disk,
    };
    Arc::new(Venture::new(fetch.into(), parts))
}

/// More than so much of the download is here.
fn is_at(e: &Event, much: f64) -> bool {
    matches!(e, Event::Part { part, text, .. } if *part > much && text.contains(" of "))
}

/// The programs that run out of this folder.
fn running(folder: &Path) -> Vec<u32> {
    let said = Command::new("powershell").args(["-NoProfile", "-Command", "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ExecutablePath)\" }"]).output().unwrap();
    String::from_utf8_lossy(&said.stdout).lines().filter(|l| l.contains(&*folder.to_string_lossy())).filter_map(|l| l.split(' ').next()?.parse().ok()).collect()
}

/// What one start of the download asks for before the first file.
const EACH_START: [&str; 8] = ["library", "who", "trials", "item", "history", "history", "details", "files-login"];

// ---------------------------------------------------------------- it goes well

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn it_goes_well() {
    let w = World::new();
    let told = w.gets();
    w.has_the_game(&told);
    println!("      asked: {:?}", w.server.asked());
    assert_eq!((w.server.count("link"), w.server.count("answer"), w.server.count("history")), (1, 1, 1));
    assert!(w.his.got().is_empty() && w.browser.pages.lock().unwrap().len() == 1);
    // The tool itself takes the account away, until it says that there is none, and only then the folder goes.
    let commands = w.commands.lock().unwrap().clone();
    assert_eq!(commands[commands.len() - 2..], ["--offline accounts remove 1 --yes"; 2], "{commands:?}");
    // As it lies there, the rest of this program finds the game in it: one APK, and the data with nothing else among them.
    let crate::folder::Shown::Whole(found) = crate::folder::find(told.result.as_ref().unwrap(), Path::new(""), &apk::certificate()).unwrap() else { panic!("another version") };
    println!("      {:?}", files::below(told.result.as_ref().unwrap()).unwrap());
    assert_eq!(found.files, vec![PathBuf::from(DATA_FILE)]);
    // Once more: it is here, and nobody is asked for anything.
    let asked = w.server.asked().len();
    let told = w.gets();
    w.has_the_game(&told);
    assert_eq!(w.server.asked().len(), asked);
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_link_belonged_to_nobody() {
    let mut w = World::new();
    w.link = Made::up();
    w.browser = Arc::new(Browser { server: w.server.clone(), scheme: w.link.scheme.clone(), does: he_signs_in(), pages: Mutex::default() });
    w.before = w.link.all();
    let told = w.gets();
    w.has_the_game(&told);
}

// ---------------------------------------------------------------- what Meta can say

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_does_not_hand_it_out() {
    let w = World::new();
    w.server.is(json!({ "offered": false }));
    w.says(&w.gets(), "Meta doesn't hand out version 20261115D to this account any more", false);
    // It lists the build, and the file is gone.
    w.server.is(json!({ "offered": true }));
    w.server.faults(json!({ (format!("file {PACKAGE}.apk")): ["always", 404] }));
    w.says(&w.gets(), "Meta doesn't hand out version 20261115D to this account any more", false);
    // A 404 anywhere else is no such no.
    w.server.faults(json!({ "history": ["always", ["refused", 404]] }));
    let told = w.gets();
    assert!(!told.sentence().contains("hand out"), "{}", told.story());
    w.nothing_is_left(&told);
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_account_does_not_have_the_game() {
    let w = World::new();
    w.server.is(json!({ "owned": false }));
    w.says(&w.gets(), "Meta doesn't list this game for the account that you have used", true);
}

/// In whatever way it says so. At the sign-in that is the end; later the sign-in stays, and it goes on by itself, twice.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_wants_a_pause() {
    let mut w = World::new();
    w.faster = IN_SECONDS;
    let (apk, data) = (format!("cdn {PACKAGE}.apk"), format!("cdn {DATA_FILE}"));
    for (kind, fault, starts) in [
        ("link", json!(429), 0),
        ("answer", json!(["refused", 403, 4]), 0),
        ("history", json!(["refused", 400, 613]), 3),
        ("details", json!(["refused", 403, 341]), 3),
        (&apk, json!(429), 3),
        (&data, json!(429), 3),
    ] {
        w.server.faults(json!({ (kind): ["always", fault] }));
        let told = w.gets();
        assert_eq!(told.events.iter().filter(|e| matches!(e, Event::Line { text, .. } if text.contains("venture-cli install"))).count(), starts, "{kind} {fault}\n{}", told.story());
        assert!(told.sentence().starts_with("Meta still wants us to wait, so leave it alone until tomorrow."), "{kind} {fault}: {}", told.sentence());
        assert!(told.waited() == 1 + starts.min(2) || starts == 0);
        assert!(w.server.count("answer") <= 1, "nobody signs in again");
        w.nothing_is_left(&told);
    }
    // It asks for one at something that the tool can do without, and only its log says so: at the sign-in, or in the download. Then it goes on after that, with
    // the same sign-in.
    for (kind, faults) in [("library", json!([["refused", 400, 17]])), ("library", json!([429])), ("trials", json!([429])), ("library", json!(["ok", 429])), ("who", json!(["ok", "ok", 429])), ("trials", json!(["ok", "limit"]))] {
        fs::remove_dir_all(w.fetch()).unwrap();
        w.server.faults(json!({ (kind): faults }));
        let told = w.gets();
        w.has_the_game(&told);
        println!("      {kind} {faults}: asked {} times", w.server.asked().len());
        assert!(told.story().contains("Meta wants us to wait a while") && w.server.count("answer") == 1, "{kind} {faults}: {}", told.story());
        assert!(w.server.count(&format!("file {DATA_FILE}")) == 1, "it has not gone on asking: {:?}", w.server.asked());
    }
}

const BLOCKED: &str = "Meta says that this account is blocked for a while";

/// 368 is a block, and every other refusal after a sign-in that Meta has just taken is a no as well. It is asked once.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_refuses() {
    let w = World::new();
    let (file, apk, data) = (format!("file {PACKAGE}.apk"), format!("cdn {PACKAGE}.apk"), format!("cdn {DATA_FILE}"));
    let block = || json!(["refused", 403, 368, 1357031]);
    for (kind, fault, stands) in [
        ("link", block(), "code 368 subcode 1357031"),
        ("answer", block(), "code 368 subcode 1357031"),
        ("library", block(), "code 368 subcode 1357031"),
        ("item", block(), "code 368 subcode 1357031"),
        ("history", block(), "code 368 subcode 1357031"),
        (&apk, block(), "HTTP 403"),
        (&file, json!(403), "HTTP 403"),
        (&apk, json!(["refused", 403]), "HTTP 403"),
        (&apk, json!(["refused", 401]), "HTTP 401"),
        (&apk, json!(400), "HTTP 400"),
        (&apk, json!(["refused", 410]), "HTTP 410"),
        (&apk, json!("page"), "returned an error page"),
        (&data, json!(403), "HTTP 403"),
        ("files-login", json!(["refused", 403, 10]), "code 10"),
        ("details", json!(["refused", 400, 100, 33]), "code 100 subcode 33"),
    ] {
        w.server.faults(json!({ (kind): ["always", fault] }));
        let told = w.gets();
        assert!(told.all().contains(stands), "{kind} {fault}: {stands}\n{}", told.story());
        assert!(!told.sentence().to_lowercase().contains("sign in again") && told.waited() <= 1);
        assert!(w.server.count("history") <= 1 && w.server.count("answer") <= 1, "{kind}: {:?}", w.server.asked());
        // The file server gives no number of its own, so there it is a no like every other one.
        w.says(&told, if stands.contains("code 368") { BLOCKED } else { "Meta has refused this" }, false);
    }
}

/// Meta blocks the account at a request that the tool can do without. It says so only in its log, and would go on asking.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn only_the_log_says_it() {
    let block = || json!(["refused", 403, 368, 1357031]);
    for (kind, faults, most) in [("trials", json!(["always", block()]), 8), ("library", json!(["ok", block()]), 12), ("who", json!(["ok", "ok", block()]), 12)] {
        let w = World::new();
        w.server.is(json!({ "delay": 0.2 }));
        w.server.faults(json!({ (kind): faults }));
        let told = w.gets();
        let asked = w.server.asked();
        println!("      {kind}: {asked:?}");
        assert!(asked.len() <= most && told.all().contains("code 368"), "{kind}: {asked:?}\n{}", told.story());
        w.says(&told, BLOCKED, false);
    }
}

/// It has answered, only not with a list. That is no lost connection.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_sends_no_list() {
    let w = World::new();
    for body in [json!({}), json!({ "data": null })] {
        w.server.faults(json!({ "library": ["always", { "status": 200, "body": body }] }));
        let told = w.gets();
        assert!(!told.all().contains("New start") && w.server.count("history") == 0, "{}", told.story());
        w.says(&told, "Meta has answered something that this program doesn't know", true);
    }
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_does_not_take_the_sign_in() {
    let w = World::new();
    for (kind, fault) in [("link", json!(["refused", 400, 100])), ("answer", json!(["refused", 403, 190]))] {
        w.server.faults(json!({ (kind): ["always", fault] }));
        w.says(&w.gets(), "Meta didn't accept the sign-in", false);
    }
}

// ---------------------------------------------------------------- the connection

/// The tool goes on by itself, in both files, and nobody is asked anew. Only when it breaks before the first byte this program starts it once more.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_connection_breaks() {
    let (apk, data) = (format!("cdn {PACKAGE}.apk"), format!("cdn {DATA_FILE}"));
    for (faults, starts) in [
        (json!({ (&apk): [["drop", 1000]], (&data): [["drop", 2_000_000], "drop", ["drop", 5_000_000]] }), 1),
        // For so long nobody can be reached, and nothing gets there meanwhile.
        (json!({ (&data): [["gone", 2_000_000, "refused", 25]] }), 1),
        (json!({ (&data): [["gone", 2_000_000, "names", 10]] }), 1),
        (json!({ (&apk): [["gone", 1000, "silent", 10]] }), 1),
        // The server closes it in good order, or is out of order: for that the tool doesn't wait in the data.
        (json!({ (&data): [["end", 2_000_000]] }), 2),
        (json!({ (&data): [["drop", 2_000_000], 503] }), 2),
        (json!({ "history": ["drop"] }), 2),
        (json!({ "details": ["drop"] }), 2),
    ] {
        let w = World::new();
        w.server.faults(faults.clone());
        let told = w.gets();
        w.has_the_game(&told);
        let asked = w.server.asked();
        println!("      {faults}: asked {} times", asked.len());
        assert_eq!((w.server.count("history"), told.all().matches("New start").count(), w.server.count("answer")), (starts, starts - 1, 1), "{faults}: {asked:?}\n{}", told.story());
        if faults[&data][0][0] == "gone" {
            assert!(told.all().contains("waiting for the connection") && asked.iter().filter(|a| a.starts_with(&data)).count() == 2, "{asked:?}\n{}", told.story());
        }
    }
}

/// Somebody else answers for a while, whose certificate is good for nothing: a router that has lost its line. For the tool that is no lost connection.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_page_of_a_hotel() {
    let w = World::new();
    w.server.faults(json!({ (format!("cdn {DATA_FILE}")): [["gone", 2_000_000, "portal", 8]] }));
    let told = w.gets();
    w.has_the_game(&told);
    // The second start finds the same one, and Meta hears nothing of it.
    assert_eq!((w.server.count("history"), told.all().matches("New start").count()), (2, 2), "{:?}\n{}", w.server.asked(), told.story());
}

/// Meta's list of the files is out of order, three times: the tool takes the APK for the whole game, and notes that. When he tries it again the data come.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn only_the_apk_comes() {
    let w = World::new();
    w.server.faults(json!({ "details": [503, 503, 503, 503] }));
    w.says(&w.gets(), "Meta has answered something that this program doesn't know", true);
    assert_eq!((w.server.count("history"), w.server.count(&format!("cdn {PACKAGE}.apk"))), (1, 1));
    w.server.faults(json!({}));
    let told = w.gets();
    w.has_the_game(&told);
    assert_eq!(w.server.count(&format!("cdn {PACKAGE}.apk")), 0);
}

/// It breaks again and again, and each time a little more has come. After its twelfth try the tool gives up. Here a minute is a minute: so it is seen that this
/// program knows it, and waits for ten minutes.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn long_the_tool_gives_up() {
    let mut w = World::new();
    w.faster = 1.0;
    let drops: Vec<Value> = (1..=13).map(|n| json!(["drop", 600_000 * n])).collect();
    w.server.faults(json!({ (format!("cdn {DATA_FILE}")): drops }));
    let began = Instant::now();
    let told = w.gets_with(&w.venture(), |e, r| if matches!(e, Event::Part { text, .. } if text.contains("goes on at")) { r.stop() });
    println!("      it gives up after {:.0} s", began.elapsed().as_secs_f64());
    // In the tests the clock on the wall stands at midnight.
    assert!(told.all().contains("7 of 9 MB, goes on at 0:10"), "{}", told.story());
    assert_eq!((w.server.count("history"), w.server.count(&format!("file {DATA_FILE}"))), (1, 13));
    w.nothing_is_left(&told);
}

/// The connection is gone for longer than the tool waits, and Windows knows it. Nobody is asked for anything meanwhile, and then it goes on by itself.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn long_without_internet() {
    let w = World::new();
    w.server.faults(json!({ (format!("cdn {DATA_FILE}")): [["gone", 2_000_000, "names"]] }));
    let (offline, server, asked) = (w.offline.clone(), w.server.clone(), Arc::new(AtomicUsize::new(0)));
    let count = asked.clone();
    let told = w.gets_with(&w.venture(), move |e, _| match e {
        Event::Part { text, .. } if text.ends_with("waiting for the connection") => offline.store(true, Ordering::Relaxed),
        Event::Part { text, .. } if text.ends_with("waiting for the internet") => {
            let (offline, server, count) = (offline.clone(), server.clone(), count.clone());
            thread::spawn(move || {
                thread::sleep(Duration::from_secs(6));
                count.store(server.asked().len(), Ordering::Relaxed);
                server.asks(json!({ "comes_back": true }));
                offline.store(false, Ordering::Relaxed);
            });
        }
        _ => {}
    });
    w.has_the_game(&told);
    let (all, before) = (w.server.asked(), asked.load(Ordering::Relaxed));
    assert!(all[..before].last().unwrap().starts_with("cdn ") && all[before..].iter().filter(|a| *a == "history").count() == 1, "{before} {all:?}");
    assert_eq!(told.all().matches("New start").count(), 1, "{}", told.story());
}

/// The same twice in one evening, each time for longer than the tool waits, and Windows sees it go and come. Once every connection is refused, and once nobody says
/// anything. (Without names it would be so for every tool that runs at that time.)
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn long_breaks_in_one_evening() {
    World::new(); // the certificates are made only once
    thread::scope(|all| {
        for (how, seconds) in [("refused", 320), ("silent", 540)] {
            all.spawn(move || {
                let w = World::new();
                w.server.faults(json!({ (format!("cdn {DATA_FILE}")): [["gone", 2_000_000, how, seconds], ["gone", 5_000_000, how, seconds]] }));
                let (over, began) = (AtomicBool::new(false), Instant::now());
                let told = thread::scope(|and| {
                    and.spawn(|| while !over.load(Ordering::Relaxed) {
                        w.offline.store(w.server.asks(json!({}))["gone"] == json!(true), Ordering::Relaxed);
                        thread::sleep(Duration::from_secs(1));
                    });
                    let told = w.gets();
                    over.store(true, Ordering::Relaxed);
                    told
                });
                w.has_the_game(&told);
                println!("      {how}: {:.0} s, asked {} times", began.elapsed().as_secs_f64(), w.server.asked().len());
                assert_eq!((w.server.count("history"), told.all().matches("New start").count(), w.server.count("answer")), (3, 2, 1), "{how}: {:?}\n{}", w.server.asked(), told.story());
            });
        }
    });
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn there_is_no_internet() {
    // Nobody is there, whatever Windows says about it: the tool finds that out itself, and nobody was asked for anything.
    let w = World::new();
    let b = w.browser.clone();
    let v = venture(&w.fetch(), &w.link.scheme, 9, &w.server.root, &w.files, 20.0, Box::new(move |page| b.opens(page)), Box::new(|| false), Commands::default());
    let told = w.gets_with(&v, |_, _| ());
    assert_eq!((w.server.asked().len(), w.browser.pages.lock().unwrap().len()), (0, 0));
    assert!(words::has_reached_nobody(&told.all(), true), "{}", told.story());
    w.says(&told, "This PC can't reach Meta.", true);
    // Windows says that there is none, and is wrong: a VPN, or a filter at home.
    w.offline.store(true, Ordering::Relaxed);
    let told = w.gets();
    w.has_the_game(&told);
    fs::remove_dir_all(w.fetch()).unwrap();
    // It thinks that there is one.
    w.offline.store(false, Ordering::Relaxed);
    w.server.faults(json!({ "link": ["always", "drop"] }));
    w.says(&w.gets(), "This PC can't reach Meta.", true);
}

/// How often Meta is asked in one work, when the same goes wrong for good. It may never be more than the last number: so often it was asked when the tool did not
/// wait by itself, and this program started it six times. Two more or less say nothing: at its very end the tool asks for the page of the game in the store, or it
/// doesn't come to that.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn long_how_often_it_is_asked() {
    let (apk, data) = (format!("cdn {PACKAGE}.apk"), format!("cdn {DATA_FILE}"));
    let cases = [
        (&data[..], json!("drop"), 2, 80),
        (&data, json!(["drop", 2_000_000]), 2, 80),
        (&data, json!("silent"), 2, 79),
        (&data, json!(503), 6, 80),
        (&data, json!(["end", 2_000_000]), 6, 79),
        // 101, and in each start one more: the tool looks whether what is here can still be had, before it says that the rest does not come.
        (&apk, json!(["drop", 1000]), 6, 107),
        (&apk, json!("drop"), 2, 79),
        (&apk, json!(503), 6, 77),
        ("history", json!("drop"), 6, 37),
        ("history", json!(503), 6, 37),
        // 21, and that page: here it takes five.
        ("details", json!(503), 1, 26),
    ];
    World::new(); // the certificates are made only once
    thread::scope(|all| {
        for (kind, fault, starts, most) in cases {
            all.spawn(move || {
                let w = World::new();
                w.server.faults(json!({ (kind): ["always", fault] }));
                let began = Instant::now();
                let told = w.gets();
                let (asked, seen) = (w.server.asked(), told.all().matches("venture-cli install").count());
                println!("      {kind} {fault}: asked {} times (at the most {most}), {seen} starts, {:.0} s. {}", asked.len(), began.elapsed().as_secs_f64(), told.sentence());
                assert!(!told.done() && seen == starts && asked.len() <= most + 2, "{kind} {fault}: {asked:?}\n{}", told.story());
                w.nothing_is_left(&told);
            });
        }
    });
}

/// Somebody stands between this PC and Meta.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_connection_is_not_safe() {
    let w = World::new();
    let stranger = Path::new(&w.server.root).with_file_name("stranger.pem");
    let b = w.browser.clone();
    let v = venture(&w.fetch(), &w.link.scheme, w.server.port, &stranger.to_string_lossy(), &w.files, 20.0, Box::new(move |page| b.opens(page)), Box::new(|| true), Commands::default());
    w.says(&w.gets_with(&v, |_, _| ()), "This PC can't make a safe connection to Meta.", true);
}

/// The server hands out what is here of the APK, and the rest not, three times. The tool would ask for all the other builds now, and is ended there.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_apk_is_given_up() {
    let w = World::new();
    w.server.is(json!({ "delay": 0.1 }));
    // Between the second and the third time the tool looks whether what is here can still be had.
    w.server.faults(json!({ (format!("cdn {PACKAGE}.apk")): [["end", 1000], ["end", 1000], "ok", ["end", 1000]] }));
    let told = w.gets();
    let asked = w.server.asked();
    let others: Vec<&String> = asked.iter().filter(|a| a.contains("another")).collect();
    println!("      asked {} times in all, {} times for another build", asked.len(), others.len());
    assert!(others.len() <= 4, "as many as come in between two looks, and this PC can be busy: {others:?}");
    assert!(told.all().contains("every time: "), "{}", told.story());
    w.has_the_game(&told);
}

/// The connection breaks in the APK, and then Meta refuses it. The tool says what it was, and asks for no other build.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_refuses_when_it_goes_on() {
    let (apk, data) = (format!("cdn {PACKAGE}.apk"), format!("cdn {DATA_FILE}"));
    for (file, fault, times, says) in [
        (&apk, json!(429), 1, None),
        (&apk, json!(429), 3, None),
        (&apk, json!(404), 9, Some("Meta doesn't hand out version")),
        (&apk, json!(403), 9, Some("Meta has refused this")),
        // In the data it is asked only once. The next start gets another key for the files.
        (&data, json!(401), 1, None),
        (&data, json!(403), 9, Some("Meta has refused this")),
    ] {
        let w = World::new();
        let faults: Vec<Value> = std::iter::once(json!(["drop", 1000])).chain(std::iter::repeat_n(fault.clone(), times)).collect();
        w.server.faults(json!({ (file): faults }));
        let told = w.gets();
        let asked = w.server.asked();
        println!("      {file} {fault}, {times} times: asked {} times", asked.len());
        assert!(w.server.count("history") <= 2);
        assert!(!asked.iter().any(|a| a.contains("another")) && !told.all().contains("every time: "), "{asked:?}\n{}", told.story());
        // One refusal alone heals the tool itself. After that it wants a pause.
        assert_eq!(told.story().contains("Meta wants us to wait a while"), times == 3);
        match says {
            Some(begins) => w.says(&told, begins, false),
            None => w.has_the_game(&told),
        }
    }
}

/// The same in every start, each time after a little more has come. One of them may have been too late with its key, and the second one is told no: he reads that, and
/// nobody says that he has no connection.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn meta_refuses_in_every_start() {
    let w = World::new();
    let faults: Vec<Value> = (2..9).flat_map(|n| [json!(["drop", n * 1_000_000]), json!(403)]).collect();
    w.server.faults(json!({ (format!("cdn {DATA_FILE}")): faults }));
    let told = w.gets();
    println!("      asked {} times", w.server.asked().len());
    assert_eq!((w.server.count("history"), told.all().matches("New start").count()), (2, 1), "{}", told.story());
    assert!(!told.all().contains("The connection was lost") && told.all().contains("HTTP 403"), "{}", told.story());
    w.says(&told, "Meta has refused this", false);
}

// ---------------------------------------------------------------- what comes

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn another_file_comes() {
    let w = World::new();
    let wrong = w.folder.0.join("wrong.data");
    let mut bytes = fs::read(&w.files[1]).unwrap();
    bytes[5_000_000] ^= 1;
    fs::write(&wrong, bytes).unwrap();
    let b = w.browser.clone();
    let v = venture(&w.fetch(), &w.link.scheme, w.server.port, &w.server.root, &[w.files[0].clone(), wrong], 20.0, Box::new(move |page| b.opens(page)), Box::new(|| true), Commands::default());
    let told = w.gets_with(&v, |_, _| ());
    assert_eq!((told.sentence(), w.server.count("history"), w.server.count("answer")), (words::NOT_THEIRS, 2, 1));
    assert!(!files::below(&w.fetch()).unwrap().iter().any(|f| f.ends_with(DATA_FILE)), "it is deleted");
    w.nothing_is_left(&told);
}

// ---------------------------------------------------------------- his page

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn an_old_answer_comes_first() {
    let w = World::with(Box::new(|b, page, _| {
        b.comes_back(&format!("{}://old/?token=0123456789abcdef&blob=x", b.scheme));
        thread::sleep(Duration::from_secs(2));
        b.comes_back(&b.right(page, 700));
    }));
    let told = w.gets();
    assert!(told.all().contains("belongs to another page"), "{}", told.story());
    assert_eq!(w.his.got(), [format!("{}://old/?token=0123456789abcdef&blob=x", w.link.scheme)], "it was meant for the one before us");
    w.has_the_game(&told);
}

/// The second answer comes while the tool speaks with Meta, and is longer than what the pipe to it holds.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn he_presses_continue_twice() {
    let mut w = World::with(Box::new(|b, page, _| {
        let answer = b.right(page, 6000);
        b.comes_back(&answer);
        thread::sleep(Duration::from_millis(1200));
        b.comes_back(&answer);
    }));
    w.faster = 5.0;
    w.server.is(json!({ "delay": 0.6 }));
    let told = w.gets();
    assert_eq!(w.server.count("answer"), 1);
    w.has_the_game(&told);
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn nothing_comes_back() {
    let mut w = World::with(Box::new(|_, _, _| ()));
    w.faster = 300.0;
    let told = w.gets();
    assert_eq!((w.server.asked(), w.browser.pages.lock().unwrap().len()), (vec!["link".to_string()], 1));
    w.says(&told, words::NOTHING_CAME, true);
    // The second page does it.
    let mut w = World::with(Box::new(|b, page, n| if n == 2 { b.comes_back(&b.right(page, 700)) }));
    w.faster = 60.0;
    let told = w.gets_with(&w.venture(), |e, r| {
        if matches!(e, Event::Wait { text, .. } if text.starts_with("This page has expired")) {
            let r = r.clone();
            thread::spawn(move || { thread::sleep(Duration::from_millis(500)); r.answer(true) });
        }
    });
    assert_eq!(w.server.count("link"), 2);
    w.has_the_game(&told);
}

/// "Open the page again" opens the same one, and then he stops it.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn he_opens_it_again_and_stops() {
    let w = World::with(Box::new(|_, _, _| ()));
    let waits = AtomicUsize::new(0);
    let told = w.gets_with(&w.venture(), move |e, r| {
        if matches!(e, Event::Wait { .. }) {
            let (r, n) = (r.clone(), waits.fetch_add(1, Ordering::Relaxed));
            thread::spawn(move || { thread::sleep(Duration::from_millis(700)); if n == 0 { r.answer(true) } else { r.stop() } });
        }
    });
    assert!(matches!(told.events.last(), Some(Event::Stopped { .. })));
    let pages = w.browser.pages.lock().unwrap().clone();
    assert!(pages.len() == 2 && pages[0] == pages[1] && w.server.count("link") == 1);
    w.nothing_is_left(&told);
}

#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_link_cannot_be_taken() {
    let w = World::new();
    crate::venture::registry::write(&format!(r"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\{}\UserChoice", w.link.scheme), "ProgId", &crate::venture::registry::Value::text("Made.Up")).unwrap();
    let told = w.gets();
    assert_eq!((w.browser.pages.lock().unwrap().len(), w.server.asked().len()), (0, 0), "nobody is asked for a page whose answer cannot come back");
    w.says(&told, words::ANOTHER_PROGRAM, false);
}

/// Something keeps the tool from writing on this PC. He reads that, and nobody says that Meta has answered something odd.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_folder_is_protected() {
    let rights = |folder: &Path, change: &[&str]| Command::new("icacls").arg(folder).args(change).output().unwrap().status.success();
    for (which, from) in [("game", "the beginning"), ("game", "the download"), ("account", "the page")] {
        let w = World::new();
        w.server.is(json!({ "speed": 3_000_000 }));
        let folder = w.fetch().join(which);
        let (done, protected) = (AtomicBool::new(false), folder.clone());
        let protects = move || assert!(rights(&protected, &["/deny", "*S-1-1-0:(OI)(CI)(WD,AD)"]));
        if from == "the beginning" {
            fs::create_dir_all(&folder).unwrap();
            protects();
        }
        let told = w.gets_with(&w.venture(), move |e, _| {
            let now = match from {
                "the page" => matches!(e, Event::Wait { .. }),
                "the download" => is_at(e, 0.3),
                _ => false,
            };
            if now && !done.swap(true, Ordering::Relaxed) {
                protects();
            }
        });
        rights(&folder, &["/remove:d", "*S-1-1-0", "/T"]);
        println!("      {which} from {from} on: {}", told.story());
        w.says(&told, "Something keeps this program from writing into its folder on this PC", true);
    }
}

// ---------------------------------------------------------------- it ends in the middle

/// He stops it in the download, and comes back: only the rest is fetched.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn he_stops_in_the_download_and_comes_back() {
    let w = World::new();
    w.server.is(json!({ "speed": 2_000_000 }));
    let told = w.gets_with(&w.venture(), |e, r| if is_at(e, 0.2) { r.stop() });
    assert!(matches!(told.events.last(), Some(Event::Stopped { .. })));
    w.nothing_is_left(&told);
    let here = w.venture().here();
    assert!(here.bytes > 1_800_000 && here.bytes < here.all, "{here:?}");
    w.server.is(json!({ "speed": null }));
    w.server.faults(json!({}));
    let told = w.gets();
    w.has_the_game(&told);
    let files: Vec<String> = w.server.asked().into_iter().filter(|a| a.starts_with("cdn ")).collect();
    assert!(files.len() == 1 && files[0].starts_with(&format!("cdn {DATA_FILE} from ")), "{files:?}");
}

/// The program that crashes: this very one, once more.
#[test]
#[ignore = "is started by the others"]
fn the_program() {
    let given: Vec<String> = behind().iter().map(|a| a.to_string_lossy().into_owned()).collect();
    if let [fetch, scheme, port, root, apk, data, page_file] = &given[..] {
        let page_file = PathBuf::from(page_file);
        let v = venture(fetch.as_ref(), scheme, port.parse().unwrap(), root, &[apk.into(), data.into()], 20.0, Box::new(move |page| fs::write(&page_file, page).unwrap()), Box::new(|| true), Commands::default());
        let _ = v.get(&Report::quiet());
    }
}

impl World {
    /// Starts it in a process of its own, and ends that without a word as soon as `when` says so, as when the PC goes off.
    fn crashes(&self, signs_in: bool, when: impl Fn(&Self) -> bool) {
        let page_file = self.folder.0.join("page.txt");
        let _ = fs::remove_file(&page_file);
        let mut c = once_more("tests::real_tool::the_program");
        c.arg(self.fetch()).args([&self.link.scheme, &self.server.port.to_string(), &self.server.root]).args(&self.files).arg(&page_file).stdout(Stdio::null());
        let mut program = c.spawn().unwrap();
        assert!(wait(20, || page_file.exists()));
        thread::sleep(Duration::from_millis(300));
        assert!(self.link.is_ours());
        if signs_in {
            self.browser.comes_back(&self.browser.right(&fs::read_to_string(&page_file).unwrap(), 700));
        }
        assert!(wait(30, || when(self)), "it has got as far as that");
        program.kill().unwrap();
        program.wait().unwrap();
        assert!(wait(5, || running(&self.folder.0).is_empty()), "the tool ends with it");
    }

    fn account(&self) -> bool {
        files::below(&self.fetch().join("account").join("accounts")).is_ok_and(|all| all.iter().any(|f| f.ends_with("session.dpapi")))
    }
}

/// Nobody gives anything back. The next start does it first of all, and then it goes on.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn everything_is_killed_and_he_starts_it_again() {
    let w = World::new();
    w.server.is(json!({ "speed": 2_000_000 }));
    w.crashes(true, |w| w.venture().here().bytes > 1_000_000);
    assert!(w.account(), "the account is still here");
    w.server.is(json!({ "speed": null }));
    let v = w.venture();
    v.begins();
    v.is_quiet();
    assert!(!w.fetch().join("account").exists() && !w.fetch().join("tool").exists() && v.here().bytes > 1_000_000);
    w.server.faults(json!({}));
    let told = w.gets_with(&v, |_, _| ());
    w.has_the_game(&told);

    // The same while the page is open and the link is ours.
    let w = World::new();
    w.crashes(false, |_| true);
    assert!(w.link.is_ours());
    let v = w.venture();
    v.begins();
    assert!(!w.link.is_ours());
    let told = w.gets_with(&v, |_, _| ());
    w.has_the_game(&told);

    // Or he does not start it again, and a link of his own program is opened: it gets there.
    let w = World::new();
    w.crashes(false, |_| true);
    let address = format!("{}://his/own?x=1", w.link.scheme);
    w.browser.comes_back(&address);
    assert!(wait(10, || !w.his.got().is_empty()));
    assert_eq!((w.his.got(), w.link.all()), (vec![address], w.before.clone()));
}

/// Windows ends the program, or the window goes at once. While the page is open, and in the download.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn windows_ends_the_program() {
    for in_the_download in [false, true] {
        let w = if in_the_download { World::new() } else { World::with(Box::new(|_, _, _| ())) };
        w.server.is(json!({ "speed": 2_000_000 }));
        let v = w.venture();
        let (it, fetch) = (v.clone(), w.fetch());
        let took = Arc::new(Mutex::new(None));
        let time = took.clone();
        let done = AtomicBool::new(false);
        let told = w.gets_with(&v, move |e, _| {
            let now = if in_the_download { is_at(e, 0.1) } else { matches!(e, Event::Wait { .. }) };
            if now && !done.swap(true, Ordering::Relaxed) {
                let (it, fetch, time) = (it.clone(), fetch.clone(), time.clone());
                thread::spawn(move || {
                    thread::sleep(Duration::from_millis(400));
                    let began = Instant::now();
                    it.ends();
                    assert!(!fetch.join("account").exists());
                    *time.lock().unwrap() = Some(began.elapsed());
                });
            }
        });
        assert!(!told.done());
        assert!(wait(5, || took.lock().unwrap().is_some()), "the end has come to its end");
        let took = took.lock().unwrap().unwrap();
        println!("      ({} ms)", took.as_millis());
        assert!(took < Duration::from_secs(3));
        w.nothing_is_left(&told);
    }
}

/// So many milliseconds after the beginning, as often as somebody wants it: MOMENTS says how many lie between two of them.
fn moments(to: u64, between: usize) -> impl Iterator<Item = u64> {
    (0..to).step_by(std::env::var("MOMENTS").ok().and_then(|m| m.parse().ok()).unwrap_or(between))
}

/// At whatever moment Windows ends the program: as soon as it has said that it is through there is no account, no answer of the page, and no link of ours.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn windows_ends_it_at_any_moment() {
    for at in moments(3000, 270) {
        let w = World::new();
        w.server.is(json!({ "speed": 5_000_000 }));
        let v = w.venture();
        let (it, fetch, scheme) = (v.clone(), w.fetch(), w.link.scheme.clone());
        let ends = thread::spawn(move || {
            thread::sleep(Duration::from_millis(at));
            let began = Instant::now();
            it.ends();
            let took = began.elapsed();
            let left: Vec<PathBuf> = files::below(&fetch).unwrap_or_default().into_iter().filter(|f| !f.starts_with("game") && !f.starts_with("tool")).collect();
            let command = crate::venture::registry::read(&format!(r"Software\Classes\{scheme}\shell\open\command"), "").unwrap().and_then(|v| v.as_text()).unwrap_or_default();
            (took, left, command)
        });
        let told = w.gets_with(&v, |_, _| ());
        let (took, left, command) = ends.join().unwrap();
        assert!(left.is_empty() && !command.contains("--meta-link") && took < Duration::from_secs(3), "{at} ms: {left:?} {command} {took:?}");
        w.nothing_is_left(&told);
    }
}

/// At whatever moment the program is killed: nothing goes on running, the next start puts everything right, and then it goes well.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn it_is_killed_at_any_moment() {
    for at in moments(3600, 390) {
        let w = World::new();
        w.server.is(json!({ "speed": 5_000_000 }));
        let page_file = w.folder.0.join("page.txt");
        let mut c = once_more("tests::real_tool::the_program");
        c.arg(w.fetch()).args([&w.link.scheme, &w.server.port.to_string(), &w.server.root]).args(&w.files).arg(&page_file).stdout(Stdio::null());
        let mut program = c.spawn().unwrap();
        let (began, mut answered) = (Instant::now(), false);
        while began.elapsed() < Duration::from_millis(at) {
            if !answered && w.link.is_ours() && fs::read_to_string(&page_file).is_ok_and(|page| page.len() > 30) {
                answered = true;
                w.browser.comes_back(&w.browser.right(&fs::read_to_string(&page_file).unwrap(), 700));
            }
            thread::sleep(Duration::from_millis(5));
        }
        let _ = program.kill();
        program.wait().unwrap();
        assert!(wait(5, || super::the_tool::started_by(program.id()).is_empty()), "{at} ms: the tool goes on");
        let v = w.venture();
        v.begins();
        v.is_quiet();
        let left: Vec<PathBuf> = files::below(&w.fetch()).unwrap_or_default().into_iter().filter(|f| !f.starts_with("game")).collect();
        assert!(left.is_empty() && w.link.all() == w.before, "{at} ms: {left:?}");
        w.server.is(json!({ "speed": null }));
        let told = w.gets_with(&v, |_, _| ());
        w.has_the_game(&told);
    }
}

/// An antivirus ends the tool and does not let it run any more. Then its folder goes without it.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn an_antivirus_takes_the_tool_away() {
    let w = World::new();
    w.server.is(json!({ "speed": 2_000_000 }));
    let folder = w.folder.0.clone();
    let done = AtomicBool::new(false);
    let exe = w.fetch().join("tool").join(NAME);
    let told = w.gets_with(&w.venture(), move |e, _| {
        if is_at(e, 0.1) && !done.swap(true, Ordering::Relaxed) {
            assert!(Command::new("icacls").arg(&exe).args(["/deny", "*S-1-1-0:(X)"]).output().unwrap().status.success());
            for process in running(&folder) {
                Command::new("taskkill").args(["/F", "/PID", &process.to_string()]).output().unwrap();
            }
        }
    });
    w.says(&told, "The program that fetches the game has ended without a word. An antivirus may be in the way.", true);
    // It may not even begin.
    let w = World::new();
    let exe = w.fetch().join("tool").join(NAME);
    files::write(&exe, &fs::read(said("VENTURE_CLI_TEST")).unwrap()).unwrap();
    assert!(Command::new("icacls").arg(&exe).args(["/deny", "*S-1-1-0:(X)"]).output().unwrap().status.success());
    let told = w.gets();
    assert!(told.sentence().starts_with("Windows can't run ") && told.sentence().contains("An antivirus may be in the way"), "{}", told.sentence());
    assert_eq!(w.server.asked().len(), 0);
    w.nothing_is_left(&told);
}

/// Nothing but what is needed is asked for, and with each new start the same again.
#[test]
#[ignore = "only with VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn what_it_asks_for() {
    let w = World::new();
    w.gets().is_done();
    let asked = w.server.asked();
    let start = asked.iter().position(|a| a == "profile").unwrap();
    let kinds: HashSet<&str> = asked[start..].iter().map(|a| a.split(' ').next().unwrap()).collect();
    let known: HashSet<&str> = EACH_START.into_iter().chain(["profile", "file", "cdn", "game-login"]).collect();
    println!("      {asked:?}");
    assert!(kinds.is_subset(&known), "{kinds:?}");
    assert!(asked.len() <= 25, "{}", asked.len());
}

/// GAME_FILES: a folder with the game's own two files of this build. What stands in the program about them has to be true.
#[test]
#[ignore = "only with GAME_FILES, the game's own files, VENTURE_CLI_TEST and VENTURE_TESTS: tests\\unpackaged.ps1"]
fn the_real_files_of_the_game() {
    let Some(from) = std::env::var_os("GAME_FILES").map(PathBuf::from) else { return println!("      left out: no GAME_FILES") };
    let there = files::below(&from).unwrap();
    let file = |name: &str| from.join(there.iter().find(|f| f.ends_with(name)).unwrap());
    let real = [file(&format!("{PACKAGE}.apk")), file(DATA_FILE)];
    let w = World::of(Folder::new(), real, he_signs_in());
    let v = w.venture();
    assert_eq!(v.here().all, game::APK_SIZE + game::DATA_SIZE);
    assert_eq!(v.wants(), [game::APK_SHA256, game::DATA_SHA256]);
    w.server.faults(json!({ (format!("cdn {DATA_FILE}")): [["gone", 1_200_000_000, "refused", 20]] }));
    let began = Instant::now();
    let told = w.gets_with(&v, move |e, _| if matches!(e, Event::Line { .. } | Event::Step { .. } | Event::End { .. }) { println!("      {:6.1} s  {e:?}", began.elapsed().as_secs_f64()) });
    w.has_the_game(&told);
    v.is_used();
    assert!(!w.fetch().exists());
}
