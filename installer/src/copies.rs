//! The copies of his save on this PC, as he chooses one of them: when it was made, from which version of the game it is, and whether it goes with the version that is on
//! the headset now. And which copy he means when he shows a folder that has something to do with one: folders are for the program, not for people.

use crate::game::{BUILD, LATER_VERSION};
use crate::report::Report;
use crate::save::{self, Fits, Listed, Save, all_called, read_and_judge};
use serde::Serialize;
use std::cmp::Reverse;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Serialize, Clone, PartialEq, Debug)]
pub struct Copy {
    /// For the job "save-from-pc".
    pub folder: PathBuf,
    /// "26 Dec 2026, 15:43". Of a folder that has another name: that name.
    pub when: String,
    /// "from version 20261221A", or "version not known".
    pub from: String,
    pub files: usize,
    /// Does it go with the game that is on the headset now: "fits", "loses" (from a later version, and not all of it is shown here), or "later" (only a later version
    /// opens it). Empty: nobody knows the game on the headset.
    pub fit: &'static str,
    /// The same in words.
    pub says: &'static str,
    /// The one from before the last exchange of the game.
    pub before: bool,
    /// The one that lay in the original game when he had opened it once, before his own went back into it.
    pub of_a_new_game: bool,
    /// What the headset had not let anybody copy, by name. Empty: nothing.
    pub missing: String,
}

pub const FITS: &str = "Fits your game.";
pub const LOSES: &str = "From a newer version: items that only that one has will be lost.";
pub const LATER: &str = "Goes with the newest version: go back to the original game for it.";

/// "from version 20261221A"
pub fn from(save: &Save) -> String {
    match save.of.name() {
        Some(name) => format!("from {name}"),
        None if save.looks_later => format!("from version {LATER_VERSION} or a later one"),
        None => "version not known".into(),
    }
}

/// All of them, the newest first. `there`: the build of the game that is on the headset now.
pub fn all(saves: &Path, there: Option<u32>) -> Vec<Copy> {
    let mut all: Vec<Listed> = fs::read_dir(saves).into_iter().flatten().flatten().filter_map(|e| save::listed(&e.path())).collect();
    all.sort_by_cached_key(|l| Reverse((l.has_a_time, l.order.clone(), l.save.folder.clone())));
    let last = all.iter().find(|l| l.before_an_exchange).map(|l| l.save.folder.clone());
    all.into_iter().map(|l| described(&l, there, last.as_ref() == Some(&l.save.folder))).collect()
}

fn described(listed: &Listed, there: Option<u32>, before: bool) -> Copy {
    let save = &listed.save;
    let (fit, says) = how_it_fits(save, there);
    Copy { folder: save.folder.clone(), when: when(save), from: from(save), files: save.files.len(), fit, says, before, of_a_new_game: listed.of_a_new_game, missing: all_called(&save.missing) }
}

/// What he has written himself is said as it stands there, and not as the headset wants it.
fn when(save: &Save) -> String {
    let when = save::when(&save.id);
    if when == save.id { save.folder.file_name().unwrap_or_default().to_string_lossy().into_owned() } else { when }
}

fn how_it_fits(save: &Save, there: Option<u32>) -> (&'static str, &'static str) {
    let Some(build) = there else { return ("", "") };
    if !save.is_later_than(build) {
        return ("fits", FITS);
    }
    // Only of the version that the mod needs somebody knows what it opens. An even older one opens no more than that.
    if build <= BUILD && read_and_judge(save, false, &Report::quiet()).fits == Fits::No { ("later", LATER) } else { ("loses", LOSES) }
}

/// So far below a folder a copy is looked for, and in so many folders at the most: he can have shown a whole drive.
const DEEP: usize = 3;
const MANY: usize = 3000;

fn is_not_finished(folder: &Path) -> bool {
    folder.extension().is_some_and(|e| e == "part")
}

/// The folder around this one, when this is SaveData or Vault, or something that lies in them.
fn around(shown: &Path) -> Option<&Path> {
    shown.ancestors().find_map(|p| {
        let inside = shown.strip_prefix(p).ok()?.iter().next().map(|n| n.to_string_lossy().to_lowercase());
        let is_part_of_it = match &p.file_name()?.to_string_lossy().to_lowercase()[..] {
            "savedata" => inside.is_none_or(|n| n.starts_with("profile")),
            "vault" => inside.is_none_or(|n| ["objects", "loadouts", "scenes"].contains(&&n[..])),
            _ => false,
        };
        if is_part_of_it { p.parent() } else { None }
    })
}

/// There is none, in one sentence.
pub const NONE: &str = "There is no whole save in this folder.";

/// The copy that he means with this folder: the folder itself, the one around it when he has shown something inside of a copy, or the only one below it. An error is
/// one sentence for him.
pub fn meant_by(shown: &Path) -> Result<PathBuf, String> {
    if let Some(copy) = [Some(shown), around(shown)].into_iter().flatten().find(|p| save::is_one(p)) {
        return if is_not_finished(copy) { Err(NONE.into()) } else { Ok(copy.into()) };
    }
    let mut found: Vec<PathBuf> = Vec::new();
    let (mut level, mut seen) = (vec![shown.to_path_buf()], 0);
    for _ in 0..DEEP {
        let mut next = Vec::new();
        for folder in level.iter().flat_map(|f| fs::read_dir(f).into_iter().flatten().flatten()).filter(|e| e.file_type().is_ok_and(|t| t.is_dir())).map(|e| e.path()) {
            seen += 1;
            if seen > MANY {
                break;
            }
            // Below a copy nothing is looked for: what the mod has moved aside lies there.
            match () {
                _ if is_not_finished(&folder) => {}
                _ if save::is_one(&folder) => found.push(folder),
                _ => next.push(folder),
            }
        }
        level = next;
    }
    match found.len() {
        1 => Ok(found.remove(0)),
        0 => Err(NONE.into()),
        n => Err(format!("There are {n} saves in this folder. Choose the folder of one of them.")),
    }
}

/// What he has shown, looked at: the copy, or why it is none.
#[derive(Serialize, Clone, PartialEq, Debug)]
pub struct Shown {
    pub copy: Option<Copy>,
    pub says: String,
}

pub fn look_at(shown: &Path, there: Option<u32>) -> Shown {
    let copy = meant_by(shown).and_then(|folder| save::listed(&folder).ok_or_else(|| NONE.into()));
    match copy {
        Ok(l) => Shown { copy: Some(described(&l, there, false)), says: String::new() },
        Err(says) => Shown { copy: None, says },
    }
}
