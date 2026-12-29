//! Meta, as this program meets it, and nothing of it is real: Venture's tool, the page in the browser, whoever sits before it, and the way on which the
//! answer comes back. It asks nobody for anything, and it writes down what it was asked for, and when.
//!
//! What goes wrong is told to it before: each start of a download takes the next one out of a list.

use super::{apk, takes_no_room};
use super::player::{FIRST_BYTES, SHA256_OF_LARGE_DATA};
use crate::files::{self, sha256_of};
use crate::game::{APP, APP_BUILD, BUILD, DATA_FILE, PACKAGE};
use crate::places::Places;
use crate::report::Stop;
use crate::source::{Exact, Right};
use crate::venture::link::{Held, No, Way};
use crate::venture::tool::{Running, Said, Tool};
use crate::venture::{Clock, HANGS, Parts, Venture, Wanted};
use std::collections::VecDeque;
use std::ffi::OsStr;
use std::fs::{self, OpenOptions};
use std::io::{self, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicU64;
use std::sync::{Arc, LazyLock, Mutex, MutexGuard};
use std::time::Duration;

/// Wherever one of these stands later, in what the player reads or in a file that stays, it has got there by mistake.
pub const SECRETS: [&str; 7] = ["Made Up Name", "MadeUpAlias", "700000000000000007", "MADEUPTOKEN", "MADEUPBLOB", "MADEUPETOKEN", "MADEUPSESSION"];

/// What comes back from the page.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Answer {
    Right,
    /// That of a page that was opened before.
    OfAnEarlierPage,
    /// Meta's own app has opened its page, too.
    SomebodyElses,
}

/// How the tool ends when the right answer is there.
#[derive(Clone, Copy, Debug)]
pub enum SignIn {
    Good,
    /// Meta has taken it, and the tool complains about something else.
    GoodBut(&'static str),
    Refused(&'static str),
    /// It is content, and only its log says this.
    GoodAndLogs(&'static str),
    /// Not a word, for ever.
    Silent,
}

/// What it gives him to open.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Page {
    Metas,
    Another(&'static str),
    /// Nothing comes.
    None,
}

/// What comes of one start of the download.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Comes {
    All,
    /// So many more bytes, and then the connection is gone for so many seconds. The tool says nothing, tries again by itself, and goes on or gives up.
    Gone(u64, u64),
    /// The same, and when it is back it says this and ends.
    GoneAndBreaks(u64, u64, &'static str),
    /// So many more bytes, and then it is cut each time, though somebody is there. After its twelve tries the tool gives up.
    Cut(u64),
    /// So many more bytes, and then it says this and ends.
    Breaks(u64, &'static str),
    /// The rest of the APK has not come three times. That stands in the log, with the reason, and then the tool asks for all the other builds until somebody ends it.
    GivesUp(u64, &'static str),
    Hangs(u64),
    /// Somebody has ended it, or it has crashed.
    Dies(u64),
    /// Everything comes, and of this file one byte is another one.
    Other(usize),
    /// Everything comes, and then it says this.
    AllBut(&'static str),
    /// Meta's list of the files is out of order: only the APK comes, and the tool is content. It notes that this is all of the game.
    OnlyTheApk,
    /// So many more bytes. Then this stands in the log and nowhere else, and it goes on asking.
    Logs(u64, &'static str),
}

/// Who has the link of Meta's page, and what he does about it.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum LinkIs {
    Free,
    Chosen,
    NotAllowed,
    /// Somebody writes himself in again and again.
    TakenBack,
}

pub struct Inside {
    folder: PathBuf,
    /// What he does with the page, the how-manieth it is: after so many seconds this comes back.
    pub does: Box<dyn Fn(usize) -> Vec<(u64, Answer)> + Send>,
    pub sign_in: SignIn,
    pub page: Page,
    pub starts: VecDeque<Comes>,
    /// Of the data, in bytes a second.
    pub speed: f64,
    pub link: LinkIs,
    /// So many starts, and after that something does not let the tool run any more.
    pub may_not_run_after: usize,
    /// The program has ended.
    over: bool,
    /// Until then there is no internet, and Windows says so.
    pub offline_until: Duration,
    /// Windows says it, and it isn't true.
    pub windows_is_wrong: bool,
    /// A router that has lost its line: when there is no internet nobody says so, and everything only gets no answer.
    pub line_is_silent: bool,
    /// It does not say who is signed in.
    pub names_nobody: bool,

    /// The commands, and when they were given.
    pub asked: Vec<(Duration, String)>,
    /// So many of them have reached Meta.
    pub reached: usize,
    /// So many times it has asked for another build of the game.
    pub others_asked: usize,
    /// So many times the window was brought to the front.
    pub front: usize,
    /// The pages that were opened in the browser.
    pub opened: Vec<String>,
    /// What was handed on to whoever has the link otherwise.
    pub handed_on: Vec<String>,
    pages: usize,
    on_the_way: Vec<(Duration, String)>,
    pub link_is_ours: bool,
    /// How often it was taken.
    pub taken: usize,
    /// So many bytes of the game have come, all in all.
    pub came: u64,
}

impl Inside {
    /// The build that comes.
    fn build(&self) -> PathBuf {
        self.folder.join("game").join(PACKAGE).join(BUILD.to_string())
    }

    /// What the tool notes beside the files. When it is there it fetches nothing more.
    fn note(&self) -> PathBuf {
        self.build().join("plan.json")
    }
}

pub struct Meta {
    pub clock: Arc<Clock>,
    /// The APK, and the data. When these have to be as large as the real ones there are only the first bytes of them, and behind them zeros.
    files: [Arc<Vec<u8>>; 2],
    data_size: u64,
    data_sha256: String,
    inside: Mutex<Inside>,
}

/// The data of the game in the tests.
static DATA: LazyLock<Arc<Vec<u8>>> = LazyLock::new(|| Arc::new((0..3_000_000u32).map(|n| (n * 7 / 3) as u8).collect()));
static SHA256_OF_DATA: LazyLock<String> = LazyLock::new(|| sha256_of(&DATA));

/// What can be the matter, for whoever tries the window: `invoke("pretend", { what: "meta pause" })`. It counts from the next start of a download on.
pub const STATES: [&str; 22] = [
    "good",             // he signs in within some seconds, and everything comes
    "slow-player",      // he needs ten minutes: the page expires
    "no-player",        // he never presses Continue
    "old-answer",       // an answer comes that is meant for somebody else, and then his
    "not-accepted",     // Meta does not take the sign-in
    "blocked",          // and says that it is a block
    "pause-at-sign-in", // it has taken it, and wants a pause
    "breaks",           // the connection is gone for a minute in the download
    "breaks-for-good",  // and for good, in every new start
    "offline",          // for ten minutes there is no internet, and Windows says so
    "hangs",            // nothing comes any more
    "pause",            // Meta wants a pause in the download
    "pause-for-good",   // and again after each
    "given-up",         // the rest of the APK does not come
    "refused",          // Meta says no to a file
    "not-handed-out",   // it does not have this build for him any more
    "not-owned",        // the game is not in this account
    "unknown",          // it says something that nobody knows
    "another-file",     // what comes is not the game
    "dies",             // something ends the tool
    "link-chosen",      // he has chosen a program for the link in Windows itself
    "link-taken-back",  // somebody takes the link back again and again
];

impl Meta {
    /// For the tests: time goes on only when somebody waits.
    pub fn new() -> Arc<Self> {
        Self::with(Clock::Steps(AtomicU64::new(0), Mutex::default()), DATA.clone(), None)
    }

    /// For the window: the data are as large as the real ones, and take no room on the disk.
    pub fn as_large_as_the_real_one(faster: f64) -> Arc<Self> {
        Self::with(Clock::faster(faster), Arc::new(FIRST_BYTES.to_vec()), Some(crate::game::DATA_SIZE))
    }

    fn with(clock: Clock, data: Arc<Vec<u8>>, size: Option<u64>) -> Arc<Self> {
        let inside = Inside {
            folder: PathBuf::new(),
            does: Box::new(|_| vec![(20, Answer::Right)]),
            sign_in: SignIn::Good,
            page: Page::Metas,
            starts: VecDeque::new(),
            speed: if size.is_some() { 12e6 } else { 1e6 },
            link: LinkIs::Free,
            may_not_run_after: usize::MAX,
            over: false,
            offline_until: Duration::ZERO,
            windows_is_wrong: false,
            line_is_silent: false,
            names_nobody: false,
            asked: Vec::new(),
            reached: 0,
            others_asked: 0,
            front: 0,
            opened: Vec::new(),
            handed_on: Vec::new(),
            pages: 0,
            on_the_way: Vec::new(),
            link_is_ours: false,
            taken: 0,
            came: 0,
        };
        let sha256 = if size.is_some() { SHA256_OF_LARGE_DATA } else { &SHA256_OF_DATA };
        Arc::new(Meta { clock: Arc::new(clock), data_size: size.unwrap_or(data.len() as u64), data_sha256: sha256.into(), files: [Arc::new(apk::store(BUILD)), data], inside: Mutex::new(inside) })
    }

    pub fn inside(&self) -> MutexGuard<'_, Inside> {
        self.inside.lock().unwrap_or_else(|e| e.into_inner())
    }

    fn sizes(&self) -> [u64; 2] {
        [self.files[0].len() as u64, self.data_size]
    }

    /// Everything that this program has around it when it fetches the game.
    pub fn parts(self: &Arc<Self>, folder: PathBuf) -> Parts {
        self.inside().folder = folder;
        let (page, net) = (self.clone(), self.clone());
        let (apk, data) = (sha256_of(&self.files[0]), self.data_sha256.clone());
        Parts {
            tool: Box::new(PretendTool(self.clone())),
            way: Box::new(Shortcut(self.clone())),
            browser: Box::new(move |address| page.is_opened(address)),
            internet: Box::new(move || !net.is_offline() && !net.inside().windows_is_wrong),
            clock: self.clock.clone(),
            hangs: HANGS,
            files: [Wanted { name: format!("{PACKAGE}.apk"), size: self.sizes()[0], sha256: apk }, Wanted { name: DATA_FILE.into(), size: self.sizes()[1], sha256: data }],
            maker: apk::certificate(),
            disk: files::disk,
        }
    }

    pub fn venture(self: &Arc<Self>, places: &Places) -> Venture {
        Venture::new(places.fetch(), self.parts(places.fetch()))
    }

    fn is_offline(&self) -> bool {
        self.clock.now() < self.inside().offline_until
    }

    fn is_opened(&self, address: &str) {
        let now = self.clock.now();
        let mut inside = self.inside();
        inside.opened.push(address.into());
        let n = inside.opened.len();
        let page: usize = address.rsplit("MADEUPETOKEN").next().and_then(|n| n.parse().ok()).unwrap_or(0);
        for (seconds, answer) in (inside.does)(n) {
            let token = match answer {
                Answer::Right => page,
                Answer::OfAnEarlierPage => page - 1,
                Answer::SomebodyElses => 999,
            };
            inside.on_the_way.push((now + Duration::from_secs(seconds), format!("oculus://link/frl_login?token=MADEUPTOKEN{token}&blob=MADEUPBLOB")));
        }
    }

    /// From now on this is the matter, and nothing of what was before.
    pub fn becomes(&self, state: &str) -> Option<()> {
        const PAUSE: &str = "The file server is limiting requests (HTTP 429). Wait a while, then resume.";
        STATES.contains(&state).then_some(())?;
        let (now, some) = (self.clock.now(), self.data_size / 4);
        let mut m = self.inside();
        (m.does, m.sign_in, m.link, m.offline_until, m.windows_is_wrong) = (Box::new(|_| vec![(8, Answer::Right)]), SignIn::Good, LinkIs::Free, Duration::ZERO, false);
        let one = |comes: Comes| VecDeque::from([comes]);
        m.starts = match state {
            "breaks" => one(Comes::Gone(some, 60)),
            "breaks-for-good" => VecDeque::from([Comes::Cut(some / 6); 4]),
            "hangs" => one(Comes::Hangs(some)),
            "pause" => one(Comes::Breaks(some, PAUSE)),
            "pause-for-good" => VecDeque::from([Comes::Breaks(some, PAUSE); 3]),
            "given-up" => one(Comes::GivesUp(1000, "Network transfer failed (Transferred a partial file)")),
            "refused" => one(Comes::Breaks(0, "File server refused the transfer (HTTP 403). Sign in again, then resume.")),
            "not-handed-out" => one(Comes::Breaks(0, "Meta does not give this file to this account (HTTP 404)")),
            "not-owned" => one(Comes::Breaks(0, "No signed-in account owns this game. Made Up Name does not have it")),
            "unknown" => one(Comes::Breaks(0, "something new (HTTP 418)")),
            "another-file" => VecDeque::from([Comes::Other(0); 2]),
            "dies" => one(Comes::Dies(some)),
            _ => VecDeque::new(),
        };
        match state {
            "slow-player" => m.does = Box::new(|n| vec![(if n == 1 { 600 } else { 8 }, Answer::Right)]),
            "no-player" => m.does = Box::new(|_| vec![]),
            "old-answer" => m.does = Box::new(|_| vec![(5, Answer::SomebodyElses), (15, Answer::Right)]),
            "not-accepted" => m.sign_in = SignIn::Refused("error: Request failed (HTTP 403, code 190). Try signing in again.\n"),
            "blocked" => m.sign_in = SignIn::Refused("error: Request failed (HTTP 403, code 368 subcode 1357031). Try signing in again.\n"),
            "pause-at-sign-in" => m.sign_in = SignIn::GoodBut("error: Meta is limiting requests\n"),
            "offline" => m.offline_until = now + Duration::from_secs(10 * 60),
            "link-chosen" => m.link = LinkIs::Chosen,
            "link-taken-back" => m.link = LinkIs::TakenBack,
            _ => {}
        }
        Some(())
    }

    /// So much of the game has come at an earlier time, 0 to 1, and no more.
    #[cfg(feature = "pretend")]
    pub fn has_brought(&self, part: f64) {
        let folder = self.inside().folder.join("game");
        let _ = fs::remove_dir_all(folder);
        if part == 0.0 {
            return;
        }
        self.writes((self.sizes().iter().sum::<u64>() as f64 * part) as u64, &mut 0, Comes::All);
    }

    /// Both files, for whoever takes what has come.
    pub fn right(&self) -> Right {
        let [apk, data] = self.sizes();
        Right { apk: Exact { sha256: sha256_of(&self.files[0]), size: apk }, data: Exact { sha256: self.data_sha256.clone(), size: data } }
    }

    /// Whether everything in this folder is what it should be.
    pub fn is_the_game(&self, folder: &Path) -> bool {
        let there = files::below(folder).unwrap_or_default();
        let is = |name: &str, bytes: &[u8]| there.iter().filter(|f| f.file_name() == Some(OsStr::new(name))).any(|f| fs::read(folder.join(f)).is_ok_and(|b| b == bytes));
        there.len() == 2 && is(&format!("{PACKAGE}.apk"), &self.files[0]) && is(DATA_FILE, &self.files[1])
    }

    /// The downloads that have been started, and when.
    pub fn downloads(&self) -> Vec<Duration> {
        self.inside().asked.iter().filter(|(_, what)| what.starts_with("install")).map(|(when, _)| *when).collect()
    }
}

/// The way of the answer, without a registry in it.
struct Shortcut(Arc<Meta>);

struct Open<'a>(&'a Meta, Mutex<String>);

impl Way for Shortcut {
    fn can_be_had(&self) -> Result<(), No> {
        if self.0.inside().link == LinkIs::Chosen { Err(No::Chosen) } else { Ok(()) }
    }

    fn take(&self) -> Result<Box<dyn Held + '_>, No> {
        self.can_be_had()?;
        let mut inside = self.0.inside();
        if inside.link == LinkIs::NotAllowed {
            return Err(No::Windows(io::ErrorKind::PermissionDenied.into()));
        }
        assert!(!inside.link_is_ours, "it is taken twice");
        (inside.link_is_ours, inside.taken) = (true, inside.taken + 1);
        Ok(Box::new(Open(&self.0, Mutex::default())))
    }

    fn give_back(&self) -> io::Result<()> {
        self.0.inside().link_is_ours = false;
        Ok(())
    }

    fn close(&self) -> io::Result<()> {
        self.give_back()
    }
}

impl Held for Open<'_> {
    fn answer(&self) -> Option<String> {
        let now = self.0.clock.now();
        let mut inside = self.0.inside();
        let at = inside.on_the_way.iter().position(|(when, _)| *when <= now)?;
        let answer = inside.on_the_way.remove(at).1;
        *self.1.lock().unwrap() = answer.clone();
        Some(answer)
    }

    fn stays(&self) -> bool {
        self.0.inside().link != LinkIs::TakenBack
    }

    fn hand_on(&self) {
        self.0.inside().handed_on.push(self.1.lock().unwrap().clone());
    }
}

impl Drop for Open<'_> {
    fn drop(&mut self) {
        self.0.inside().link_is_ours = false;
    }
}

struct PretendTool(Arc<Meta>);

/// What one start of it does, until it ends.
struct Run {
    meta: Arc<Meta>,
    said: Said,
    began: Duration,
    what: What,
    end: Option<bool>,
    log: PathBuf,
}

enum What {
    /// It says this, and that is all.
    Says,
    /// Nobody answers, and after half a minute it says that.
    NoAnswer,
    Page { number: usize, right_since: Option<Duration> },
    Download { comes: Comes, written: u64, gone: Option<Gone>, lost: Duration },
}

/// The connection is gone since then, and back at that time.
#[derive(Clone, Copy)]
struct Gone {
    since: Duration,
    back: Duration,
    how: &'static How,
}

/// After so many seconds the tool tries again, and then it gives up, and says why.
struct How {
    tries: [u64; 12],
    gives_up: u64,
    says: &'static str,
}

const NO_NAMES: How = How { tries: [2, 6, 14, 30, 60, 90, 120, 150, 180, 210, 240, 270], gives_up: 270, says: "Network transfer failed (Could not resolve hostname). Check your connection and retry." };
const NOBODY_THERE: How = How { says: "Network transfer failed (Could not connect to server). Check your connection and retry.", ..NO_NAMES };
const CUT: How = How { says: "Network transfer failed (Recv failure: Connection was reset). Check your connection and retry.", ..NO_NAMES };
/// The first silence counts after a minute, and each try after a quarter of one.
const NO_ANSWER: How = How { tries: [62, 81, 104, 135, 180, 225, 270, 315, 360, 405, 450, 495], gives_up: 510, says: "Connection timed out." };
pub const FOR_GOOD: u64 = 1_000_000;

impl Tool for PretendTool {
    fn start(&self, words: &[&OsStr]) -> Result<Box<dyn Running>, Stop> {
        let words: Vec<String> = words.iter().map(|w| w.to_string_lossy().into_owned()).collect();
        let (now, is_offline) = (self.0.clock.now(), self.0.is_offline());
        let mut inside = self.0.inside();
        let (account, number) = (inside.folder.join("account"), inside.asked.len());
        if inside.over {
            return Err(Stop::Cancelled);
        }
        if inside.asked.len() >= inside.may_not_run_after {
            return Err("Windows can't run it".into());
        }
        inside.asked.push((now, words.join(" ")));
        fs::create_dir_all(account.join("logs")).unwrap();
        let log = account.join("logs").join(format!("cli-{number}.log"));
        let _ = fs::write(&log, "I [launcher] Venture command line starting.\n");
        let is_signed_in = account.join("accounts").join("1").join("session.dpapi").exists();
        let (mut said, mut end) = (Said::default(), None);
        let words: Vec<&str> = words.iter().map(|w| &w[..]).collect();
        let what = match &words[..] {
            [first, ..] if is_offline && *first != "--offline" && inside.line_is_silent => What::NoAnswer,
            [first, ..] if is_offline && *first != "--offline" => {
                (said.err, end) = ("error: Network transfer failed (Could not resolve hostname)\n".into(), Some(false));
                What::Says
            }
            ["accounts", "sign-in"] => {
                (inside.pages, inside.reached) = (inside.pages + 1, inside.reached + 1);
                What::Page { number: inside.pages, right_since: None }
            }
            ["--offline", "accounts"] if inside.names_nobody => {
                (said.err, end) = ("error: something new about Made Up Name\n".into(), Some(false));
                What::Says
            }
            ["--offline", "accounts"] => {
                (said.out, end) = (if is_signed_in { r#"[{"name": "Made Up Name", "alias": "MadeUpAlias", "key": "700000000000000007"}]"# } else { "[]" }.into(), Some(true));
                What::Says
            }
            ["--offline", "accounts", "remove", "1", "--yes"] => {
                let _ = fs::remove_dir_all(account.join("accounts").join("1"));
                (said.err, end) = (if is_signed_in { "" } else { "error: No account matches 1\n" }.into(), Some(is_signed_in));
                What::Says
            }
            ["install", APP, "--build", APP_BUILD, "--to", folder] => {
                assert_eq!(PathBuf::from(folder), inside.folder.join("game"));
                assert!(is_signed_in, "nobody is signed in");
                inside.reached += 1;
                if inside.note().exists() {
                    (said.out, end) = (r#"{"queued": 0, "failed": []}"#.into(), Some(true));
                }
                What::Download { comes: inside.starts.pop_front().unwrap_or(Comes::All), written: 0, gone: None, lost: Duration::ZERO }
            }
            other => panic!("nobody has told it what {other:?} is"),
        };
        Ok(Box::new(Run { meta: self.0.clone(), said, began: now, what, end, log }))
    }

    fn close(&self) {
        self.0.inside().over = true;
    }
}

/// It asks Meta for the list, the builds and the login before the first byte comes.
const BEFORE_THE_FIRST_BYTE: Duration = Duration::from_secs(4);

impl Run {
    /// Everything that has happened by now.
    fn goes_on(&mut self) {
        let now = self.meta.clock.now();
        if self.meta.inside().over {
            self.end();
        }
        if self.end.is_some() {
            return;
        }
        match &mut self.what {
            What::Says => {}
            What::NoAnswer => {
                if now >= self.began + Duration::from_secs(30) {
                    (self.said.err, self.end) = (format!("error: {}\n", NO_ANSWER.says), Some(false));
                }
            }
            What::Page { number, right_since } => {
                if self.said.err.is_empty() && now >= self.began + Duration::from_secs(1) {
                    self.said.err = match self.meta.inside().page {
                        Page::Metas => format!("1. Open this link in any browser and sign in to Meta:\nhttps://auth.meta.com/native_sso/confirm?native_sso_etoken=MADEUPETOKEN{number}\n2. Paste the address that the button tries to open\n"),
                        Page::Another(address) => format!("1. Open this link in any browser and sign in to Meta:\n{address}\n"),
                        Page::None => String::new(),
                    };
                }
                if right_since.is_some_and(|since| now >= since + Duration::from_secs(2)) {
                    let inside = self.meta.inside();
                    let (good, says) = match inside.sign_in {
                        SignIn::Good => (true, ""),
                        SignIn::GoodBut(says) => (false, says),
                        SignIn::Refused(says) => (false, says),
                        SignIn::GoodAndLogs(says) => {
                            logs(&self.log, says);
                            (true, "")
                        }
                        SignIn::Silent => return,
                    };
                    if !matches!(inside.sign_in, SignIn::Refused(_)) {
                        let account = inside.folder.join("account").join("accounts").join("1");
                        fs::create_dir_all(&account).unwrap();
                        fs::write(account.join("session.dpapi"), "MADEUPSESSION").unwrap();
                        fs::write(account.with_file_name("index.json"), "Made Up Name, MadeUpAlias, 700000000000000007").unwrap();
                    }
                    self.said.err += says;
                    self.end = Some(good);
                }
            }
            What::Download { comes: planned, written, gone, lost } => {
                let failed = |says: &str| format!(r#"{{"queued": 1, "failed": ["Hot Dogs, Horseshoes & Hand Grenades 2: {says}"]}}"#);
                if let Some(Gone { since, back, how }) = *gone {
                    match how.tries.map(|s| since + Duration::from_secs(s)).into_iter().find(|t| *t >= back) {
                        Some(again) if now >= again => (*gone, *lost) = (None, *lost + (again - since)),
                        None if now >= since + Duration::from_secs(how.gives_up) => {
                            self.said.out = failed(how.says);
                            self.end = Some(false);
                            return;
                        }
                        _ => return,
                    }
                }
                let (speed, offline_until, how) = { let inside = self.meta.inside(); (inside.speed, inside.offline_until, if inside.line_is_silent { &NO_ANSWER } else { &NO_NAMES }) };
                if now < offline_until && now >= self.began + BEFORE_THE_FIRST_BYTE {
                    *gone = Some(Gone { since: now, back: offline_until, how });
                    return;
                }
                let comes = *planned;
                let may = (now.saturating_sub(self.began + BEFORE_THE_FIRST_BYTE + *lost)).as_secs_f64() * speed;
                let most = match comes {
                    Comes::Gone(n, _) | Comes::GoneAndBreaks(n, _, _) | Comes::Cut(n) | Comes::Breaks(n, _) | Comes::GivesUp(n, _) | Comes::Hangs(n) | Comes::Dies(n) | Comes::Logs(n, _) => n,
                    Comes::OnlyTheApk if self.meta.inside().note().with_file_name(format!("{PACKAGE}.apk")).exists() => *written,
                    Comes::OnlyTheApk => self.meta.sizes()[0],
                    _ => u64::MAX,
                };
                let is_all = self.meta.writes((may as u64).min(most).saturating_sub(*written), written, comes);
                if now < self.began + BEFORE_THE_FIRST_BYTE || !is_all && *written < most {
                    return;
                }
                match comes {
                    Comes::AllBut(says) if is_all => {
                        self.said.out = failed(says);
                        self.end = Some(false);
                    }
                    Comes::Gone(_, seconds) | Comes::GoneAndBreaks(_, seconds, _) => {
                        *gone = Some(Gone { since: now, back: now + Duration::from_secs(seconds), how: &NOBODY_THERE });
                        *planned = if let Comes::GoneAndBreaks(_, _, says) = comes { Comes::Breaks(*written, says) } else { Comes::All };
                    }
                    Comes::Cut(_) => *gone = Some(Gone { since: now, back: Duration::MAX, how: &CUT }),
                    _ if is_all || comes == Comes::OnlyTheApk => {
                        if !is_all {
                            fs::write(self.meta.inside().note(), "{}").unwrap();
                        }
                        self.said.out = r#"{"queued": 1, "failed": []}"#.into();
                        self.end = Some(true);
                    }
                    Comes::Breaks(_, says) => {
                        self.said.out = failed(says);
                        self.end = Some(false);
                    }
                    Comes::GivesUp(at, why) => {
                        if !logs(&self.log, &format!("[downloads] Meta's file server stops {PACKAGE}.apk of 1 at byte {at} of 9 every time: {why}")) {
                            self.meta.inside().others_asked += 1;
                        }
                    }
                    Comes::Logs(_, says) => {
                        if !logs(&self.log, says) {
                            self.meta.inside().others_asked += 1;
                        }
                    }
                    Comes::Dies(_) => self.end = Some(false),
                    _ => {}
                }
            }
        }
    }
}

/// One more line for its log. `false`: it stands there already.
fn logs(log: &Path, line: &str) -> bool {
    let line = format!("  12.345 6789 W {line}\n");
    if fs::read_to_string(log).unwrap_or_default().contains(&line) {
        return false;
    }
    OpenOptions::new().append(true).open(log).and_then(|mut f| f.write_all(line.as_bytes())).is_ok()
}

impl Meta {
    /// So many more bytes of the two files, one after the other. Whether all of it is there now.
    fn writes(&self, mut more: u64, written: &mut u64, comes: Comes) -> bool {
        let folder = self.inside().build();
        fs::create_dir_all(&folder).unwrap();
        for (n, name) in [format!("{PACKAGE}.apk"), DATA_FILE.to_string()].iter().enumerate() {
            let (file, part) = (folder.join(name), files::unfinished(&folder.join(name)));
            if file.exists() {
                continue;
            }
            let (here, size) = (fs::metadata(&part).map_or(0, |m| m.len()), self.sizes()[n]);
            let now = more.min(size - here);
            let mut f = OpenOptions::new().write(true).create(true).truncate(false).open(&part).unwrap();
            f.seek(SeekFrom::End(0)).unwrap();
            if here == 0 && size > self.files[n].len() as u64 {
                takes_no_room(&f);
            }
            let up_to = |at: u64| (at as usize).min(self.files[n].len());
            let mut bytes = self.files[n][up_to(here)..up_to(here + now)].to_vec();
            if comes == Comes::Other(n) && here == 0 && now > 0 {
                bytes[0] ^= 1;
            }
            f.write_all(&bytes).and_then(|_| f.set_len(here + now)).unwrap();
            drop(f);
            self.inside().came += now;
            (*written, more) = (*written + now, more - now);
            if here + now < size {
                return false;
            }
            fs::rename(&part, &file).unwrap();
        }
        true
    }
}

impl Running for Run {
    fn said(&mut self) -> &Said {
        self.goes_on();
        &self.said
    }

    fn give(&mut self, line: String) {
        let now = self.meta.clock.now();
        if let What::Page { number, right_since } = &mut self.what {
            assert!(right_since.is_none(), "nobody reads what is given to it after the right answer");
            if line.contains(&format!("token=MADEUPTOKEN{number}&")) {
                *right_since = Some(now);
            } else {
                self.said.err += "That address is from an earlier sign-in. Finish the page that was opened last.\n";
            }
        }
    }

    fn ended(&mut self) -> Option<bool> {
        self.goes_on();
        self.end
    }

    fn end(&mut self) {
        self.end.get_or_insert(false);
    }
}
