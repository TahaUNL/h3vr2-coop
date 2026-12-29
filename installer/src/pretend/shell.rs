//! The shell of the pretend headset: as much of it as the program uses, with the answers of a real one, word for word.

use super::storage::{Owner, Stored, parent};
use super::{Connected, Doing, Inside, Pretend, SERIAL};
use crate::apk::archive::Archive;
use crate::apk::manifest::{App, identity};
use crate::apk::signature;
use crate::files::sha256_of;
use crate::game::PACKAGE;
use crate::process::{Answer, Meanwhile};
use crate::report::Stop;
use crate::tailscale;

pub const APPS: &str = "/data/app";
pub const GAMES_FOLDER: &str = "/sdcard/Android/data/com.rustltd.h3vr2";

/// Its rights, as far as they are not those of adb: a copy has the rights of what it was made of, and what the game has is its own.
const OF_THE_GAME: u32 = 0o660;

#[derive(Default)]
struct Said {
    out: String,
    err: String,
    status: u32,
}

fn said(out: impl Into<String>) -> Said {
    Said { out: out.into(), ..Said::default() }
}

fn refused(err: impl Into<String>) -> Said {
    Said { err: format!("{}\n", err.into()), status: 1, ..Said::default() }
}

/// Seen on a real headset with "adb pull"; the tools of the shell say it like the other complaints here.
pub(super) fn not_allowed(command: &str, path: &str) -> String {
    format!("{command}: {path}: Permission denied\n")
}

/// adb joins its words with spaces, and the shell splits them again: whoever forgets quotes is found out here. Commands stand between ";" and "&&".
fn split(line: &str) -> Result<Vec<(Vec<String>, bool)>, String> {
    let (mut commands, mut words, mut word) = (Vec::new(), Vec::new(), None::<String>);
    let mut all = line.chars().peekable();
    while let Some(c) = all.next() {
        match c {
            ' ' => words.extend(word.take()),
            '\'' => {
                let w = word.get_or_insert_default();
                loop {
                    match all.next() {
                        Some('\'') => break,
                        Some(c) => w.push(c),
                        None => return Err("sh: unexpected EOF, needed '".into()),
                    }
                }
            }
            '\\' => word.get_or_insert_default().extend(all.next()),
            ';' => {
                words.extend(word.take());
                commands.push((std::mem::take(&mut words), false));
            }
            '&' if all.next_if_eq(&'&').is_some() => {
                words.extend(word.take());
                commands.push((std::mem::take(&mut words), true));
            }
            '$' if all.next_if_eq(&'?').is_some() => word.get_or_insert_default().push_str("$?"),
            '{' if all.next_if_eq(&'}').is_some() => word.get_or_insert_default().push_str("{}"),
            '"' | '&' | '|' | '<' | '>' | '(' | ')' | '$' | '`' | '*' | '?' | '[' | ']' | '#' | '!' | '{' | '}' | '\n' => return Err(format!("sh: syntax error: unexpected '{c}'")),
            c => word.get_or_insert_default().push(c),
        }
    }
    words.extend(word.take());
    commands.push((words, false));
    Ok(commands)
}

impl Pretend {
    /// `cut`: the cable comes out in the middle of it.
    pub(super) fn shell(&self, line: &str, how: Doing, cut: bool, meanwhile: Meanwhile) -> Result<Answer, Stop> {
        let mut commands = match split(line) {
            Ok(commands) => commands,
            Err(error) => {
                self.inside().wrong.push(format!("a line that the shell does not understand: {line}"));
                return Ok(Answer { ok: false, out: String::new(), err: error });
            }
        };
        if cut {
            commands.pop(); // the mark at the end
            if commands.len() > 1 {
                commands.truncate(commands.len() / 2);
            }
        }
        let (mut out, mut err, mut status, mut go_on) = (String::new(), String::new(), 0, true);
        let mut fails = how.fails;
        for (words, and) in commands {
            if go_on && !words.is_empty() {
                let words: Vec<String> = words.into_iter().map(|w| w.replace("$?", &status.to_string())).collect();
                let s = match fails.take_if(|f| words.join(" ").contains(*f)) {
                    Some(_) => refused(format!("{}: I/O error", words[0])),
                    None => self.command(&words, how, meanwhile)?,
                };
                out += &s.out;
                err += &s.err;
                status = s.status;
            }
            go_on = !and || status == 0;
        }
        Ok(Answer { ok: status == 0, out, err })
    }

    fn command(&self, words: &[String], how: Doing, meanwhile: Meanwhile) -> Result<Said, Stop> {
        let w: Vec<&str> = words.iter().map(String::as_str).collect();
        // These take their time, and somebody else may look at what is there meanwhile.
        match w[..] {
            ["cp", from, to] => return self.copy_file(from, to, how, meanwhile),
            ["sha256sum", ref files @ ..] => {
                let bytes: u64 = files.iter().filter_map(|f| self.inside().storage.file(f).map(|f| f.size)).sum();
                self.takes(|p| bytes as f64 / p.bytes_inside / 1.5, meanwhile)?;
            }
            ["pm", "install" | "uninstall", ..] => self.takes(|_| 2.0, meanwhile)?,
            _ => {}
        }
        Ok(self.inside().command(&w, how))
    }

    fn copy_file(&self, from: &str, to: &str, how: Doing, meanwhile: Meanwhile) -> Result<Said, Stop> {
        let file = {
            let mut inside = self.inside();
            inside.note_a_write("cp", to);
            let Some(file) = inside.storage.file(from).cloned() else { return Ok(refused(format!("cp: bad '{from}': No such file or directory"))) };
            if !inside.storage.the_shell_may(from, 4) {
                return Ok(Said { err: not_allowed("cp", from), status: 1, ..Said::default() });
            }
            if !inside.storage.is_folder(parent(to)) {
                return Ok(refused(format!("cp: bad '{to}': No such file or directory")));
            }
            let room = inside.capacity.saturating_sub(inside.storage.used()) + inside.storage.file(to).map_or(0, |f| f.size);
            // Over a file that is there it is written, and the file stays whose it was.
            let file = Stored::new(file.bytes, file.size, Owner::Shell, OF_THE_GAME);
            if how.half || file.size > room {
                inside.storage.write_into(to, file.half());
                return Ok(refused(format!("cp: write '{to}': No space left on device")));
            }
            if how.corrupt { file.spoiled() } else { file }
        };
        self.grows(to, file, |p| p.bytes_inside, meanwhile)?;
        Ok(Said::default())
    }
}

impl Inside {
    fn others_have_it(&self) -> bool {
        self.other_accounts + self.never_opened > 0
    }

    pub(super) fn note_a_write(&mut self, how: &str, path: &str) {
        if path.starts_with(GAMES_FOLDER) {
            self.written_into_the_game.push(format!("{how} {path}"));
        }
    }

    /// Where the APK of this app lies, if it is installed.
    pub fn apk_of(&self, package: &str) -> Option<String> {
        self.storage.below(APPS).into_iter().find(|p| p.contains(&format!("/{package}-")))
    }

    /// Lays an APK where Android lays it: under a new name each time.
    pub(super) fn lay_apk(&mut self, package: &str, apk: Stored) {
        if let Some(old) = self.apk_of(package) {
            self.storage.remove(parent(parent(&old)));
        }
        let n = super::one_more();
        self.storage.write(&format!("{APPS}/~~pre{n}_t==/{package}-end{n}-x==/base.apk"), Stored::new(apk.bytes, apk.size, Owner::System, 0o644));
    }

    /// What goes with the game, whoever takes it away.
    pub(super) fn lose_the_game(&mut self) {
        if let Some(apk) = self.apk_of(PACKAGE) {
            self.storage.remove(parent(parent(&apk)));
        }
        self.storage.remove(GAMES_FOLDER);
        self.storage.remove(crate::paths::DATA);
        self.storage_is_allowed = false;
        self.game_runs = false;
        self.has_read.clear();
    }

    fn command(&mut self, w: &[&str], how: Doing) -> Said {
        if self.connected == Connected::Starting && ["pm", "dumpsys", "appops", "am"].contains(&w[0]) {
            return refused(format!("cmd: Can't find service: {}", if w[0] == "am" { "activity" } else { "package" }));
        }
        match *w {
            ["echo"] => said("\n"),
            ["echo", ref words @ ..] => said(format!("{}\n", words.join(" "))),
            ["true"] => said(""),
            ["sync"] => {
                self.storage.all_is_on_the_disk();
                said("")
            }
            ["getprop", "ro.product.manufacturer"] => said("Oculus\n"),
            ["getprop", "ro.product.model"] => said("Quest 3\n"),
            ["getprop", "ro.serialno"] => said(format!("{SERIAL}\n")),
            ["pm", "path", package] => self.apk_of(package).map_or(Said { status: 1, ..Said::default() }, |p| said(format!("package:{p}\n"))),
            ["pm", "install", ref options @ .., apk] if options.iter().filter(|o| **o != "-r").copied().collect::<Vec<_>>() == ["--user", "0"] => self.install(apk),
            // Without that every account of the headset gets it. Seen on a real one: the next exchange asks about their saves then.
            ["pm", "install", ref options @ .., apk] if options.iter().all(|o| *o == "-r") => {
                let is_the_game = self.storage.file(apk).and_then(|f| identity_of(&f.bytes)).is_some_and(|app| app.package == PACKAGE);
                let said = self.install(apk);
                if said.status == 0 && is_the_game {
                    self.never_opened = self.accounts.saturating_sub(self.other_accounts);
                }
                said
            }
            ["pm", "uninstall", package] => self.uninstall(package),
            ["dumpsys", "package", PACKAGE] => said(self.about_the_game()),
            ["dumpsys", "package", tailscale::PACKAGE] => said(match self.apk_of(tailscale::PACKAGE).and_then(|p| identity_of(&self.storage.file(&p)?.bytes)) {
                Some(app) => format!("Packages:\n  Package [{}] (def5678):\n    versionCode={} minSdk=26 targetSdk=35\n    versionName={}\n", app.package, app.build.unwrap(), app.version.unwrap()),
                None => format!("Unable to find package: {}\n", tailscale::PACKAGE),
            }),
            ["pidof", PACKAGE] if self.game_runs => said("4242\n"),
            ["pidof", _] => Said { status: 1, ..Said::default() },
            // Whatever it has not written by then is lost.
            ["am", "force-stop", PACKAGE] => {
                self.game_runs = false;
                self.has_read.clear();
                said("")
            }
            ["appops", "set", "--uid", PACKAGE, "MANAGE_EXTERNAL_STORAGE", "allow"] => {
                self.storage_is_allowed = self.apk_of(PACKAGE).is_some();
                said("")
            }
            ["appops", "get", "--uid", PACKAGE, "MANAGE_EXTERNAL_STORAGE"] => match self.apk_of(PACKAGE) {
                Some(_) => said(format!("Uid mode: MANAGE_EXTERNAL_STORAGE: {}\n", if self.storage_is_allowed { "allow" } else { "default" })),
                None => refused(format!("Error: No UID for {PACKAGE} in user 0")),
            },
            ["df", "-k", _] => {
                let (all, used) = (self.capacity / 1024, self.storage.used() / 1024);
                let free = all.saturating_sub(used);
                said(format!("Filesystem       1K-blocks      Used Available Use% Mounted on\n/dev/block/dm-45 {all} {used} {free}  {}% /data\n", 100 * used / all.max(1)))
            }
            ["find", ref folders @ .., "-type", "f"] => {
                let closed: Vec<String> = folders.iter().flat_map(|f| self.storage.closed_below(f)).collect();
                let mut all = self.each(folders, "find", |s, p| s.storage.below(p).iter().filter(|p| s.storage.the_shell_may(parent(p), 5)).map(|p| format!("{p}\n")).collect());
                for folder in closed {
                    all.err += &not_allowed("find", &folder);
                    all.status = 1;
                }
                all
            }
            ["find", folder, "-type", kind @ ("d" | "f"), "-exec", "chmod", mode, "{}", "+"] => {
                let all = if kind == "d" { self.storage.folders_below(folder) } else { self.storage.below(folder) };
                self.set_rights(mode, &all)
            }
            ["ls", "-d", ref paths @ ..] => self.each(paths, "ls", |_, p| format!("{p}\n")),
            ["ls", folder] if self.storage.is_folder(folder) && !self.storage.the_shell_may(folder, 5) => Said { err: not_allowed("ls", folder), status: 1, ..Said::default() },
            ["ls", folder] => match self.storage.is_folder(folder) {
                true => said(self.storage.names_in(folder).iter().map(|n| format!("{n}\n")).collect::<String>()),
                false => refused(format!("ls: {folder}: No such file or directory")),
            },
            ["stat", "-c", form, ref paths @ ..] => self.each(paths, "stat", |s, p| format!("{}\n", form.replace("%s", &s.storage.file(p).map_or(3488, |f| f.size).to_string()).replace("%n", p))),
            ["cat", path] if how.unreadable == Some(path) || self.storage.exists(path) && !self.storage.the_shell_may(path, 4) => Said { err: not_allowed("cat", path), status: 1, ..Said::default() },
            ["cat", path] => match self.storage.file(path) {
                Some(f) => said(String::from_utf8_lossy(&f.bytes)),
                None => refused(format!("cat: {path}: No such file or directory")),
            },
            ["sha256sum", ref paths @ ..] => {
                let (open, closed): (Vec<&str>, Vec<&str>) = paths.iter().partition(|p| !self.storage.exists(p) || self.storage.the_shell_may(p, 4));
                let mut all = self.each(&open, "sha256sum", |s, p| {
                    let Some(f) = s.storage.file_mut(p) else { return String::new() };
                    f.compared = !how.wrong_sum;
                    let sum = f.sha256().to_string();
                    format!("{}  {p}\n", if how.wrong_sum { sum.chars().rev().collect() } else { sum })
                });
                for path in closed {
                    all.err += &not_allowed("sha256sum", path);
                    all.status = 1;
                }
                all
            }
            ["mkdir", "-p", ref paths @ ..] => {
                for path in paths {
                    self.note_a_write("mkdir", path);
                    self.storage.make_folder(path, Owner::Shell);
                }
                said("")
            }
            ["chmod", "-R", mode, path] => {
                let mut all = self.storage.below(path);
                let folders: Vec<String> = all.iter().flat_map(|p| std::iter::successors(Some(parent(p)), |p| Some(parent(p))).take_while(|p| p.len() >= path.len()).map(String::from).collect::<Vec<_>>()).collect();
                all.extend(folders);
                self.set_rights(mode, &all)
            }
            ["chmod", mode, ref paths @ ..] => self.set_rights(mode, &paths.iter().map(|p| p.to_string()).collect::<Vec<_>>()),
            ["cp", "-rf", from, to] => self.copy_folder(from, to.trim_end_matches('/'), how),
            ["mv", "-f", from, to] => {
                if !self.storage.exists(from) {
                    return refused(format!("mv: bad '{from}': No such file or directory"));
                }
                self.note_a_write("mv", to);
                if self.storage.is_folder(to) {
                    self.wrong.push(format!("mv puts {from} into the folder {to}"));
                }
                self.storage.remove(to);
                self.storage.rename(from, to);
                said("")
            }
            ["rm", "-rf", ref paths @ ..] => {
                let at = |path: &str| paths.iter().position(|p| *p == path);
                if at(crate::paths::WORK) < at(crate::paths::JOURNAL) && at(crate::paths::WORK).is_some() {
                    self.wrong.push("the journal does not go before what it speaks of".into());
                }
                let closed = paths.iter().find_map(|p| self.storage.closed_below(p).into_iter().find(|c| self.storage.below(c).len() + self.storage.folders_below(c).len() > 1));
                if let Some(folder) = closed {
                    return Said { err: not_allowed("rm", &folder), status: 1, ..Said::default() };
                }
                for path in paths {
                    self.watch_a_removal(path);
                    let files = self.storage.below(path);
                    if how.half && files.len() > 1 {
                        files[..files.len() / 2].iter().for_each(|f| self.storage.remove(f));
                        break;
                    }
                    self.storage.remove(path);
                }
                said("")
            }
            _ => {
                self.wrong.push(format!("the pretend shell does not know this: {}", w.join(" ")));
                Said { err: format!("sh: {}: inaccessible or not found\n", w[0]), status: 127, ..Said::default() }
            }
        }
    }

    /// The same for each of these that is there; for the others the complaint of this command.
    fn each(&mut self, paths: &[&str], command: &str, mut line: impl FnMut(&mut Self, &str) -> String) -> Said {
        let mut s = Said::default();
        for p in paths {
            if self.storage.exists(p) {
                s.out += &line(self, p);
            } else {
                s.err += &format!("{command}: {p}: No such file or directory\n");
                s.status = 1;
            }
        }
        s
    }

    /// Only for what is one's own.
    fn set_rights(&mut self, mode: &str, paths: &[String]) -> Said {
        let mode = u32::from_str_radix(mode, 8).unwrap();
        let mut s = Said::default();
        for p in paths {
            match self.storage.rights(p) {
                // Three digits take the bit away with which a folder hands its group on: seen on a real headset.
                Some((Owner::Shell, ..)) => self.storage.set_mode(p, mode),
                Some(_) => {
                    s.err += &format!("chmod: chmod '{p}': Operation not permitted\n");
                    s.status = 1;
                }
                None => {
                    s.err += &format!("chmod: {p}: No such file or directory\n");
                    s.status = 1;
                }
            }
        }
        s
    }

    fn copy_folder(&mut self, from: &str, to: &str, how: Doing) -> Said {
        if !self.storage.is_folder(from) || !self.storage.is_folder(to) {
            return refused(format!("cp: bad '{from}': No such file or directory"));
        }
        let at = format!("{to}/{}", from.rsplit('/').next().unwrap());
        self.note_a_write("cp", &at);
        let mut files = self.storage.below(from);
        if how.half {
            files.truncate(files.len() / 2);
        }
        for f in files {
            let there = format!("{at}{}", &f[from.len()..]);
            let file = self.storage.file(&f).unwrap().clone();
            let file = Stored::new(file.bytes, file.size, Owner::Shell, OF_THE_GAME);
            self.storage.write_into(&there, if how.corrupt { file.spoiled() } else { file });
        }
        if how.half { refused(format!("cp: write '{at}': No space left on device")) } else { said("") }
    }

    fn about_the_game(&self) -> String {
        if self.apk_of(PACKAGE).is_none() && !self.others_have_it() {
            return format!("Unable to find package: {PACKAGE}\n");
        }
        // The words of Android 14, by its own source. On record from a real headset are "User 10:", "installed=true" and "notLaunched=true".
        let account = |n: usize, installed: bool, opened: bool| {
            format!("    User {n}: ceDataInode={} installed={installed} hidden=false suspended=false distractionFlags=0 stopped={} notLaunched={} enabled=0 instant=false virtual=false\n      installReason=0\n      firstInstallTime=2026-12-26 15:43:06\n      uninstallReason=0\n", if opened { 131243 } else { 0 }, !opened, installed && !opened)
        };
        let others: String = (0..self.other_accounts + self.never_opened).map(|n| account(10 + n, true, n < self.other_accounts)).collect();
        let app = self.apk_of(PACKAGE).and_then(|p| identity_of(&self.storage.file(&p)?.bytes));
        let (build, version) = app.as_ref().map_or((0, ""), |a| (a.build.unwrap_or(0), a.version.as_deref().unwrap_or_default()));
        format!(
            "Packages:\n  Package [{PACKAGE}] (abc1234):\n    versionCode={build} minSdk=32 targetSdk=34\n    versionName={version}\n    installerPackageName=com.oculus.ocms\n{}{others}{}",
            account(0, app.is_some(), true),
            account(19, false, false),
        )
    }

    fn install(&mut self, path: &str) -> Said {
        let failure = |why: &str| Said { out: format!("Failure [{why}]\n"), status: 1, ..Said::default() };
        if !path.starts_with("/data/local/tmp/") {
            return refused(format!("Error: Unable to open file: {path}\nConsider using a file under /data/local/tmp/"));
        }
        let Some(apk) = self.storage.file(path).cloned() else { return refused(format!("Error: Unable to open file: {path}")) };
        let Ok(signer) = signature::signer(&apk.bytes).map(|c| sha256_of(&c)) else {
            return failure("INSTALL_PARSE_FAILED_NO_CERTIFICATES: Failed to collect certificates from base.apk: Attempt to get length of null array");
        };
        let Some(app) = identity_of(&apk.bytes) else { return failure("INSTALL_PARSE_FAILED_NOT_APK: Failed to parse base.apk") };
        let package = &app.package[..];
        if apk.size > self.capacity.saturating_sub(self.storage.used()) {
            return failure("INSTALL_FAILED_INSUFFICIENT_STORAGE: Failed to override installation location");
        }
        // The version before the signature, as far as anybody knows. Nobody has seen it on a real headset yet; whoever asks has to understand both.
        let was = self.apk_of(package).and_then(|p| identity_of(&self.storage.file(&p)?.bytes));
        if was.is_some_and(|old| old.build > app.build) {
            return failure(&format!("INSTALL_FAILED_VERSION_DOWNGRADE: Downgrade detected: Update version code {} is older than current", app.build.unwrap_or(0)));
        }
        let another_has_signed = self.apk_of(package).is_some_and(|old| signature::signer(&self.storage.file(&old).unwrap().bytes).map(|c| sha256_of(&c)) != Ok(signer));
        // The other accounts have the store's copy, and there is only one of each app on a headset.
        if another_has_signed || self.apk_of(package).is_none() && package == PACKAGE && self.others_have_it() {
            return failure(&format!("INSTALL_FAILED_UPDATE_INCOMPATIBLE: Existing package {package} signatures do not match newer version; ignoring!"));
        }
        self.lay_apk(package, apk);
        said("Success\n")
    }

    fn uninstall(&mut self, package: &str) -> Said {
        if package != PACKAGE || self.apk_of(PACKAGE).is_none() {
            return Said { out: "Failure [DELETE_FAILED_INTERNAL_ERROR]\n".into(), status: 1, ..Said::default() };
        }
        self.watch_the_uninstall();
        self.lose_the_game();
        (self.other_accounts, self.never_opened) = (0, 0); // it goes from all of them
        said("Success\n")
    }
}

pub(super) fn identity_of(apk: &[u8]) -> Option<App> {
    identity(&Archive::new(apk).ok()?.unpacked("AndroidManifest.xml").ok()?)
}

#[cfg(test)]
mod tests {
    use super::split;

    #[test]
    fn a_line_as_the_shell_reads_it() {
        let words = |l: &str| split(l).map(|all| all.into_iter().map(|(w, _)| w).collect::<Vec<_>>());
        assert_eq!(words(r"ls 'it'\''s 1 (new) $x'; echo a $?").unwrap(), [vec!["ls", "it's 1 (new) $x"], vec!["echo", "a", "$?"]]);
        assert_eq!(words("a  b && c").unwrap(), [vec!["a", "b"], vec!["c"]]);
        assert!(words("ls it's").is_err() && words("ls a(b").is_err() && words("ls $x").is_err() && words("a | b").is_err());
    }
}
