//! The link of Meta's page belongs to somebody else. It is taken, held, and given back in every case: byte for byte, also after a crash, and also when
//! somebody else has written there in between.
//!
//! All of it on links that are made up, one for each story: the real one is never touched. What only needs the registry runs with all the others. What has
//! to be opened by Windows itself is left out, because a program that has been started by an app out of the Store writes into a registry of its own, and
//! Windows does not know a link that stands there: `tests\unpackaged.ps1` starts them as a double click would.

use super::Folder;
use crate::system::wide;
use crate::venture::link::{Link, META_LINK, No, Way, answers};
use crate::venture::registry::{self, Value};
use std::cell::{Cell, RefCell};
use std::ffi::OsString;
use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use std::process::{Child, Command};
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::mpsc::channel;
use std::thread;
use std::time::{Duration, Instant};
use windows_sys::Win32::System::Registry::{HKEY, HKEY_CURRENT_USER, KEY_READ, REG_EXPAND_SZ, REG_SZ, RegCloseKey, RegDeleteTreeW, RegOpenKeyExW};
use windows_sys::Win32::System::Threading::{CreateMutexW, ReleaseMutex, WaitForSingleObject};
use windows_sys::Win32::UI::Shell::{SEE_MASK_FLAG_NO_UI, SHELLEXECUTEINFOW, ShellExecuteExW};

/// So many seconds what Windows starts may take until it has done something. On a PC that is full of other work ten were not enough.
pub const PATIENCE: u64 = 90;

pub fn wait(seconds: u64, mut what: impl FnMut() -> bool) -> bool {
    let until = Instant::now() + Duration::from_secs(seconds);
    while Instant::now() < until {
        if what() {
            return true;
        }
        thread::sleep(Duration::from_millis(30));
    }
    what()
}

/// Runs this very program once more, with only this one test in it. What stands behind it, the test finds in `behind`.
pub fn once_more(test: &str) -> Command {
    let mut c = Command::new(std::env::current_exe().unwrap());
    c.args(["--exact", "--ignored", "--nocapture", test, "--"]);
    c
}

pub fn behind() -> Vec<OsString> {
    std::env::args_os().skip_while(|a| a != "--").skip(1).collect()
}

/// A link that nobody else has, and the folder in which its answers arrive. When this goes nothing of it is left.
pub struct Made {
    pub scheme: String,
    pub folder: Folder,
    choice: String,
}

impl Made {
    pub fn up() -> Self {
        static COUNT: AtomicU32 = AtomicU32::new(0);
        let scheme = format!("oculus-coop-test-{}-{}", std::process::id(), COUNT.fetch_add(1, Ordering::Relaxed));
        let choice = format!(r"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\{scheme}");
        Made { scheme, folder: Folder::new(), choice }
    }

    fn link(&self) -> Link {
        Self::of(&self.scheme, &self.folder.0)
    }

    /// Windows starts INSTALLER, the program itself, built with the feature "pretend". Without that it starts this very program, as `second` below.
    pub fn of(scheme: &str, folder: &Path) -> Link {
        let what = if std::env::var_os("INSTALLER").is_some() { "" } else { "--exact --ignored --nocapture tests::the_link::second -- " };
        Link::made_up(scheme, folder.into(), format!("\"{}\" {what}--pretend-link {scheme} \"{}\"", second_program().display(), folder.display()))
    }

    pub fn key(&self, below: &str) -> String {
        format!(r"Software\Classes\{}{below}", self.scheme)
    }

    fn note(&self) -> String {
        format!(r"Software\H3VR2 Co-op\link-tests\{}", self.scheme)
    }

    /// Everything that stands there, as Windows' own program says it, and the bytes of the three values.
    pub fn all(&self) -> (String, [Option<Value>; 3]) {
        let said = Command::new("reg").args(["query", &format!(r"HKCU\{}", self.key("")), "/s"]).output().unwrap();
        let value = |below: &str, name: &str| registry::read(&self.key(below), name).unwrap();
        (String::from_utf8_lossy(&said.stdout).into(), [value("", ""), value("", "URL Protocol"), value(r"\shell\open\command", "")])
    }

    /// The same, only what this program has to do with. It asks nobody, so it can be asked a thousand times.
    fn quickly(&self) -> ([Option<Value>; 3], [bool; 4], bool) {
        let value = |below: &str, name: &str| registry::read(&self.key(below), name).unwrap();
        let keys = ["", r"\shell", r"\shell\open", r"\shell\open\command"].map(|below| registry::exists(&self.key(below)).unwrap());
        ([value("", ""), value("", "URL Protocol"), value(r"\shell\open\command", "")], keys, registry::exists(&self.note()).unwrap())
    }

    pub fn command(&self) -> String {
        registry::read(&self.key(r"\shell\open\command"), "").unwrap().and_then(|v| v.as_text()).unwrap_or_default()
    }

    pub fn is_ours(&self) -> bool {
        self.command().contains(META_LINK)
    }

    /// Nothing of it is anywhere.
    fn is_gone(&self) {
        assert_eq!((registry::exists(&self.key("")).unwrap(), registry::exists(&self.note()).unwrap()), (false, false), "{}", self.command());
    }

    fn is_as(&self, before: &(String, [Option<Value>; 3])) {
        assert_eq!(&self.all(), before);
        assert!(!registry::exists(&self.note()).unwrap(), "the note is still there");
    }

    /// As a browser does it. Whether Windows has started something.
    pub fn is_opened(&self, address: &str) -> bool {
        opens(address)
    }

    /// A program that has the link, as Meta's app has the real one. It writes down with what it is started.
    pub fn owner(&self, name: &str) -> Owner {
        let (got, script) = (self.folder.0.join(format!("{name}.txt")), self.folder.0.join(format!("{name}.cmd")));
        // Each argument in a line of its own, as it comes. "echo(" says nothing by itself; what is in an address with a % in it stays as it is.
        fs::write(&script, format!("@echo off\r\nsetlocal DisableDelayedExpansion\r\n>>\"{}\" echo(%*\r\n", got.display())).unwrap();
        Owner { got, command: format!("cmd.exe /d /c \"\"{}\" --url \"%1\"\"", script.display()) }
    }

    pub fn settles(&self, owner: &Owner, kind: u32) {
        let put = |below: &str, name: &str, v: Value| registry::write(&self.key(below), name, &v).unwrap();
        put("", "", Value::text("URL:Made up"));
        put("", "URL Protocol", Value::text(""));
        put("", "Of his own", Value::of_bytes(&[1, 2]));
        put(r"\DefaultIcon", "", Value::text("his.ico"));
        put(r"\shell\open\command", "", Value { kind, ..Value::text(&owner.command) });
    }

    /// Exactly as it stands on a PC with Meta's app: three values and nothing else, and two of them are the same as ours.
    fn is_metas(&self, owner: &Owner) {
        registry::write(&self.key(""), "", &Value::text(&format!("URL:{}", self.scheme))).unwrap();
        registry::write(&self.key(""), "URL Protocol", &Value::text("")).unwrap();
        registry::write(&self.key(r"\shell\open\command"), "", &Value::text(&owner.command)).unwrap();
    }

    pub fn takes_it_back(&self, owner: &Owner) {
        registry::write(&self.key(r"\shell\open\command"), "", &Value::text(&owner.command)).unwrap();
    }

    /// Something watches over this key.
    fn nobody_may_write(&self, below: &str, no: bool) {
        let script = format!(
            "$k = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('{}', 'ReadWriteSubTree', 'ChangePermissions,ReadPermissions'); $a = $k.GetAccessControl('Access'); $r = [Security.AccessControl.RegistryAccessRule]::new([Security.Principal.WindowsIdentity]::GetCurrent().User, 'SetValue', 'Deny'); $a.{}($r); $k.SetAccessControl($a)",
            self.key(below),
            if no { "AddAccessRule" } else { "RemoveAccessRule" }
        );
        let done = Command::new("powershell").args(["-NoProfile", "-Command", &script]).output().unwrap();
        assert!(done.status.success() && done.stderr.is_empty(), "{}", String::from_utf8_lossy(&done.stderr));
    }

    /// The program that waits, in a process of its own, for whoever wants to kill it.
    fn somebody_waits(&self) -> Child {
        let child = once_more("tests::the_link::first").arg(&self.scheme).arg(&self.folder.0).spawn().unwrap();
        assert!(wait(20, || self.is_ours()), "it has the link");
        child
    }

    fn somebody_waited_and_was_killed(&self) {
        let mut child = self.somebody_waits();
        child.kill().unwrap();
        child.wait().unwrap();
        assert!(self.is_ours(), "nobody has given it back");
    }
}

impl Drop for Made {
    fn drop(&mut self) {
        for key in [self.key(""), self.note(), self.choice.clone()] {
            unsafe { RegDeleteTreeW(HKEY_CURRENT_USER, wide(key).as_ptr()) };
        }
        for key in [r"Software\H3VR2 Co-op\link-tests", r"Software\H3VR2 Co-op"] {
            let _ = registry::delete_empty(key);
        }
    }
}

pub struct Owner {
    got: PathBuf,
    command: String,
}

impl Owner {
    /// The addresses with which it has been started. What cmd.exe writes of a letter that is not in every alphabet depends on the PC.
    pub fn got(&self) -> Vec<String> {
        let all = String::from_utf8_lossy(&fs::read(&self.got).unwrap_or_default()).into_owned();
        all.lines().map(|l| l.trim().trim_start_matches("--url ").trim_matches('"').to_string()).collect()
    }
}

pub fn opens(address: &str) -> bool {
    opens_as(address, None)
}

/// `verb`: what somebody wants to do with it. None: whatever is usual there.
fn opens_as(address: &str, verb: Option<&str>) -> bool {
    let (name, verb) = (wide(address), verb.map(wide));
    let mut how: SHELLEXECUTEINFOW = unsafe { std::mem::zeroed() };
    how.cbSize = size_of::<SHELLEXECUTEINFOW>() as u32;
    how.fMask = SEE_MASK_FLAG_NO_UI;
    how.lpFile = name.as_ptr();
    how.lpVerb = verb.as_ref().map_or(std::ptr::null(), |v| v.as_ptr());
    unsafe { ShellExecuteExW(&mut how) != 0 }
}

fn second_program() -> PathBuf {
    std::env::var_os("INSTALLER").map_or_else(|| std::env::current_exe().unwrap(), PathBuf::from)
}

/// What Windows starts when a link is opened: the program does with it what it does in the end.
#[test]
#[ignore = "is started by the others"]
fn second() {
    if let Some(at) = behind().iter().position(|a| a == "--pretend-link") {
        assert!(answers(&behind()[at..]));
    }
}

#[test]
#[ignore = "is started by the others"]
fn first() {
    if let [scheme, folder] = &behind()[..] {
        let link = Made::of(&scheme.to_string_lossy(), folder.as_ref());
        let _held = link.take().unwrap();
        thread::sleep(Duration::from_secs(120));
    }
}

// ---------------------------------------------------------------- what only needs the registry

#[test]
fn nobody_had_it() {
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    assert!(m.is_ours() && m.folder.0.join("waiting").exists());
    assert_eq!(registry::read(&m.key(""), "URL Protocol").unwrap(), Some(Value::text("")));
    drop(held);
    m.is_gone();
    assert_eq!(crate::files::below(&m.folder.0).unwrap(), Vec::<PathBuf>::new());
    link.give_back().unwrap();
    m.is_gone();
}

/// With whatever else he has written there, in the one kind of text and in the other.
#[test]
fn somebody_had_it() {
    for kind in [REG_SZ, REG_EXPAND_SZ] {
        let m = Made::up();
        m.settles(&m.owner("his"), kind);
        let before = m.all();
        let link = m.link();
        let held = link.take().unwrap();
        assert!(m.is_ours() && m.all() != before);
        drop(held);
        m.is_as(&before);
    }
}

/// Something is missing, a text has no end, one is no text at all: it comes back as it was.
#[test]
fn he_had_it_in_an_odd_way() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let no_end: Vec<u8> = "URL:odd".encode_utf16().flat_map(u16::to_le_bytes).collect();
    registry::write(&m.key(""), "", &Value { kind: REG_SZ, bytes: no_end }).unwrap();
    registry::delete(&m.key(""), "URL Protocol").unwrap();
    registry::write(&m.key(r"\shell\open\command"), "", &Value::of_bytes(&[7, 0, 255])).unwrap();
    let before = m.all();
    drop(m.link().take().unwrap());
    m.is_as(&before);

    // Only the first of the keys is there, and it is empty: it stays, and nothing else does.
    let m = Made::up();
    registry::write(&m.key(""), "x", &Value::text("")).unwrap();
    registry::delete(&m.key(""), "x").unwrap();
    let before = m.all();
    drop(m.link().take().unwrap());
    m.is_as(&before);
    assert!(registry::exists(&m.key("")).unwrap());
}

/// Meta's app for the PC names itself exactly as this program does, "URL:oculus". So what is ours cannot be told from what is his, and nothing of his may go.
#[test]
fn his_words_are_the_same_as_ours() {
    let same = |m: &Made, owner: &Owner| {
        m.settles(owner, REG_SZ);
        registry::write(&m.key(""), "", &Value::text(&format!("URL:{}", m.scheme))).unwrap();
    };
    // It was there before.
    let m = Made::up();
    same(&m, &m.owner("his"));
    let before = m.all();
    drop(m.link().take().unwrap());
    m.is_as(&before);

    // It is installed while this program waits, and at the end it has everything that it has written.
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    same(&m, &m.owner("his"));
    let his = m.all();
    drop(held);
    m.is_as(&his);

    // The same, and this program has seen it in between, and has taken the link once more.
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    same(&m, &m.owner("his"));
    let his = m.all();
    assert!(held.stays() && m.is_ours());
    drop(held);
    m.is_as(&his);
}

/// It is installed after this program has crashed.
#[test]
fn somebody_comes_after_a_crash() {
    let m = Made::up();
    std::mem::forget(m.link().take().unwrap());
    m.settles(&m.owner("his"), REG_SZ);
    registry::write(&m.key(""), "", &Value::text(&format!("URL:{}", m.scheme))).unwrap();
    let his = m.all();
    m.link().give_back().unwrap();
    m.is_as(&his);
}

#[test]
fn he_takes_it_back_while_we_wait() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let link = m.link();
    let held = link.take().unwrap();
    assert!(held.stays());
    let newer = m.owner("newer");
    for turn in 1..=3 {
        m.takes_it_back(&newer);
        assert!(held.stays() && m.is_ours(), "ours again, {turn}");
    }
    m.takes_it_back(&newer);
    assert!(!held.stays(), "the fourth time it is left to him");
    let left = m.all();
    drop(held);
    m.is_as(&left);
    assert_eq!((m.command(), &left.1[0]), (newer.command.clone(), &Some(Value::text("URL:Made up"))), "his name for it is back as well");

    // What he has written last comes back.
    let held = link.take().unwrap();
    let newest = m.owner("newest");
    m.takes_it_back(&newest);
    assert!(held.stays());
    drop(held);
    assert_eq!(m.command(), newest.command);
    // Also when nobody has looked since.
    let held = link.take().unwrap();
    m.takes_it_back(&newer);
    drop(held);
    assert_eq!(m.command(), newer.command);
    // Or he has uninstalled his program in the meantime.
    let held = link.take().unwrap();
    assert!(Command::new("reg").args(["delete", &format!(r"HKCU\{}", m.key("")), "/f"]).output().unwrap().status.success());
    drop(held);
    m.is_gone();
}

#[test]
fn he_has_chosen_a_program_in_windows_itself() {
    for name in ["UserChoice", "UserChoiceLatest"] {
        let m = Made::up();
        m.settles(&m.owner("his"), REG_SZ);
        let before = m.all();
        registry::write(&format!(r"{}\{name}", m.choice), "ProgId", &Value::text("Made.Up")).unwrap();
        assert!(matches!(m.link().take(), Err(No::Chosen)));
        m.is_as(&before);
    }
}

/// The program lies in a folder in whose name Windows would see something else.
#[test]
fn a_percent_in_the_folder() {
    let m = Made::up();
    let link = Link::made_up(&m.scheme, m.folder.0.clone(), r#""C:\50% of it\x.exe""#.into());
    assert!(matches!(link.take(), Err(No::Percent)));
    m.is_gone();
}

/// Something watches over the registry. Then nothing has changed, and nothing says that something had to go back.
#[test]
fn windows_does_not_allow_it() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    m.nobody_may_write(r"\shell\open\command", true);
    let come = m.link().take().err();
    m.nobody_may_write(r"\shell\open\command", false);
    assert!(matches!(&come, Some(No::Windows(e)) if e.kind() == std::io::ErrorKind::PermissionDenied), "{come:?}");
    m.is_as(&before);

    // It begins in the middle: then what could be given back is given back, and the note stays for the rest.
    let link = m.link();
    let held = link.take().unwrap();
    m.nobody_may_write("", true);
    drop(held);
    m.nobody_may_write("", false);
    assert!(m.command() == before.1[2].as_ref().unwrap().as_text().unwrap() && registry::exists(&m.note()).unwrap());
    m.link().give_back().unwrap();
    m.is_as(&before);
}

/// It cannot be given back at this moment. Then the note stays, and the next start does it.
#[test]
fn it_goes_back_the_next_time() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    let link = m.link();
    std::mem::forget(link.take().unwrap());
    // Half of it has been given back, and then the PC went off.
    registry::write(&m.key(""), "", &Value::text("URL:Made up")).unwrap();
    m.link().give_back().unwrap();
    m.is_as(&before);
    // Whatever else stands where the note does: nothing had been changed yet.
    registry::write(&m.note(), "before", &Value::text(r#"{"values":[nul"#)).unwrap();
    m.link().give_back().unwrap();
    m.is_as(&before);
}

/// The program ends in the middle of it, by itself or with Windows: from then on nobody takes the link any more, also not whoever still waits.
#[test]
fn the_program_ends_while_somebody_waits() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    let link = m.link();
    let held = link.take().unwrap();
    link.close().unwrap();
    m.is_as(&before);
    assert!(held.stays());
    m.is_as(&before);
    drop(held);
    assert!(link.take().is_err());
    m.is_as(&before);
}

/// Whoever comes with an answer while somebody waits only lays it down. This is what the second program does, without Windows in between.
#[test]
fn an_answer_comes() {
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    assert_eq!(held.answer(), None);
    let address = format!("{}://link/x?token=0123&blob=Ab%2B-_", m.scheme);
    m.link().comes(&address);
    assert!(m.is_ours(), "the link stays where it is");
    assert_eq!(held.answer().as_deref(), Some("oculus://link/x?token=0123&blob=Ab%2B-_"), "as Meta calls it");
    assert!(!m.folder.0.join("answer").exists());
    // The button was pressed twice: nobody has to hear the same once more.
    m.link().comes(&address);
    assert_eq!(held.answer(), None);
    for other in ["://y", "-client://z"].map(|rest| m.scheme.clone() + rest) {
        m.link().comes(&other);
        assert_eq!(held.answer(), Some(other.replace(&m.scheme, "oculus")));
    }
    let s = &m.scheme;
    for bad in ["http://x".into(), format!("{s}:x"), format!("{s}://a\"b"), format!("{s}://a b"), format!("{s}://a\nb"), format!("{s}://ü"), format!("{s}x://a"), format!("{s}://{}", "x".repeat(40_000)), String::new()] {
        m.link().comes(&bad);
        assert_eq!(held.answer(), None, "{}", bad.chars().take(60).collect::<String>());
    }
    assert!(!answers(&[]) && !answers(&["--check".into()]) && !answers(&["--pretend-link".into()]));
}

/// The program or the PC goes off before this change, the how-manieth it is, and nothing is changed any more. `half`: a value whose key was not there has its
/// key by then. Whether it has got so far.
fn goes_off_before(change: u32, half: bool, does: impl FnOnce()) -> bool {
    let count = Rc::new(Cell::new(0));
    let n = count.clone();
    registry::BEFORE.set(Some(Box::new(move |what, key| {
        if what == "read" {
            return Ok(());
        }
        n.set(n.get() + 1);
        if n.get() == change && half && what == "write" && !registry::exists(key)? {
            registry::write(key, "x", &Value::text(""))?;
            registry::delete(key, "x")?;
        }
        if n.get() >= change { Err(io::Error::other("it is off")) } else { Ok(()) }
    })));
    does();
    registry::BEFORE.set(None);
    count.get() >= change
}

/// Somebody makes a key of his own below ours in the very moment in which the empty one goes. Then that stays, and it is no error.
#[test]
fn something_comes_into_an_empty_key() {
    let m = Made::up();
    let (key, below) = (m.key(r"\a"), m.key(r"\a\b"));
    registry::write(&key, "x", &Value::text("")).unwrap();
    registry::delete(&key, "x").unwrap();
    let his = below.clone();
    registry::BEFORE.set(Some(Box::new(move |what, _| if what == "delete key" { registry::write(&his, "", &Value::text("his")) } else { Ok(()) })));
    let come = registry::delete_empty(&key);
    registry::BEFORE.set(None);
    assert!(come.is_ok() && registry::exists(&below).unwrap(), "{come:?}");
}

/// Somebody takes the same key away in the very moment in which it is looked at. Then it is not there, and that is no error either: so it is with the keys above
/// the notes, which all the stories here share.
#[test]
fn a_key_goes_while_it_is_looked_at() {
    let m = Made::up();
    let (key, over) = (m.key(r"\a"), AtomicBool::new(false));
    let come = thread::scope(|s| {
        s.spawn(|| {
            while !over.load(Ordering::Relaxed) {
                let _ = registry::write(&key, "x", &Value::text("")).and_then(|_| registry::delete(&key, "x"));
                let _ = registry::delete_empty(&key);
            }
        });
        let come = (0..20_000).try_for_each(|_| registry::read(&key, "x").and_then(|_| registry::delete(&key, "x")).and_then(|_| registry::delete_empty(&key)));
        over.store(true, Ordering::Relaxed);
        come
    });
    assert!(come.is_ok(), "{come:?}");
}

/// Wherever it goes off, the next start brings everything to what it was before, also when somebody has written himself in again in between.
#[test]
fn it_goes_off_at_any_moment() {
    registry::NO_DISK.set(true);
    let mut count = 0;
    for state in ["nobody", "his", "metas", "only the command", "an empty key", "another verb"] {
        for (comes_back, half) in [(false, false), (false, true), (true, false), (true, true)] {
            for change in 1.. {
                let m = Made::up();
                let put = |below: &str, name: &str, text: &str| registry::write(&m.key(below), name, &Value::text(text)).unwrap();
                match state {
                    "nobody" => {}
                    "his" => m.settles(&m.owner("his"), REG_EXPAND_SZ),
                    "metas" => m.is_metas(&m.owner("his")),
                    "only the command" => put(r"\shell\open\command", "", "his.exe %1"),
                    "an empty key" => {
                        put("", "x", "");
                        registry::delete(&m.key(""), "x").unwrap();
                    }
                    _ => put(r"\shell\print\command", "", "print.exe %1"),
                }
                let (before, newer, is_newer) = (m.quickly(), m.owner("newer"), Cell::new(false));
                let goes_off = goes_off_before(change, half, || {
                    let link = m.link();
                    let Ok(held) = link.take() else { return };
                    if comes_back {
                        let counts = registry::BEFORE.take();
                        m.takes_it_back(&newer);
                        is_newer.set(true);
                        registry::BEFORE.set(counts);
                        held.stays();
                    }
                    drop(held);
                });
                m.link().give_back().unwrap();
                let mut right = before.clone();
                if is_newer.get() {
                    // His newest command counts, with the keys that it needs. All the rest is as it was; what was not there may be what he has found there.
                    let now = m.quickly();
                    (right.0[2], right.1) = (Some(Value::text(&newer.command)), [true; 4]);
                    for n in 0..2 {
                        right.0[n] = right.0[n].clone().or(now.0[n].clone());
                    }
                }
                assert_eq!(m.quickly(), right, "{state}, before change {change}, he comes back: {comes_back}, half: {half}");
                count += 1;
                if !goes_off {
                    break;
                }
            }
        }
    }
    assert!(count > 200, "{count}");
}

/// The link and the note lie in two files. When the PC goes off just after the link was given back, the note must not be the only one of them that has been
/// written: our command would stand there, and nobody would know what was there before.
#[test]
fn the_link_is_on_the_disk_before_the_note_goes() {
    let m = Made::up();
    m.is_metas(&m.owner("his"));
    let before = m.all();
    let link = m.link();
    let held = link.take().unwrap();
    let said = Rc::new(RefCell::new(Vec::new()));
    let hears = said.clone();
    registry::BEFORE.set(Some(Box::new(move |what, key| Ok(if what != "read" { hears.borrow_mut().push((what.to_string(), key.to_string())) }))));
    drop(held);
    registry::BEFORE.set(None);
    let said = said.borrow();
    let changed = said.iter().rposition(|(what, key)| what == "write" && key.starts_with(&m.key(""))).unwrap();
    let kept = said.iter().rposition(|(what, key)| what == "keep" && key == r"Software\Classes").expect("it is written to the disk");
    let forgotten = said.iter().position(|(what, key)| what == "delete key" && *key == m.note()).unwrap();
    assert!(changed < kept && kept < forgotten, "{said:?}");
    m.is_as(&before);

    // It cannot be written: then the note stays for the next start, and giving back a second time does no harm. Taking it in between does not hang on that.
    let no_disk = || Some(Box::new(|what: &str, key: &str| if what == "keep" && key == r"Software\Classes" { Err(io::Error::other("the disk")) } else { Ok(()) }) as registry::Before);
    let held = link.take().unwrap();
    registry::BEFORE.set(no_disk());
    drop(held);
    assert!(registry::exists(&m.note()).unwrap() && !m.is_ours());
    let held = link.take().unwrap();
    assert!(m.is_ours());
    drop(held);
    registry::BEFORE.set(None);
    m.link().give_back().unwrap();
    m.is_as(&before);
}

/// He writes himself in while the link is given back, before each single look at the registry and before each change. Only between the last look and the
/// change that belongs to it he can come too late.
#[test]
fn somebody_writes_at_the_same_moment() {
    registry::NO_DISK.set(true);
    for (was_his, may_be) in [(true, 1), (false, 2)] {
        let (mut lost, mut moments) = (Vec::new(), 0);
        for moment in 1.. {
            let m = Made::up();
            if was_his {
                m.is_metas(&m.owner("his"));
            }
            let newest = m.owner("newest");
            let link = m.link();
            let held = link.take().unwrap();
            let (n, key, command, came) = (Cell::new(0), m.key(r"\shell\open\command"), Value::text(&newest.command), Rc::new(Cell::new(false)));
            let comes = came.clone();
            registry::BEFORE.set(Some(Box::new(move |_, _| {
                n.set(n.get() + 1);
                if n.get() == moment {
                    comes.set(true);
                    registry::write(&key, "", &command)?;
                }
                Ok(())
            })));
            drop(held);
            registry::BEFORE.set(None);
            if !came.get() {
                break;
            }
            m.link().give_back().unwrap();
            moments += 1;
            if m.command() != newest.command {
                lost.push(moment);
            }
        }
        assert!(moments > 10 && lost.len() <= may_be, "{lost:?} of {moments}");
    }
}

/// Somebody deletes the note while the page is open: a cleaner, an uninstaller, whoever tidies up by hand. The one that waits knows it all the same.
#[test]
fn the_note_is_deleted_while_the_page_is_open() {
    for how in ["ends", "closes", "looks", "looks, and crashes", "he comes back"] {
        for was_his in [true, false] {
            let m = Made::up();
            let (his, newer) = (m.owner("his"), m.owner("newer"));
            if was_his {
                m.settles(&his, REG_SZ);
            }
            let before = m.all();
            let link = m.link();
            let held = link.take().unwrap();
            registry::delete_key(&m.note()).unwrap();
            match how {
                "ends" => drop(held),
                "closes" => {
                    link.close().unwrap();
                    m.is_as(&before);
                    drop(held);
                }
                "looks" => {
                    assert!(held.stays() && registry::exists(&m.note()).unwrap(), "it is noted once more");
                    drop(held);
                }
                "looks, and crashes" => {
                    assert!(held.stays());
                    std::mem::forget(held);
                    m.link().give_back().unwrap();
                }
                _ => {
                    m.takes_it_back(&newer);
                    assert!(held.stays() && m.is_ours());
                    registry::delete_key(&m.note()).unwrap();
                    drop(held);
                    assert_eq!(m.command(), newer.command);
                    if was_his {
                        assert_eq!(m.quickly().0[0], before.1[0], "his name for it");
                    }
                    continue;
                }
            }
            m.is_as(&before);
        }
    }
}

/// This program was ended while the link was here, and then somebody opens a link of Meta's app, of whatever shape that is. The link goes back at once, and
/// whatever could be handed on is.
#[test]
fn any_link_brings_it_back() {
    for (rest, is_handed_on) in [("://store/app/123", true), (":store", true), ("://x?name=Ada L", true), ("://x?a=`b`&c=<d>", true), ("://x?a=%1F%20%L%l", true), ("://x\"y", false), ("://x\ny", false), ("", false)] {
        let m = Made::up();
        let his = m.owner("his");
        m.is_metas(&his);
        let before = m.all();
        std::mem::forget(m.link().take().unwrap());
        let address = format!("{}{rest}", m.scheme);
        m.link().comes(&address);
        m.is_as(&before);
        if is_handed_on {
            assert!(wait(PATIENCE, || !his.got().is_empty()), "{rest}");
            assert_eq!(his.got(), [address]);
        } else {
            thread::sleep(Duration::from_millis(300));
            assert_eq!(his.got(), Vec::<String>::new(), "{rest}");
        }
    }
    // A quote in it makes several arguments of it, and one can come without any.
    for pieces in [&["x://a", "b\"", "--check"][..], &[]] {
        let m = Made::up();
        m.is_metas(&m.owner("his"));
        let before = m.all();
        std::mem::forget(m.link().take().unwrap());
        let mut words: Vec<OsString> = vec!["--pretend-link".into(), m.scheme.clone().into(), m.folder.0.clone().into(), META_LINK.into()];
        words.extend(pieces.iter().map(OsString::from));
        assert!(answers(&words));
        m.is_as(&before);
    }
}

/// While the page is open such a link of his app comes, which can be no answer: the one that waits has no use for it, so his app gets it.
#[test]
fn a_link_that_is_no_answer_while_the_page_is_open() {
    let m = Made::up();
    let his = m.owner("his");
    m.is_metas(&his);
    let link = m.link();
    let held = link.take().unwrap();
    m.link().comes(&format!("{}:store", m.scheme));
    assert!(wait(PATIENCE, || !his.got().is_empty()) && held.answer().is_none() && m.is_ours());
    assert_eq!(his.got(), [format!("{}:store", m.scheme)]);
}

/// The program ends when an answer has just been laid down, or one comes while it ends. It stays in no file.
#[test]
fn no_answer_stays_when_the_program_ends() {
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    let address = format!("{}://link/x?token=0123&blob=x", m.scheme);
    m.link().comes(&address);
    fs::write(m.folder.0.join("answer.part"), "half of another one").unwrap();
    assert!(m.folder.0.join("answer").exists());
    link.close().unwrap();
    assert_eq!(crate::files::below(&m.folder.0).unwrap(), Vec::<PathBuf>::new());
    m.link().comes(&address);
    assert_eq!(crate::files::below(&m.folder.0).unwrap(), Vec::<PathBuf>::new());
    drop(held);
    m.is_gone();
}

/// Another program hangs with the link in its hand. At the end of the program nobody has ten seconds for that.
#[test]
fn somebody_holds_it_up_at_the_end() {
    let m = Made::up();
    m.is_metas(&m.owner("his"));
    let before = m.all();
    let link = m.link();
    let held = link.take().unwrap();
    let (name, (tell, holds), (ends, over)) = (wide(format!("Local\\H3VR2 Co-op {}", m.scheme)), channel(), channel::<()>());
    let hangs = thread::spawn(move || unsafe {
        let one = CreateMutexW(std::ptr::null(), 0, name.as_ptr());
        WaitForSingleObject(one, 1000);
        tell.send(()).unwrap();
        let _ = over.recv();
        ReleaseMutex(one);
    });
    holds.recv().unwrap();
    let began = Instant::now();
    link.close().unwrap();
    let took = began.elapsed();
    m.is_as(&before);
    ends.send(()).unwrap();
    hangs.join().unwrap();
    assert!(took >= Duration::from_millis(900) && took < Duration::from_secs(3), "{took:?}");
    drop(held);
}

/// Beside the command stands something that counts more than that. Then the answer would never come here, and he would wait for half an hour.
#[test]
fn somebody_has_written_more_than_a_command() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    registry::write(&m.key(r"\shell\open\command"), "DelegateExecute", &Value::text("{7A1B0D2E-0000-4000-8000-00000000C00B}")).unwrap();
    let before = m.all();
    let come = m.link().take().err();
    assert!(matches!(come, Some(No::Chosen)), "{come:?}");
    m.is_as(&before);
    assert_eq!(crate::files::below(&m.folder.0).unwrap(), [PathBuf::from("his.cmd")], "nobody waits any more");
}

// ---------------------------------------------------------------- what Windows itself has to open

#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn windows_brings_the_answer() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    let link = m.link();
    let held = link.take().unwrap();
    for address in [format!("{}://link/?token=0123&blob={}", m.scheme, "Ab%2B-_".repeat(4200)), format!("{}://link/frl_login?token=0123&blob=Ab%2B-_%22x%20y", m.scheme)] {
        assert!(m.is_opened(&address));
        let mut answer = None;
        assert!(wait(PATIENCE, || { answer = held.answer(); answer.is_some() }), "{} letters", address.len());
        assert_eq!(answer.unwrap(), address.replace(&m.scheme, "oculus"));
    }
    // The last one was not meant for us.
    held.hand_on();
    held.hand_on();
    let his = m.owner("his");
    assert!(wait(PATIENCE, || !his.got().is_empty()));
    thread::sleep(Duration::from_millis(500));
    assert_eq!(his.got(), [format!("{}://link/frl_login?token=0123&blob=Ab%2B-_%22x%20y", m.scheme)], "once");
    drop(held);
    m.is_as(&before);
}

/// The link goes back, and this one is handed on, once, with not a letter changed. Nothing of ours is started a second time.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn it_was_killed_and_then_such_a_link_is_opened() {
    for kind in [REG_SZ, REG_EXPAND_SZ] {
        let m = Made::up();
        let his = m.owner("his");
        m.settles(&his, kind);
        let before = m.all();
        m.somebody_waited_and_was_killed();
        // Whoever cleans up by hand deletes the folder. The note does not lie in there.
        let _ = fs::remove_file(m.folder.0.join("waiting"));
        let address = format!("{}://his/own?x=1&y=%22a%20b%22&z={}", m.scheme, "q".repeat(500));
        assert!(m.is_opened(&address));
        assert!(wait(PATIENCE, || !his.got().is_empty()), "handed on");
        thread::sleep(Duration::from_millis(500));
        assert_eq!(his.got(), [address]);
        m.is_as(&before);
        assert!(!m.folder.0.join("answer").exists());
    }
}

/// Where Windows really has this key of the user: "\\REGISTRY\\USER\\S-1-5-21-..._Classes" is another file than "\\REGISTRY\\USER\\S-1-5-21-...".
fn really(key: &str) -> String {
    #[link(name = "ntdll")]
    unsafe extern "system" {
        fn NtQueryKey(key: HKEY, what: i32, into: *mut u16, room: u32, needs: *mut u32) -> i32;
    }
    const NAME: i32 = 3;
    let (mut k, mut name, mut needs) = (std::ptr::null_mut(), [0u16; 1000], 0);
    unsafe {
        assert_eq!(RegOpenKeyExW(HKEY_CURRENT_USER, wide(key).as_ptr(), 0, KEY_READ, &mut k), 0, "{key}");
        assert_eq!(NtQueryKey(k, NAME, name.as_mut_ptr(), 2000, &mut needs), 0);
        RegCloseKey(k);
    }
    // How long it is comes first, in four bytes.
    String::from_utf16_lossy(&name[2..(needs / 2) as usize])
}

/// The links lie in a file of their own. What is written to the disk before the note goes is that one, and not the one with the note.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn the_links_and_the_note_lie_in_two_files() {
    let m = Made::up();
    let link = m.link();
    let held = link.take().unwrap();
    let (written, link, note) = (really(r"Software\Classes"), really(&m.key("")), really(&m.note()));
    assert!(written.ends_with("_Classes") && link.starts_with(&format!("{written}\\")) && !note.contains("_Classes"), "{written}\n{link}\n{note}");
    drop(held);
}

/// The same with links that no page of Meta's would send. Without this program he would get each of them.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn it_was_killed_and_then_an_odd_link_is_opened() {
    for rest in [":store", "://store/app?name=Ada L", "://store/app?name=`x`", "://store/app?name=Çağrı"] {
        let m = Made::up();
        let his = m.owner("his");
        m.settles(&his, REG_SZ);
        let before = m.all();
        m.somebody_waited_and_was_killed();
        assert!(m.is_opened(&format!("{}{rest}", m.scheme)));
        assert!(wait(PATIENCE, || !his.got().is_empty()), "{rest}");
        m.is_as(&before);
    }
}

/// He has a verb of his own that is the usual one there. Whoever says "open", as the browsers do, comes to us all the same; only who says nothing comes to
/// him. Then he reads at the end that he should take another browser, and that is right.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn his_usual_verb_is_another_one() {
    let m = Made::up();
    let his = m.owner("his");
    m.settles(&his, REG_SZ);
    registry::write(&m.key(r"\shell"), "", &Value::text("launch")).unwrap();
    registry::write(&m.key(r"\shell\launch\command"), "", &Value::text(&his.command)).unwrap();
    let before = m.all();
    let link = m.link();
    let held = link.take().unwrap();
    assert!(opens_as(&format!("{}://link/x?token=1", m.scheme), Some("open")));
    assert!(wait(PATIENCE, || held.answer().is_some()) && his.got().is_empty());
    assert!(m.is_opened(&format!("{}://link/x?token=2", m.scheme)));
    assert!(wait(PATIENCE, || !his.got().is_empty()) && held.answer().is_none());
    drop(held);
    m.is_as(&before);
}

#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn it_was_killed_and_then_it_is_started_again() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    m.somebody_waited_and_was_killed();
    m.link().give_back().unwrap();
    m.is_as(&before);
    // Or the next one takes it at once.
    m.somebody_waited_and_was_killed();
    m.somebody_waited_and_was_killed();
    drop(m.link().take().unwrap());
    m.is_as(&before);
}

/// Our command stands there, and nobody knows what was there before: it goes, and that is the end. Nothing is started again and again.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn ours_without_a_note() {
    let m = Made::up();
    m.somebody_waited_and_was_killed();
    registry::delete_key(&m.note()).unwrap();
    assert!(m.is_opened(&format!("{}://x", m.scheme)));
    assert!(wait(PATIENCE, || !registry::exists(&m.key("")).unwrap()));
    m.is_gone();
}

/// Somebody has noted a command that leads back to this program.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn nobody_starts_ourselves() {
    let m = Made::up();
    let got = m.folder.0.join("started.txt");
    let back = format!("cmd.exe /d /c \"echo x>>\"{}\" & \"{}\" \"%1\"\"", got.display(), second_program().display());
    registry::write(&m.key(r"\shell\open\command"), "", &Value::text(&back)).unwrap();
    m.somebody_waited_and_was_killed();
    assert!(m.is_opened(&format!("{}://x", m.scheme)));
    assert!(wait(PATIENCE, || m.command() == back), "given back");
    thread::sleep(Duration::from_secs(1));
    assert!(!got.exists(), "and not called");
}

/// Two programs at the same time: one waits, and one that comes with an address looks whether anybody does.
#[test]
#[ignore = "only outside of an app from the Store: tests\\unpackaged.ps1"]
fn many_answers_at_once() {
    let m = Made::up();
    m.settles(&m.owner("his"), REG_SZ);
    let before = m.all();
    let link = m.link();
    for _ in 0..3 {
        let held = link.take().unwrap();
        for n in 0..8 {
            assert!(m.is_opened(&format!("{}://{n}", m.scheme)));
        }
        let mut last = None;
        assert!(wait(20, || { last = held.answer().or(last.take()); last.is_some() }));
        thread::sleep(Duration::from_millis(300));
        assert!(m.is_ours() && held.stays());
        drop(held);
    }
    // The last of them may still be on their way: they are handed on, and change nothing.
    thread::sleep(Duration::from_secs(2));
    m.is_as(&before);
}
