//! Another version of the game than the one that the mod needs is on the headset, or none at all: this part fetches the right one from Meta, with the
//! player's own account.
//!
//! The fetching itself does Venture's command line tool. That is a program of its own, made by other people, under the GPL: it lies in this one as a file, as
//! adb does, and the two speak to each other by arguments, input, output and files. Nothing of it is in here.
//!
//!   tool.rs      the tool as a process: with a folder of its own, and never longer than this program (child.rs)
//!   words.rs     what it says, what that means, and what the player reads
//!   link.rs      Meta's page gives its answer to whatever program Windows has for "oculus:". For as long as it is open that is this one
//!   sign_in.rs   the page in his browser, and the answer that comes back
//!   fetch.rs     the download, what comes when the tool has given up, and whether what has come is genuine
//!   account.rs   that nothing of the account stays, in whatever way it ends
//!   log.rs       what the tool writes only into its log
//!   net.rs       whether there is a way to the internet
//!   awake.rs     the PC does not fall asleep in the middle of the download
//!
//! Everything lies in one folder: `tool`, the tool; `account`, what it keeps, from the sign-in until the files are here; `game`, the files. Between two works
//! only `game` stays.
//!
//! Meta is asked for nothing that nobody has asked for, and every single request is one of the player's account. So nothing here tries by itself again and
//! again: how often it may is said in one place each, and there is an end to it.

mod account;
pub mod awake;
mod child;
mod fetch;
pub mod link;
mod log;
mod net;
pub mod registry;
mod sign_in;
pub mod tool;
pub mod words;

use crate::files::{self, Disk, size_text};
use crate::game::{self, APK_SHA256, APK_SIZE, DATA_FILE, DATA_SHA256, DATA_SIZE, PACKAGE, VERSION};
use crate::places::Places;
use crate::report::{Report, Step, Stop};
use crate::source::Fetches;
use crate::system;
use account::Guard;
use link::{Link, Way};
use std::ffi::OsStr;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicU32;
#[cfg(any(test, feature = "pretend"))]
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, OnceLock, TryLockError};
use std::thread;
use std::time::{Duration, Instant};
use tool::{Program, Running, Tool, VentureCli};
use words::{Means, sentence, shown};

/// The version of the tool as it says it itself, though it has what came after that: build.rs knows which one it is. And where it is at home: the page says
/// "Powered by Venture".
pub const TOOL: &str = "0.3.3";
pub const ITS_PAGE: &str = "https://github.com/Villagers654/Venture";

pub const SIGN_IN: Step = Step("sign-in", "Sign in at Meta", 60.0);
/// Instead of that when everything is here from an earlier time.
const CHECKS: &str = "Checking the files on this PC";
pub use account::is_a_way;
pub use fetch::FETCH;

const SECOND: Duration = Duration::from_secs(1);
const MINUTE: Duration = Duration::from_secs(60);
pub const HANGS: Duration = Duration::from_secs(10 * 60);

/// The time as this part feels it. For whoever tries the window it can go faster, and in the tests it goes on only when somebody waits.
pub enum Clock {
    Real { began: Instant, faster: f64 },
    #[cfg(any(test, feature = "pretend"))]
    Steps(AtomicU64, Mutex<Vec<(Duration, Deed)>>),
}

/// What somebody does at a certain time.
#[cfg(any(test, feature = "pretend"))]
pub type Deed = Box<dyn FnOnce() + Send>;

impl Clock {
    pub fn real() -> Self {
        Self::faster(1.0)
    }

    pub fn faster(faster: f64) -> Self {
        Clock::Real { began: Instant::now(), faster }
    }

    pub fn now(&self) -> Duration {
        match self {
            Clock::Real { began, faster } => began.elapsed().mul_f64(*faster),
            #[cfg(any(test, feature = "pretend"))]
            Clock::Steps(passed, _) => Duration::from_millis(passed.load(Ordering::SeqCst)),
        }
    }

    pub fn pause(&self, how_long: Duration) {
        match self {
            Clock::Real { faster, .. } => thread::sleep(how_long.div_f64(*faster).max(Duration::from_millis(1))),
            #[cfg(any(test, feature = "pretend"))]
            Clock::Steps(passed, deeds) => {
                passed.fetch_add(how_long.as_millis() as u64, Ordering::SeqCst);
                let now = self.now();
                let due: Vec<_> = deeds.lock().unwrap().extract_if(.., |(when, _)| *when <= now).collect();
                due.into_iter().for_each(|(_, deed)| deed());
            }
        }
    }

    #[cfg(any(test, feature = "pretend"))]
    pub fn at(&self, when: Duration, deed: impl FnOnce() + Send + 'static) {
        if let Clock::Steps(_, deeds) = self {
            deeds.lock().unwrap().push((when, Box::new(deed)));
        }
    }
}

/// One of the two files of the game.
pub struct Wanted {
    pub name: String,
    pub size: u64,
    pub sha256: String,
}

/// What it is made of. The tests and the pretend window exchange nearly all of it.
pub struct Parts {
    pub tool: Box<dyn Tool>,
    pub way: Box<dyn Way>,
    /// Opens a page in his browser.
    pub browser: Box<dyn Fn(&str) + Send + Sync>,
    pub internet: Box<dyn Fn() -> bool + Send + Sync>,
    pub clock: Arc<Clock>,
    /// So long nothing comes from a tool that hangs. For a connection that is gone it waits up to nine minutes by itself, and for one answer a minute.
    pub hangs: Duration,
    /// The APK and the data.
    pub files: [Wanted; 2],
    /// The certificate that the APK has to carry, by its SHA-256.
    pub maker: String,
    /// The drive on which a folder is.
    pub disk: fn(&Path) -> Disk,
}

pub struct Venture {
    folder: PathBuf,
    parts: Parts,
    /// Held by whoever fetches something, or puts something away.
    one: Mutex<()>,
    /// How many of Meta's pages have been opened since the program was. Each of them can still be open in his browser.
    pages: AtomicU32,
    /// Brings the window to the front.
    front: OnceLock<Box<dyn Fn() + Send + Sync>>,
}

/// How much of the game is on this PC already.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Here {
    pub bytes: u64,
    pub all: u64,
}

impl Here {
    /// 0 to 1, for the bar.
    pub fn part(&self) -> f64 {
        self.bytes as f64 / self.all.max(1) as f64
    }

    /// "1.4 of 2.5 GB", for the page.
    pub fn text(&self) -> String {
        words::so_much(self.bytes, self.all)
    }

    /// 0 to 100. There are 100 of them only when nothing is missing.
    pub fn percent(&self) -> u8 {
        (self.bytes.min(self.all) as u128 * 100 / self.all.max(1) as u128) as u8
    }
}

impl Venture {
    pub fn real(places: &Places) -> Self {
        let folder = places.fetch();
        let wanted = |name: &str, size, sha256: &str| Wanted { name: name.into(), size, sha256: sha256.into() };
        let parts = Parts {
            tool: Box::new(VentureCli::new(Program::ours(), folder.join("tool"), folder.join("account"))),
            way: Box::new(Link::of_meta(folder.clone())),
            browser: Box::new(|page| system::open(page)),
            internet: Box::new(net::is_there),
            clock: Arc::new(Clock::real()),
            hangs: HANGS,
            files: [wanted(&format!("{PACKAGE}.apk"), APK_SIZE, APK_SHA256), wanted(DATA_FILE, DATA_SIZE, DATA_SHA256)],
            maker: game::MAKER.into(),
            disk: files::disk,
        };
        Self::new(folder, parts)
    }

    pub fn new(folder: PathBuf, parts: Parts) -> Self {
        Venture { folder, parts, one: Mutex::new(()), pages: AtomicU32::new(0), front: OnceLock::new() }
    }

    /// The window is there: this brings it to the front when the player has done what he had to do in his browser.
    pub fn comes_to_the_front(&self, how: impl Fn() + Send + Sync + 'static) {
        let _ = self.front.set(Box::new(how));
    }

    /// An answer has come out of his browser, so he looks for this window now.
    pub fn is_wanted(&self) {
        if let Some(front) = self.front.get() {
            front();
        }
    }

    /// After a crash the cleaning can still be going on. Meanwhile he sees that something is being done, and he can stop it.
    fn turn(&self, r: &Report) -> Result<MutexGuard<'_, ()>, Stop> {
        let its_turn = || match self.one.try_lock() {
            Ok(one) => Some(Ok(one)),
            Err(TryLockError::Poisoned(one)) => Some(Ok(one.into_inner())),
            Err(TryLockError::WouldBlock) => r.go_on().err().map(Err),
        };
        if let Some(come) = its_turn() {
            return come;
        }
        r.part(0.0, "Putting away what the last time has left");
        let come = loop {
            thread::sleep(SECOND / 20);
            if let Some(come) = its_turn() {
                break come;
            }
        };
        r.part(0.0, "");
        come
    }

    /// Fetches the two files, whole and as the makers have signed them. Returns the folder in which they are.
    pub fn get(&self, r: &Report) -> Result<PathBuf, Stop> {
        let is_all_here = self.whole_files().is_some();
        r.step(SIGN_IN.0, if is_all_here { CHECKS } else { SIGN_IN.1 })?;
        let before_it = |stop: Stop| {
            self.stands(&stop, "", r);
            stop
        };
        let _one = self.turn(r).map_err(before_it)?;
        let _ = fs::remove_file(self.is_used_up()); // if they are still there from the last time, somebody needs them once more
        // Everything is here from an earlier time. Then nobody has to sign in, and nobody is asked for anything.
        if is_all_here {
            if fetch::is_genuine(self, r).map_err(before_it)? {
                r.end("No sign-in needed");
                r.step(FETCH.0, FETCH.1).map_err(before_it)?;
                r.end(format!("Version {VERSION} is on this PC already, and it is genuine: 2 files, checked"));
                return Ok(self.game());
            }
            r.step(SIGN_IN.0, SIGN_IN.1)?; // it is needed after all
        }
        self.has_room()?;
        // What an earlier time has left, because somebody held it, would be taken for the sign-in of this one.
        if self.account().exists() && !self.put_away() {
            return Err(Stop::Say(format!("Another program holds a file that has to be deleted first: {}. Close it, or restart the PC, and try again.", self.account().display())));
        }
        let account = Guard::over(self);
        let come = sign_in::sign_in(self, r).and_then(|pause| fetch::fetch(self, r, pause));
        let was_signed_in = self.is_signed_in();
        // Before anything is done with the files, and whatever has come of it. Only then he is told what has become of it.
        let is_gone = account.goes();
        match &come {
            Ok(_) => r.end(format!("Version {VERSION} is here, and it is genuine: 2 files, checked")),
            Err(stop) => self.stands(stop, if !was_signed_in { "" } else if !is_gone { words::STILL_THERE } else if self.whole_files().is_some() { words::IS_DELETED } else { words::IS_DELETED_AND_SO }, r),
        }
        if is_gone && was_signed_in {
            r.good("The key that Meta gave back is deleted from this PC, with everything else about the account. Your browser can still be signed in at Meta.");
        } else if !is_gone {
            r.careful(format!("Another program holds a file of the account, so it isn't deleted yet. It goes when you close this program, or the next time you open it: {}", self.account().display()));
        }
        come.map(|_| self.game())
    }

    /// What he reads behind the sentence with which it has ended: when he has stopped it, what is here and what is not; otherwise only what he would not expect.
    fn stands(&self, stop: &Stop, account: &str, r: &Report) {
        match stop {
            Stop::Cancelled => r.adds(self.stays_with(account)),
            _ if account == words::STILL_THERE => r.adds(account),
            _ => {}
        }
    }

    /// What of the game stays on this PC, and behind that what becomes of the account.
    fn stays_with(&self, account: &str) -> String {
        let (here, days) = (self.here(), words::DAYS);
        let stays = match here.bytes {
            0 => String::new(),
            _ if self.whole_files().is_some() => format!("All of the game stays on this PC for {days} days, so next time nothing is downloaded."),
            _ => format!("{} stay on this PC for {days} days, so next time only the rest is downloaded.", here.text()),
        };
        [&stays, account].into_iter().filter(|t| !t.is_empty()).collect::<Vec<_>>().join(" ")
    }

    fn account(&self) -> PathBuf {
        self.folder.join("account")
    }

    /// Where the files arrive.
    pub fn game(&self) -> PathBuf {
        self.folder.join("game")
    }

    /// What is there of each of the two files, whole or not.
    fn pieces(&self) -> [u64; 2] {
        let there = files::below(&self.game()).unwrap_or_default();
        let size = |name: String| there.iter().filter(|f| f.file_name() == Some(OsStr::new(&name))).filter_map(|f| fs::metadata(self.game().join(f)).ok()).map(|m| m.len()).max().unwrap_or(0);
        self.parts.files.each_ref().map(|f| size(f.name.clone()).max(size(format!("{}.part", f.name))).min(f.size))
    }

    /// Both of them, when both are whole: until then each has another name.
    fn whole_files(&self) -> Option<[PathBuf; 2]> {
        let there = files::below(&self.game()).ok()?;
        let named = |name: &str| there.iter().find(|f| f.file_name() == Some(OsStr::new(name))).map(|f| self.game().join(f));
        Some([named(&self.parts.files[0].name)?, named(&self.parts.files[1].name)?])
    }

    #[cfg(test)]
    pub fn wants(&self) -> [&str; 2] {
        self.parts.files.each_ref().map(|f| &f.sha256[..])
    }

    pub fn here(&self) -> Here {
        Here { bytes: self.pieces().iter().sum(), all: self.parts.files.iter().map(|f| f.size).sum() }
    }

    /// Before anybody signs in: is there room for what is still missing, and for what is made of it afterwards?
    fn has_room(&self) -> Result<(), Stop> {
        let (here, apk) = (self.here(), self.parts.files[0].size);
        let needs = here.all - here.bytes + 2 * apk + (300 << 20);
        match (self.parts.disk)(&self.folder).free {
            Some(free) if free < needs => {
                let drive = self.folder.to_string_lossy().split_once(':').map_or("this PC's drive".into(), |(letter, _)| format!("drive {letter}"));
                Err(Stop::Say(format!("This needs {} of free space on {drive}, and it has {}. Make some room and try again.", size_text(needs), size_text(free))))
            }
            _ => Ok(()),
        }
    }

    /// Whether Meta has taken the sign-in. The tool can end with a complaint all the same: about the list of his games, which comes with it.
    fn is_signed_in(&self) -> bool {
        files::below(&self.account().join("accounts")).is_ok_and(|all| all.iter().any(|f| f.ends_with("session.dpapi")))
    }

    fn start(&self, words: &[&str], r: &Report) -> Result<Box<dyn Running>, Stop> {
        // As with adb: of a folder on this PC only its name.
        let name = |w: &str| Path::new(w).file_name().filter(|_| Path::new(w).is_absolute()).map_or(w.to_string(), |n| n.to_string_lossy().into_owned());
        r.run(format!("venture-cli {}", shown(&words.iter().map(|w| name(w)).collect::<Vec<_>>().join(" "), &[])));
        self.parts.tool.start(&words.iter().map(OsStr::new).collect::<Vec<_>>())
    }

    /// It has not gone well: the player reads what that means, and under Details stands what was said, without anything of the account.
    fn no(&self, means: Means, said: &str, r: &Report) -> Stop {
        self.tells(said, r);
        if means == Means::Disk
            && let Err(no_room) = self.has_room()
        {
            return no_room;
        }
        let here = self.here();
        sentence(means, here.bytes, here.all, &self.folder)
    }

    fn tells(&self, said: &str, r: &Report) {
        match self.names() {
            Some(names) => words::reasons(said).iter().map(|l| shown(l, &names)).for_each(|l| r.line(format!("venture-cli: {l}"))),
            None => r.line("venture-cli has said why, but the name of an account could stand in it, so it isn't shown here."),
        }
    }

    /// What must not be shown: how the account is called, and its number. None: it is signed in, and the tool does not say it.
    fn names(&self) -> Option<Vec<String>> {
        if !self.account().join("accounts").exists() {
            return Some(Vec::new());
        }
        let (_, said) = tool::run(&*self.parts.tool, &["--offline", "accounts"], 20 * SECOND).ok()?;
        let all: serde_json::Value = serde_json::from_str(&said.out).ok()?;
        let text = |v: &serde_json::Value| v.as_str().map(String::from).or_else(|| v.is_number().then(|| v.to_string()));
        Some(all.as_array()?.iter().flat_map(|a| ["name", "alias", "key"].map(|n| text(&a[n]))).flatten().collect())
    }
}

impl Fetches for Venture {
    fn steps(&self) -> Vec<Step> {
        vec![SIGN_IN, FETCH]
    }

    fn here(&self) -> String {
        let here = self.here();
        match here.bytes {
            0 => String::new(),
            _ if self.is_here() => format!("Version {VERSION} is on this PC already."),
            _ => format!("{} are on this PC already.", here.text()),
        }
    }

    fn is_here(&self) -> bool {
        self.whole_files().is_some()
    }

    fn get(&self, r: &Report) -> Result<PathBuf, Stop> {
        self.get(r)
    }

    fn stays(&self) -> String {
        self.stays_with(if !self.is_signed_in() { "" } else if self.whole_files().is_some() { words::IS_DELETED } else { words::IS_DELETED_AND_SO })
    }

    fn is_done(&self) -> Option<String> {
        self.is_used();
        self.what_is_left().map(String::from)
    }
}

/// For `--check`: the tool in this program is unpacked and started. It is asked for its version and stays offline, in a folder that has nothing to do with the
/// one where a window may be fetching something at this moment.
pub fn what_the_tool_says() -> Result<String, Stop> {
    let folder = std::env::temp_dir().join(format!("h3vr2-coop-check-{}", std::process::id()));
    let come = tool::run(&VentureCli::new(Program::ours(), folder.join("tool"), folder.join("account")), &["--offline", "--version"], 30 * SECOND);
    let _ = fs::remove_dir_all(&folder);
    come.map(|(_, said)| said.all().trim().into())
}

/// So far away from now, as a clock on the wall has it: "21:45".
fn at(how_long: Duration) -> String {
    let now = system::now();
    let number = |from: usize| now.get(from..from + 2).and_then(|n| n.parse::<u64>().ok()).unwrap_or(0);
    let minutes = number(11) * 60 + number(14) + how_long.as_secs().div_ceil(60);
    format!("{}:{:02}", minutes / 60 % 24, minutes % 60)
}
