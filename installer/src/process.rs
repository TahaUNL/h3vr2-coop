//! Runs another program without a window of its own, and hears what it says: adb, and the curl of Windows.

use crate::report::Stop;
use std::ffi::OsStr;
use std::io::Read;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::{Command, Stdio};
use std::sync::mpsc::{Receiver, channel};
use std::thread;
use std::time::Duration;
use windows_sys::Win32::System::Threading::CREATE_NO_WINDOW;

#[derive(Default, Clone, Debug)]
pub struct Answer {
    pub ok: bool,
    pub out: String,
    pub err: String,
}

impl Answer {
    /// All that it has said, in one line.
    pub fn words(&self) -> String {
        [&self.err, &self.out].iter().flat_map(|t| t.lines()).map(str::trim).filter(|l| !l.is_empty()).collect::<Vec<_>>().join(" | ")
    }

    /// adb.exe writes as Windows does: each "\n" of the headset comes as "\r\n". What the headset has said, to the letter.
    pub fn as_the_headset_said_it(self) -> Self {
        Answer { out: self.out.replace("\r\n", "\n"), err: self.err.replace("\r\n", "\n"), ..self }
    }

    /// The other way, for headsets that are made up: they answer as adb.exe does.
    #[cfg(any(test, feature = "pretend"))]
    pub fn as_adb_writes_it(self) -> Self {
        Answer { out: self.out.replace('\n', "\r\n"), err: self.err.replace('\n', "\r\n"), ..self }
    }
}

/// Is called again and again as long as something takes its time; an error of it ends that.
pub type Meanwhile<'a> = &'a mut dyn FnMut() -> Result<(), Stop>;

pub fn reader(mut pipe: impl Read + Send + 'static) -> Receiver<Vec<u8>> {
    let (tx, rx) = channel();
    thread::spawn(move || {
        let mut b = [0; 1 << 16];
        while let Ok(n) = pipe.read(&mut b) {
            if n == 0 || tx.send(b[..n].to_vec()).is_err() {
                break;
            }
        }
    });
    rx
}

/// In its own folder: adb's server stays, and would hold on to the folder where it was started.
pub fn run(program: &Path, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
    run_in(program.parent().unwrap_or(Path::new(r"C:\")), program, arguments, meanwhile)
}

pub fn run_in(folder: &Path, program: &Path, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
    let no = |e: std::io::Error| Stop::Say(format!("Windows can't run {}: {e}. An antivirus may be in the way.", program.display()));
    let mut child = Command::new(program)
        .args(arguments)
        // The server that adb starts would look for headsets in the home network by itself, and connect to those that it knows. Nobody has asked for that.
        // (adb.exe 37.0.3 compares both with "0", and that means no.)
        .envs([("ADB_MDNS", "0"), ("ADB_MDNS_AUTO_CONNECT", "0")])
        .current_dir(folder)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .creation_flags(CREATE_NO_WINDOW)
        .spawn()
        .map_err(no)?;
    let (out, err) = (reader(child.stdout.take().unwrap()), reader(child.stderr.take().unwrap()));
    let (mut said, mut complained) = (Vec::new(), Vec::new());
    let status = loop {
        if let Some(s) = child.try_wait().map_err(no)? {
            break s;
        }
        if let Err(stop) = meanwhile() {
            let _ = child.kill();
            let _ = child.wait();
            return Err(stop);
        }
        said.extend(out.try_iter().flatten());
        complained.extend(err.try_iter().flatten());
        thread::sleep(Duration::from_millis(5));
    };
    // Does not wait for the end of the pipes for long: adb's server, when this call has started it, can go on holding them. But on a busy PC it can take
    // a while until the first word of the answer is here, and nothing at all would mean something else.
    let rest = |rx: Receiver<Vec<u8>>, mut all: Vec<u8>, first: u64| {
        while let Ok(b) = rx.recv_timeout(Duration::from_millis(if all.is_empty() { first } else { 400 })) {
            all.extend(b);
        }
        String::from_utf8_lossy(&all).into_owned()
    };
    Ok(Answer { ok: status.success(), out: rest(out, said, 5000), err: rest(err, complained, 400) })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn adb_does_not_look_into_the_network() {
        let cmd = Path::new(r"C:\Windows\System32\cmd.exe");
        let said = run(cmd, &["/c", "echo %ADB_MDNS% %ADB_MDNS_AUTO_CONNECT%"].map(OsStr::new), &mut || Ok(())).unwrap();
        assert_eq!(said.out.trim(), "0 0");
    }
}
