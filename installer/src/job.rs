//! One piece of work that the page has asked for: which one it is, and how it ends.

use crate::create;
use crate::headset::Headset;
use crate::install;
use crate::journal::Journal;
use crate::logs;
use crate::look::{self, look, tidy};
use crate::mod_files;
use crate::names::{clean_name, name_fits};
use crate::question::{self, Unread};
use crate::report::{Event, Report, Standing, Stop};
use crate::restore;
use crate::setup::Setup;
use crate::shapes::{InTheField, Shapes};
use crate::update;
use serde::Deserialize;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::{Path, PathBuf};

#[derive(Deserialize, Clone, Copy, PartialEq, Debug)]
#[serde(rename_all = "kebab-case")]
pub enum Wanted {
    Install,
    /// Create files only.
    Files,
    /// Back to the original game.
    Restore,
    /// The last part of that alone.
    SaveBack,
    /// A copy on this PC takes the place of the save in the game.
    SaveFromPc,
    /// The save comes to this PC, and nothing else is done.
    CopySave,
    Logs,
    Off,
    On,
    /// A newer version of this program takes its place. The headset hears nothing of it.
    Update,
}

#[derive(Deserialize, Clone, Debug)]
pub struct Job {
    pub what: Wanted,
    /// What stands in the field for his name, and whether he has typed it himself.
    #[serde(default)]
    pub name: String,
    #[serde(default)]
    pub typed: bool,
    /// Whose shapes he has chosen by hand for the Chinese signs in it.
    #[serde(default)]
    pub chosen: Option<Shapes>,
    #[serde(default)]
    pub tailscale: bool,
    /// For the files: a folder with the game in it. None: the game on the headset. To install: a folder with the version that the mod needs, when the headset
    /// has another one. For a save from this PC: the folder of the copy.
    #[serde(default)]
    pub folder: Option<String>,
    /// To install: somebody fetches that version (`Setup::fetches`). For the files: the same, when what is shown there is the store's copy, but not that version.
    #[serde(default)]
    pub meta: bool,
    /// For the files, with `meta`: an earlier time has begun to fetch it, or was about to, and that goes on. The game was shown then.
    #[serde(default)]
    pub goes_on: bool,
    /// For the files: where they go.
    #[serde(default)]
    pub target: String,
}

impl Job {
    pub fn in_the_field(&self) -> InTheField<'_> {
        InTheField { name: &self.name, typed: self.typed, chosen: self.chosen }
    }

    /// What is wrong with it, before anything has begun.
    pub fn trouble(&self) -> Option<&'static str> {
        if self.typed && !clean_name(&self.name).is_empty() && !name_fits(&self.name) {
            return Some("A name can have up to 32 characters.");
        }
        if self.what == Wanted::Files && !Path::new(self.target.trim()).is_absolute() {
            return Some("Choose a folder for the files.");
        }
        if self.what == Wanted::Install && self.folder.as_ref().is_some_and(|f| !Path::new(f).is_dir()) {
            return Some("Choose the folder with the game.");
        }
        if self.what == Wanted::SaveFromPc && self.folder.as_ref().is_none_or(|f| !Path::new(f).is_dir()) {
            return Some("Choose the folder of the save that you want to put back.");
        }
        None
    }
}

#[derive(Default, Debug)]
pub struct Done {
    pub title: String,
    /// What he does now, one after the other.
    pub next: Vec<String>,
    /// What the button at the end opens: "result", "saves", or nothing.
    pub open: Option<&'static str>,
    pub result: Option<PathBuf>,
}

impl Done {
    /// He can play.
    pub fn ready(save_comes_back: bool) -> Self {
        let mut next = vec![format!("Put the headset on and open {} from your library.", crate::game::NAME)];
        if save_comes_back {
            next.push("Your save is put back when the game opens for the first time. Look at your save slots before you play.".into());
        }
        next.push(NOT_FROM_THE_STORE.into());
        next.push("In the game, open the menu on your wrist and press the button with three people. Host opens your game to the others, Join by address takes you to theirs.".into());
        Done { title: "Ready to play".into(), next, ..Done::default() }
    }
}

/// The headset says that this isn't the original app, and has a button for that. It takes more than the mod: Android deletes the save with the game. In one line:
/// with one more the last page would no longer be seen as a whole. How somebody changes back stands in the guide, and on the first page.
pub const NOT_FROM_THE_STORE: &str = "If the headset offers the original app or an update, choose No or Cancel. A yes deletes the modded game and its save.";

/// How things stand before the uninstall.
pub const AS_THEY_WERE: &str = "Your game and your save are as they were.";
/// And when there is no game any more.
pub const NOTHING_HAS_CHANGED: &str = "Nothing on your headset has changed.";

/// And from there on, until everything is in its place.
pub fn halfway(j: &Journal) -> Standing {
    Standing::Halfway { save: j.save.is_some() }
}

/// The end of what he reads when it has not come to its end. `again`: below it is a button that goes on.
fn how_it_stands(now: Option<Standing>, again: bool) -> String {
    let save = |there| if there { " Your save is safe." } else { "" };
    match now {
        None => String::new(),
        Some(Standing::Is(sentence)) => format!(" {sentence}"),
        Some(Standing::Halfway { save: there }) if again => format!(" The game isn't ready yet, so don't open it.{} Press Continue to finish.", save(there)),
        // He has been told another way out, and there he may have to open it.
        Some(Standing::Halfway { save: there }) => save(there).into(),
    }
}

/// Does it. Returns how it has ended, for the page, and what "open the result" opens from now on.
#[cfg(any(test, feature = "pretend"))]
pub fn run(setup: &Setup, job: &Job, r: &Report) -> (Event, Option<PathBuf>) {
    how_it_ends(whatever_comes(setup, job, r), r)
}

/// The same, and before the page hears of the end it is noted what is on the headset now: `Setup::seen`. So the first page is there at once afterwards, whatever
/// has come of the work.
pub fn run_and_look(setup: &Setup, job: &Job, r: &Report) -> (Event, Option<PathBuf>) {
    let come = whatever_comes(setup, job, r);
    let asks_no_headset = job.what == Wanted::Update || job.what == Wanted::Files && (job.folder.is_some() || job.goes_on);
    match &come {
        // One that doesn't answer is not asked once more now: he waits for this.
        Err(Stop::Gone) => *setup.seen.lock().unwrap() = None,
        _ if asks_no_headset => {}
        _ => look::seen_after_a_work(setup),
    }
    how_it_ends(come, r)
}

fn whatever_comes(setup: &Setup, job: &Job, r: &Report) -> Result<Done, Stop> {
    // A mistake of this program must not leave him before a bar that stands still.
    catch_unwind(AssertUnwindSafe(|| work(setup, job, r))).unwrap_or_else(|_| Err("This program has made a mistake and can't go on. Try again. If it stays like that, save the logs and report it.".into()))
}

/// The last thing that the page hears of a work.
pub fn how_it_ends(come: Result<Done, Stop>, r: &Report) -> (Event, Option<PathBuf>) {
    let with = |text: &str, again: bool| [text, how_it_stands(r.standing(), again).trim(), &r.added()].into_iter().filter(|t| !t.is_empty()).collect::<Vec<_>>().join(" ");
    let is_halfway = matches!(r.standing(), Some(Standing::Halfway { .. }));
    let end = match come {
        Ok(done) => return (Event::Done { title: done.title, next: done.next, open: done.open }, done.result),
        Err(Stop::Say(text)) => Event::Failed { text: with(&text, true), again: true },
        Err(Stop::Final(text)) => Event::Failed { text: with(&text, false), again: false },
        Err(Stop::Gone) => Event::Failed { text: with("The headset doesn't answer any more. Plug the cable in again and wake the headset.", true), again: true },
        Err(Stop::Cancelled) => Event::Stopped { text: with("Stopped.", is_halfway), again: is_halfway },
    };
    (end, None)
}

/// He closes the window while something is being done, and is asked whether he means it: this is what comes of it now.
pub fn if_he_leaves(setup: &Setup, r: &Report) -> String {
    let ((signs_in, _), (fetches, is_fetched)) = (r.is_at("sign-in"), r.is_at("fetch"));
    let begins = if signs_in || fetches { "" } else { "Something is still being done. It stops at the next safe place, then the window closes. You can go on later." };
    let stands = match r.standing() {
        None => String::new(),
        Some(Standing::Halfway { .. }) => "The game isn't ready yet, so don't open it.".into(),
        Some(Standing::Is(sentence)) if sentence == AS_THEY_WERE => "Your game and your save stay as they are.".into(),
        Some(Standing::Is(sentence)) => sentence,
    };
    let stays = setup.fetches.as_ref().filter(|_| is_fetched).map_or(String::new(), |f| f.stays());
    let all = [begins, &stands, &stays].into_iter().filter(|t| !t.is_empty()).collect::<Vec<_>>().join(" ");
    if all.is_empty() { "Nothing has been downloaded yet.".into() } else { all }
}

fn work(setup: &Setup, job: &Job, r: &Report) -> Result<Done, Stop> {
    if job.what == Wanted::Update {
        return update::run(setup, r);
    }
    if let Some(why) = setup.github.silence() {
        r.line(format!("Is there a newer version of this program? GitHub doesn't say: {why}"));
    }
    mod_files::remember(&setup.places, &job.in_the_field());
    if job.what == Wanted::Files {
        return create::run(setup, job, r);
    }
    // With a headset or without one.
    if job.what == Wanted::Logs {
        return logs::run(setup, r);
    }
    let mut h = Headset::connect(&setup.cable, r)?;
    r.line(format!("Connected: {}", h.model));
    *setup.shown.lock().unwrap() = None; // his settings can be other ones after this
    match job.what {
        Wanted::Install => install::run(setup, &mut h, job, r),
        Wanted::Restore => restore::run(setup, &h, r),
        Wanted::SaveBack => restore::only_the_save(setup, &h, r),
        Wanted::SaveFromPc => restore::from_this_pc(setup, &h, Path::new(job.folder.as_deref().unwrap_or_default()), r),
        Wanted::CopySave => copy_the_save(setup, &h, r),
        Wanted::Off | Wanted::On => {
            let off = job.what == Wanted::Off;
            mod_files::switch(&h, off, r)?;
            Ok(Done { title: if off { "The mod is off" } else { "The mod is on" }.into(), next: vec!["This counts from the next start of the game.".into()], ..Done::default() })
        }
        Wanted::Files | Wanted::Logs | Wanted::Update => unreachable!("done above"),
    }
    .inspect_err(|_| leave_nothing_behind(setup, &h, r))
}

/// As long as nothing has been taken away, whatever has been laid ready is of no use to anybody. If the headset is gone, the next run does this.
fn leave_nothing_behind(setup: &Setup, h: &Headset, r: &Report) {
    if r.standing().is_some() {
        // Under Details the reason stands at the end. So only what is taken away comes behind it, and not everything that is asked for that.
        let _ = look(&h.telling(Report::quiet()), setup).and_then(|there| tidy(&h.telling(r.putting_away()), &there));
    }
}

const NO_SAVE: &str = "There is no save of this game on this headset.";
/// It lies on the headset, and the mod puts it in at the first start.
const SAVE_IS_TO_COME: &str = "Your save isn't in the game yet: it goes into it when you open the game for the first time. After that it can be copied.";

/// Also out of a copy of the game on which nothing else is done.
fn copy_the_save(setup: &Setup, h: &Headset, r: &Report) -> Result<Done, Stop> {
    r.plan(&[install::SAVE]);
    r.stands(AS_THEY_WERE);
    close_the_game(h, r)?;
    let there = look(h, setup)?;
    let none = if there.save_to_come(h)? { SAVE_IS_TO_COME } else { NO_SAVE };
    let Some(save) = install::copy_save(setup, h, &there.edition(), r)? else { return Err(Stop::last(none)) };
    // Out of such a copy of the game he takes it because he uninstalls that himself then.
    let cant_be_read = question::cant_be_read(&save, "your save", if there.save_in_a_foreign_game { Unread::AreLost } else { Unread::Stay });
    if save.files.is_empty() {
        return Err(Stop::last(if save.missing.is_empty() { none.into() } else { cant_be_read.unwrap_or_default() }));
    }
    let (here, files) = (save.folder.display(), crate::save::so_many(save.files.len()));
    let mut next = vec![if save.was_here { format!("Nothing has changed since your last copy, so that one stays: {here}, {files}, checked.") } else { format!("It is in {here}, {files} checked.") }];
    next.extend(cant_be_read);
    if there.save_in_a_foreign_game {
        next.push("Now uninstall the game in the headset. Then install the game from your library in the headset, open it once and quit it.".into());
        next.push("Then come back here and press \"Your save\", then \"Put an earlier one back\": before or after you install the mod.".into());
    }
    Ok(Done { title: "Your save is on this PC".into(), next, open: Some("saves"), ..Done::default() })
}

/// He quits it himself, because only then it saves.
pub fn close_the_game(h: &Headset, r: &Report) -> Result<(), Stop> {
    if !h.game_runs()? {
        return Ok(());
    }
    let taken = r.wait(
        "Quit the game in your headset",
        "Quit it from its own menu, so that it saves. This goes on by itself as soon as the game is closed.",
        Some("Close it for me. What isn't saved is lost"),
        || {
            h.pause();
            Ok(!h.game_runs()?)
        },
    )?;
    if taken { h.close_game() } else { Ok(()) }
}
