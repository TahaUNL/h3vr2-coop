//! The save: copied to this PC, laid ready on the headset for the game that comes, and put into the original game again. Whatever is copied is compared,
//! file by file.
//!
//! The game keeps it in its own folder, which Android deletes when the game is uninstalled: SaveData, and beside it the vault with the guns, loadouts and
//! scenes that he has saved, one file each, under names of his own.

use crate::files;
use crate::game::{BUILD, Edition, LATER_BUILD};
use crate::headset::{DAMAGED, Headset, quoted};
use crate::journal::Kept;
use crate::look::There;
use crate::paths::{FILES, PUT_BACK, SAVE_BEING_LAID, SAVE_NEWER, SAVE_ON_ITS_WAY, WAITING_SAVE};
use crate::places::Places;
use crate::report::{Report, Stop};
use crate::system;
use flate2::read::GzDecoder;
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};
use std::fs::{self, File};
use std::io::{self, Read};
use std::path::{Path, PathBuf};

const PARTS: [&str; 2] = ["SaveData", "Vault"];

/// Lies beside the two in a copy on a PC, and says which version of the game it was in: for people, and for whoever puts it back one day. Behind that it can say
/// that the game was exchanged after this copy was made, or that a new game had it before his own came back, and what of the save is not in it.
const OF_WHICH: &str = "game-version.txt";
const BEFORE_AN_EXCHANGE: &str = "This is the save as it was when this program exchanged the game.";
const OF_A_NEW_GAME: &str = "This was in the original game when it had been opened once, before your own save went back into it.";
const NOT_IN_IT: &str = "The headset didn't let these parts of the save be read, so they are not in this copy:";

/// A copy on this PC.
#[derive(Clone, Debug)]
pub struct Save {
    /// Its name on the headset. It keeps it wherever it goes, also to another PC. The mod takes letters, digits, points, lines and nothing else.
    pub id: String,
    pub folder: PathBuf,
    /// The files of both parts, with "/" in their names, and the SHA-256 of each.
    pub files: BTreeMap<String, String>,
    /// The version of the game in which it was. Not of every copy anybody knows it.
    pub of: Edition,
    /// What is in it shows that a later version than the one that the mod needs has written it. Only looked for when nobody has said which version it was.
    pub looks_later: bool,
    /// Files and folders of the save that are not in this copy: the headset has not let them be read.
    pub missing: Vec<String>,
    /// The same of saves that lie moved aside in the folder of the game. They are none of this one, but they go with the game as well. Only known of what has just been
    /// copied from there.
    pub missing_beside: Vec<String>,
    /// Nothing has changed since this copy was made, so no other one was made now.
    pub was_here: bool,
}

/// A copy on this PC, for the list of them: what can be known without reading all of it.
pub struct Listed {
    pub save: Save,
    pub before_an_exchange: bool,
    /// A new game had it before his own save came back.
    pub of_a_new_game: bool,
    /// The newest one is the largest. One whose name doesn't begin with a time comes last.
    pub order: Vec<u32>,
    /// The name of its folder begins with a time.
    pub has_a_time: bool,
}

/// None: there is no save in this folder. The sums of its files are left out: `Save::files` has only their names.
pub fn listed(folder: &Path) -> Option<Listed> {
    let name = folder.file_name()?.to_string_lossy().into_owned();
    if !is_one(folder) || name.ends_with(".part") {
        return None;
    }
    let files: BTreeMap<String, String> = names_in(folder).ok()?.into_iter().map(|n| (n, String::new())).collect();
    let (said, order) = (Said::of(folder), order_of(&name));
    let looks_later = said.of.build.is_none() && shows_a_later_version(folder, files.keys());
    let save = Save { id: id_of(&name), folder: folder.into(), files, of: said.of, looks_later, missing: said.missing, missing_beside: Vec::new(), was_here: false };
    Some(Listed { save, before_an_exchange: said.before_an_exchange, of_a_new_game: said.of_a_new_game, has_a_time: order.is_some(), order: order.unwrap_or_default() })
}

/// The time at the beginning of the name of a copy. Two of the same second have a number behind it.
fn order_of(name: &str) -> Option<Vec<u32>> {
    let time = Time::of(name)?;
    let number = name[time.length..].strip_prefix('-').and_then(|n| n.split(' ').next()?.parse().ok()).unwrap_or(1);
    Some(time.numbers.into_iter().chain([number]).collect())
}

/// Lies something in this folder that this game has written as a save? Other games and programs have folders with these names, too.
pub fn is_one(folder: &Path) -> bool {
    let below = |f: PathBuf| fs::read_dir(f).into_iter().flatten().flatten().map(|e| (e.file_name().to_string_lossy().into_owned(), e.path()));
    let is_a_profile = |name: &str| name.strip_prefix("Profile").is_some_and(|n| !n.is_empty() && n.bytes().all(|b| b.is_ascii_digit()));
    let profiles = below(folder.join(PARTS[0])).filter(|(name, _)| is_a_profile(name)).map(|(_, p)| p.join("footlong.base"));
    let vaults = ["Objects", "Loadouts", "Scenes"].map(|of| folder.join(PARTS[1]).join(of));
    profiles.chain(vaults).any(|f| below(f).any(|(name, p)| name.ends_with(".json.gz") && p.is_file()))
}

impl Save {
    pub fn kept(&self) -> Kept {
        Kept { id: self.id.clone(), files: self.files.clone() }
    }

    /// The copy of this one, if it is on this PC and all of it is there.
    pub fn known(saves: &Path, kept: &Kept) -> Option<Save> {
        called(saves, &kept.id).into_iter().find_map(|folder| {
            let here = Self::in_folder(&folder, kept.id.clone()).ok()?;
            if kept.files.is_empty() {
                return Some(here).filter(|h| !h.files.is_empty());
            }
            // He can have put something of his own beside them.
            kept.files.iter().all(|(name, sha)| here.files.get(name) == Some(sha)).then(|| Save { files: kept.files.clone(), ..here })
        })
    }

    /// What of a save lies in this folder.
    pub fn in_folder(folder: &Path, id: String) -> io::Result<Save> {
        let mut files = BTreeMap::new();
        for name in names_in(folder)? {
            let sha256 = files::sha256(&folder.join(&name), &mut |_| Ok(()))?;
            files.insert(name, sha256);
        }
        let said = Said::of(folder);
        let looks_later = said.of.build.is_none() && shows_a_later_version(folder, files.keys());
        Ok(Save { id, folder: folder.into(), files, of: said.of, looks_later, missing: said.missing, missing_beside: Vec::new(), was_here: false })
    }

    /// Was it in a later version of the game than this one?
    pub fn is_later_than(&self, build: u32) -> bool {
        self.of.build.map_or(self.looks_later && build < LATER_BUILD, |b| b > build)
    }

    /// The same without these files.
    fn without(&self, stays: &BTreeSet<String>) -> Save {
        Save { files: self.files.iter().filter(|(name, _)| !stays.contains(*name)).map(|(n, s)| (n.clone(), s.clone())).collect(), ..self.clone() }
    }
}

/// The files of a save in this folder of the PC, as they are called on the headset.
fn names_in(folder: &Path) -> io::Result<Vec<String>> {
    let mut names = Vec::new();
    for part in PARTS.iter().filter(|p| folder.join(p).is_dir()) {
        names.extend(files::below(&folder.join(part))?.into_iter().filter(|f| !is_of_windows(f)).map(|f| format!("{part}/{}", f.to_string_lossy().replace('\\', "/"))));
    }
    Ok(names)
}

/// What `game-version.txt` says.
#[derive(Clone, Default, PartialEq, Debug)]
struct Said {
    of: Edition,
    before_an_exchange: bool,
    of_a_new_game: bool,
    missing: Vec<String>,
}

impl Said {
    fn of(folder: &Path) -> Said {
        fs::read_to_string(folder.join(OF_WHICH)).map_or(Said::default(), |text| Said::read(&text))
    }

    fn text(&self) -> Option<String> {
        let build = self.of.build.filter(|_| self.of.version.is_some()).map_or(String::new(), |b| format!(", build {b}"));
        let mut lines: Vec<String> = self.of.name().map(|name| format!("This save is from {name} of the game{build}.")).into_iter().collect();
        lines.extend(self.before_an_exchange.then(|| BEFORE_AN_EXCHANGE.into()));
        lines.extend(self.of_a_new_game.then(|| OF_A_NEW_GAME.into()));
        if !self.missing.is_empty() {
            lines.push(NOT_IN_IT.into());
            lines.extend(self.missing.iter().cloned());
        }
        (!lines.is_empty()).then(|| lines.join("\r\n") + "\r\n")
    }

    /// The same the other way round.
    fn read(text: &str) -> Said {
        let mut said = Said::default();
        let mut lines = text.lines().map(str::trim);
        while let Some(line) = lines.next() {
            if line == NOT_IN_IT {
                said.missing = lines.by_ref().filter(|l| !l.is_empty()).map(String::from).collect();
            } else if line == BEFORE_AN_EXCHANGE {
                said.before_an_exchange = true;
            } else if line == OF_A_NEW_GAME {
                said.of_a_new_game = true;
            } else if said.of == Edition::default() {
                let words: Vec<&str> = line.split_whitespace().map(|w| w.trim_matches([',', '.'])).collect();
                let behind = |word: &str| words.iter().position(|w| *w == word).and_then(|at| words.get(at + 1)).copied();
                said.of = Edition::new(behind("build").and_then(|b| b.parse().ok()), behind("version"));
            }
        }
        said
    }
}

/// The game is taken away now, and this is the save that was in it: of all the copies the one that he looks for when something has gone wrong.
pub fn was_in_the_game_that_goes(save: Option<&Save>) {
    let Some(save) = save.filter(|s| s.folder.is_dir()) else { return };
    let said = Said { before_an_exchange: true, ..Said::of(&save.folder) };
    // Without this line it is as good a copy as with it.
    let _ = files::write(&save.folder.join(OF_WHICH), said.text().unwrap_or_default().as_bytes());
}

/// Windows lays files of its own into a folder that somebody looks into.
fn is_of_windows(file: &Path) -> bool {
    file.file_name().is_some_and(|n| ["desktop.ini", "thumbs.db"].iter().any(|own| n.eq_ignore_ascii_case(own)))
}

/// How the folder of a save with this name is called on a PC. The name comes from a headset, so it has to be one.
/// "2026-12-26_15.43.06_20261115D" -> "2026-12-26 15.43.06 (20261115D)". Those of earlier programs have no version in it.
fn name_here(id: &str) -> Option<String> {
    let is_a_name = !id.is_empty() && id.len() < 100 && !id.starts_with('.') && !id.ends_with('.') && id.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b));
    let name = first_name(id).replace('_', " ");
    let version = Time::of(&name).and_then(|t| name[t.length..].split_once(' ')).filter(|(_, v)| v.trim_start_matches("build ").starts_with(|c: char| c.is_ascii_digit()));
    let called = version.map(|(_, v)| format!("{} ({v})", &name[..name.len() - v.len() - 1]));
    is_a_name.then(|| called.unwrap_or(name))
}

/// Whoever puts a copy back a second time gives it a name of its own, with the time behind it: the mod takes each name only once. It is still the same copy.
fn first_name(id: &str) -> &str {
    id.rsplit_once('.').filter(|(first, time)| !first.is_empty() && time.len() == 14 && time.bytes().all(|b| b.is_ascii_digit())).map_or(id, |(first, _)| first)
}

/// That name, for a copy that has this one.
pub fn once_more(id: &str) -> String {
    format!("{}.{}", first_name(id), system::now().replace([' ', '-', '.'], ""))
}

/// The folders here that can be this copy: he can have given his another name that says the same.
fn called(saves: &Path, id: &str) -> Vec<PathBuf> {
    let Some(name) = name_here(id) else { return Vec::new() };
    let (first, exact) = (first_name(id), saves.join(&name));
    let others = fs::read_dir(saves).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| *p != exact && p.is_dir() && p.file_name().is_some_and(|n| id_of(&n.to_string_lossy()) == first));
    let mut others: Vec<PathBuf> = others.collect();
    others.sort();
    Some(exact).into_iter().filter(|p| p.is_dir()).chain(others).collect()
}

/// The name for a headset of a copy whose folder is called so. He can have called it whatever he likes.
pub fn id_of(folder: &str) -> String {
    let id: String = folder.chars().filter(|c| !"()".contains(*c)).map(|c| if c.is_ascii_alphanumeric() || ".-".contains(c) { c } else { '_' }).take(60).collect();
    id.trim_matches('.').into()
}

/// The name of a new copy: when it was made, and of which version of the game it is.
fn new_name(of: &Edition) -> String {
    let version = of.version.clone().filter(|v| v.bytes().all(|b| b.is_ascii_alphanumeric()) && v.starts_with(|c: char| c.is_ascii_digit())).or(of.build.map(|b| format!("build {b}")));
    system::now() + &version.map_or(String::new(), |v| format!(" ({v})"))
}

/// The time at the beginning of a name, of a folder or of a save on a headset: "2026-12-26 15.43.06", also with fewer digits: "2026-12-26_1543".
#[derive(PartialEq, Eq, PartialOrd, Ord, Debug)]
struct Time {
    /// Year, month, day, hour, minute, second.
    numbers: [u32; 6],
    /// So long it is.
    length: usize,
}

impl Time {
    fn of(name: &str) -> Option<Time> {
        let bytes = name.as_bytes();
        let (mut numbers, mut at) = ([0; 6], 0);
        for (n, number) in numbers.iter_mut().enumerate() {
            let digits = if n == 0 { 4 } else { 2 };
            let is_apart = bytes.get(at).is_some_and(|b| b"-_ .".contains(b)) && n > 0;
            let from = at + usize::from(is_apart);
            match bytes.get(from..from + digits).filter(|d| d.iter().all(u8::is_ascii_digit)) {
                Some(_) => (*number, at) = (name[from..from + digits].parse().ok()?, from + digits),
                None if n == 5 => {} // nobody needs the seconds
                None => return None,
            }
        }
        let [_, month, day, hour, minute, _] = numbers;
        ((1..=12).contains(&month) && (1..=31).contains(&day) && hour < 24 && minute < 60).then_some(Time { numbers, length: at })
    }
}

/// "1 file", "28 files"
pub fn so_many(files: usize) -> String {
    if files == 1 { "1 file".into() } else { format!("{files} files") }
}

/// "2026-12-25_15.04.05" -> "25 Dec 2026, 15:04"
pub fn when(id: &str) -> String {
    let months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
    match Time::of(id).map(|t| t.numbers) {
        Some([year, month, day, hour, minute, _]) => format!("{day} {} {year}, {hour:02}:{minute:02}", months[month as usize - 1]),
        None => id.into(),
    }
}

/// Windows cuts, changes or refuses other names.
fn windows_can_keep(name: &str) -> bool {
    name.split('/').all(|n| !n.is_empty() && !n.ends_with(['.', ' ']) && !n.contains(['<', '>', ':', '"', '|', '?', '*', '\\']) && !n.chars().any(char::is_control))
}

fn can_be_kept(names: &[String]) -> Result<(), Stop> {
    let Some(bad) = names.iter().find(|n| !windows_can_keep(n)) else { return Ok(()) };
    let bad = bad.rsplit('/').next().unwrap().trim_end_matches(".json.gz");
    Err(format!("Your vault has something in it whose name Windows can't store: {bad}. Save it in the game under a plain name, delete the old one, and try again.").into())
}

fn is_own(name: &str) -> bool {
    PARTS.iter().any(|p| name.split('/').next() == Some(p))
}

/// The SHA-256 of each of these files below a folder of the headset.
fn hashes_in(h: &Headset, folder: &str, names: &[String]) -> Result<BTreeMap<String, String>, Stop> {
    let mut there = h.hashes(&names.iter().map(|n| format!("{folder}/{n}")).collect::<Vec<_>>())?;
    let all: Option<BTreeMap<String, String>> = names.iter().map(|n| Some((n.clone(), there.remove(&format!("{folder}/{n}"))?))).collect();
    all.ok_or_else(|| "A file of your save can't be read on the headset. Restart the headset and try again.".into())
}

/// What of a save lies in a folder of the headset.
struct Lying {
    /// The SHA-256 of each file.
    files: BTreeMap<String, String>,
    /// Files and folders that nobody but the game may read. So it is when the game has made them in a folder that somebody has put there over a cable.
    closed: Vec<String>,
}

fn lying_in(h: &Headset, folder: &str, parts: &[&str]) -> Result<Lying, Stop> {
    let (names, mut closed) = h.files_and_closed_folders(folder, parts)?;
    let (mut there, not_allowed) = h.hashes_and_closed(&names.iter().map(|n| format!("{folder}/{n}")).collect::<Vec<_>>())?;
    let mut files = BTreeMap::new();
    for name in names {
        let path = format!("{folder}/{name}");
        match there.remove(&path) {
            Some(sha) => _ = files.insert(name, sha),
            None if not_allowed.contains(&path) => closed.push(name),
            None => return Err("A file of your save can't be read on the headset. Restart the headset and try again.".into()),
        }
    }
    closed.sort();
    Ok(Lying { files, closed })
}

/// Fetches these files of a folder of the headset. adb breaks off in the middle of a folder when it can't read something in it, and leaves the rest where it is: such
/// a folder comes file by file.
fn fetch_all(h: &Headset, from: &str, there: &Lying, to: &Path, r: &Report) -> Result<(), Stop> {
    let first = |name: &str| name.split('/').next().unwrap_or_default().to_string();
    let not_as_a_whole: BTreeSet<String> = there.closed.iter().map(|n| first(n)).collect();
    let folders: BTreeSet<String> = there.files.keys().map(|n| first(n)).collect();
    for folder in folders.iter().filter(|f| !not_as_a_whole.contains(*f)) {
        h.pull(&format!("{from}/{folder}"), to, &mut |_| ())?;
    }
    for name in there.files.keys().filter(|n| not_as_a_whole.contains(&first(n))) {
        let here = to.join(name);
        fs::create_dir_all(here.parent().unwrap_or(to)).map_err(|e| r.no(e, &here))?;
        h.pull(&format!("{from}/{name}"), &here, &mut |_| ())?;
    }
    Ok(())
}

/// "SaveData/Profile1/footlong.base/Stores.json.gz" -> "Stores (save slot 2)". For what he reads: the game counts its slots from 1.
fn called_in_the_game(name: &str) -> String {
    let words: Vec<&str> = name.split('/').collect();
    let last = words.last().unwrap_or(&name).trim_end_matches(".json.gz");
    match words.get(1).and_then(|p| p.strip_prefix("Profile")?.parse::<u32>().ok()) {
        // A whole folder of it, which the game has made for this slot.
        Some(n) if words.len() == 2 || last == "footlong.base" => format!("save slot {}", n + 1),
        Some(n) => format!("{last} (save slot {})", n + 1),
        None => last.into(),
    }
}

/// The names of what is missing in a copy, for him: "Stores (save slot 2), Lessons (save slot 2) and 3 more"
pub fn all_called(missing: &[String]) -> String {
    let mut names: Vec<String> = Vec::new();
    // Several saves that lie aside can have the same part.
    for name in missing.iter().map(|n| called_in_the_game(n)) {
        if !names.contains(&name) {
            names.push(name);
        }
    }
    match names.len() {
        0..=4 => names.join(", "),
        n => format!("{} and {} more", names[..3].join(", "), n - 3),
    }
}

/// The save that lies there, and beside it those that the mod or this program has moved aside. They go with the game as well, so they are copied, too; but they are not
/// the one that comes back.
fn with_those_beside(h: &Headset, from: &str) -> Result<Lying, Stop> {
    let aside: Vec<String> = h.shell(&format!("ls {}", quoted(from)))?.out.lines().filter(|l| l.starts_with("SaveData.before-")).map(String::from).collect();
    lying_in(h, from, &PARTS.into_iter().chain(aside.iter().map(String::as_str)).collect::<Vec<_>>())
}

/// Copies the save that lies there to this PC. None: there is none. `id`: when it has a name already, and perhaps lies here too. `of`: the version of the game
/// in which it is or was. What the headset doesn't let anybody read is not in the copy, and the copy says so (`missing`): whoever takes something away afterwards
/// has to tell him before.
pub fn copy_to_pc(h: &Headset, from: &str, saves: &Path, id: Option<&str>, of: &Edition, r: &Report) -> Result<Option<Save>, Stop> {
    bring_here(h, from, saves, id, Said { of: of.clone(), ..Said::default() }, r)
}

/// The same of the original game that he has just opened for the first time, so that it makes its folder: before his own save goes in there. Mostly it is one of nothing,
/// that the game has made itself. But it can also be one from Meta's cloud, so it is kept; and the copy says what it is, or he takes it for his own.
pub fn copy_of_a_new_game(h: &Headset, saves: &Path, of: &Edition, r: &Report) -> Result<Option<Save>, Stop> {
    bring_here(h, FILES, saves, None, Said { of: of.clone(), of_a_new_game: true, ..Said::default() }, r)
}

/// `says`: what the copy says about itself, but for what is missing in it.
fn bring_here(h: &Headset, from: &str, saves: &Path, id: Option<&str>, says: Said, r: &Report) -> Result<Option<Save>, Stop> {
    let there = with_those_beside(h, from)?;
    let of = &says.of;
    if there.files.is_empty() && there.closed.is_empty() {
        return Ok(None);
    }
    for name in &there.closed {
        r.careful(format!("The headset doesn't let this be read: {name}"));
    }
    can_be_kept(&there.files.keys().cloned().collect::<Vec<_>>())?;
    let all = &there.files;
    let own: BTreeMap<String, String> = all.iter().filter(|(n, _)| is_own(n)).map(|(n, s)| (n.clone(), s.clone())).collect();
    let (missing, missing_beside): (Vec<String>, Vec<String>) = there.closed.iter().cloned().partition(|n| is_own(n));
    let id = id.filter(|id| name_here(id).is_some());
    if let Some(known) = id.and_then(|id| Save::known(saves, &Kept { id: id.into(), files: own.clone() })) {
        return Ok(Some(if known.of == Edition::default() { Save { of: of.clone(), ..known } } else { known }));
    }
    if all.is_empty() {
        return Ok(Some(Save { id: String::new(), folder: PathBuf::new(), files: own, of: of.clone(), looks_later: false, missing, missing_beside, was_here: false }));
    }
    let says = Said { missing: missing.clone(), ..says.clone() };
    if let Some(folder) = newest_like(saves, &says).filter(|_| id.is_none()).filter(|f| has_nothing_else(f, all)) {
        r.line(format!("Nothing has changed since this copy was made: {}", folder.file_name().unwrap_or_default().to_string_lossy()));
        let id = id_of(&folder.file_name().unwrap_or_default().to_string_lossy());
        let looks_later = of.build.is_none() && shows_a_later_version(&folder, own.keys());
        return Ok(Some(Save { id, folder, files: own, of: of.clone(), looks_later, missing, missing_beside, was_here: true }));
    }

    let (part, whole) = new_folder(saves, id.and_then(name_here).unwrap_or_else(|| new_name(of))).map_err(|e| r.no(e, saves))?;
    let copied = || {
        fetch_all(h, from, &there, &part, r)?;
        match all.iter().find(|(n, sha)| files::sha256(&part.join(n), &mut |_| Ok(())).ok().as_ref() != Some(sha)) {
            Some((n, _)) => {
                r.line(format!("not the same on this PC: {n}"));
                Err(Stop::Say("Your save arrived damaged on this PC, so nothing else was done. Try again, with another cable if it stays like that.".into()))
            }
            None => {
                let noted = says.text().map_or(Ok(()), |text| files::write(&part.join(OF_WHICH), text.as_bytes()));
                noted.and_then(|_| files::put_in_place(&part, &whole)).map_err(|e| r.no(e, &whole))
            }
        }
    };
    copied().inspect_err(|_| _ = fs::remove_dir_all(&part))?;
    let id = id.map_or_else(|| id_of(&whole.file_name().unwrap_or_default().to_string_lossy()), String::from);
    let looks_later = of.build.is_none() && shows_a_later_version(&whole, own.keys());
    Ok(Some(Save { id, folder: whole, files: own, of: of.clone(), looks_later, missing, missing_beside, was_here: false }))
}

/// The newest copy here that was made of the same kind of game, if it says the same about itself. Who looks into the list for the save of yesterday must not find ten that
/// are the same one: so nobody makes another one of what has not changed. An older one doesn't count, because he looks for the last one by its date.
fn newest_like(saves: &Path, says: &Said) -> Option<PathBuf> {
    let named = |p: PathBuf| Some((order_of(&p.file_name()?.to_string_lossy())?, p));
    let all = fs::read_dir(saves).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| p.is_dir() && p.extension().is_none_or(|e| e != "part")).filter_map(named);
    let like = all.map(|(order, p)| (order, Said::of(&p), p)).filter(|(_, said, _)| said.of_a_new_game == says.of_a_new_game);
    let (_, said, folder) = like.max_by(|a, b| a.0.cmp(&b.0))?;
    (said.of == says.of && said.missing == says.missing).then_some(folder)
}

/// Has this copy exactly these files of a save, and each of them as it is on the headset? `all`: also those of saves that lie aside there.
fn has_nothing_else(folder: &Path, all: &BTreeMap<String, String>) -> bool {
    let own: BTreeSet<&String> = all.keys().filter(|n| is_own(n)).collect();
    names_in(folder).is_ok_and(|names| names.iter().collect::<BTreeSet<_>>() == own) && all.iter().all(|(n, sha)| files::sha256(&folder.join(n), &mut |_| Ok(())).is_ok_and(|s| s == *sha))
}

/// One with this name. What is not whole must not look like a copy of his save later, also when the program is ended
/// in the middle of it: until it is, the folder has another name. Those that have stayed like that go now.
fn new_folder(saves: &Path, name: String) -> io::Result<(PathBuf, PathBuf)> {
    fs::create_dir_all(saves)?;
    for old in fs::read_dir(saves)?.flatten().filter(|e| e.file_name().to_string_lossy().ends_with(".part")) {
        let _ = fs::remove_dir_all(old.path());
    }
    // Two in the same second. The number stands behind the time.
    let (time, version) = name.split_once(" (").map_or((&name[..], String::new()), |(time, version)| (time, format!(" ({version}")));
    let whole = (1..).map(|n| saves.join(if n == 1 { name.clone() } else { format!("{time}-{n}{version}") })).find(|f| !f.exists()).unwrap();
    let part = files::unfinished(&whole);
    fs::create_dir(&part).map(|_| (part, whole))
}

/// Has nothing been saved in the game since this copy was made?
pub fn is_still(h: &Headset, save: Option<&Save>) -> Result<bool, Stop> {
    let there = lying_in(h, FILES, &PARTS)?;
    Ok(match save {
        Some(save) => there.files == save.files && there.closed.iter().all(|n| save.missing.contains(n)),
        None => there.files.is_empty() && there.closed.is_empty(),
    })
}

/// Is there something in the save in the game that nobody but the game may read?
pub fn something_is_closed(h: &Headset) -> Result<bool, Stop> {
    Ok(!lying_in(h, FILES, &PARTS)?.closed.is_empty())
}

/// Is there one in the game?
pub fn is_in_the_game(h: &Headset) -> Result<bool, Stop> {
    let (files, closed) = h.files_and_closed_folders(FILES, &PARTS)?;
    Ok(!files.is_empty() || !closed.is_empty())
}

/// What lies ready on the headset (SAVE_ON_ITS_WAY), or waits for a later version of the game (SAVE_NEWER). Its `ready` says all this, in four lines: its name,
/// how many files it has, where the game lay, and which version that was.
#[derive(Clone, PartialEq, Debug)]
pub struct Laid {
    /// Its name. Empty: it has none, so it is not whole.
    pub id: String,
    /// Where the APK of the game lay in which this save was when it was copied. As long as that installation is there nothing has been taken away: the
    /// game still has it, or what he has made of it since. Empty: it was in no game any more, and here lies the only one on the headset.
    pub from: String,
    /// The version of that game. An earlier version of this program has not said it.
    pub of: Edition,
    /// All of its files are there.
    pub whole: bool,
}

/// For the headset's shell: everything that `Laid::read` needs to know of this folder.
pub fn ask_what_is_laid(folder: &str) -> String {
    format!("cat {folder}/ready; echo; find {}", PARTS.map(|p| format!("{folder}/{p}")).join(" ")) + " -type f"
}

impl Laid {
    /// It is that of the game whose APK lies in this place.
    pub fn is_in(&self, place: &str) -> bool {
        !place.is_empty() && self.from == place
    }

    pub fn read(folder: &str, answer: &str) -> Self {
        let files = answer.lines().filter(|l| l.starts_with(folder)).count();
        let mut ready = answer.lines().take_while(|l| !l.starts_with(folder)).map(str::trim);
        let mut next = || ready.next().unwrap_or_default().to_string();
        let (id, count, from, of) = (next(), next(), next(), next());
        Laid { whole: !id.is_empty() && files > 0 && count == files.to_string(), id, from, of: Edition::of_line(&of) }
    }
}

/// Lays it ready on the headset, whole and compared, under a name that the mod does not look for yet. `from`: see `Laid`.
pub fn lay_ready(h: &Headset, save: &Save, from: &str, r: &Report) -> Result<(), Stop> {
    lay(h, save, SAVE_ON_ITS_WAY, from, r)
}

/// The same under any name. It is put together and compared under another one: what lies under this one is whole.
fn lay(h: &Headset, save: &Save, to: &str, from: &str, r: &Report) -> Result<(), Stop> {
    h.new_folder(SAVE_BEING_LAID)?;
    for part in PARTS.into_iter().filter(|p| save.files.keys().any(|n| n.split('/').next() == Some(p))) {
        h.push(&save.folder.join(part), &format!("{SAVE_BEING_LAID}/"))?;
    }
    // Windows can have put something of its own into the folder. The mod counts the files.
    let strangers: Vec<String> = h.files_below(SAVE_BEING_LAID)?.into_iter().filter(|n| !save.files.contains_key(n)).map(|n| format!("{SAVE_BEING_LAID}/{n}")).collect();
    if !strangers.is_empty() {
        h.remove(&strangers.iter().map(String::as_str).collect::<Vec<_>>())?;
    }
    let ready = format!("{}\n{}\n{from}\n{}\n", save.id, save.files.len(), save.of.line());
    h.push_bytes(ready.as_bytes(), &format!("{SAVE_BEING_LAID}/ready"), &mut r.no_meter())?;
    let mut files = save.files.clone();
    files.insert("ready".into(), files::sha256_of(ready.as_bytes()));
    if hashes_in(h, SAVE_BEING_LAID, &files.keys().cloned().collect::<Vec<_>>())? != files {
        return Err(DAMAGED.into());
    }
    h.exchange_folder(SAVE_BEING_LAID, to, &format!("{to}/ready"))
}

/// The names of the save that waits for the next start of the game, and of the one that the mod has put back last.
fn names_there(h: &Headset) -> Result<[Option<String>; 2], Stop> {
    let (texts, _) = h.ask([format!("cat {WAITING_SAVE}/ready"), format!("cat {PUT_BACK}")])?;
    Ok(texts.map(|t| t.lines().next().map(|l| l.trim().to_string()).filter(|l| !l.is_empty())))
}

/// Where the save that is still to come back was found.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Lies {
    /// On the headset, ready for the exchange.
    Ready,
    /// On the headset, laid aside for a later version of the game.
    Aside,
    /// Somewhere else.
    Elsewhere,
}

/// The save that is still to come back, copied to this PC as well.
pub struct Earlier {
    pub save: Save,
    pub lies: Lies,
}

/// Is there a save that is not in the game that is there now? `kept`: what the journal says. `comes`: the build that takes the place of this game, and None is
/// the newest that the store has.
pub fn earlier(h: &Headset, places: &Places, there: &There, kept: Option<&Kept>, comes: Option<u32>, r: &Report) -> Result<Option<Earlier>, Stop> {
    let saves = places.saves();
    if let Some(l) = there.laid.as_ref().filter(|l| l.whole && !l.is_in(there.place())) {
        return Ok(copy_to_pc(h, SAVE_ON_ITS_WAY, &saves, Some(&l.id), &l.of, r)?.map(|save| Earlier { save, lies: Lies::Ready }));
    }
    let [waits, back] = names_there(h)?;
    if let Some(id) = waits {
        let of = Laid::read(WAITING_SAVE, &h.shell(&ask_what_is_laid(WAITING_SAVE))?.out).of;
        if let Some(save) = copy_to_pc(h, WAITING_SAVE, &saves, Some(&id), &of, r)? {
            return Ok(Some(Earlier { save, lies: Lies::Elsewhere }));
        }
    }
    // Somebody has deleted it on the headset. Unless the mod has put it back already, this PC can have it.
    let gone = kept.filter(|k| back.as_ref() != Some(&k.id));
    if let Some(save) = gone.and_then(|k| Save::known(&saves, k)) {
        return Ok(Some(Earlier { save, lies: Lies::Elsewhere }));
    }
    match there.save_for(comes) {
        Some(n) => Ok(copy_to_pc(h, SAVE_NEWER, &saves, Some(&n.id), &n.of, r)?.map(|save| Earlier { save, lies: Lies::Aside })),
        None => Ok(None),
    }
}

/// Does this one lie ready, whole and as it was? If not, and this PC has it, it is laid there once more. Returns which version of the game it was in. None: it is
/// nowhere.
pub fn make_ready(h: &Headset, places: &Places, kept: &Kept, r: &Report) -> Result<Option<Edition>, Stop> {
    let laid = Laid::read(SAVE_ON_ITS_WAY, &h.shell(&ask_what_is_laid(SAVE_ON_ITS_WAY))?.out);
    if laid.whole && laid.id == kept.id && (kept.files.is_empty() || hashes_in(h, SAVE_ON_ITS_WAY, &h.files_in(SAVE_ON_ITS_WAY, &PARTS)?)? == kept.files) {
        return Ok(Some(laid.of));
    }
    match Save::known(&places.saves(), kept) {
        Some(save) => {
            r.careful("Your save didn't lie ready on the headset as it should. The copy on this PC is used");
            lay_ready(h, &save, "", r).map(|_| Some(save.of))
        }
        None => Ok(None),
    }
}

/// What has become of the save that should come back.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Handed {
    /// At the next start of the game it is there.
    Over,
    /// The version of the game that is there can't open it. It lies aside for a later one, and what lay ready of it is of no use any more.
    Aside,
    /// It is neither on the headset nor on this PC.
    Nowhere,
}

/// Gives the save that has been laid ready the name for which the mod looks: at the next start of the game it is there. Every save that the mod puts back goes
/// through here, whoever has laid it there and whatever was asked before. So here is looked for the last time whether this version of the game, `build`, can open it.
pub fn hand_over(h: &Headset, places: &Places, kept: &Kept, build: Option<u32>, r: &Report) -> Result<Handed, Stop> {
    let [waits, back] = names_there(h)?;
    // The mod has it already: the game has been started since.
    if back.as_ref() == Some(&kept.id) {
        return Ok(Handed::Over);
    }
    // Or it has its name already. But all of a save can have been waiting for its first start in a later version, and this is what of the same one goes into the older one.
    if waits.as_ref() == Some(&kept.id) && if kept.files.is_empty() { !h.has(SAVE_ON_ITS_WAY)? } else { hashes_in(h, WAITING_SAVE, &h.files_in(WAITING_SAVE, &PARTS)?)? == kept.files } {
        return Ok(Handed::Over);
    }
    let Some(of) = make_ready(h, places, kept, r)? else { return Ok(Handed::Nowhere) };
    if build == Some(BUILD)
        && of.build.is_none_or(|b| b > BUILD)
        && let Some(save) = copy_to_pc(h, SAVE_ON_ITS_WAY, &places.saves(), Some(&kept.id), &of, r)?
    {
        match what_goes_along(h, &save, r)? {
            None => return Ok(Handed::Aside),
            Some(goes) if goes.files != save.files => lay_ready(h, &goes, "", r)?,
            Some(_) => {}
        }
    }
    put_aside(h, WAITING_SAVE)?;
    h.rename(SAVE_ON_ITS_WAY, WAITING_SAVE).map(|_| Handed::Over)
}

/// One that has never been picked up is not thrown away.
pub fn put_aside(h: &Headset, folder: &str) -> Result<(), Stop> {
    if h.has(folder)? { h.rename(folder, &name_aside(h)?) } else { Ok(()) }
}

/// A name for one that nobody asks for any more. Two can come in the same second.
fn name_aside(h: &Headset) -> Result<String, Stop> {
    let name = format!("{WAITING_SAVE}-old-{}", system::now().replace(' ', "_"));
    for n in 1.. {
        let one = if n == 1 { name.clone() } else { format!("{name}-{n}") };
        if !h.has(&one)? {
            return Ok(one);
        }
    }
    unreachable!("one of them is free")
}

// -------------------------------------------------------------------- what a later version of the game has written

/// Which of two it is that lies aside for a later version, when there are two.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Rank {
    /// The player has chosen it, and not the one that lies there.
    First,
    /// Only when nothing lies there: nobody has been asked about the two.
    IfFree,
    /// The player has chosen another one.
    Last,
}

/// What a later version of the game has written stays on the headset, whole, whatever becomes of it in the older one: until the player is back at a game like
/// the one that has written it. `from`: see `Laid`. Of two only one is offered to him then. The other one is not thrown away.
pub fn keep_for_later(h: &Headset, save: &Save, from: &str, rank: Rank, r: &Report) -> Result<(), Stop> {
    let there = Laid::read(SAVE_NEWER, &h.shell(&ask_what_is_laid(SAVE_NEWER))?.out);
    if there.whole && hashes_in(h, SAVE_NEWER, &h.files_in(SAVE_NEWER, &PARTS)?)? == save.files {
        return Ok(());
    }
    // An earlier state of the same one, from an exchange that has not come, only gives way.
    let is_another_one = there.whole && !there.is_in(from);
    if rank == Rank::Last || rank == Rank::IfFree && is_another_one {
        return lay(h, save, &name_aside(h)?, "", r);
    }
    if !there.is_in(from) {
        put_aside(h, SAVE_NEWER)?;
    }
    lay(h, save, SAVE_NEWER, from, r)
}

/// What of this one gets into the version that the mod needs. When that is not all of it, all of it stays on the headset as well, for a later version. None: nothing,
/// because it can't be opened there.
pub fn what_goes_along(h: &Headset, save: &Save, r: &Report) -> Result<Option<Save>, Stop> {
    let goes = judge(save, r).goes_along(save);
    if goes.as_ref().is_none_or(|g| g.files != save.files) {
        keep_for_later(h, save, "", Rank::IfFree, r)?;
    }
    Ok(goes)
}

/// Can the version of the game that the mod needs open this save?
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Fits {
    Yes,
    /// It can, but some things in it are saved in a way that it does not know.
    NotAllOfIt,
    No,
}

/// The files that the game has for each of its three profiles. Whatever else lies there nobody opens.
const KINDS: [&str; 19] = [
    "Activities", "Challenges", "Cheats", "Cosmetics", "Economy", "Experience", "FacilityRunHistory", "FacilityRunInProgress", "Flags", "HubItemsAutosave", "Inventory", "Lessons", "PlayStats",
    "PlayerHubState", "ScanData", "Settings", "Stores", "VendOS", "WorkOrders",
];

/// The run that somebody has begun and not finished. The later version saves it in a newer way, and writes this file at the beginning of every level, mostly without a
/// run in it. The older one can't open it, and its first screen stops at that, also when it is empty; without this file it comes, and the hub with it (tried with the game's
/// own code). So this one file stays behind, and nothing else does because of it.
const THE_RUN: &str = "FacilityRunInProgress";

/// What there is to say about a save before it gets into the version that the mod needs.
#[derive(Clone, PartialEq, Debug)]
pub struct Judged {
    pub fits: Fits,
    /// These files stay behind: that version can't open them, or doesn't know them.
    stays: BTreeSet<String>,
    /// One of them has a run in it that he could still go on with.
    pub has_a_run: bool,
}

impl Judged {
    pub fn fits() -> Self {
        Judged { fits: Fits::Yes, stays: BTreeSet::new(), has_a_run: false }
    }

    /// Something of it doesn't get into that version.
    pub fn leaves_something(&self) -> bool {
        !self.stays.is_empty()
    }

    /// The save as it gets there. None: not at all.
    pub fn goes_along(&self, save: &Save) -> Option<Save> {
        Some(save.without(&self.stays)).filter(|s| self.fits != Fits::No && !s.files.is_empty())
    }
}

/// The kind of a file that the game has for a profile: "Stores". None: this is none.
fn kind_of(name: &str) -> Option<&str> {
    match name.split('/').collect::<Vec<_>>()[..] {
        ["SaveData", profile, "footlong.base", file] if profile.starts_with("Profile") => file.strip_suffix(".json.gz"),
        _ => None,
    }
}

/// Each of these files has a number at its top that says in which way it is saved, and so has each thing in it, also in the vault. In the version that the mod
/// needs all of them are 0. A file with a higher one it does not open; of a thing with a higher one it takes what it knows. What a later version has besides,
/// such as the presents that have been opened, stays behind: the older one has no use for it.
pub fn judge(save: &Save, r: &Report) -> Judged {
    // Of a save that is not from a later version nobody has to ask.
    if save.of.build.is_some_and(|b| b <= BUILD) { Judged::fits() } else { read_and_judge(save, true, r) }
}

/// The same, whatever it says about itself. `vault`: also the things in the vault. They can only be worth a warning.
pub fn read_and_judge(save: &Save, vault: bool, r: &Report) -> Judged {
    let mut all = Judged::fits();
    let is_later = save.is_later_than(BUILD);
    for name in save.files.keys() {
        let kind = kind_of(name);
        if kind.is_some_and(|k| !KINDS.contains(&k)) {
            if is_later {
                all.stays.insert(name.clone());
            }
            continue;
        }
        if kind.is_none() && !(vault && name.starts_with("Vault/") && name.ends_with(".json.gz")) {
            continue;
        }
        match unpacked(&save.folder.join(name)) {
            // Damaged, and not newer. The game has it like that, and it goes along like that.
            Err(why) => r.line(format!("{name} can't be read, so nobody knows how it is saved: {why}")),
            Ok(file) if kind == Some(THE_RUN) && is_higher(&file["Version"]) => {
                all.stays.insert(name.clone());
                all.has_a_run |= file["Data"]["run"].is_object();
            }
            Ok(file) if kind.is_some() && is_higher(&file["Version"]) => {
                r.careful(format!("{name} is saved in a newer way"));
                all.fits = Fits::No;
            }
            Ok(file) if something_is_higher(&file) && all.fits == Fits::Yes => all.fits = Fits::NotAllOfIt,
            Ok(_) => {}
        }
    }
    all
}

/// A later version than the one that the mod needs shows itself in what it has written, also when nobody has noted which one it was: by a kind of file that the older
/// one doesn't have, by the number of the run, or by one of these words. (Compared on 26 December 2026 on one save, before and after some minutes in the later one.)
const ONLY_LATER: [(&str, &str); 3] = [("PlayStats", "\"CampaignDeployCount\""), ("Settings", "\"reloadAssist\""), ("WorkOrders", "\"ObjectiveProgressTarget\"")];

fn shows_a_later_version<'a>(folder: &Path, names: impl Iterator<Item = &'a String>) -> bool {
    names.filter_map(|n| Some((n, kind_of(n)?))).any(|(name, kind)| {
        let has = |word: &str| text_of(&folder.join(name)).is_ok_and(|text| text.contains(word));
        match ONLY_LATER.iter().find(|(k, _)| *k == kind) {
            Some((_, word)) => has(word),
            None if kind == THE_RUN => unpacked(&folder.join(name)).is_ok_and(|file| is_higher(&file["Version"])),
            None => kind.starts_with("Meatmas"),
        }
    })
}

/// A first look at the save in the game, before something that takes long: can the version that comes open it? He can go on playing meanwhile, so this decides
/// nothing, and what can't be read now is no reason to stop. But a save that could not be copied afterwards either is one. None: there is no save. The one that
/// comes back has only names: its files are gone again.
pub fn at_first_sight(h: &Headset, places: &Places, r: &Report) -> Result<Option<(Save, Judged)>, Stop> {
    let there = with_those_beside(h, FILES)?;
    can_be_kept(&there.files.keys().cloned().collect::<Vec<_>>())?;
    if there.files.is_empty() && there.closed.is_empty() {
        return Ok(None);
    }
    let folder = places.passing().join("a look at the save");
    let _ = fs::remove_dir_all(&folder);
    let come = fs::create_dir_all(&folder).map_err(|e| r.no(e, &folder)).and_then(|_| fetch_all(h, FILES, &there, &folder, r));
    let (missing, missing_beside) = there.closed.into_iter().partition(|n| is_own(n));
    let seen = Save::in_folder(&folder, String::new()).map(|save| Save { missing, missing_beside, ..save }).map(|save| (judge(&save, r), save));
    let _ = fs::remove_dir_all(&folder);
    match come {
        Err(stop @ (Stop::Gone | Stop::Cancelled)) => Err(stop),
        _ => Ok(seen.ok().map(|(judged, save)| (save, judged))),
    }
}

/// The last save on this PC that he has had in the version that the mod needs. That can be from before the store has brought a later one, or from the last time that he
/// has gone back to this one. Whose it is nobody knows, so it is only offered beside the one in the game.
pub fn of_the_older_version(saves: &Path, than: &Save) -> Option<Save> {
    let named = |p: PathBuf| Some((p.file_name()?.to_string_lossy().into_owned(), p));
    let mut all: Vec<(Time, String, PathBuf)> = fs::read_dir(saves).into_iter().flatten().flatten().filter_map(|e| named(e.path())).filter_map(|(name, p)| Some((Time::of(&name)?, name, p))).collect();
    all.retain(|(_, name, p)| !name.ends_with(".part") && is_one(p) && Some(Said::of(p)).is_some_and(|said| said.of.build == Some(BUILD) && !said.of_a_new_game));
    all.sort();
    all.into_iter().rev().find_map(|(_, name, p)| Save::in_folder(&p, id_of(&name)).ok().filter(|s| !s.files.is_empty() && s.files != than.files))
}

/// Another save on this PC that a later version has written: the largest one. Whose it is nobody knows, so it is only named.
pub fn another_later_one(saves: &Path, than: &Save) -> Option<Save> {
    let is_later = |p: &PathBuf| p != &than.folder && is_one(p) && Some(Said::of(p)).is_some_and(|said| said.of.is_later_than(BUILD) && !said.of_a_new_game);
    let all = fs::read_dir(saves).into_iter().flatten().flatten().map(|e| e.path()).filter(is_later);
    let all = all.filter_map(|p| Save::in_folder(&p, id_of(&p.file_name()?.to_string_lossy())).ok());
    all.filter(|s| !s.files.is_empty() && s.files != than.files).max_by_key(|s| s.files.len())
}

fn text_of(file: &Path) -> Result<String, String> {
    let mut text = String::new();
    GzDecoder::new(File::open(file).map_err(|e| e.to_string())?).take(256 << 20).read_to_string(&mut text).map_err(|e| e.to_string())?;
    Ok(text)
}

fn unpacked(file: &Path) -> Result<Value, String> {
    let text = text_of(file)?;
    let all: Value = serde_json::from_str(text.trim_start_matches('\u{feff}')).map_err(|e| e.to_string())?;
    if all.is_object() { Ok(all) } else { Err("it has nothing in it".into()) }
}

fn is_higher(version: &Value) -> bool {
    version.as_f64().or_else(|| version.as_str()?.trim().parse().ok()).is_some_and(|n| n > 0.0)
}

fn something_is_higher(file: &Value) -> bool {
    let mut next = vec![file];
    while let Some(one) = next.pop() {
        match one {
            Value::Object(all) if all.get("Version").is_some_and(is_higher) => return true,
            Value::Object(all) => next.extend(all.values()),
            Value::Array(all) => next.extend(all),
            _ => {}
        }
    }
    false
}

/// Puts the save that has been laid ready, and looked at, into the game's own folder. The game has made that folder itself by then, and is closed. Returns
/// its files.
pub fn put_into_the_game(h: &Headset) -> Result<BTreeMap<String, String>, Stop> {
    let files = hashes_in(h, SAVE_ON_ITS_WAY, &h.files_in(SAVE_ON_ITS_WAY, &PARTS)?)?;
    // What this save does not have belongs to the one that is there now. In the vault both stay.
    let there = lying_in(h, FILES, &["SaveData"])?;
    let others: Vec<String> = there.files.keys().filter(|n| !files.contains_key(*n)).map(|n| format!("{FILES}/{n}")).collect();
    if !there.closed.is_empty() {
        // Of a part of it nobody has a copy, so it only gets another name: the one that the mod gives to a save that it moves aside.
        let name = format!("{FILES}/SaveData.before-{}", system::now().replace(' ', "_"));
        h.rename(&format!("{FILES}/SaveData"), &name)?;
    } else if !others.is_empty() {
        h.remove(&others.iter().map(String::as_str).collect::<Vec<_>>())?;
    }
    for part in PARTS.into_iter().filter(|p| files.keys().any(|n| n.split('/').next() == Some(p))) {
        // What the shell has made the game may only use when everybody may. What the game has made itself keeps its rights, and is no error here. The 2 is for the
        // time after this: a folder hands its group on then, as the game's own do. Without it the game keeps what it makes anew in there for itself, and nobody can ever
        // copy that part of the save. (Seen on a real headset.)
        let there = quoted(&format!("{FILES}/{part}"));
        h.shell(&format!("cp -rf {} {}; find {there} -type d -exec chmod 2777 {{}} +; find {there} -type f -exec chmod 666 {{}} +", quoted(&format!("{SAVE_ON_ITS_WAY}/{part}")), quoted(&format!("{FILES}/"))))?;
    }
    if hashes_in(h, FILES, &files.keys().cloned().collect::<Vec<_>>())? == files { Ok(files) } else { Err(DAMAGED.into()) }
}

/// It was cut off while this save went into the game: is what is there now only a part of it, and of the one that was there before? Then nobody has played with
/// that. `was`: the files of that one.
pub fn is_only_on_its_way(h: &Headset, save: &Save, was: &BTreeMap<String, String>) -> Result<bool, Stop> {
    let Lying { files: there, closed } = lying_in(h, FILES, &PARTS)?;
    // The game has made that anew, so somebody has played.
    if !closed.is_empty() {
        return Ok(false);
    }
    for (name, _) in there.iter().filter(|(n, sha)| was.get(*n) != Some(sha) && save.files.get(*n) != Some(sha)) {
        // The cable can have come out in the middle of a file.
        let begins_like_it = |part: Vec<u8>| save.files.contains_key(name) && fs::read(save.folder.join(name)).is_ok_and(|all| all.starts_with(&part));
        if !h.fetch(&format!("{FILES}/{name}"))?.is_some_and(begins_like_it) {
            return Ok(false);
        }
    }
    Ok(true)
}

/// Are these files in the game, as they are?
pub fn has_these(h: &Headset, files: &BTreeMap<String, String>) -> Result<bool, Stop> {
    let there = h.hashes(&files.keys().map(|n| format!("{FILES}/{n}")).collect::<Vec<_>>())?;
    Ok(files.iter().all(|(n, sha)| there.get(&format!("{FILES}/{n}")) == Some(sha)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_that_windows_can_keep() {
        for (name, can) in [("Vault/Objects/My AK 5.45.json.gz", true), ("Vault/Objects/Keleş it's mine", true), ("Vault/a: b?", false), ("Vault/a.", false), ("Vault/a ", false), ("a\\b", false), ("a\u{1}", false)] {
            assert_eq!(windows_can_keep(name), can, "{name}");
        }
    }

    #[test]
    fn the_time_of_a_save_for_people() {
        assert_eq!(when("2026-12-05_09.04.05"), "5 Dec 2026, 09:04");
        assert_eq!(when("2026-12-25_15.04.05-2"), "25 Dec 2026, 15:04");
        assert_eq!(when("something"), "something");
    }
}
