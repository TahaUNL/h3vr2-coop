//! What the tool keeps of the account goes in every case: when the files are here, when he stops, when something goes wrong, when the program or Windows
//! ends; and after a crash at the next start, before anything else is done. First the tool does it itself, then the folder goes with everything in it.
//!
//! No single file stands in the way of the others. What somebody holds is emptied, tried again, and tried again at the end of the program and at the next
//! start. The files of the game are never emptied: the player's folder can have the same file under a second name.

use super::words::{DAYS, NOBODY, STILL_THERE};
use super::{SECOND, Venture, tool};
use std::fs::{self, OpenOptions};
use std::io::ErrorKind;
use std::path::{Path, PathBuf};
use std::sync::Arc;
use std::sync::mpsc::channel;
use std::thread;
use std::time::{Duration, Instant};

/// Somebody can hold a file for a moment: an antivirus, or whatever looks through all of the disk.
const PATIENCE: Duration = Duration::from_secs(if cfg!(test) { 2 } else { 10 });
/// Windows lets a program that ends have some five seconds.
const AT_THE_END: Duration = Duration::from_secs(2);
/// What there is besides the account and the files of the game. Nothing else is touched.
const OTHERS: [&str; 4] = ["tool", "answer", "answer.part", "waiting"];

impl Venture {
    /// The program has been opened, and it is the only one: whatever an earlier one has left that was cut off is put right. The link goes back before this
    /// returns; the rest goes on beside the window, and whoever wants to fetch something waits for it.
    pub fn begins(self: &Arc<Self>) {
        let _ = self.parts.way.give_back();
        let (it, (tell, begun)) = (self.clone(), channel());
        thread::spawn(move || {
            let _one = it.one.lock().unwrap_or_else(|e| e.into_inner());
            let _ = tell.send(());
            it.put_away();
            if it.is_used_up().exists() || is_old(&it.game()) {
                it.game_goes();
            }
            it.folder_goes();
        });
        let _ = begun.recv();
    }

    /// The program ends, in whatever way Windows lets it end, and work can still be going on: nothing is started or taken after this.
    pub fn ends(&self) {
        self.parts.tool.close();
        // Both at the same time: whatever holds up the one, a busy disk or another program, must not keep the other here.
        thread::scope(|both| {
            let link = thread::Builder::new().spawn_scoped(both, || self.parts.way.close());
            if self.account().exists() {
                delete(&self.account(), AT_THE_END);
            }
            if link.is_err() {
                let _ = self.parts.way.close();
            }
        });
    }

    /// The game is on the headset, or its files are where he wants them. Nobody needs any of this any more.
    pub fn is_used(&self) {
        let _one = self.one.lock().unwrap_or_else(|e| e.into_inner());
        self.put_away();
        self.game_goes();
        self.folder_goes();
    }

    /// What somebody holds just now goes at the next start of the program.
    fn game_goes(&self) {
        if delete_whole(&self.game(), PATIENCE) {
            let _ = fs::remove_file(self.is_used_up());
        } else {
            let _ = fs::write(self.is_used_up(), b"");
        }
    }

    /// This file says that nobody needs the files of the game any more, and that they are still there.
    pub(super) fn is_used_up(&self) -> PathBuf {
        self.folder.join("game.used")
    }

    /// For the last screen: something of his account is still on this PC, because somebody holds it. It is tried once more before that is said.
    pub fn what_is_left(&self) -> Option<&'static str> {
        (!delete(&self.account(), Duration::ZERO)).then_some(STILL_THERE)
    }

    /// Only when nothing is in it. A way to another drive goes also when that is full there, and then nobody finds it again: he has laid it, so it stays.
    fn folder_goes(&self) {
        if !is_a_way(&self.folder) {
            let _ = fs::remove_dir(&self.folder);
        }
    }

    /// Waits until whoever has begun something with this is through with it.
    #[cfg(test)]
    pub fn is_quiet(&self) {
        drop(self.one.lock());
    }

    /// The account, and everything else but the files of the game. `false`: something of the account is still there.
    pub(super) fn put_away(&self) -> bool {
        let account = self.account();
        if account.join("accounts").exists() {
            // One after the other. The tool can be missing, or not be allowed to run: then the folder has to do.
            for _ in 0..4 {
                match tool::run(&*self.parts.tool, &["--offline", "accounts", "remove", "1", "--yes"], 10 * SECOND) {
                    Ok((_, said)) if !said.all().contains(NOBODY) => {}
                    _ => break,
                }
            }
        }
        let is_gone = delete(&account, PATIENCE);
        for other in OTHERS {
            delete(&self.folder.join(other), PATIENCE / 3);
        }
        is_gone
    }
}

/// The account goes with this, also when this program makes a mistake in the middle.
pub(super) struct Guard<'a>(Option<&'a Venture>);

impl<'a> Guard<'a> {
    pub fn over(v: &'a Venture) -> Self {
        Guard(Some(v))
    }

    pub fn goes(mut self) -> bool {
        self.0.take().is_none_or(|v| v.put_away())
    }
}

impl Drop for Guard<'_> {
    fn drop(&mut self) {
        self.0.take().map(|v| v.put_away());
    }
}

/// Fourteen days after its last byte has come. The clock of a PC can have been wrong, now or then: what has come tomorrow is new.
fn is_old(folder: &Path) -> bool {
    let all = crate::files::below(folder).unwrap_or_default();
    let youngest = all.iter().filter_map(|f| fs::metadata(folder.join(f)).ok()?.modified().ok()).map(|then| then.elapsed().unwrap_or_default()).min();
    youngest.is_none_or(|age| age > Duration::from_secs(DAYS * 24 * 3600))
}

/// A link or a junction that leads to a folder, also when that is not there now.
pub fn is_a_way(what: &Path) -> bool {
    fs::symlink_metadata(what).is_ok_and(|m| m.file_type().is_symlink()) && !fs::metadata(what).is_ok_and(|m| m.is_file())
}

/// Everything in it that can be deleted, and then once more, until nothing is left or the time is up. Whether nothing is left. If it is itself a way to
/// somewhere else, it goes on there, and the way stays. One that lies in it goes, and what is where it leads stays. Of what can't be deleted now nothing can be read
/// any more, if whoever holds it lets that happen.
fn delete(what: &Path, patience: Duration) -> bool {
    goes(what, patience, true)
}

/// The same, but what can't be deleted stays as it is.
fn delete_whole(what: &Path, patience: Duration) -> bool {
    goes(what, patience, false)
}

fn goes(what: &Path, patience: Duration, or_is_emptied: bool) -> bool {
    let (until, is_a_way) = (Instant::now() + patience, is_a_way(what));
    loop {
        for (path, is_folder) in in_order(what, is_a_way) {
            if is_folder {
                let _ = fs::remove_dir(&path);
            } else if fs::remove_file(&path).is_err() && fs::remove_dir(&path).is_err() {
                if let Ok(m) = fs::symlink_metadata(&path).map(|m| m.permissions())
                    && m.readonly()
                {
                    let mut may = m;
                    #[expect(clippy::permissions_set_readonly_false, reason = "that is about other systems")]
                    may.set_readonly(false);
                    let _ = fs::set_permissions(&path, may);
                }
                // Somebody holds it. Often he lets others write into it.
                let is_gone = fs::remove_file(&path).is_ok();
                let _ = is_gone || !or_is_emptied || OpenOptions::new().write(true).truncate(true).open(&path).is_ok();
            }
        }
        let is_gone = if is_a_way { fs::read_dir(what).map_or_else(|e| e.kind() == ErrorKind::NotFound, |mut there| there.next().is_none()) } else { fs::symlink_metadata(what).is_err() };
        if is_gone || Instant::now() >= until {
            return is_gone;
        }
        thread::sleep(Duration::from_millis(200));
    }
}

/// The key first, then the other files, then the folders from within. And whether each is a folder of its own.
fn in_order(what: &Path, is_a_way: bool) -> Vec<(PathBuf, bool)> {
    let mut all = Vec::new();
    if is_a_way {
        fs::read_dir(what).into_iter().flatten().flatten().for_each(|e| list(&e.path(), &mut all));
    } else {
        list(what, &mut all);
    }
    all.sort_by_key(|(path, is_folder)| (*is_folder, !path.ends_with("session.dpapi"), std::cmp::Reverse(path.components().count())));
    all
}

fn list(what: &Path, all: &mut Vec<(PathBuf, bool)>) {
    let Ok(is) = fs::symlink_metadata(what) else { return };
    if is.is_dir() {
        fs::read_dir(what).into_iter().flatten().flatten().for_each(|e| list(&e.path(), all));
    }
    all.push((what.into(), is.is_dir()));
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::files;
    use std::os::windows::fs::OpenOptionsExt;
    use std::process::Command;

    fn folder(name: &str) -> PathBuf {
        let f = std::env::temp_dir().join(format!("h3vr2-coop-account-{}-{name}", std::process::id()));
        for file in ["accounts/1/session.dpapi", "accounts/index.json", "logs/a.log", "zz"] {
            files::write(&f.join(file), b"something of the account").unwrap();
        }
        f
    }

    #[test]
    fn everything_goes() {
        let f = folder("all");
        let mut only_read = fs::metadata(f.join("zz")).unwrap().permissions();
        only_read.set_readonly(true);
        fs::set_permissions(f.join("zz"), only_read).unwrap();
        // It leads to a folder that has nothing to do with it.
        let elsewhere = folder("elsewhere");
        assert!(Command::new("cmd").args(["/c", "mklink", "/J"]).arg(f.join("logs").join("link")).arg(&elsewhere).output().unwrap().status.success());
        assert!(delete(&f, Duration::ZERO) || delete(&f, Duration::from_secs(1)));
        assert!(!f.exists() && elsewhere.join("accounts/1/session.dpapi").exists());
        assert!(delete(&elsewhere, Duration::from_secs(1)) && delete(&elsewhere, Duration::ZERO), "what is not there is gone");
    }

    /// Whatever ends this program in the middle of it: the key is what has gone by then.
    #[test]
    fn the_key_goes_first() {
        let f = folder("order");
        files::write(&f.join("a/deeper/than/the/key"), b"").unwrap();
        let all = in_order(&f, false);
        assert!(all[0].0.ends_with("session.dpapi") && all.len() == 13 && all.last().unwrap().0 == f, "{all:?}");
        assert!(delete(&f, Duration::ZERO), "once is enough");
    }

    /// The folder leads to another drive. What is there goes, and the way stays.
    #[test]
    fn it_leads_to_another_drive() {
        let (there, way) = (folder("there"), std::env::temp_dir().join(format!("h3vr2-coop-account-{}-way", std::process::id())));
        assert!(Command::new("cmd").args(["/c", "mklink", "/J"]).arg(&way).arg(&there).output().unwrap().status.success());
        let held = OpenOptions::new().read(true).share_mode(1).open(there.join("zz")).unwrap();
        assert!(!delete(&way, Duration::ZERO) && files::below(&there).unwrap() == [PathBuf::from("zz")]);
        drop(held);
        assert!(delete(&way, Duration::from_secs(1)) && there.is_dir() && is_a_way(&way) && files::below(&there).unwrap().is_empty());
        // The drive is not there now.
        fs::remove_dir(&there).unwrap();
        assert!(delete(&way, Duration::ZERO) && is_a_way(&way));
        fs::remove_dir(&way).unwrap();
        assert!(!is_a_way(&way));
    }

    /// One file does not stand in the way of the others, whichever it is.
    #[test]
    fn somebody_holds_one_of_them() {
        for held in ["accounts/1/session.dpapi", "accounts/index.json", "logs/a.log"] {
            let f = folder("held");
            // He lets others read it, and write into it.
            let it = OpenOptions::new().read(true).share_mode(3).open(f.join(held)).unwrap();
            assert!(!delete(&f, Duration::from_millis(300)));
            assert_eq!(files::below(&f).unwrap(), [PathBuf::from(held.replace('/', "\\"))]);
            assert_eq!(fs::read(f.join(held)).unwrap(), b"", "nothing is in it any more");
            let lets_go = thread::spawn(move || {
                thread::sleep(Duration::from_millis(500));
                drop(it);
            });
            assert!(delete(&f, Duration::from_secs(5)) && !f.exists());
            lets_go.join().unwrap();
        }
    }
}
