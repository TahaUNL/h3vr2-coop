//! This program takes a newer version of itself: when he presses Update, never while something else is being done, and without a word to the headset.
//!
//! The new one is fetched, judged (release.rs), laid beside this one, and run once before anything is changed. Then it takes the name of this one, which goes
//! on under another until the window of the new one stands. When that does not come up, or he stops it, this one gets its name back. So whatever is cut off,
//! and wherever: what has the name of the program is always a whole one that starts.

use crate::files::{self, patiently};
use crate::job::Done;
use crate::places::Places;
use crate::process::reader;
use crate::release::{FILE, mine};
use crate::report::{Report, Stop};
use crate::setup::Setup;
use crate::version::Version;
use serde::{Deserialize, Serialize};
use std::fs::{self, File};
use std::io::{self, Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::Mutex;
use std::sync::atomic::{AtomicBool, Ordering};
use std::thread;
use std::time::{Duration, Instant};

/// With this the new program is started in the place of the old one. What that one hands over comes through its input.
pub const TAKES_OVER: &str = "--take-over";
/// What it says when its window stands.
const STANDS: &str = "ready";
/// So long it may take to say what it is, and until its window stands. The first start of a program can take a while: an antivirus looks at all of it.
const PATIENCE: Duration = Duration::from_secs(60);

/// What the version before has handed over to this one. Every later version has to understand it, and to do without whatever is missing.
#[derive(Serialize, Deserialize, Default, Clone)]
#[serde(default)]
pub struct Before {
    /// Which version that was.
    pub from: String,
    /// Where its window was.
    pub at: Option<(i32, i32)>,
    /// What stood in it. Only the page knows more about that.
    pub entered: serde_json::Value,
    /// This program lies in the downloads now, and that one has stayed where it was.
    pub in_the_downloads: bool,
}

/// What the version before hands over, for whoever has been started in its place.
pub fn handed_over() -> Before {
    let mut all = Vec::new();
    let _ = io::stdin().take(1 << 20).read_to_end(&mut all);
    serde_json::from_slice(&all).unwrap_or_default()
}

/// This program itself, as long as it is open.
pub struct Own {
    exe: PathBuf,
    /// Held as long as it is open.
    lock: Mutex<Option<File>>,
    /// An update, or what puts away the things of the last one.
    turn: Mutex<()>,
    has_gone: AtomicBool,
    stands: AtomicBool,
    /// For the one that takes its place.
    pub hands_over: Mutex<Before>,
}

/// What lies beside the program during an update: the new one, and the old one.
fn beside(exe: &Path) -> (PathBuf, PathBuf) {
    let mut old = exe.as_os_str().to_owned();
    old.push(".old");
    (exe.with_extension("new.exe"), old.into())
}

impl Own {
    pub fn new(exe: PathBuf) -> Self {
        Own { exe, lock: Default::default(), turn: Default::default(), has_gone: Default::default(), stands: Default::default(), hands_over: Default::default() }
    }

    /// Two of them would get into each other's way at the headset. False: there is one already.
    pub fn is_the_only_one(&self, places: &Places) -> bool {
        match Self::lock_of(places) {
            Ok(file) if file.try_lock().is_err() => false,
            file => {
                *self.lock.lock().unwrap() = file.ok();
                true
            }
        }
    }

    fn lock_of(places: &Places) -> io::Result<File> {
        let lock = places.lock();
        fs::create_dir_all(lock.parent().unwrap_or(&lock)).and_then(|_| File::create(&lock))
    }

    /// The same for one that takes the place of another. That one is the only one until it goes, and whoever has been waiting for that comes next: so nobody whom
    /// somebody opens meanwhile gets in between. Returns when it is so.
    pub fn is_next(&self, places: &Places) {
        let file = Self::lock_of(places).and_then(|file| file.lock().map(|_| file));
        *self.lock.lock().unwrap() = file.ok();
    }

    /// Another one goes on in its place: nothing of what lies on this PC is this one's any more.
    pub fn has_gone(&self) -> bool {
        self.has_gone.load(Ordering::Relaxed)
    }

    /// The window stands. The version before, if there is one, waits for that word, and goes when it hears it. True: it is the first time.
    pub fn stands(&self, has_taken_over: bool) -> bool {
        let first = !self.stands.swap(true, Ordering::Relaxed);
        if first && has_taken_over {
            let _ = writeln!(io::stdout(), "{STANDS}").and_then(|_| io::stdout().flush());
        }
        first
    }

    pub fn has_come(&self) -> bool {
        self.stands.load(Ordering::Relaxed)
    }

    /// Puts away what an update has left: this program as it was before, a new one that has not come to its place, and what the browser of an earlier
    /// version has kept. True: nothing is left of it.
    pub fn clean_up(&self, places: &Places) -> bool {
        let Ok(_turn) = self.turn.try_lock() else { return false };
        let (new, old) = beside(&self.exe);
        let programs = [files::unfinished(&new), new, old].map(|f| !f.is_file() || fs::remove_file(&f).is_ok());
        let mine = places.browser();
        let earlier = fs::read_dir(mine.parent().unwrap_or(&mine)).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| *p != mine);
        // A folder in which somebody still has something open does not get another name.
        let goes = |p: PathBuf| fs::rename(&p, p.with_extension("part")).and_then(|_| fs::remove_dir_all(p.with_extension("part")).or_else(|_| fs::remove_file(p.with_extension("part")))).is_ok();
        let browsers = earlier.map(goes).fold(true, |all, gone| all & gone);
        programs == [true; 3] && browsers
    }
}

/// The job. When it is done another program has the name of this one, and its window stands.
pub fn run(setup: &Setup, r: &Report) -> Result<Done, Stop> {
    let own = &setup.own;
    let _turn = own.turn.lock().unwrap_or_else(|e| e.into_inner());
    let version = setup.github.newest().ok_or("There is no newer version of this program.")?;
    if !own.exe.is_file() {
        return Err("This program has been moved or renamed since it was opened. Close it, open it again, and press Update once more.".into());
    }
    let (new, old) = beside(&own.exe);
    r.step("get", format!("Getting {version}"))?;
    if !setup.places.stays(own.exe.parent().unwrap_or(&own.exe)) || !files::can_be_renamed(&own.exe) {
        let new = in_the_downloads(setup, version, r)?;
        opens(setup, &new, version, true, r)?;
        return Ok(Done::default());
    }
    if old.is_file() {
        patiently(10, || fs::remove_file(&old)).map_err(|e| r.no(e, &old))?;
    }
    lay(&new, &setup.github.fetch(version, r)?, version, r)?;
    r.go_on().and_then(|_| exchange(&own.exe, &new, &old).map_err(|(e, file)| r.no(e, file))).inspect_err(|_| forget(&new))?;
    opens(setup, &own.exe, version, false, r).map_err(|why| match files::put_in_place(&old, &own.exe) {
        Ok(()) => why,
        Err(e) => {
            r.careful(format!("{}: {e}", own.exe.display()));
            Stop::Say(format!("Version {version} didn't open, and this one couldn't get its place back. It is there under the name {}. Get the program from the download page again.", old.display()))
        }
    })?;
    Ok(Done::default())
}

fn forget(file: &Path) {
    let _ = patiently(10, || fs::remove_file(file));
}

/// Where the program lies nothing can be written, or it may not be touched itself, or it was opened inside a ZIP file: then the new one goes to the downloads. What is there already stays; one
/// that has been fetched before is taken again.
fn in_the_downloads(setup: &Setup, version: Version, r: &Report) -> Result<PathBuf, Stop> {
    let (name, folder) = (FILE.trim_end_matches(".exe"), &setup.places.downloads);
    let mut names = (1..).map(|n| folder.join(if n == 1 { format!("{name} {version}.exe") } else { format!("{name} {version} ({n}).exe") }));
    let is_it = |f: &Path| fs::read(f).is_ok_and(|program| setup.github.judges(&program) == Ok(version));
    let file = names.find(|f| !f.exists() || is_it(f)).expect("there is always one more number");
    if !file.exists() {
        lay(&file, &setup.github.fetch(version, r)?, version, r)?;
    }
    Ok(file)
}

/// From here on he enters nothing more: it would not go along.
fn is_about_to_open(version: Version, r: &Report) -> Result<(), Stop> {
    r.step("opens", format!("Opening {version}"))
}

/// Writes the new program there and lets it say what it is: if something on this PC does not let it run, that shows before anything has been changed. When it
/// is no good nothing of it is left.
fn lay(to: &Path, program: &[u8], version: Version, r: &Report) -> Result<(), Stop> {
    is_about_to_open(version, r)?;
    files::write(to, program).map_err(|e| r.no(e, to))?;
    let is_it = |line: &str| line.starts_with(&format!("H3VR2 co-op installer {version},"));
    first_line(to, "--version", String::new(), &is_it, r).inspect_err(|_| forget(to)).map_err(|why| {
        because(why, r, format!("Windows didn't let version {version} run on this PC. An antivirus or Smart App Control may have blocked it. This version stays as it is."))
    })
}

/// What he reads, and the reason for the details. That he has stopped it stays what it is.
fn because(why: Stop, r: &Report, says: String) -> Stop {
    if let Stop::Say(why) = why {
        r.line(why);
        return says.into();
    }
    why
}

/// Starts this program and waits for its first line. When that does not come, or is not the right one, or he has stopped it, the program does not run any more.
fn first_line(exe: &Path, argument: &str, input: String, is_right: &dyn Fn(&str) -> bool, r: &Report) -> Result<(), Stop> {
    let start = || Command::new(exe).arg(argument).stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null()).spawn();
    let mut child = patiently(10, start).map_err(|e| format!("{argument}: {e}"))?;
    if let Some(mut to) = child.stdin.take() {
        thread::spawn(move || to.write_all(input.as_bytes()));
    }
    let (from, until, mut said) = (child.stdout.take().map(reader), Instant::now() + PATIENCE, Vec::new());
    let why: Stop = loop {
        if let Err(stopped) = r.go_on() {
            break stopped;
        }
        // Asked first: what it has said before its end is still read then.
        let ended = child.try_wait().ok().flatten();
        while !said.contains(&b'\n')
            && let Some(Ok(b)) = from.as_ref().map(|f| f.recv_timeout(Duration::from_millis(100)))
        {
            said.extend(b);
        }
        if let Some(end) = said.iter().position(|b| *b == b'\n') {
            let line = String::from_utf8_lossy(&said[..end]).trim().to_string();
            if is_right(&line) {
                return Ok(());
            }
            break format!("{argument}: it says \"{line}\"").into();
        }
        if let Some(status) = ended {
            break format!("{argument}: it has ended without a word, code {:#x}", status.code().unwrap_or_default()).into();
        }
        if Instant::now() > until {
            break format!("{argument}: not a word in {} seconds", PATIENCE.as_secs()).into();
        }
        thread::sleep(Duration::from_millis(20));
    };
    let _ = child.kill();
    let _ = child.wait();
    Err(why)
}

/// The new program gets the name of this one, which goes on under another. An error comes with the file that could not be had, and then nothing has changed.
fn exchange<'a>(exe: &'a Path, new: &'a Path, old: &Path) -> Result<(), (io::Error, &'a Path)> {
    // With a second name for the old one there is hardly a moment in which nothing has the name of the program. Not every drive can do that.
    if fs::hard_link(exe, old).is_ok() {
        if files::put_in_place(new, exe).is_ok() {
            return Ok(());
        }
        fs::remove_file(old).map_err(|e| (e, exe))?;
    }
    // Here there is one. So whoever still holds the new one is waited for before it, and not in it: a file that somebody holds cannot get a name, not even its
    // own.
    patiently(10, || fs::rename(new, new)).map_err(|e| (e, new))?;
    files::put_in_place(exe, old).map_err(|e| (e, exe))?;
    patiently(1, || fs::rename(new, exe)).map_err(|e| {
        let _ = files::put_in_place(old, exe);
        (e, new)
    })
}

/// Lets the new program take over. From its first moment on the headset and the program's own folder are for that one alone. This one keeps the lock until it goes.
fn opens(setup: &Setup, exe: &Path, version: Version, in_the_downloads: bool, r: &Report) -> Result<(), Stop> {
    let own = &setup.own;
    is_about_to_open(version, r)?;
    let hands_over = Before { from: mine().to_string(), in_the_downloads, ..own.hands_over.lock().unwrap().clone() };
    setup.cable.adb.leave();
    let come = first_line(exe, TAKES_OVER, serde_json::to_string(&hands_over).unwrap_or_default(), &|line| line == STANDS, r);
    own.has_gone.store(come.is_ok(), Ordering::Relaxed);
    come.map_err(|why| {
        because(why, r, format!("Version {version} didn't open on this PC, so this version is back in its place. If that happens again, download the new one yourself: \"What's new\" opens its page."))
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::pretend::apk;
    use std::sync::atomic::AtomicU32;

    struct Folder(PathBuf);

    impl Folder {
        fn new(name: &str) -> Self {
            let f = apk::folder().join(format!("update-{}-{name} Çağrı", std::process::id()));
            fs::create_dir_all(&f).unwrap();
            Folder(f)
        }

        fn names(&self) -> Vec<PathBuf> {
            files::below(&self.0).unwrap()
        }
    }

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    /// A program of Windows that runs until it is ended.
    fn runs(exe: &Path) -> std::process::Child {
        fs::copy(r"C:\Windows\System32\PING.EXE", exe).unwrap();
        patiently(10, || Command::new(exe).args(["-n", "60", "127.0.0.1"]).stdout(Stdio::null()).spawn()).unwrap()
    }

    /// While it runs, and with somebody who looks all the time whether there is a program.
    #[test]
    fn the_two_change_their_names() {
        for can_have_a_second_name in [true, false] {
            let f = Folder::new(if can_have_a_second_name { "links" } else { "no links" });
            let exe = f.0.join("Installer (1).exe");
            let (new, old) = beside(&exe);
            assert_eq!((new.file_name().unwrap(), old.file_name().unwrap()), ("Installer (1).new.exe".as_ref(), "Installer (1).exe.old".as_ref()));
            let mut child = runs(&exe);
            let was = fs::read(&exe).unwrap();
            let names = Folder::new("names");
            if !can_have_a_second_name {
                // As on a stick, where a file has one name: more than 1024 it cannot have anywhere.
                assert!((0..2000).take_while(|n| fs::hard_link(&exe, names.0.join(n.to_string())).is_ok()).count() < 2000);
            }
            let (over, there, gaps, longest) = (AtomicBool::new(false), AtomicU32::new(0), AtomicU32::new(0), Mutex::new(Duration::ZERO));
            thread::scope(|s| {
                s.spawn(|| {
                    let mut missing: Option<Instant> = None;
                    while !over.load(Ordering::Relaxed) {
                        if !exe.exists() {
                            missing.get_or_insert_with(Instant::now);
                            continue;
                        }
                        there.fetch_add(1, Ordering::Relaxed);
                        if let Some(since) = missing.take() {
                            gaps.fetch_add(1, Ordering::Relaxed);
                            let mut longest = longest.lock().unwrap();
                            *longest = since.elapsed().max(*longest);
                        }
                    }
                });
                for _ in 0..20 {
                    fs::write(&new, b"the new one").unwrap();
                    let looked = there.load(Ordering::Relaxed);
                    while there.load(Ordering::Relaxed) == looked {}
                    exchange(&exe, &new, &old).map_err(|(e, file)| format!("{}: {e}", file.display())).unwrap();
                    assert_eq!(fs::read(&exe).unwrap(), b"the new one");
                    assert!(fs::read(&old).unwrap() == was && f.names().len() == 2);
                    // And back, as when the new one does not open.
                    files::put_in_place(&old, &exe).unwrap();
                    assert!(fs::read(&exe).unwrap() == was && f.names().len() == 1);
                }
                over.store(true, Ordering::Relaxed);
            });
            let (there, gaps, longest) = (there.into_inner(), gaps.into_inner(), longest.into_inner().unwrap());
            println!("second name: {can_have_a_second_name}, somebody saw it {there} times, and it was missing {gaps} times, for {longest:?} at most");
            // Once in a long while Windows needs up to a fifth of a second to give one name to another file, and says meanwhile that there is none.
            assert!(gaps <= 3 || !can_have_a_second_name, "{gaps} times in 40 exchanges");
            assert!(longest < Duration::from_secs(2), "{longest:?}");
            child.kill().unwrap();
            child.wait().unwrap();
        }
    }

    /// Somebody looks at one of the two just then, as an antivirus does: others may read it, and nothing else.
    #[test]
    fn somebody_holds_one_of_them() {
        let held = |file: &Path, seconds: u64| {
            let file = std::os::windows::fs::OpenOptionsExt::share_mode(fs::OpenOptions::new().read(true), 1).open(file).unwrap();
            thread::spawn(move || {
                thread::sleep(Duration::from_secs(seconds));
                drop(file);
            })
        };
        let f = Folder::new("held");
        let exe = f.0.join("Installer.exe");
        let (new, old) = beside(&exe);
        for holds in [&exe, &new] {
            fs::write(&exe, "the old one").unwrap();
            fs::write(&new, "the new one").unwrap();
            let lets_go = held(holds, 1);
            exchange(&exe, &new, &old).map_err(|(e, _)| e).unwrap();
            lets_go.join().unwrap();
            assert_eq!((fs::read(&exe).unwrap(), fs::read(&old).unwrap(), new.exists()), (b"the new one".to_vec(), b"the old one".to_vec(), false));
            fs::remove_file(&old).unwrap();
        }
        // For good: it gives up, says which one, and there is the old one as before.
        thread::scope(|s| {
            for holds_the_new_one in [false, true] {
                s.spawn(move || {
                    let f = Folder::new(if holds_the_new_one { "held new" } else { "held old" });
                    let exe = f.0.join("Installer.exe");
                    let (new, old) = beside(&exe);
                    fs::write(&exe, "the old one").unwrap();
                    fs::write(&new, "the new one").unwrap();
                    let holds = if holds_the_new_one { &new } else { &exe };
                    let lets_go = held(holds, 26);
                    let (e, which) = exchange(&exe, &new, &old).unwrap_err();
                    assert!(files::in_use(&e) && which == holds, "{e} {}", which.display());
                    assert_eq!(fs::read(&exe).unwrap(), b"the old one");
                    lets_go.join().unwrap();
                });
            }
        });
    }

    /// Whatever was left when the PC went off goes at the next start, and nothing else.
    #[test]
    fn what_an_update_has_left() {
        let f = Folder::new("left");
        let (places, exe) = (Places::below(&f.0), f.0.join("Program").join("Installer.exe"));
        let own = Own::new(exe.clone());
        let mine = places.browser().join("EBWebView");
        let earlier = places.browser().with_file_name("0.1.9").join("EBWebView");
        for folder in [&mine, &earlier, &exe.parent().unwrap().to_path_buf()] {
            fs::create_dir_all(folder).unwrap();
        }
        assert!(own.clean_up(&places) && !earlier.exists() && mine.exists());
        let (new, old) = beside(&exe);
        for file in [&exe, &new, &old, &files::unfinished(&new), &exe.with_file_name("Installer.exe.older"), &exe.with_file_name("Installer 0.3.0.exe")] {
            fs::write(file, "x").unwrap();
        }
        // The version before is still about to end.
        let mut child = runs(&old);
        assert!(!own.clean_up(&places) && exe.is_file() && old.is_file() && !new.exists());
        child.kill().unwrap();
        child.wait().unwrap();
        assert!(patiently(10, || if own.clean_up(&places) { Ok(()) } else { Err(io::Error::from_raw_os_error(32)) }).is_ok());
        assert_eq!(fs::read_dir(exe.parent().unwrap()).unwrap().count(), 3);
        // A folder that is called so is his.
        fs::create_dir(&old).unwrap();
        assert!(own.clean_up(&places) && old.is_dir());
        // Not while there is an update.
        fs::write(&new, "x").unwrap();
        let _turn = own.turn.lock().unwrap();
        assert!(!own.clean_up(&places) && new.is_file());
    }

    #[test]
    fn what_is_handed_over() {
        let b: Before = serde_json::from_str(r#"{"from":"0.2.0","at":[-1200,35],"entered":{"name":"Ada #1"},"something_later":[1]}"#).unwrap();
        assert_eq!((&b.from[..], b.at, b.entered["name"].as_str(), b.in_the_downloads), ("0.2.0", Some((-1200, 35)), Some("Ada #1"), false));
        assert_eq!(serde_json::from_str::<Before>("{}").unwrap().at, None);
    }

    #[test]
    fn one_at_a_time() {
        let f = Folder::new("lock");
        let (places, one, two) = (Places::below(&f.0), Own::new("a".into()), Own::new("b".into()));
        assert!(one.is_the_only_one(&places) && !two.is_the_only_one(&places));
        // The second one takes the place of the first. Somebody opens the program again and again meanwhile: none of these is ever the only one.
        thread::scope(|s| {
            let next = s.spawn(|| two.is_next(&places));
            let again = || assert!((0..50).all(|_| !Own::new("c".into()).is_the_only_one(&places)));
            thread::sleep(Duration::from_millis(100));
            again();
            assert!(!next.is_finished(), "as long as the first one is there");
            *one.lock.lock().unwrap() = None; // it goes
            again();
            next.join().unwrap();
        });
        assert!(!one.is_the_only_one(&places));
        assert!(one.stands(false) && !one.stands(false));
    }
}
