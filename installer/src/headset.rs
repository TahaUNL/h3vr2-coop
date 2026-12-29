//! The headset, over adb: which of the connected devices it is, what it is asked, and what it is told to do.
//!
//! Nothing is taken for done because nobody has complained: every line for the headset's shell ends with a mark and the status of the last command in it.
//! When the mark is missing the cable has come out in the middle of it, and nobody knows how far it has come.

use crate::adb::Adb;
use crate::command;
use crate::files::{self, Disk};
use crate::game::PACKAGE;
use crate::hide::without_long_numbers;
use crate::paths::WORK;
use crate::process::Answer;
use crate::report::{Meter, Report, Stop, disk_is_full};
use std::collections::HashMap;
use std::ffi::OsStr;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, MutexGuard, TryLockError};
use std::thread;
use std::time::{Duration, Instant};

const END: &str = "end-of-answer";
/// Stands between two answers.
const NEXT: &str = "\nnext-answer\n";

/// Stands behind every line for the headset's shell.
pub fn end_mark() -> String {
    format!("; echo {END} $?")
}

/// Stands between the questions of one call.
pub fn next_mark() -> String {
    format!("; echo; echo {}; ", NEXT.trim())
}

/// What leads to a headset from here.
pub struct Cable {
    pub adb: Box<dyn Adb>,
    /// The folder on this PC in which files for the headset lie for a moment.
    passing: PathBuf,
    /// Held as long as somebody talks to it. The page looks for the headset by itself, and must not get in the way of the work.
    turn: Mutex<()>,
    /// So long one call may say nothing when nobody is there to stop it. A file that grows is a sign of life.
    pub patience: Duration,
    /// The drive on which this folder is or will be.
    pub disk: fn(&Path) -> Disk,
}

/// Why there is no headset to talk to.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Absent {
    /// None is connected.
    None,
    /// It has not been told yet that this PC may talk to it.
    Asks,
    /// It is connected and does not answer.
    Silent,
    Several,
}

impl Absent {
    /// For whoever has to do something about it.
    pub fn says(self) -> &'static str {
        match self {
            Absent::None => "No headset is connected. Plug in the cable and wake the headset. If it still isn't found, try another cable or another port.",
            Absent::Asks => "Put the headset on. It asks whether this PC may use USB debugging: tick \"Always allow from this computer\" and allow it. If it doesn't ask, unplug the cable and plug it in again.",
            Absent::Silent => "The headset is connected but doesn't answer. Unplug the cable, wake the headset and plug it in again.",
            Absent::Several => "More than one headset is connected. Unplug the ones you don't mean.",
        }
    }
}

/// What the headset's shell has answered.
pub struct Reply {
    pub out: String,
    pub err: String,
    pub status: u32,
}

impl Reply {
    pub fn ok(&self) -> bool {
        self.status == 0
    }
}

/// A path for the headset's shell, which gets one line and splits it again: names can have spaces and quotes.
pub fn quoted(path: &str) -> String {
    format!("'{}'", path.replace('\'', r"'\''"))
}

fn all_quoted<'a>(paths: impl IntoIterator<Item = &'a str>) -> String {
    paths.into_iter().map(quoted).collect::<Vec<_>>().join(" ")
}

impl Cable {
    pub fn new(adb: Box<dyn Adb>, passing: PathBuf) -> Self {
        Cable { adb, passing, turn: Mutex::new(()), patience: Duration::from_secs(30), disk: files::disk }
    }

    fn my_turn(&self, r: &Report) -> Result<MutexGuard<'_, ()>, Stop> {
        loop {
            match self.turn.try_lock() {
                Ok(turn) => return Ok(turn),
                Err(TryLockError::Poisoned(e)) => return Ok(e.into_inner()),
                Err(TryLockError::WouldBlock) => thread::sleep(Duration::from_millis(15)),
            }
            r.go_on()?;
        }
    }

    /// Everything that adb is given goes through here, and is said before it is run. (Only that adb ends when the program is closed is not said: nobody is there
    /// any more who could read it.) `tick` says how far it is, in whatever way.
    fn run(&self, arguments: &[&OsStr], r: &Report, tick: &mut dyn FnMut() -> u64) -> Result<Answer, Stop> {
        command::shown(arguments).into_iter().for_each(|line| r.run(line));
        let (mut alive, mut far) = (Instant::now(), 0);
        let mut goes_on = || {
            r.go_on()?;
            let now = tick();
            if now != far {
                (alive, far) = (Instant::now(), now);
            }
            if r.is_quiet() && alive.elapsed() > self.patience { Err(Stop::Gone) } else { Ok(()) }
        };
        self.adb.run(arguments, &mut goes_on).map(Answer::as_the_headset_said_it)
    }

    /// Nothing when the end of the answer is missing.
    fn shell(&self, device: &str, line: &str, r: &Report, tick: &mut dyn FnMut() -> u64) -> Result<Option<Reply>, Stop> {
        let a = self.run(&["-s", device, "shell", &format!("{line}{}", end_mark())].map(OsStr::new), r, tick)?;
        let end = a.out.rsplit_once(END).and_then(|(out, status)| Some((out.to_string(), status.trim().parse().ok()?)));
        Ok(end.map(|(out, status)| Reply { out, err: a.err, status }))
    }

    /// What is connected, and the state of each.
    fn devices(&self, r: &Report) -> Result<Vec<(String, String)>, Stop> {
        let a = self.run(&["devices".as_ref()], r, &mut || 0)?;
        if !a.ok {
            r.line(format!("adb: {}", a.words()));
            return Err("The connection to headsets can't be started on this PC. Close other programs that talk to the headset, such as SideQuest, and try again.".into());
        }
        let states = ["device", "unauthorized", "authorizing", "connecting", "offline"];
        let line = |l: &str| l.split_once('\t').map(|(name, state)| (name.trim().to_string(), state.trim().to_string()));
        Ok(a.out.lines().filter_map(line).filter(|(_, state)| states.contains(&&state[..])).collect())
    }
}

pub struct Headset<'a> {
    cable: &'a Cable,
    /// How adb calls it, and its serial number. Neither is ever written or shown.
    device: String,
    serial: String,
    pub model: String,
    r: Report,
    _turn: Option<MutexGuard<'a, ()>>,
}

impl<'a> Headset<'a> {
    /// The headset, if it is there right now. Only a Quest is taken for one: a phone can be connected too, or an emulator run. A headset is there twice
    /// when it is connected by cable and by Wi-Fi.
    pub fn find(cable: &'a Cable, r: &Report) -> Result<Result<Self, Absent>, Stop> {
        let turn = cable.my_turn(r)?;
        Ok(Self::which(cable, r)?.map(|(serial, device, model)| Headset { cable, device, serial, model, r: r.clone(), _turn: Some(turn) }))
    }

    /// Its serial number, how adb calls it, and its model.
    fn which(cable: &Cable, r: &Report) -> Result<Result<(String, String, String), Absent>, Stop> {
        let devices = cable.devices(r)?;
        let mut found = Vec::new();
        for (device, _) in devices.iter().filter(|(_, state)| state == "device") {
            let Some(who) = cable.shell(device, "getprop ro.product.manufacturer; getprop ro.product.model; getprop ro.serialno", r, &mut || 0)? else { continue };
            let mut lines = who.out.lines().map(|l| l.trim().to_string());
            let (maker, model, serial) = (lines.next().unwrap_or_default().to_lowercase(), lines.next().unwrap_or_default(), lines.next().unwrap_or_default());
            let serial = if serial.is_empty() { device.clone() } else { serial };
            if maker.contains("oculus") || maker.contains("meta") || model.starts_with("Quest") {
                found.push((serial, device.clone(), model));
            }
        }
        // By cable it is called by its serial number, and that is faster.
        found.sort_by_key(|(serial, device, _)| serial != device);
        let state = |s: &[&str]| devices.iter().any(|(_, state)| s.contains(&&state[..]));
        Ok(match found.first().cloned() {
            Some(one) if found.iter().all(|f| f.0 == one.0) => Ok(one),
            Some(_) => Err(Absent::Several),
            None if state(&["unauthorized", "authorizing"]) => Err(Absent::Asks),
            None if state(&["offline", "connecting"]) => Err(Absent::Silent),
            None => Err(Absent::None),
        })
    }

    /// The files have been fetched, and by now the cable can have been out, or another headset can be on it. From here on this is the one that is there now. If
    /// there is none it is waited for.
    pub fn comes_back(&mut self) -> Result<(), Stop> {
        let r = self.r.clone();
        if self.is_there_again()? {
            return Ok(());
        }
        r.wait("Connect your headset", "Plug the cable in and wake the headset. If it asks whether this PC may use USB debugging, allow it. This goes on by itself.", None, || {
            self.pause();
            self.is_there_again()
        })?;
        Ok(())
    }

    /// Several of them are not waited for: he has to say which one he means, and he does that with the cable.
    fn is_there_again(&mut self) -> Result<bool, Stop> {
        match Self::which(self.cable, &self.r)? {
            Ok((serial, device, model)) => {
                (self.serial, self.device, self.model) = (serial, device, model);
                Ok(true)
            }
            Err(Absent::Several) => Err(Absent::Several.says().into()),
            Err(_) => Ok(false),
        }
    }

    /// For whoever cannot do without it.
    pub fn connect(cable: &'a Cable, r: &Report) -> Result<Self, Stop> {
        Self::if_there(cable, r)?.map_err(|absent| absent.says().into())
    }

    /// For whoever takes what there is.
    pub fn if_there(cable: &'a Cable, r: &Report) -> Result<Result<Self, Absent>, Stop> {
        if let Ok(h) = Self::find(cable, r)? {
            return Ok(Ok(h));
        }
        cable.adb.pause(Duration::from_secs(2)); // right after its start adb does not always see everything
        Self::find(cable, r)
    }

    /// The same headset for something that somebody else hears of, or nobody.
    pub fn telling(&self, r: Report) -> Headset<'_> {
        Headset { cable: self.cable, device: self.device.clone(), serial: self.serial.clone(), model: self.model.clone(), r, _turn: None }
    }

    /// Lets a second pass, for whoever waits for something in the headset.
    pub fn pause(&self) {
        self.cable.adb.pause(Duration::from_secs(1));
    }

    // ---------------------------------------------------------------- talking to it

    /// adb's own words, for the details. The headset's name and its number stay out of them.
    pub fn note(&self, words: &str) {
        if !words.trim().is_empty() {
            let lines = words.lines().map(str::trim).filter(|l| !l.is_empty()).collect::<Vec<_>>().join(" | ");
            self.r.line(format!("adb: {}", without_long_numbers(&self.without_its_number(&lines))));
        }
    }

    /// One line for its shell.
    pub fn shell(&self, line: &str) -> Result<Reply, Stop> {
        self.shell_with(line, &mut || 0)
    }

    fn shell_with(&self, line: &str, tick: &mut dyn FnMut() -> u64) -> Result<Reply, Stop> {
        self.cable.shell(&self.device, line, &self.r, tick)?.ok_or(Stop::Gone)
    }

    /// Several questions in one call, because each call takes its time. The answers in their order, and all complaints together.
    pub fn ask<const N: usize>(&self, questions: [String; N]) -> Result<([String; N], String), Stop> {
        let a = self.shell(&questions.join(&next_mark()))?;
        let answers: Vec<String> = a.out.split(NEXT).map(String::from).collect();
        Ok((answers.try_into().map_err(|_| Stop::Gone)?, a.err))
    }

    /// It has not done what it was told. `otherwise`: what he reads if there is nothing better to say.
    fn refused(&self, words: &str, otherwise: &str) -> Stop {
        self.note(words);
        if words.contains("No space left") { "The headset is full. Delete something there and try again." } else { otherwise }.into()
    }

    fn order(&self, line: &str, otherwise: &str) -> Result<(), Stop> {
        let a = self.shell(line)?;
        if a.ok() { Ok(()) } else { Err(self.refused(&a.err, otherwise)) }
    }

    /// Copies files between the two, by adb's own way. Returns adb's words when that has failed although the headset is there.
    fn transfer(&self, arguments: &[&OsStr], tick: &mut dyn FnMut() -> u64) -> Result<Result<(), String>, Stop> {
        let a = self.cable.run(&[&["-s".as_ref(), self.device.as_ref()], arguments].concat(), &self.r, tick)?;
        if a.ok {
            // "C:\...\modded.apk: 1 file pushed, 0 skipped. 36.2 MB/s (111149056 bytes in 2.928s)"
            self.note(a.words().rsplit(": ").next().unwrap_or_default());
            return Ok(Ok(()));
        }
        self.shell("true")?; // or is it gone altogether?
        Ok(Err(a.words()))
    }

    // ---------------------------------------------------------------- what is there

    /// All files in these folders below `root`, as names below that; of a folder that is not there, none. An error when one cannot be looked through as a
    /// whole.
    pub fn files_in(&self, root: &str, folders: &[&str]) -> Result<Vec<String>, Stop> {
        let paths: Vec<String> = folders.iter().map(|f| format!("{root}/{f}")).collect();
        self.files_at(root, &paths)
    }

    /// The same for everything below one folder.
    pub fn files_below(&self, folder: &str) -> Result<Vec<String>, Stop> {
        self.files_at(folder, &[folder.to_string()])
    }

    fn files_at(&self, root: &str, paths: &[String]) -> Result<Vec<String>, Stop> {
        match self.looks_through(root, paths)? {
            (files, closed) if closed.is_empty() => Ok(files),
            _ => Err(not_read_as_a_whole(root)),
        }
    }

    /// The same for the folders of a save. The game can have made some in it that nobody else may open: these come behind the files, and he has to hear of them.
    pub fn files_and_closed_folders(&self, root: &str, folders: &[&str]) -> Result<(Vec<String>, Vec<String>), Stop> {
        self.looks_through(root, &folders.iter().map(|f| format!("{root}/{f}")).collect::<Vec<_>>())
    }

    fn looks_through(&self, root: &str, paths: &[String]) -> Result<(Vec<String>, Vec<String>), Stop> {
        let a = self.shell(&format!("find {} -type f", all_quoted(paths.iter().map(String::as_str))))?;
        let below = |path: &str| path.strip_prefix(root).and_then(|p| p.strip_prefix('/')).map(String::from);
        let mut closed = Vec::new();
        if !a.ok() {
            let complaints: Vec<&str> = a.err.lines().filter_map(|l| l.trim().strip_prefix("find:")).map(|l| l.trim_start_matches([' ', '\''])).collect();
            let not_there = |l: &str| paths.iter().any(|p| l.strip_prefix(&p[..]).is_some_and(|rest| !rest.starts_with('/') && rest.contains("No such file")));
            let mut understood = !complaints.is_empty();
            for line in complaints.iter().filter(|l| !not_there(l)) {
                match line.split_once(NOT_ALLOWED).and_then(|(path, _)| below(path.trim_end_matches([' ', ':', '\'']))) {
                    Some(folder) => closed.push(folder),
                    None => understood = false,
                }
            }
            if !understood || !closed.is_empty() {
                self.note(&a.err);
            }
            if !understood {
                return Err(not_read_as_a_whole(root));
            }
        }
        Ok((a.out.lines().filter_map(below).collect(), closed))
    }

    /// Asks about many files with few calls: each call takes its time, whatever it asks. Returns all complaints.
    fn of_files(&self, command: &str, paths: &[String], mut line: impl FnMut(&str)) -> Result<String, Stop> {
        let (mut rest, mut complaints) = (paths, String::new());
        while !rest.is_empty() {
            let (mut n, mut length) = (0, 0);
            while n < rest.len() && length < 8000 {
                length += rest[n].len() + 3;
                n += 1;
            }
            let a = self.shell(&format!("{command} {}", all_quoted(rest[..n].iter().map(String::as_str))))?;
            a.out.lines().for_each(&mut line);
            if !a.ok() && !a.err.contains("No such file") {
                self.note(&a.err);
            }
            complaints += &a.err;
            rest = &rest[n..];
        }
        Ok(complaints)
    }

    /// The sizes of those files that are there.
    pub fn sizes(&self, paths: &[String]) -> Result<HashMap<String, u64>, Stop> {
        let mut all = HashMap::new();
        self.of_files("stat -c '%s %n'", paths, |l| {
            if let Some((size, path)) = l.split_once(' ')
                && let Ok(size) = size.parse()
            {
                all.insert(path.to_string(), size);
            }
        })?;
        Ok(all)
    }

    /// The SHA-256 of those files that are there and can be read.
    pub fn hashes(&self, paths: &[String]) -> Result<HashMap<String, String>, Stop> {
        self.hashes_and_closed(paths).map(|(all, _)| all)
    }

    /// The same, and those that adb's shell may not read: that does not change when it is tried again.
    pub fn hashes_and_closed(&self, paths: &[String]) -> Result<(HashMap<String, String>, Vec<String>), Stop> {
        let mut all = HashMap::new();
        let complaints = self.of_files("sha256sum", paths, |l| {
            if let Some((sha, path)) = l.split_once("  ")
                && sha.len() == 64
            {
                all.insert(path.to_string(), sha.to_string());
            }
        })?;
        let says_so = |path: &str| complaints.lines().any(|l| l.contains(NOT_ALLOWED) && l.split_once(path).is_some_and(|(_, rest)| rest.starts_with([':', '\''])));
        let closed = paths.iter().filter(|p| !all.contains_key(*p) && says_so(p)).cloned().collect();
        Ok((all, closed))
    }

    pub fn hash(&self, path: &str) -> Result<Option<String>, Stop> {
        Ok(self.hashes(&[path.to_string()])?.remove(path))
    }

    /// Is something there under this name? Any other complaint than that there is nothing is no answer to that.
    pub fn has(&self, path: &str) -> Result<bool, Stop> {
        let a = self.shell(&format!("ls -d {}", quoted(path)))?;
        if a.ok() || a.err.contains("No such file") {
            return Ok(a.ok());
        }
        self.note(&a.err);
        Err(not_read(path))
    }

    /// A small file, byte for byte, if it is there. An error when it is there and cannot be read.
    pub fn fetch(&self, path: &str) -> Result<Option<Vec<u8>>, Stop> {
        if !self.has(path)? {
            return Ok(None);
        }
        let here = self.cable.passing.join("fetched");
        let come = fs::create_dir_all(&self.cable.passing).map_err(|e| self.r.no(e, &here)).and_then(|_| self.pull(path, &here, &mut |_| ())).and_then(|_| files::fresh(&here).map_err(|e| self.r.no(e, &here)));
        let _ = fs::remove_file(&here);
        let bytes = come?;
        if self.hash(path)? == Some(files::sha256_of(&bytes)) { Ok(Some(bytes)) } else { Err(not_read(path)) }
    }

    /// Where the APK of this app lies there; each installation has another place. None: it is not installed.
    pub fn apk_of(&self, package: &str) -> Result<Option<String>, Stop> {
        let a = self.shell(&format!("pm path {package}"))?;
        self.note(&a.out);
        apk_in(&a.out, &a.err)
    }

    /// Is the game open? It stays so while the headset sleeps.
    pub fn game_runs(&self) -> Result<bool, Stop> {
        Ok(self.shell(&format!("pidof {PACKAGE}"))?.out.trim().starts_with(|c: char| c.is_ascii_digit()))
    }

    /// The other accounts of this headset that have the game, too. `is_here`: his own account has it. Then an uninstall takes their saves, so this has to
    /// be a real answer: his account stands in it as well. When he does not have it nothing is taken away, and nobody has seen yet what a headset says of an app
    /// that is on none of its accounts.
    pub fn other_accounts(&self, is_here: bool) -> Result<Others, Stop> {
        let a = self.shell(&format!("dumpsys package {PACKAGE}"))?;
        let accounts: Vec<(u32, &str)> = a.out.lines().filter_map(|l| l.trim().strip_prefix("User ")?.split_once(':')).filter_map(|(n, rest)| Some((n.parse().ok()?, rest))).collect();
        if is_here && (!a.ok() || accounts.iter().all(|(n, _)| *n != 0)) {
            self.note(&format!("{} {}", a.err, a.out.lines().next().unwrap_or_default()));
            return Err("The headset doesn't say who else has this game on it. Restart it and try again.".into());
        }
        let have_it: Vec<&str> = accounts.iter().filter(|(n, rest)| *n != 0 && rest.contains(" installed=true")).map(|(_, rest)| *rest).collect();
        // A copy that comes over adb can land on all of them, and there it lies without ever having been opened.
        Ok(Others { have_it: have_it.len(), have_played: have_it.iter().filter(|rest| !rest.contains(" notLaunched=true")).count() })
    }

    /// Free bytes in the storage. Everything of his lies in the same one.
    pub fn free_space(&self) -> Result<u64, Stop> {
        let a = self.shell("df -k /data/local/tmp")?;
        let words: Vec<&str> = a.out.split_whitespace().collect();
        let free = words.iter().rposition(|w| w.ends_with('%') && w.len() > 1 && w[..w.len() - 1].bytes().all(|b| b.is_ascii_digit())).and_then(|at| words.get(at.checked_sub(1)?)?.parse::<u64>().ok());
        free.map(|kb| kb * 1024).ok_or_else(|| {
            self.note(&format!("{} {}", a.err, a.out));
            "The headset doesn't say how much room it has. Restart it and try again.".into()
        })
    }

    /// The headset's own log, all of it that is still there.
    pub fn log(&self) -> Result<String, Stop> {
        let a = self.cable.run(&["-s".as_ref(), self.device.as_ref(), "logcat".as_ref(), "-d".as_ref(), "-v".as_ref(), "time".as_ref()], &self.r, &mut || 0)?;
        if a.ok { Ok(a.out) } else { Err(Stop::Gone) }
    }

    /// Without the names by which somebody could know this headset again.
    pub fn without_its_number(&self, text: &str) -> String {
        text.replace(&self.device, "<headset>").replace(&self.serial, "<headset>")
    }

    // ---------------------------------------------------------------- what it is told to do

    /// The game may read the folder of the mod.
    pub fn allow_storage(&self) -> Result<(), Stop> {
        let a = self.shell(&format!("appops set --uid {PACKAGE} MANAGE_EXTERNAL_STORAGE allow; {}", ask_for_storage()))?;
        if says_allowed(&a.out) {
            self.note(&a.out);
            return Ok(());
        }
        self.note(&a.err);
        Err("The headset doesn't let the game read the mod's folder. Restart the headset and try again.".into())
    }

    pub fn close_game(&self) -> Result<(), Stop> {
        self.order(&format!("am force-stop {PACKAGE}"), "The game can't be closed from here. Quit it in the headset and try again.")
    }

    pub fn rename(&self, from: &str, to: &str) -> Result<(), Stop> {
        self.order(&format!("mv -f {} {}", quoted(from), quoted(to)), NOT_WRITTEN)
    }

    /// What lies in the place of the second one goes, `first` before the rest, and the first one gets its name.
    pub fn exchange_folder(&self, new: &str, old: &str, first: &str) -> Result<(), Stop> {
        let (first, old, new) = (quoted(first), quoted(old), quoted(new));
        self.order(&format!("rm -rf {first} {old} && mv -f {new} {old}"), NOT_WRITTEN)
    }

    /// With everything in them, one after the other. What is not there is no error.
    pub fn remove(&self, paths: &[&str]) -> Result<(), Stop> {
        if paths.is_empty() {
            return Ok(());
        }
        self.order(&format!("rm -rf {}", all_quoted(paths.iter().copied())), NOT_WRITTEN)
    }

    /// An empty one.
    pub fn new_folder(&self, path: &str) -> Result<(), Stop> {
        self.order(&format!("rm -rf {0} && mkdir -p {0}", quoted(path)), NOT_WRITTEN)
    }

    /// Copies one file inside the headset. The meter shows how much of it is there.
    pub fn copy(&self, from: &str, to: &str, meter: &mut Meter) -> Result<(), Stop> {
        let line = format!("mkdir -p {} && cp {} {}", quoted(folder_of(to)), quoted(from), quoted(to));
        let _once = self.r.each_once();
        let a = self.shell_with(&line, &mut self.watch(to, meter))?;
        if a.ok() { Ok(()) } else { Err(self.refused(&a.err, NOT_WRITTEN)) }
    }

    /// While something is written there, asks twice a second how large it is by now.
    fn watch<'b>(&'b self, path: &'b str, meter: &'b mut Meter) -> impl FnMut() -> u64 + 'b {
        let (before, mut asked) = (meter.done(), Instant::now());
        move || {
            if asked.elapsed() > Duration::from_millis(500) {
                let come = self.cable.shell(&self.device, &format!("stat -c %s {}", quoted(path)), &self.r, &mut || 0);
                if let Ok(Some(size)) = come
                    && let Ok(size) = size.out.trim().parse::<u64>()
                {
                    let _ = meter.set(before + size);
                }
                asked = Instant::now();
            }
            meter.done()
        }
    }

    /// Copies a file or a whole folder to the PC. `on` hears how much of the file is there.
    pub fn pull(&self, from: &str, to: &Path, on: &mut dyn FnMut(u64)) -> Result<(), Stop> {
        let mut tick = || {
            let come = fs::metadata(to).map_or(0, |m| m.len());
            on(come);
            come
        };
        let Err(words) = self.transfer(&["pull".as_ref(), from.as_ref(), to.as_os_str()], &mut tick)? else { return Ok(()) };
        self.note(&words);
        // adb takes away what it could not finish. So there can be some room again, but not enough for all of it.
        let needed = self.sizes(&[from.to_string()])?.remove(from).unwrap_or_default().max(50 << 20);
        if words.contains("No space left") || (self.cable.disk)(to).free.is_some_and(|free| free < needed) {
            return Err(disk_is_full(to));
        }
        Err("A file couldn't be copied from the headset to this PC. Try again, with another cable if it stays like that.".into())
    }

    /// The same for a large file that is fetched while somebody only looks. He hears how far it is.
    pub fn pull_and_tell(&self, from: &str, to: &Path) -> Result<(), Stop> {
        if !self.r.is_quiet() {
            return self.pull(from, to, &mut |_| ());
        }
        let all = self.sizes(&[from.to_string()])?.remove(from).unwrap_or_default();
        let mut meter = self.r.meter(all);
        self.pull(from, to, &mut |come| _ = meter.set(come))?;
        let _ = meter.set(all);
        Ok(())
    }

    /// Copies a file or a whole folder of the PC to the headset.
    pub fn push(&self, from: &Path, to: &str) -> Result<(), Stop> {
        self.pushed(from, to, &mut || 0)
    }

    fn pushed(&self, from: &Path, to: &str, tick: &mut dyn FnMut() -> u64) -> Result<(), Stop> {
        self.transfer(&["push".as_ref(), from.as_os_str(), to.as_ref()], tick)?.map_err(|words| self.refused(&words, NOT_WRITTEN))
    }

    /// Puts files there, each whole or not at all: beside its place first, compared there, and then under its own name. What is the same already stays.
    pub fn put(&self, files: &[(&[u8], &str)], meter: &mut Meter) -> Result<(), Stop> {
        self.put_after("", files, meter)
    }

    /// The same, and in the moment in which they get their names this folder gets another one: no cable comes out between the two.
    pub fn put_and_rename(&self, files: &[(&[u8], &str)], (from, to): (&str, &str), meter: &mut Meter) -> Result<(), Stop> {
        self.put_after(&format!("mv -f {} {}", quoted(from), quoted(to)), files, meter)
    }

    fn put_after(&self, first: &str, files: &[(&[u8], &str)], meter: &mut Meter) -> Result<(), Stop> {
        let mut laid = Vec::new();
        let put = self.lay_and_rename(first, files, meter, &mut laid);
        // He reads why. What was laid beside the old files would only take room, on a headset that has none left. If it does not go, the next time writes over it.
        // The work folder is put away as a whole by whoever has made it.
        laid.retain(|file| !file.starts_with(WORK));
        if matches!(put, Err(Stop::Say(_))) {
            let _ = self.remove(&laid.iter().map(String::as_str).collect::<Vec<_>>());
        }
        put
    }

    /// `laid`: what this has begun to write, each beside the file whose place it takes in the end.
    fn lay_and_rename(&self, first: &str, files: &[(&[u8], &str)], meter: &mut Meter, laid: &mut Vec<String>) -> Result<(), Stop> {
        let mut folders: Vec<&str> = files.iter().map(|(_, to)| folder_of(to)).collect();
        folders.dedup();
        let names: Vec<String> = files.iter().map(|(_, to)| to.to_string()).collect();
        self.order(&format!("mkdir -p {}", all_quoted(folders)), NOT_WRITTEN)?;
        let there = self.hashes(&names)?;
        let new: Vec<(&[u8], &str, String)> = files.iter().map(|(bytes, to)| (*bytes, *to, files::sha256_of(bytes))).filter(|(_, to, sha)| there.get(*to) != Some(sha)).collect();
        let all = meter.done() + files.iter().map(|(bytes, _)| bytes.len() as u64).sum::<u64>();
        let beside = |to: &str| format!("{to}.new");
        for (bytes, to, _) in &new {
            let before = meter.done();
            laid.push(beside(to));
            self.push_bytes(bytes, &beside(to), meter)?;
            meter.set(before + bytes.len() as u64).map_err(|_| Stop::Cancelled)?;
        }
        meter.set(all).map_err(|_| Stop::Cancelled)?;
        if new.is_empty() && first.is_empty() {
            return Ok(());
        }
        let come = self.hashes(&new.iter().map(|(_, to, _)| beside(to)).collect::<Vec<_>>())?;
        if new.iter().any(|(_, to, sha)| come.get(&beside(to)) != Some(sha)) {
            return Err(DAMAGED.into());
        }
        let names = new.iter().map(|(_, to, _)| format!("mv -f {} {}", quoted(&beside(to)), quoted(to)));
        self.order(&Some(first.to_string()).into_iter().filter(|f| !f.is_empty()).chain(names).collect::<Vec<_>>().join(" && "), NOT_WRITTEN)
    }

    /// Sends a file of this PC as it lies there: one of 2.4 GB does not belong into the memory. It goes straight to its place, so this is for a place where half a
    /// file harms nobody; and half of one is sent from its beginning, because adb can't go on. `sha256`: what has to have come.
    pub fn send_file(&self, from: &Path, to: &str, sha256: &str, meter: &mut Meter) -> Result<(), Stop> {
        let size = fs::File::open(from).and_then(|f| f.metadata()).map_err(|e| self.r.no(e, from))?.len();
        self.order(&format!("mkdir -p {}", quoted(folder_of(to))), NOT_WRITTEN)?;
        let before = meter.done();
        let once = self.r.each_once();
        let mut watch = self.watch(to, meter);
        self.pushed(from, to, &mut watch)?;
        drop((watch, once));
        meter.set(before + size).map_err(|_| Stop::Cancelled)?;
        if self.hash(to)?.as_deref() == Some(sha256) { Ok(()) } else { Err(DAMAGED.into()) }
    }

    /// Over a file on this PC, because adb knows nothing else.
    pub fn push_bytes(&self, bytes: &[u8], to: &str, meter: &mut Meter) -> Result<(), Stop> {
        let here = self.cable.passing.join(to.rsplit('/').next().unwrap());
        let written = fs::create_dir_all(&self.cable.passing).and_then(|_| fs::write(&here, bytes)).map_err(|e| self.r.no(e, &here));
        let _once = self.r.each_once();
        let mut watch = self.watch(to, meter);
        let pushed = written.and_then(|_| self.pushed(&here, to, &mut watch));
        let _ = fs::remove_file(&here);
        pushed
    }

    /// Installs an APK that lies on the headset, for his own account only: without a word about that every account of the headset gets it. An error in it: why
    /// the headset does not take it, in its own words.
    pub fn install(&self, apk: &str) -> Result<Result<(), String>, Stop> {
        self.pm_install("", apk)
    }

    /// The same for an app that can be there in another version: that one keeps everything that it has.
    pub fn install_or_update(&self, apk: &str) -> Result<Result<(), String>, Stop> {
        self.pm_install("-r ", apk)
    }

    fn pm_install(&self, option: &str, apk: &str) -> Result<Result<(), String>, Stop> {
        let a = self.shell(&format!("pm install {option}--user 0 {}", quoted(apk)))?;
        if a.ok() && a.out.contains("Success") {
            self.note(&a.out);
            return Ok(Ok(()));
        }
        let words = format!("{} {}", a.err.trim(), a.out.trim()).trim().to_string();
        self.note(&words);
        Ok(Err(words))
    }

    /// Takes the game away, with everything that Android has for it. He does not stop that in the middle: the headset would go on with it, and nobody would know
    /// whether the game is still there. Only a headset that says nothing for too long after he has stopped it is given up.
    pub fn uninstall_game(&self) -> Result<(), Stop> {
        let mut waits = 0;
        let a = self.telling(self.r.putting_away()).shell_with(&format!("pm uninstall {PACKAGE}"), &mut || {
            waits += u64::from(self.r.go_on().is_ok());
            waits
        })?;
        if a.ok() && a.out.contains("Success") {
            self.note(&a.out);
            return Ok(());
        }
        self.note(&format!("{} {}", a.err, a.out));
        Err("The headset doesn't let go of the game. Restart the headset and try again.".into())
    }
}

/// The other accounts of a headset that have the game.
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct Others {
    pub have_it: usize,
    /// They have opened it as well, so they can have a save.
    pub have_played: usize,
}

/// What the headset's tools say behind the name of something that they may not open.
const NOT_ALLOWED: &str = "Permission denied";
const NOT_WRITTEN: &str = "The headset couldn't write a file. Restart it and try again.";
/// It has just been switched on, or Android is starting anew.
pub const STARTING: &str = "The headset is still starting. Wait a moment and try again.";
pub const DAMAGED: &str = "A file arrived damaged on the headset and isn't used. Try again, with another cable if it stays like that.";

fn folder_of(path: &str) -> &str {
    path.rsplit_once('/').map_or("/", |(folder, _)| folder)
}

/// May the game read the folder of the mod?
pub fn ask_for_storage() -> String {
    format!("appops get --uid {PACKAGE} MANAGE_EXTERNAL_STORAGE")
}

pub fn says_allowed(answer: &str) -> bool {
    answer.contains("MANAGE_EXTERNAL_STORAGE: allow")
}

fn not_read_as_a_whole(folder: &str) -> Stop {
    Stop::Say(format!("A folder on the headset can't be read as a whole: {folder}. Restart the headset and try again."))
}

fn not_read(path: &str) -> Stop {
    Stop::Say(format!("A file on the headset can't be read: {path}. Restart the headset and try again."))
}

/// The answer of `pm path`, and what the headset has complained about.
pub fn apk_in(answer: &str, complaints: &str) -> Result<Option<String>, Stop> {
    // Without a word it is not there. With one of these the headset cannot say it: it has just been switched on, or Android is starting anew.
    if ["Can't find service", "Failure calling service", "Failed transaction"].iter().any(|c| complaints.contains(c)) {
        return Err(STARTING.into());
    }
    let mut parts = answer.lines().filter_map(|l| l.strip_prefix("package:")).map(|p| p.trim().to_string());
    let first = parts.next();
    if parts.next().is_some() { Err(Stop::last("This game consists of several parts on this headset. This program can't work with that yet.")) } else { Ok(first) }
}
