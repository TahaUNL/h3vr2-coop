//! Venture's command line tool, as a process. It is always the one that this program carries, looked at before every start; it keeps what it needs in a
//! folder of its own, so it never meets a Venture that the player has; and it never lives longer than this program.
//!
//! Its words are in words.rs. What it asks Meta, and how often, is up to whoever starts it.

use super::child::{self, Child, Started};
use crate::files;
use crate::parts::{Part, VENTURE, VENTURE_TEXT};
use crate::report::Stop;
use std::ffi::{OsStr, OsString};
use std::fs::{File, OpenOptions};
use std::io::{self, Read, Write};
use std::os::windows::fs::OpenOptionsExt;
use std::path::PathBuf;
use std::ptr::null;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{Receiver, Sender, TryRecvError, channel};
use std::sync::{Mutex, OnceLock};
use std::thread;
use std::time::{Duration, Instant};
use windows_sys::Win32::Foundation::{CloseHandle, HANDLE};
use windows_sys::Win32::Storage::FileSystem::FILE_SHARE_READ;
use windows_sys::Win32::System::Diagnostics::Debug::{SEM_FAILCRITICALERRORS, SEM_NOGPFAULTERRORBOX, SetErrorMode};
use windows_sys::Win32::System::JobObjects::{CreateJobObjectW, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE, JOBOBJECT_EXTENDED_LIMIT_INFORMATION, JobObjectExtendedLimitInformation, SetInformationJobObject, TerminateJobObject};

/// The tests and the pretend window have another one (src/pretend/meta.rs), which asks nobody.
pub trait Tool: Send + Sync {
    fn start(&self, words: &[&OsStr]) -> Result<Box<dyn Running>, Stop>;
    /// The program ends: whatever still runs is ended, and nothing is started any more.
    fn close(&self);
}

/// Everything that it has said up to now.
#[derive(Default, Clone, Debug)]
pub struct Said {
    pub out: String,
    pub err: String,
}

impl Said {
    pub fn all(&self) -> String {
        format!("{}\n{}", self.out, self.err)
    }
}

/// It runs, until it ends or this is dropped.
pub trait Running {
    fn said(&mut self) -> &Said;
    /// One line for its input. Never waits, whether it is read or not.
    fn give(&mut self, line: String);
    /// None as long as it runs. Then whether it was content, and everything that it had to say has been said.
    fn ended(&mut self) -> Option<bool>;
    fn end(&mut self);
}

/// Runs it to its end, for `most` at the longest.
pub fn run(tool: &dyn Tool, words: &[&str], most: Duration) -> Result<(bool, Said), Stop> {
    let mut it = tool.start(&words.iter().map(OsStr::new).collect::<Vec<_>>())?;
    let until = Instant::now() + most;
    loop {
        if let Some(good) = it.ended() {
            return Ok((good, it.said().clone()));
        }
        if Instant::now() > until {
            return Err("Venture's tool doesn't come to an end".into());
        }
        thread::sleep(Duration::from_millis(20));
    }
}

/// The file that is started, and what it has to be.
pub struct Program {
    pub sha256: String,
    pub bytes: Box<dyn Fn() -> Vec<u8> + Send + Sync>,
    /// In front of every command. It would speak the language of Windows otherwise, and only JSON leaves out the player's name where nobody has asked for it.
    pub front: Vec<String>,
    /// Lies beside it: its licence, and where its source is.
    pub text: Option<&'static Part>,
    /// For the tests: where their own server is.
    pub around: Vec<(OsString, OsString)>,
}

impl Program {
    /// The one that lies in this program.
    pub fn ours() -> Self {
        Program { sha256: VENTURE.sha256.into(), bytes: Box::new(|| VENTURE.bytes().into()), front: FRONT.map(String::from).into(), text: Some(&VENTURE_TEXT), around: Vec::new() }
    }
}

pub const FRONT: [&str; 3] = ["--language", "en", "--json"];
pub const NAME: &str = "venture-cli.exe";

pub struct VentureCli {
    program: Program,
    /// Where it lies, and nothing else does.
    pub folder: PathBuf,
    /// What it keeps: the account, its lists, its log.
    account: PathBuf,
    job: OnceLock<Job>,
    over: AtomicBool,
}

/// One at a time: how a crash is dealt with is set for all of this program, for as long as one of them is started.
static STARTING: Mutex<()> = Mutex::new(());

/// Whatever is in it ends when this program does, also after a crash.
struct Job(HANDLE);

unsafe impl Send for Job {}
unsafe impl Sync for Job {}

impl Job {
    fn new() -> Self {
        unsafe {
            let job = CreateJobObjectW(null(), null());
            let mut limits: JOBOBJECT_EXTENDED_LIMIT_INFORMATION = std::mem::zeroed();
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            let size = size_of::<JOBOBJECT_EXTENDED_LIMIT_INFORMATION>() as u32;
            if SetInformationJobObject(job, JobObjectExtendedLimitInformation, (&raw const limits).cast(), size) == 0 {
                return Job(std::ptr::null_mut()); // with this one nothing is started
            }
            Job(job)
        }
    }
}

impl Drop for Job {
    fn drop(&mut self) {
        unsafe { CloseHandle(self.0) };
    }
}

impl VentureCli {
    pub fn new(program: Program, folder: PathBuf, account: PathBuf) -> Self {
        VentureCli { program, folder, account, job: OnceLock::new(), over: AtomicBool::new(false) }
    }

    /// Unpacked, if it is not there as it should be. As long as the file is held nobody can put another one in its place.
    fn exe(&self) -> io::Result<(PathBuf, File)> {
        let exe = self.folder.join(NAME);
        let as_it_should_be = || {
            let held = OpenOptions::new().read(true).share_mode(FILE_SHARE_READ).open(&exe)?;
            Ok::<_, io::Error>((files::sha256(&exe, &mut |_| Ok(()))? == self.program.sha256).then_some(held))
        };
        if let Ok(Some(held)) = as_it_should_be() {
            return Ok((exe, held));
        }
        files::write(&exe, &(self.program.bytes)())?;
        if let Some(text) = self.program.text {
            files::write(&self.folder.join(text.name), text.bytes())?;
        }
        // An antivirus takes a new file for a moment, or for good.
        for _ in 0..20 {
            match as_it_should_be() {
                Ok(Some(held)) => return Ok((exe, held)),
                Err(e) if !files::in_use(&e) => return Err(e),
                _ => thread::sleep(Duration::from_millis(200)),
            }
        }
        Err(io::Error::other("it is not the file that this program has written"))
    }

    fn spawn(&self, words: &[&OsStr]) -> io::Result<Started> {
        let (exe, _held) = self.exe()?;
        // Nothing around it may tell it to do anything else, or lead it to the folder of another Venture.
        let mut around = child::around();
        around.retain(|name, _| !["VENTURE_", "QUESTPORT_"].iter().any(|of_ours| name.to_string_lossy().starts_with(of_ours)));
        for (name, value) in [("VENTURE_DATA_DIR".into(), self.account.clone().into())].iter().chain(&self.program.around) {
            around.insert(name.to_ascii_uppercase(), (name.clone(), value.clone()));
        }
        let words: Vec<&OsStr> = self.program.front.iter().map(OsStr::new).chain(words.iter().copied()).collect();
        let job = self.job.get_or_init(Job::new).0;
        if job.is_null() {
            return Err(io::Error::other("it would not end with this program"));
        }
        // It has the key to the account readable in its memory. When it crashes, Windows shall not make a report out of that; a child takes this over.
        let before = unsafe { SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX) };
        let come = child::start(&exe, &words, &self.folder, &around, job);
        unsafe { SetErrorMode(before) };
        come
    }
}

impl Tool for VentureCli {
    fn start(&self, words: &[&OsStr]) -> Result<Box<dyn Running>, Stop> {
        // Whoever ends the program waits until this one has been started, or finds that nothing was.
        let _one = STARTING.lock().unwrap_or_else(|e| e.into_inner());
        if self.over.load(Ordering::SeqCst) {
            return Err(Stop::Cancelled);
        }
        let exe = self.folder.join(NAME);
        let it = self.spawn(words).map_err(|e| Stop::Say(format!("Windows can't run {}: {e}. An antivirus may be in the way. Try again.", exe.display())))?;
        let (input, lines) = channel::<String>();
        let mut pipe = it.input;
        // When it does not read, writing waits for ever. So somebody else waits. At the end the input is closed.
        thread::spawn(move || lines.iter().try_for_each(|line| pipe.write_all(line.as_bytes()).and_then(|_| pipe.write_all(b"\n")).and_then(|_| pipe.flush())));
        Ok(Box::new(Process { child: it.child, input, out: Hearing::of(it.out), err: Hearing::of(it.err), said: Said::default(), end: None }))
    }

    fn close(&self) {
        self.over.store(true, Ordering::SeqCst);
        let _one = STARTING.lock().unwrap_or_else(|e| e.into_inner());
        if let Some(job) = self.job.get() {
            unsafe { TerminateJobObject(job.0, 1) };
        }
    }
}

/// One of its two ways to say something.
struct Hearing {
    from: Receiver<Vec<u8>>,
    /// The end of what has come can be half a letter.
    rest: Vec<u8>,
    over: bool,
}

impl Hearing {
    fn of(mut pipe: impl Read + Send + 'static) -> Self {
        let (to, from): (Sender<Vec<u8>>, _) = channel();
        thread::spawn(move || {
            let mut b = [0; 1 << 14];
            while let Ok(n @ 1..) = pipe.read(&mut b) {
                if to.send(b[..n].to_vec()).is_err() {
                    break;
                }
            }
        });
        Hearing { from, rest: Vec::new(), over: false }
    }

    fn adds_to(&mut self, text: &mut String) {
        loop {
            match self.from.try_recv() {
                Ok(bytes) => self.rest.extend(bytes),
                Err(TryRecvError::Empty) => break,
                Err(TryRecvError::Disconnected) => {
                    self.over = true;
                    break;
                }
            }
        }
        let whole = match std::str::from_utf8(&self.rest) {
            Err(e) if e.error_len().is_none() && !self.over => e.valid_up_to(),
            _ => self.rest.len(),
        };
        text.push_str(&String::from_utf8_lossy(&self.rest.drain(..whole).collect::<Vec<_>>()));
    }
}

struct Process {
    child: Child,
    input: Sender<String>,
    out: Hearing,
    err: Hearing,
    said: Said,
    /// Whether it was content, and since when it is over.
    end: Option<(bool, Instant)>,
}

impl Running for Process {
    fn said(&mut self) -> &Said {
        self.out.adds_to(&mut self.said.out);
        self.err.adds_to(&mut self.said.err);
        &self.said
    }

    fn give(&mut self, line: String) {
        let _ = self.input.send(line);
    }

    fn ended(&mut self) -> Option<bool> {
        if self.end.is_none() {
            self.end = self.child.ended().map(|good| (good, Instant::now()));
        }
        let (good, since) = self.end?;
        self.said();
        // Its last words can still be on their way.
        (self.out.over && self.err.over || since.elapsed() > Duration::from_secs(5)).then_some(good)
    }

    fn end(&mut self) {
        self.child.end();
    }
}

impl Drop for Process {
    fn drop(&mut self) {
        self.end();
    }
}
