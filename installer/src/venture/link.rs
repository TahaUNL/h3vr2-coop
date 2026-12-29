//! The page on which he signs in at Meta ends with an address that begins with "oculus:", and Windows opens such an address with whatever program the
//! registry names. That is somebody else's: Meta's own app for the PC. So while the page is open this program stands there in its place, and in every
//! case the other one gets the link back:
//!
//! - Before anything is changed, what stands there is noted, in the registry as well: whoever deletes the folder of this program does not lose it. The
//!   one that waits remembers it besides, for somebody who deletes the note.
//! - It goes back at the end of the waiting, at every start of this program, and when such an address comes although nobody waits for one.
//! - Only what is ours is taken away. When somebody has written himself in again in between, it is his already.
//! - This program never starts itself: a command that names it is not called, whoever has written it.
//!
//! Three values are written, all of them for this user alone, and nothing else is.

use super::registry::{self, Value};
use crate::files;
use crate::places::Places;
use crate::system::wide;
use serde::{Deserialize, Serialize};
use std::cell::{Cell, RefCell};
use std::ffi::OsString;
use std::fs::{self, File, TryLockError};
use std::io;
use std::path::PathBuf;
use std::ptr::null;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, MutexGuard};
use std::thread;
use std::time::{Duration, Instant};
use windows_sys::Win32::Foundation::{CloseHandle, HANDLE};
use windows_sys::Win32::System::Threading::{CreateMutexW, CreateProcessW, PROCESS_INFORMATION, ReleaseMutex, STARTUPINFOW, WaitForSingleObject};
use windows_sys::Win32::UI::Shell::{ASSOCSTR_COMMAND, ASSOCSTR_DELEGATEEXECUTE, SHCNE_ASSOCCHANGED, SHCNF_IDLIST, SHChangeNotify};
use windows_sys::Win32::UI::WindowsAndMessaging::{ASFW_ANY, AllowSetForegroundWindow};

/// Stands in front of the address when Windows starts this program with it. Whatever command has this in it is ours, also one of an earlier version.
pub const META_LINK: &str = "--meta-link";
const NOTES: &str = r"Software\H3VR2 Co-op";
/// The one value in which all of the note stands. So it is there as a whole or not at all, whenever this program is ended.
const BEFORE: &str = "before";
/// Of an address. Windows starts nothing with a line of more than 32,767.
const LONGEST: usize = 32_000;
/// So often it is taken again from somebody who writes himself in while this program waits. Whoever does it once more needs it more than we do.
const AGAIN: u32 = 3;
/// One at a time has the link. Whoever holds that up for longer hangs, and nobody else must hang with him; least of all when the program ends.
const PATIENCE: Duration = Duration::from_secs(10);
const AT_THE_END: Duration = Duration::from_secs(1);

/// The keys that have to be there, each below the one before it.
const KEYS: [&str; 4] = ["", r"\shell", r"\shell\open", r"\shell\open\command"];
/// The three values: in which of the keys, and their names. The command is the last one: as long as it is ours, it can be seen that something has to go back.
const VALUES: [(usize, &str); 3] = [(0, ""), (0, "URL Protocol"), (3, "")];
const COMMAND: usize = 2;

/// Why it cannot be had.
#[derive(Debug)]
pub enum No {
    /// He has chosen a program for it in Windows itself, or somebody has written more there than a command. That counts more than what is written here.
    Chosen,
    /// In a command Windows takes a % for the beginning of something else.
    Percent,
    /// Windows, or something that watches over it, does not allow it.
    Windows(io::Error),
}

impl From<io::Error> for No {
    fn from(e: io::Error) -> Self {
        No::Windows(e)
    }
}

/// The way on which an answer of Meta's page comes back here. The tests and the pretend window have one that leads through no registry.
pub trait Way: Send + Sync {
    /// Whether it can be had, as far as that can be seen without changing anything.
    fn can_be_had(&self) -> Result<(), No>;
    /// From now on what he opens with this link comes here, until that is dropped.
    fn take(&self) -> Result<Box<dyn Held + '_>, No>;
    /// Does nothing when it has been given back already. What could not be given back stays noted, for the next time.
    fn give_back(&self) -> io::Result<()>;
    /// The program ends: it is given back, and nobody takes it any more.
    fn close(&self) -> io::Result<()>;
}

/// The link is with us, until this is dropped.
pub trait Held {
    /// The answer that has come since the last time, as the tool wants it. It is deleted at once.
    fn answer(&self) -> Option<String>;
    /// Is it still with us? Somebody can write himself in again: then he is noted anew, and it is taken once more, a few times. Otherwise `false`.
    fn stays(&self) -> bool;
    /// The last answer was meant for whoever has the link otherwise: he gets it, once.
    fn hand_on(&self);
}

pub struct Link {
    scheme: String,
    /// Where the note lies.
    note: String,
    /// In it: `waiting`, which is held locked as long as somebody waits, and `answer`.
    folder: PathBuf,
    /// This program, as it stands in a command.
    us: String,
    /// The program ends. From here on nobody takes it any more.
    over: AtomicBool,
    /// What stood there, as long as the link is with this program: the note as well can be deleted by somebody.
    kept: Mutex<Option<Note>>,
    /// The file that is held locked as long as this program waits.
    waiting: Mutex<Option<File>>,
}

/// What stood there.
#[derive(Clone, Default, PartialEq, Debug, Serialize, Deserialize)]
struct Note {
    values: [Option<Value>; 3],
    keys: [bool; 4],
}

/// One at a time looks at the link and changes it, in all programs of this user.
struct Alone(HANDLE);

impl Drop for Alone {
    fn drop(&mut self) {
        unsafe {
            ReleaseMutex(self.0);
            CloseHandle(self.0);
        }
    }
}

impl Link {
    pub fn of_meta(folder: PathBuf) -> Self {
        assert!(!cfg!(test), "a test never touches the real one");
        let us = std::env::current_exe().unwrap_or_default();
        Self::of("oculus", format!(r"{NOTES}\link"), folder, format!("\"{}\"", us.display()))
    }

    fn of(scheme: &str, note: String, folder: PathBuf, us: String) -> Self {
        Link { scheme: scheme.into(), note, folder, us, over: AtomicBool::new(false), kept: Mutex::default(), waiting: Mutex::default() }
    }

    /// One that nobody has: the tests never touch the real one. `us`: what Windows starts.
    #[cfg(any(test, feature = "pretend"))]
    pub fn made_up(scheme: &str, folder: PathBuf, us: String) -> Self {
        assert!(scheme.starts_with("oculus-coop-test"), "never the real one");
        Self::of(scheme, format!(r"{NOTES}\link-tests\{scheme}"), folder, us)
    }

    fn key(&self, n: usize) -> String {
        format!(r"Software\Classes\{}{}", self.scheme, KEYS[n])
    }

    fn ours(&self) -> [Value; 3] {
        [format!("URL:{}", self.scheme), String::new(), format!("{} {META_LINK} \"%1\"", self.us)].map(|t| Value::text(&t))
    }

    fn value_now(&self, n: usize) -> io::Result<Option<Value>> {
        registry::read(&self.key(VALUES[n].0), VALUES[n].1)
    }

    fn is_with_us(&self) -> io::Result<bool> {
        Ok(is_our_command(&self.value_now(COMMAND)?))
    }

    fn alone(&self, patience: Duration) -> Alone {
        let name = wide(format!("Local\\H3VR2 Co-op {}", self.scheme));
        unsafe {
            let one = CreateMutexW(null(), 0, name.as_ptr());
            WaitForSingleObject(one, patience.as_millis() as u32);
            Alone(one)
        }
    }

    fn kept(&self) -> MutexGuard<'_, Option<Note>> {
        self.kept.lock().unwrap_or_else(|e| e.into_inner())
    }

    // ---------------------------------------------------------------- the note

    fn what_is_there(&self) -> io::Result<Note> {
        let mut now = Note::default();
        for n in 0..VALUES.len() {
            now.values[n] = self.value_now(n)?;
        }
        for n in 0..KEYS.len() {
            now.keys[n] = registry::exists(&self.key(n))?;
        }
        Ok(now)
    }

    /// On the disk before anything is changed.
    fn write_note(&self, note: &Note) -> io::Result<()> {
        registry::write(&self.note, BEFORE, &Value::text(&serde_json::to_string(note)?))?;
        registry::keep(&self.note)?;
        if self.read_note()?.as_ref() == Some(note) { Ok(()) } else { Err(io::Error::other("the note is not what has been written")) }
    }

    /// Only a whole one counts: what else may stand there has not been written before a change.
    fn read_note(&self) -> io::Result<Option<Note>> {
        Ok(registry::read(&self.note, BEFORE)?.and_then(|v| serde_json::from_str(&v.as_text()?).ok()))
    }

    /// The one that has the link knows it best.
    fn noted(&self) -> io::Result<Option<Note>> {
        match self.kept().clone() {
            Some(note) => Ok(Some(note)),
            None => self.read_note(),
        }
    }

    fn forget(&self) -> io::Result<()> {
        registry::delete_key(&self.note)?;
        let above = self.note.match_indices('\\').map(|(at, _)| &self.note[..at]).filter(|k| k.len() >= NOTES.len());
        above.collect::<Vec<_>>().into_iter().rev().try_for_each(registry::delete_empty)
    }

    // ---------------------------------------------------------------- taking it, and giving it back

    /// Each by itself: when one of them does not go, the others do all the same. Returns whether anything had to go back.
    fn undo(&self) -> io::Result<bool> {
        let (note, ours) = (self.noted()?, self.ours());
        let (is_noted, was_with_us) = (note.is_some(), self.is_with_us()?);
        let mut come = vec![];
        for n in 0..VALUES.len() {
            let (key, name) = (self.key(VALUES[n].0), VALUES[n].1);
            // Looked at directly before it is changed: somebody can write himself in at this very moment.
            let (with_us, now) = match self.is_with_us().and_then(|with_us| Ok((with_us, self.value_now(n)?))) {
                Ok(seen) => seen,
                Err(e) => {
                    come.push(Err(e));
                    continue;
                }
            };
            let is_ours = if n == COMMAND { is_our_command(&now) } else { now.as_ref() == Some(&ours[n]) };
            // When the command is somebody else's by now, the other two may be his as well, although they look like ours. Then nothing is taken away.
            match note.as_ref().and_then(|note| note.values[n].as_ref()) {
                Some(was) if is_ours || (with_us && now.is_none()) => come.push(registry::write(&key, name, was)),
                None if with_us && is_ours => come.push(registry::delete(&key, name)),
                _ => {}
            }
        }
        // Also when the command has gone already: this program can have been ended between the two.
        for n in (0..KEYS.len()).rev().filter(|n| note.as_ref().map_or(was_with_us, |note| !note.keys[*n])) {
            come.push(registry::delete_empty(&self.key(n)));
        }
        if !come.is_empty() {
            tell_windows();
        }
        come.into_iter().collect::<io::Result<()>>()?;
        if self.is_with_us()? { Err(io::Error::other("the link is still here")) } else { Ok(is_noted || was_with_us) }
    }

    /// When something does not go, the note stays, and with it the next start does it.
    fn back(&self) -> io::Result<()> {
        if self.undo()? {
            // The link and the note lie in two files, and Windows writes each of them when it likes. If only the one without the note were on the disk when
            // the PC goes off, our command would stand there, and nobody would know what was there before it.
            registry::keep(r"Software\Classes")?;
        }
        *self.kept() = None;
        self.forget()
    }

    /// Nobody waits any more: the link goes back, and no answer stays. Whoever comes with one after this finds that nobody waits.
    fn lets_go(&self, patience: Duration) -> io::Result<()> {
        let _alone = self.alone(patience);
        let come = self.back();
        *self.waiting.lock().unwrap_or_else(|e| e.into_inner()) = None;
        for file in [self.answer_file(), files::unfinished(&self.answer_file()), self.waiting_file()] {
            let _ = fs::remove_file(file);
        }
        come
    }

    fn put_us_there(&self, note: Note) -> io::Result<()> {
        self.write_note(&note)?;
        *self.kept() = Some(note);
        // The command first: from the first change on it can be seen that it is ours.
        for n in [COMMAND, 0, 1] {
            let ours = &self.ours()[n];
            registry::write(&self.key(VALUES[n].0), VALUES[n].1, ours)?;
            if self.value_now(n)?.as_ref() != Some(ours) {
                return Err(io::Error::other("it is not there after it has been written"));
            }
        }
        tell_windows();
        Ok(())
    }

    /// Has he chosen a program for it in the settings of Windows? That is only looked at.
    fn is_chosen(&self) -> io::Result<bool> {
        let choice = format!(r"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\{}", self.scheme);
        Ok(registry::exists(&format!(r"{choice}\UserChoice"))? || registry::exists(&format!(r"{choice}\UserChoiceLatest"))?)
    }

    /// Whom would Windows start now? A program that it names itself counts more than a command, and a chosen one can stand in places that nobody here knows.
    /// It is asked as the browsers do it. When it asks the player whom to take, he can still take this one.
    fn is_in_force(&self) -> bool {
        let (command, delegate) = (registry::opens_with(&self.scheme, ASSOCSTR_COMMAND), registry::opens_with(&self.scheme, ASSOCSTR_DELEGATEEXECUTE));
        match command {
            Some(c) if c.contains(META_LINK) => delegate.is_none(),
            Some(c) => c.to_lowercase().contains("openwith.exe"),
            None => true,
        }
    }

    fn waiting_file(&self) -> PathBuf {
        self.folder.join("waiting")
    }

    fn answer_file(&self) -> PathBuf {
        self.folder.join("answer")
    }

    fn waits(&self) -> io::Result<()> {
        fs::create_dir_all(&self.folder)?;
        for file in [self.answer_file(), files::unfinished(&self.answer_file())] {
            let _ = fs::remove_file(file);
        }
        let (file, until) = (File::create(self.waiting_file())?, Instant::now() + Duration::from_secs(3));
        loop {
            match file.try_lock() {
                Ok(()) => break,
                // Somebody looks whether anybody waits.
                Err(TryLockError::WouldBlock) if Instant::now() < until => thread::sleep(Duration::from_millis(20)),
                Err(TryLockError::WouldBlock) => return Err(io::ErrorKind::WouldBlock.into()),
                Err(TryLockError::Error(e)) => return Err(e),
            }
        }
        *self.waiting.lock().unwrap_or_else(|e| e.into_inner()) = Some(file);
        Ok(())
    }

    /// The file of somebody who has crashed is not locked.
    fn somebody_waits(&self) -> bool {
        File::open(self.waiting_file()).is_ok_and(|f| matches!(f.try_lock_shared(), Err(TryLockError::WouldBlock)))
    }

    // ---------------------------------------------------------------- the second program, with an address

    /// Windows has started this program because somebody has opened such an address, of whatever shape.
    pub fn comes(&self, address: &str) {
        let his = {
            let _alone = self.alone(PATIENCE);
            if self.somebody_waits() {
                if self.is_answer(address) {
                    // He has just allowed it in his browser, so this program may come to the front, and it hands that on to the one that waits.
                    unsafe { AllowSetForegroundWindow(ASFW_ANY) };
                    let _ = files::write(&self.answer_file(), address.as_bytes());
                    return;
                }
                // Meta's page never answers like that, so it is meant for whoever has the link otherwise.
                self.noted().ok().flatten().and_then(|note| note.values[COMMAND].clone())
            } else {
                // This program has crashed while the link was here. It goes back, whatever it is that has come.
                let _ = self.back();
                registry::read_in_force(&format!("{}{}", self.scheme, KEYS[3]), "").ok().flatten()
            }
        };
        if let Some(command) = his
            && self.is_address(address)
        {
            self.call(&command, address);
        }
    }

    /// What may be given to somebody else, as Windows would have given it to him. Only a quote ends the place in his command where it stands.
    fn is_address(&self, text: &str) -> bool {
        text.len() <= LONGEST && self.behind_the_scheme(text).is_some() && !text.contains(|c: char| c == '"' || c.is_control() || c == char::REPLACEMENT_CHARACTER)
    }

    /// And what the tool gets: an address as a browser makes it, without a blank or anything else over which it could stumble.
    fn is_answer(&self, text: &str) -> bool {
        self.is_address(text) && self.behind_the_scheme(text).is_some_and(|rest| rest.starts_with("//")) && text.bytes().all(|b| b.is_ascii_graphic() && !b"`<>".contains(&b))
    }

    fn behind_the_scheme<'a>(&self, text: &'a str) -> Option<&'a str> {
        let (scheme, rest) = text.split_once(':')?;
        [self.scheme.clone(), format!("{}-client", self.scheme)].iter().any(|s| s.eq_ignore_ascii_case(scheme)).then_some(rest)
    }

    /// Starts what somebody else has written there, with this address. Never ourselves, or one would start the next for ever.
    fn call(&self, command: &Value, address: &str) -> bool {
        let Some(command) = command.as_windows_reads_it() else { return false };
        let small = command.to_lowercase();
        let own = std::env::current_exe().unwrap_or_default();
        let names_us = [Some(own.as_os_str()), own.file_name()].into_iter().flatten().any(|n| small.contains(&n.to_string_lossy().to_lowercase()));
        // Only what stands in his command is a place: in an address "%1F" is a letter.
        let (mut whole, mut rest) = (String::new(), &command[..]);
        while let Some(at) = ["%1", "%L", "%l"].iter().filter_map(|place| rest.find(place)).min() {
            whole = whole + &rest[..at] + address;
            rest = &rest[at + 2..];
        }
        if command.contains(META_LINK) || names_us || whole.is_empty() {
            return false;
        }
        start(&(whole + rest))
    }
}

fn is_our_command(value: &Option<Value>) -> bool {
    value.as_ref().and_then(|v| v.as_text()).is_some_and(|c| c.contains(META_LINK))
}

fn tell_windows() {
    unsafe { SHChangeNotify(SHCNE_ASSOCCHANGED as i32, SHCNF_IDLIST, null(), null()) };
}

fn start(command: &str) -> bool {
    let mut line = wide(command);
    unsafe {
        let mut how: STARTUPINFOW = std::mem::zeroed();
        how.cb = size_of::<STARTUPINFOW>() as u32;
        let mut it: PROCESS_INFORMATION = std::mem::zeroed();
        if CreateProcessW(null(), line.as_mut_ptr(), null(), null(), 0, 0, null(), null(), &how, &mut it) == 0 {
            return false;
        }
        CloseHandle(it.hThread);
        CloseHandle(it.hProcess);
    }
    true
}

impl Way for Link {
    fn can_be_had(&self) -> Result<(), No> {
        if self.us.contains('%') {
            return Err(No::Percent);
        }
        if self.is_chosen()? { Err(No::Chosen) } else { Ok(()) }
    }

    fn take(&self) -> Result<Box<dyn Held + '_>, No> {
        self.can_be_had()?;
        // Whoever comes with an answer looks at this first, and only then at the link. So it is locked before the link is ours.
        self.waits()?;
        let _alone = self.alone(PATIENCE);
        let taken = || {
            self.undo()?;
            if self.over.load(Ordering::SeqCst) {
                return Err(No::Windows(io::ErrorKind::Interrupted.into()));
            }
            self.put_us_there(self.what_is_there()?)?;
            if self.is_in_force() { Ok(()) } else { Err(No::Chosen) }
        };
        if let Err(no) = taken() {
            let _ = self.lets_go(PATIENCE);
            return Err(no);
        }
        Ok(Box::new(WithUs { link: self, again: Cell::new(0), handed_on: Cell::new(false), last: RefCell::default() }))
    }

    fn give_back(&self) -> io::Result<()> {
        let _alone = self.alone(PATIENCE);
        self.back()
    }

    fn close(&self) -> io::Result<()> {
        self.over.store(true, Ordering::SeqCst);
        self.lets_go(AT_THE_END)
    }
}

struct WithUs<'a> {
    link: &'a Link,
    again: Cell<u32>,
    handed_on: Cell<bool>,
    last: RefCell<String>,
}

impl Held for WithUs<'_> {
    fn answer(&self) -> Option<String> {
        let file = self.link.answer_file();
        let answer = fs::read_to_string(&file).ok()?;
        let _ = fs::remove_file(&file);
        // Once more the same one tells us nothing: he has pressed the button twice, or something holds the file.
        let new = self.last.replace(answer.clone()) != answer;
        // Only a made-up link has to be given its real name here.
        (new && self.link.is_answer(&answer)).then(|| format!("oculus{}", &answer[self.link.scheme.len()..]))
    }

    fn stays(&self) -> bool {
        let link = self.link;
        let _alone = link.alone(PATIENCE);
        if link.over.load(Ordering::SeqCst) {
            return true;
        }
        if link.is_with_us().unwrap_or(true) {
            // Somebody has thrown the note away. If this program crashed now, nobody would know any more what stood there.
            let kept = link.kept().clone();
            if let (Ok(None), Some(note)) = (link.read_note(), kept) {
                let _ = link.write_note(&note);
            }
            return true;
        }
        self.again.set(self.again.get() + 1);
        let again = || {
            let (mut now, before, ours) = (link.what_is_there()?, link.noted()?.unwrap_or_default(), link.ours());
            for n in 0..VALUES.len() {
                // What still is as we have written it was something else before.
                if now.values[n].as_ref() == Some(&ours[n]) && before.values[n].is_some() {
                    now.values[n] = before.values[n].clone();
                }
            }
            link.put_us_there(now)
        };
        let ours_again = self.again.get() <= AGAIN && again().is_ok();
        if !ours_again {
            let _ = link.back();
        }
        ours_again
    }

    fn hand_on(&self) {
        let (address, note) = (self.last.borrow(), self.link.noted().ok().flatten());
        if let Some(command) = note.and_then(|n| n.values[COMMAND].clone()).filter(|_| self.link.is_address(&address) && !self.handed_on.replace(true)) {
            self.link.call(&command, &address);
        }
    }
}

impl Drop for WithUs<'_> {
    fn drop(&mut self) {
        let _ = self.link.lets_go(PATIENCE);
    }
}

/// Is this what Windows calls when such an address is opened? Then it is dealt with here, without a window.
pub fn answers(arguments: &[OsString]) -> bool {
    let words: Vec<_> = arguments.iter().map(|a| a.to_string_lossy()).collect();
    let (link, address) = match &words[..] {
        [a, address @ ..] if a == META_LINK => (Link::of_meta(Places::of_this_pc().fetch()), address),
        #[cfg(any(test, feature = "pretend"))]
        [a, scheme, folder, b, address @ ..] if a == "--pretend-link" && b == META_LINK => (Link::made_up(scheme, PathBuf::from(&**folder), String::new()), address),
        _ => return false,
    };
    // With a quote in it, it comes in pieces, and nobody gets those. The link goes back all the same.
    link.comes(if let [address] = address { address } else { "" });
    true
}
