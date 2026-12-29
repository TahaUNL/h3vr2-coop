//! A headset that exists only in the memory of this program. It takes the place of adb: the same commands go in, and the same words come out as from a real
//! one, with the rules that matter here. Who may touch what, what an uninstall takes, which signature goes over which, and what the mod does at the first
//! start. Its cable can be pulled at every single call, other things go wrong when they are told to, and it looks at everything that is deleted: is there
//! still a copy of that?
//!
//! The tests run on it (src/tests), and a program that is built with the feature "pretend" has it in the place of a real one.
#![cfg_attr(not(test), allow(dead_code))] // the window needs less of it than the tests

pub mod apk;
#[cfg(feature = "venture")]
pub mod meta;
mod player;
pub mod server;
mod shell;
mod storage;
mod watch;
#[cfg(feature = "pretend")]
pub mod window;

use crate::adb::Adb;
use crate::places::Places;
use crate::process::{Answer, Meanwhile};
use crate::report::Stop;
use crate::setup::Setup;
use crate::tailscale::Tailscale;
use std::collections::{BTreeMap, VecDeque};
use std::ffi::OsStr;
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex, MutexGuard};
use std::thread;
use std::time::Duration;
use server::{NEWEST, Server};
#[cfg(test)]
pub use storage::Owner;
#[cfg(not(test))]
use storage::Owner;
use storage::{Storage, Stored, parent};

#[cfg(test)]
pub use player::Start;
pub use player::{Deed, a_save, saved};
#[cfg(test)]
pub use player::{data_of, in_the_vault};
#[cfg(all(test, feature = "venture"))]
pub use player::right;

const SERIAL: &str = "PRETEND0HEADSET";
const OVER_WIFI: &str = "192.168.0.9:5555";
const PHONE: &str = "PRETEND0PHONE";

/// What is connected to the PC.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Connected {
    Headset,
    Nothing,
    /// The headset has not said yes yet.
    Unauthorized,
    Offline,
    TwoHeadsets,
    PhoneOnly,
    /// With a headset that has not said yes yet.
    PhoneFirst,
    PhoneToo,
    /// By cable and by Wi-Fi.
    Twice,
    /// It has just been switched on.
    Starting,
}

/// When the cable comes out of a call.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Moment {
    /// The call never arrives.
    Before,
    /// In the middle: half a file, half of the files, the first of several commands.
    Middle,
    /// Everything has been done, but nobody hears of it.
    After,
    /// The same, and adb does not even complain.
    Silent,
}

#[derive(Clone, PartialEq, Debug)]
pub enum Fault {
    /// This one still goes as usual; the next fault in the list is for the next call.
    None,
    /// It says this, and does nothing.
    Refuse(&'static str),
    /// It comes to its end, and one bit of what it has written is another one.
    Corrupt,
    /// Half of it, and then the room is full or the connection breaks.
    Half,
    /// The SHA-256 that it says is a wrong one.
    WrongSum,
    /// It never comes back.
    Hang,
    /// Everybody can see that this file is there, but it cannot be read.
    Unreadable(&'static str),
    /// Of the commands in this line the first one that has these words in it does nothing, and complains. The others are left out or not, as the line has it.
    One(&'static str),
}

/// How something is done that is not done as usual.
#[derive(Clone, Copy, Default)]
struct Doing {
    half: bool,
    corrupt: bool,
    wrong_sum: bool,
    unreadable: Option<&'static str>,
    fails: Option<&'static str>,
}

#[derive(Clone)]
pub struct Inside {
    pub storage: Storage,
    pub connected: Connected,
    pub cable_is_out: bool,
    pub game_runs: bool,
    /// The save as the game has read it when it was opened. It writes that when he quits it.
    has_read: BTreeMap<String, Stored>,
    /// How many other accounts of the headset have the game, too, and have played it.
    pub other_accounts: usize,
    /// How many of them have it and have never opened it. So it is after an installation that was meant for all of them.
    pub never_opened: usize,
    /// How many other accounts there are.
    pub accounts: usize,
    /// Of the storage, in bytes.
    pub capacity: u64,
    pub storage_is_allowed: bool,
    pub log: String,
    /// The data that belong to each build of the game: the files, and the SHA-256 of each.
    right_data: BTreeMap<u32, Vec<(String, String)>>,

    pub calls: Vec<String>,
    /// The cable comes out at this call, counted from 1.
    pub pull_at: Option<(usize, Moment)>,
    /// What goes wrong with the first call that fits.
    pub faults: Vec<(String, Fault)>,
    /// What the player does after the first call that fits.
    pub meanwhile: Option<(String, fn(&Pretend))>,
    /// What the player does while the program waits for him, one after the other.
    pub deeds: VecDeque<Deed>,
    /// How often the program has waited.
    pub idle: u32,
    /// What should never have happened.
    pub wrong: Vec<String>,
    /// What has been written over the cable into the folder of the game.
    pub written_into_the_game: Vec<String>,
    /// The folders on the PCs in which copies of his saves can lie.
    pub pcs: Vec<PathBuf>,
    /// The game comes back from his library: then nobody has to keep its data.
    pub the_store_brings_it: bool,
    /// The build that he gets from there.
    pub in_the_store: u32,
    /// They come from a PC, so nobody has to keep them on the headset.
    pub a_pc_has_the_data: bool,
}

/// How fast it is. In the tests nothing takes any time.
#[derive(Clone, Copy)]
pub struct Pace {
    pub call: f64,
    pub bytes_over_the_cable: f64,
    pub bytes_inside: f64,
}

pub struct Pretend {
    inside: Mutex<Inside>,
    pub pace: Mutex<Option<Pace>>,
}

/// adb would be here.
pub struct Cable(pub Arc<Pretend>);

impl Adb for Cable {
    fn exe(&self) -> Result<PathBuf, Stop> {
        Ok(PathBuf::from(r"C:\Pretend\adb.exe"))
    }

    fn run(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
        meanwhile()?;
        self.0.call(arguments, meanwhile).map(Answer::as_adb_writes_it)
    }

    fn pause(&self, how_long: Duration) {
        if self.0.pace().is_some() {
            return thread::sleep(how_long);
        }
        let deed = {
            let mut inside = self.0.inside();
            inside.idle += 1;
            inside.deeds.pop_front()
        };
        match deed {
            Some(deed) => self.0.does(deed),
            None => assert!(self.0.inside().idle < 100, "the program waits for something that nobody does"),
        }
    }
}

/// A PC with this headset on its cable. Everything that the program has on it lies in this folder.
pub fn pc(headset: &Arc<Pretend>, folder: &Path) -> Setup {
    let places = Places::below(folder);
    #[cfg(feature = "venture")]
    let venture = Arc::new(meta::Meta::new().venture(&places));
    headset.inside().pcs.push(places.saves());
    // Another window of the tests can be putting away all of it at this very moment.
    let made = || fs::create_dir_all(folder.join("Program")).is_ok();
    assert!((0..40).any(|_| made() || { thread::sleep(Duration::from_millis(50)); false }), "a folder for the program");
    Setup {
        cable: crate::headset::Cable::new(Box::new(Cable(headset.clone())), places.passing()),
        tailscale: Arc::new(Tailscale::new(places.passing(), apk::tailscales_certificate(), Server::of(NEWEST).opens())),
        github: Arc::new(crate::release::GitHub::nobody()),
        own: crate::update::Own::new(folder.join("Program").join(crate::release::FILE)),
        log: Default::default(),
        known: Mutex::new(crate::look::Known::on(&places)),
        seen: Default::default(),
        shown: Default::default(),
        places,
        maker: apk::certificate(),
        right: player::right(),
        fetches: None,
        disk: crate::files::disk,
        languages: Box::new(Vec::new), // never those of whoever runs the tests
        #[cfg(feature = "venture")]
        venture,
    }
}

/// What is in a file, and how large it is. The data in the window are nearly all zeros: of a file as large as these only what is before the last zeros.
fn read(file: &Path) -> std::io::Result<(Vec<u8>, u64)> {
    if fs::metadata(file)?.len() < 1 << 30 {
        return fs::read(file).map(|all| { let size = all.len() as u64; (all, size) });
    }
    let (mut from, mut all, mut size, mut piece) = (fs::File::open(file)?, Vec::new(), 0u64, vec![0; 1 << 20]);
    loop {
        let n = from.read(&mut piece)?;
        if n == 0 {
            return Ok((all, size));
        }
        if let Some(last) = piece[..n].iter().rposition(|b| *b != 0) {
            all.resize(size as usize, 0);
            all.extend_from_slice(&piece[..=last]);
        }
        size += n as u64;
    }
}

/// What has not been written into it takes no room on the disk.
#[cfg(any(feature = "venture", feature = "pretend"))]
fn takes_no_room(file: &fs::File) {
    use std::os::windows::io::AsRawHandle;
    use windows_sys::Win32::System::IO::DeviceIoControl;
    use windows_sys::Win32::System::Ioctl::FSCTL_SET_SPARSE;
    let mut n = 0;
    unsafe { DeviceIoControl(file.as_raw_handle(), FSCTL_SET_SPARSE, std::ptr::null(), 0, std::ptr::null_mut(), 0, &mut n, std::ptr::null_mut()) };
}

/// "^pull .*base.apk": these pieces stand in the call, one after the other, and with "^" the first one at its beginning.
fn fits(pattern: &str, call: &str) -> bool {
    let (from_the_start, pattern) = pattern.strip_prefix('^').map_or((false, pattern), |p| (true, p));
    let mut rest = call;
    pattern.split(".*").enumerate().all(|(n, piece)| match rest.find(piece) {
        Some(at) if at == 0 || n > 0 || !from_the_start => {
            rest = &rest[at + piece.len()..];
            true
        }
        _ => false,
    })
}

/// Another number each time, for whatever has another name each time on a real headset.
fn one_more() -> u32 {
    static COUNT: AtomicU32 = AtomicU32::new(1);
    COUNT.fetch_add(1, Ordering::Relaxed)
}

fn no(words: impl Into<String>) -> Answer {
    Answer { ok: false, out: String::new(), err: words.into() }
}

impl Pretend {
    pub fn new() -> Arc<Self> {
        let mut storage = Storage::default();
        for folder in ["/data/local/tmp", "/data/app"] {
            storage.make_folder(folder, Owner::System);
        }
        for folder in ["/sdcard/Android/data", "/sdcard/Android/obb"] {
            storage.make_folder_of_the_apps(folder);
        }
        Arc::new(Pretend {
            inside: Mutex::new(Inside {
                storage,
                connected: Connected::Headset,
                cable_is_out: false,
                game_runs: false,
                has_read: BTreeMap::new(),
                other_accounts: 0,
                never_opened: 0,
                accounts: 1,
                capacity: 100 << 30,
                storage_is_allowed: false,
                log: String::new(),
                right_data: BTreeMap::new(),
                calls: Vec::new(),
                pull_at: None,
                faults: Vec::new(),
                meanwhile: None,
                deeds: VecDeque::new(),
                idle: 0,
                wrong: Vec::new(),
                written_into_the_game: Vec::new(),
                pcs: Vec::new(),
                the_store_brings_it: false,
                in_the_store: crate::game::BUILD,
                a_pc_has_the_data: false,
            }),
            pace: Mutex::new(None),
        })
    }

    /// Another headset that is just like this one.
    pub fn another_like_it(&self) -> Arc<Self> {
        Arc::new(Pretend { inside: Mutex::new(self.inside().clone()), pace: Mutex::new(None) })
    }

    pub fn inside(&self) -> MutexGuard<'_, Inside> {
        self.inside.lock().unwrap_or_else(|e| e.into_inner())
    }

    /// Nobody may hold on to it: while something takes its time somebody else can look at the headset.
    fn pace(&self) -> Option<Pace> {
        *self.pace.lock().unwrap()
    }

    /// `pattern`: see `fits`.
    pub fn goes_wrong(&self, pattern: &str, fault: Fault) {
        self.inside().faults.push((pattern.into(), fault));
    }

    /// The player does this as soon as such a call has been made.
    pub fn goes_on_at(&self, pattern: &str, what: fn(&Pretend)) {
        self.inside().meanwhile = Some((pattern.into(), what));
    }

    // ---------------------------------------------------------------- adb

    fn devices(&self) -> Answer {
        let inside = self.inside();
        let list: &[(&str, &str)] = match inside.connected {
            _ if inside.cable_is_out => &[],
            Connected::Headset | Connected::Starting => &[(SERIAL, "device")],
            Connected::Nothing => &[],
            Connected::Unauthorized => &[(SERIAL, "unauthorized")],
            Connected::Offline => &[(SERIAL, "offline")],
            Connected::TwoHeadsets => &[(SERIAL, "device"), ("PRETEND0OTHER", "device")],
            Connected::PhoneOnly => &[(PHONE, "device")],
            Connected::PhoneFirst => &[(PHONE, "device"), (SERIAL, "unauthorized")],
            Connected::PhoneToo => &[(PHONE, "device"), (SERIAL, "device")],
            Connected::Twice => &[(OVER_WIFI, "device"), (SERIAL, "device")],
        };
        let lines: String = list.iter().map(|(name, state)| format!("{name}\t{state}\r\n")).collect();
        Answer { ok: true, out: format!("List of devices attached\r\n{lines}\r\n"), err: String::new() }
    }

    /// Whatever is not this headset: it only says who it is.
    fn somebody_else(name: &str, line: &str) -> Option<Answer> {
        let (maker, model, serial) = match name {
            PHONE => ("Google", "Pixel 9", PHONE),
            "PRETEND0OTHER" => ("Oculus", "Quest 2", "PRETEND0OTHER"),
            _ => return None,
        };
        Some(Answer { ok: line.contains("getprop"), out: format!("{maker}\n{model}\n{serial}\nend-of-answer 0\n"), err: String::new() })
    }

    fn call(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
        let words: Vec<String> = arguments.iter().map(|a| a.to_string_lossy().into_owned()).collect();
        if words[0] == "devices" {
            return Ok(self.devices());
        }
        let [dash_s, device, command, rest @ ..] = &words[..] else { return Ok(no("adb.exe: usage")) };
        assert_eq!(dash_s, "-s", "every call names its device");
        let line = words[2..].join(" ");
        if let Some(answer) = Self::somebody_else(device, &line) {
            return Ok(answer);
        }
        let gone = no(format!("adb.exe: device '{device}' not found"));
        let (moment, fault) = {
            let mut inside = self.inside();
            let there = !inside.cable_is_out && ([Connected::Nothing, Connected::Unauthorized, Connected::Offline, Connected::PhoneOnly, Connected::PhoneFirst].iter().all(|c| *c != inside.connected));
            if !there || device != SERIAL && !(device == OVER_WIFI && inside.connected == Connected::Twice) {
                return Ok(gone);
            }
            inside.calls.push(line.clone());
            let moment = inside.pull_at.filter(|(n, _)| *n == inside.calls.len()).map(|(_, m)| m);
            let at = inside.faults.iter().position(|(pattern, _)| fits(pattern, &line));
            let fault = at.map(|n| inside.faults.remove(n).1);
            if moment.is_some() {
                inside.cable_is_out = true;
            }
            (moment, fault)
        };
        if moment == Some(Moment::Before) {
            return Ok(gone);
        }
        if fault == Some(Fault::Hang) {
            loop {
                meanwhile()?;
                thread::sleep(Duration::from_millis(5));
            }
        }
        if let Some(Fault::Refuse(words)) = fault {
            let end = if command == "shell" { "end-of-answer 1\n" } else { "" };
            return Ok(Answer { ok: false, out: end.into(), err: format!("{words}\n") });
        }
        let how = Doing { half: fault == Some(Fault::Half) || moment == Some(Moment::Middle), corrupt: fault == Some(Fault::Corrupt), wrong_sum: fault == Some(Fault::WrongSum), unreadable: if let Some(Fault::Unreadable(path)) = fault { Some(path) } else { None }, fails: if let Some(Fault::One(words)) = fault { Some(words) } else { None } };
        self.takes(|p| p.call, meanwhile)?;
        let answer = match &command[..] {
            "shell" => self.shell(&rest.join(" "), how, moment == Some(Moment::Middle), meanwhile)?,
            "push" => self.push(Path::new(&rest[0]), &rest[1], how, meanwhile)?,
            "pull" => self.pull(&rest[0], Path::new(&rest[1]), how, meanwhile)?,
            "logcat" => Answer { ok: true, out: self.inside().log.clone(), err: String::new() },
            other => no(format!("adb.exe: unknown command {other}")),
        };
        let deed = self.inside().meanwhile.take_if(|(pattern, _)| fits(pattern, &line));
        if let Some((_, what)) = deed {
            what(self);
        }
        Ok(match moment {
            None => answer,
            Some(Moment::Silent) => no(""),
            Some(_) => gone,
        })
    }

    /// Lets the time pass that this would take on a real headset.
    fn takes(&self, seconds: impl Fn(Pace) -> f64, meanwhile: Meanwhile) -> Result<(), Stop> {
        let Some(pace) = self.pace() else { return Ok(()) };
        let until = std::time::Instant::now() + Duration::from_secs_f64(seconds(pace));
        while std::time::Instant::now() < until {
            meanwhile()?;
            thread::sleep(Duration::from_millis(15));
        }
        Ok(())
    }

    /// Writes a file, bit by bit when that takes its time. What has been written so far can be seen meanwhile.
    fn grows(&self, path: &str, file: Stored, bytes_a_second: impl Fn(Pace) -> f64, meanwhile: Meanwhile) -> Result<(), Stop> {
        let mut so_far = 0.0;
        while let Some(pace) = self.pace().filter(|_| so_far < file.size as f64) {
            self.inside().storage.write_into(path, Stored::new(file.bytes.clone(), so_far as u64, file.owner, file.mode));
            meanwhile()?;
            let begun = std::time::Instant::now();
            thread::sleep(Duration::from_millis(15));
            so_far += begun.elapsed().as_secs_f64() * bytes_a_second(pace); // it can become faster in between
        }
        self.inside().storage.write_into(path, file);
        Ok(())
    }

    fn push(&self, from: &Path, to: &str, how: Doing, meanwhile: Meanwhile) -> Result<Answer, Stop> {
        let folder = to.trim_end_matches('/');
        let name = from.file_name().unwrap().to_string_lossy();
        let inside_it = to.ends_with('/') || self.inside().storage.is_folder(folder);
        let at = if inside_it { format!("{folder}/{name}") } else { folder.to_string() };
        let mut files: Vec<(PathBuf, String)> = match crate::files::below(from) {
            Ok(all) => all.into_iter().map(|f| (from.join(&f), format!("{at}/{}", f.to_string_lossy().replace('\\', "/")))).collect(),
            Err(_) if from.is_file() => vec![(from.into(), at)],
            Err(_) => return Ok(no(format!("adb: error: cannot stat '{}': No such file or directory", from.display()))),
        };
        let one = files.len() == 1;
        if how.half && !one {
            files.truncate(files.len() / 2);
        }
        for (n, (here, there)) in files.iter().enumerate() {
            let (bytes, size) = read(here).unwrap();
            // adb removes what is there first. Everybody may read what it writes.
            let mut file = Stored::new(Arc::new(bytes), size, Owner::Shell, 0o666);
            if how.corrupt && n == 0 {
                file = file.spoiled();
            }
            if how.half && one {
                file = file.half();
            }
            self.inside().note_a_write("push", there);
            self.inside().storage.remove(there);
            self.grows(there, file, |p| p.bytes_over_the_cable, meanwhile)?;
        }
        if how.half {
            return Ok(no(format!("adb: error: failed to copy '{}': remote write failed: No space left on device", from.display())));
        }
        Ok(self.transferred(&from.display().to_string(), "pushed", files.len(), files.iter().map(|(here, _)| fs::metadata(here).map_or(0, |m| m.len())).sum()))
    }

    fn pull(&self, from: &str, to: &Path, how: Doing, meanwhile: Meanwhile) -> Result<Answer, Stop> {
        // What lies in a folder into which it can't look it does not even see. At a file that it can't read it breaks off, and leaves an empty one: seen on a real headset.
        let (one, mut all) = {
            let inside = self.inside();
            let sees = |p: &String| inside.storage.the_shell_may(parent(p), 5);
            (inside.storage.file(from).cloned(), inside.storage.below(from).into_iter().filter(sees).map(|p| (p.clone(), inside.storage.file(&p).unwrap().clone())).collect::<Vec<_>>())
        };
        let closed = all.iter().position(|(p, _)| !self.inside().storage.the_shell_may(p, 4)).map(|at| {
            all.truncate(at + 1);
            all[at].0.clone()
        });
        let name = from.rsplit('/').next().unwrap();
        let at = if to.is_dir() { to.join(name) } else { to.to_path_buf() };
        let mut files: Vec<(PathBuf, Stored)> = match one {
            Some(file) => vec![(at.clone(), file)],
            None if !all.is_empty() => all.into_iter().map(|(p, f)| (at.join(p[from.len() + 1..].split('/').collect::<PathBuf>()), f)).collect(),
            None => return Ok(no(format!("adb: error: failed to stat remote object '{from}': No such file or directory"))),
        };
        if let Some(closed) = &closed {
            let empty = files.pop().unwrap().0;
            let left = fs::create_dir_all(empty.parent().unwrap()).and_then(|_| fs::write(&empty, b""));
            assert!(left.is_ok());
            files.iter().try_for_each(|(here, file)| fs::create_dir_all(here.parent().unwrap()).and_then(|_| fs::write(here, &file.bytes[..]))).unwrap();
            return Ok(no(format!("adb: error: failed to copy '{closed}' to '{}': remote open failed: Permission denied", empty.display())));
        }
        let single = files.len() == 1;
        if how.half && !single {
            files.truncate(files.len() / 2);
        }
        for (n, (here, file)) in files.iter().enumerate() {
            let mut file = file.clone();
            if how.corrupt && n == 0 {
                file = file.spoiled();
            }
            if how.half && single {
                file = file.half();
            }
            // It grows as it comes: the bytes that there are, and behind them zeros.
            let up_to = |n: u64| fs::write(here, &file.bytes[..file.bytes.len().min(n as usize)]).and_then(|_| fs::OpenOptions::new().write(true).open(here)?.set_len(n));
            let (begun, pace) = (std::time::Instant::now(), self.pace());
            let mut come = fs::create_dir_all(here.parent().unwrap());
            while let Some(so_far) = pace.map(|p| (begun.elapsed().as_secs_f64() * p.bytes_over_the_cable) as u64).filter(|n| *n < file.size) {
                come = come.and_then(|_| up_to(so_far));
                meanwhile()?;
                thread::sleep(Duration::from_millis(15));
            }
            if come.and_then(|_| up_to(file.size)).is_err() {
                return Ok(no(format!("adb: error: cannot create file '{}'", here.display())));
            }
        }
        if how.half {
            return Ok(no(format!("adb: error: failed to copy '{from}': connection reset")));
        }
        Ok(self.transferred(from, "pulled", files.len(), files.iter().map(|(_, file)| file.size).sum()))
    }

    /// As adb 37 says it when nobody watches it.
    fn transferred(&self, what: &str, done: &str, files: usize, bytes: u64) -> Answer {
        let seconds = (bytes as f64 / self.pace().map_or(33e6, |p| p.bytes_over_the_cable)).max(0.001);
        let rate = format!("{:.1} MB/s ({bytes} bytes in {seconds:.3}s)", bytes as f64 / seconds / f64::from(1 << 20));
        Answer { ok: true, out: format!("{what}: {files} file{} {done}, 0 skipped. {rate}\n", if files == 1 { "" } else { "s" }), err: String::new() }
    }
}
