//! Google's adb, through which a PC talks to a headset. It comes out of this program; one that happens to be on the PC is never used.

use crate::files;
use crate::parts::{ADB, ADB_NOTICE, ADB_WIN_API, ADB_WIN_USB_API};
use crate::process::{self, Answer, Meanwhile};
use crate::report::Stop;
use std::ffi::OsStr;
use std::fs;
use std::net::{Ipv4Addr, SocketAddr, TcpStream};
use std::path::PathBuf;
use std::sync::OnceLock;
use std::thread;
use std::time::Duration;

/// What the program needs of adb. The other one that can do this is a headset that is only pretended (src/pretend).
pub trait Adb: Send + Sync {
    /// Runs one command and waits for its end.
    fn run(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop>;
    /// Where it lies on this PC, for whoever wants to use it by hand.
    fn exe(&self) -> Result<PathBuf, Stop>;
    /// Lets some time pass before the headset is looked at again.
    fn pause(&self, how_long: Duration) {
        thread::sleep(how_long);
    }
    /// The program ends, and nothing that it has started stays behind.
    fn leave(&self) {}
}

pub struct GoogleAdb {
    /// In it a folder for each version of adb: one that is still running cannot be exchanged.
    folder: PathBuf,
    exe: OnceLock<Result<PathBuf, String>>,
    /// adb leaves a server behind that goes on after each command. One that somebody else has started is not ours to end.
    its_server_is_ours: OnceLock<bool>,
}

impl GoogleAdb {
    pub fn new(folder: PathBuf) -> Self {
        GoogleAdb { folder, exe: OnceLock::new(), its_server_is_ours: OnceLock::new() }
    }

    fn unpack(&self) -> Result<PathBuf, String> {
        let mine = self.folder.join(&ADB.sha256[..8]);
        for part in [&ADB, &ADB_WIN_API, &ADB_WIN_USB_API, &ADB_NOTICE] {
            let file = mine.join(part.name);
            if files::sha256(&file, &mut |_| Ok(())).ok().as_deref() != Some(part.sha256) {
                files::write(&file, part.bytes()).map_err(|e| format!("Windows doesn't let this program write {}: {e}. An antivirus may be in the way.", file.display()))?;
            }
        }
        for earlier in fs::read_dir(&self.folder).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| *p != mine) {
            let _ = fs::remove_dir_all(earlier);
        }
        Ok(mine.join(ADB.name))
    }
}

/// Is there a server of adb on this PC?
fn a_server_runs() -> bool {
    TcpStream::connect_timeout(&SocketAddr::from((Ipv4Addr::LOCALHOST, 5037)), Duration::from_millis(300)).is_ok()
}

impl Adb for GoogleAdb {
    /// It is unpacked first, unless it is there already as it should be.
    fn exe(&self) -> Result<PathBuf, Stop> {
        self.exe.get_or_init(|| self.unpack()).clone().map_err(Stop::Say)
    }

    fn run(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
        let exe = self.exe()?;
        self.its_server_is_ours.get_or_init(|| !a_server_runs());
        process::run(&exe, arguments, meanwhile)
    }

    fn leave(&self) {
        if self.its_server_is_ours.get() == Some(&true)
            && let Ok(exe) = self.exe()
        {
            let _ = process::run(&exe, &["kill-server".as_ref()], &mut || Ok(()));
        }
    }
}
