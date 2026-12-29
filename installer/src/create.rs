//! "Create files only": the modded APK, the game's data and the folder of the mod in one folder on this PC, out of the headset or out of a folder with the
//! game's own files. Nothing is installed, and nothing on a headset is changed.
//!
//! He shows the game first, on the headset or in the folder: with the makers' own signature, whichever version it is. Only when it is not the version that the mod needs,
//! or its data are not there, that one is fetched, if he wants it. What an earlier time has begun to fetch goes on without that: he has shown it then.
//!
//!   com.rustltd.h3vr2-coop.apk     the modded APK
//!   com.rustltd.h3vr2\             the game's data, goes to Android/obb
//!   ModData\com.rustltd.h3vr2\     loader, mod, and coop.cfg with his name and settings; goes to the top of the storage
//!   README.txt                     how it gets onto a headset
//!   LICENSES.txt                   the licences of what others have made in it

use crate::exchange;
use crate::files::{self, size_text};
use crate::folder::{self, Game, Shown};
use crate::game::{self, BUILD, DATA_FILE, DATA_SHA256, Kind, PACKAGE, VERSION};
use crate::headset::Headset;
use crate::install::modded_copy;
use crate::job::{Done, Job};
use crate::look::{apk_from, game_is_foreign, game_is_missing, look};
use crate::mod_files::{anew, settings_for};
use crate::parts;
use crate::paths::{DATA, SETTINGS};
use crate::report::{Report, Step, Stop};
use crate::setup::Setup;
use crate::source::{Fetches, STAYS};
use crate::window::DEVELOPER_MODE;
use std::fs;
use std::path::{Path, PathBuf};

const FIND: Step = Step("find", "Find the game", 5.0);
const GAME: Step = Step("game", "Make a modded copy of the game", 8.0);
const DATA_STEP: Step = Step("data", "Copy the game's data", 90.0);
const THE_MOD: Step = Step("mod", "Add the mod", 2.0);

const README: &str = include_str!("../assets/README-files.txt");
/// Goes into it when his settings are not in these files. His name is, as the window has shown it.
const NO_SETTINGS: &str = "\nIF THE MOD IS ON YOUR HEADSET ALREADY\n\nThese files were made without looking at your headset, so your settings aren't in them. Then don't copy ModData as a\nwhole, or they are gone. Copy only the mod itself. Instead of the third line above:\n\n  {ADB} push ModData/com.rustltd.h3vr2/Modloader /sdcard/ModData/com.rustltd.h3vr2/\n";

pub fn run(setup: &Setup, job: &Job, r: &Report) -> Result<Done, Stop> {
    let target = PathBuf::from(job.target.trim());
    let fetches = if job.meta { Some(setup.fetches.as_deref().ok_or(Stop::last("This program can't fetch the game. Choose where else to take it from."))?) } else { None };
    let (find, comes) = (if job.goes_on { Vec::new() } else { vec![FIND] }, fetches.map_or(Vec::new(), |f| f.steps()));
    r.plan(&[&find[..], &comes, &[GAME, DATA_STEP, THE_MOD]].concat());
    let (is_fetched, his) = match (&job.folder, fetches) {
        (_, Some(f)) if job.goes_on => {
            let shown = setup.shown.lock().unwrap().clone();
            if shown.is_none() && f.here().is_empty() {
                return Err(Stop::last("Nothing of the download is on this PC any more. Press Back, and choose the headset or a folder on this PC."));
            }
            from_meta(setup, f, &target, r)?;
            (true, shown.flatten())
        }
        (Some(folder), _) => (from_folder(setup, Path::new(folder), &target, fetches, r)?, None),
        (None, _) => {
            let (is_fetched, his) = from_headset(setup, &target, fetches, r)?;
            (is_fetched, Some(his))
        }
    };
    r.step("mod", "Adding the mod")?;
    let mod_folder = target.join("ModData").join(PACKAGE);
    let file = settings_for(his.as_deref().unwrap_or_default(), &anew(his.as_deref(), setup, &job.in_the_field()), r);
    put(&mod_folder.join("Modloader").join(parts::LOADER.name), parts::LOADER.bytes(), r)?;
    put(&mod_folder.join("Modloader").join("mods").join(parts::MOD.name), parts::MOD.bytes(), r)?;
    put(&mod_folder.join(parts::SETTINGS.name), &file, r)?;
    put(&target.join("LICENSES.txt"), parts::LICENCES.bytes(), r)?;
    put(&target.join("README.txt"), readme(&setup.cable.adb.exe()?, his.is_some()).as_bytes(), r)?;
    r.end(format!("Mod {} added", parts::MOD_VERSION));

    let mut next = vec!["README.txt in the folder says how the files get onto a headset.".to_string()];
    if his.is_none() {
        next.push("Your settings on the headset aren't in these files. If the mod is on your headset already, README.txt says what to copy instead of ModData.".into());
    }
    next.push("The files are the game itself, so don't pass them on.".into());
    r.adds("");
    next.extend(fetches.filter(|_| is_fetched).and_then(|f| f.is_done()));
    Ok(Done { title: "The files are ready".into(), next, open: Some("result"), result: Some(target) })
}

/// The version that the mod needs comes from somebody who can fetch it. Whether the files have room is said before anybody has to do anything for that.
fn from_meta(setup: &Setup, fetches: &dyn Fetches, target: &Path, r: &Report) -> Result<(), Stop> {
    let here = setup.places.passing().join("on this drive");
    let is_one_drive = files::write(&here, b"").is_ok() && can_be_linked(&here, target);
    let _ = fs::remove_file(&here);
    let data = if is_one_drive { Vec::new() } else { still_to_come(target, std::iter::once((Path::new(DATA_FILE), setup.right.data.size))) };
    has_room(setup, target, &data, setup.right.apk.size)?;
    let come = fetches.get(r)?;
    r.adds(STAYS); // from here on, whatever stops it
    match folder::find(&come, target, &setup.maker).map_err(Stop::Final)? {
        Shown::Whole(game) => out_of(setup, &game, target, r),
        Shown::ButNotThat(says) => Err(Stop::last(says)),
    }
}

/// He has shown the right version after all, since the page has looked.
fn nothing_has_to_come(fetches: Option<&dyn Fetches>, r: &Report) -> Result<(), Stop> {
    for step in fetches.map_or(Vec::new(), |f| f.steps()) {
        r.step(step.0, step.1)?;
        r.end("Not needed: the right version is there");
    }
    Ok(())
}

/// This file as PowerShell takes it. His name stands in the folder of the program, and he may hand on the sheet: Windows knows that folder by another name.
fn for_powershell(file: &Path) -> String {
    let plain = |c: char| c.is_ascii_alphanumeric() || " \\-_.".contains(c);
    if let Some(rest) = dirs::data_local_dir().and_then(|d| Some(file.strip_prefix(d).ok()?.display().to_string())).filter(|rest| rest.chars().all(plain)) {
        return format!("\"$env:LOCALAPPDATA\\{rest}\"");
    }
    // In quotes in which PowerShell reads nothing but another such quote. It takes the slanted ones for the same.
    let text: String = file.display().to_string().chars().flat_map(|c| std::iter::repeat_n(c, if "'\u{2018}\u{2019}\u{201a}\u{201b}".contains(c) { 2 } else { 1 })).collect();
    format!("'{text}'")
}

pub fn readme(adb: &Path, with_settings: bool) -> String {
    let text = README.replace("{VERSION}", parts::MOD_VERSION).replace("{DEVELOPER_MODE}", DEVELOPER_MODE);
    let text = text.replace("{NO_SETTINGS}", if with_settings { "" } else { NO_SETTINGS }).replace("{ADB}", &format!("& {}", for_powershell(adb)));
    text.replace('\r', "").replace('\n', "\r\n")
}

fn put(file: &Path, bytes: &[u8], r: &Report) -> Result<(), Stop> {
    r.go_on()?;
    files::write(file, bytes).map_err(|e| r.no(e, file))
}

/// Does all of it go there? That is said before anything has begun. `data`: the files of the game's data that are not there yet. `apk`: how large one is.
fn has_room(setup: &Setup, target: &Path, data: &[u64], apk: u64) -> Result<(), Stop> {
    let disk = (setup.disk)(target);
    if let Some(too_large) = data.iter().find(|bytes| **bytes > disk.largest) {
        return Err(Stop::last(format!("The drive of {} can't hold a file of {}, because it is formatted with FAT32. Choose a folder on another drive.", target.display(), size_text(*too_large))));
    }
    let needed = data.iter().sum::<u64>() + 2 * apk + (300 << 20);
    match disk.free {
        Some(free) if free < needed => Err(format!("The files need {} of free space, and the drive of {} has {}. Make some room there or choose another folder.", size_text(needed), target.display(), size_text(free)).into()),
        _ => Ok(()),
    }
}

/// Those of them that are not there yet, as far as their size says it.
fn still_to_come<'a>(target: &Path, files: impl Iterator<Item = (&'a Path, u64)>) -> Vec<u64> {
    let there = |name: &Path| fs::metadata(target.join(PACKAGE).join(name)).map(|m| m.len()).ok();
    files.filter(|(name, size)| there(name) != Some(*size)).map(|(_, size)| size).collect()
}

/// Can one file have a name here and one there? Then nothing of it has to be copied. That is so on one drive, but not on every kind of it.
fn can_be_linked(file: &Path, target: &Path) -> bool {
    let Some(there) = files::nearest(target) else { return false };
    let probe = there.join(format!(".h3vr2-coop-link-{}", std::process::id()));
    let made = fs::hard_link(file, &probe).is_ok();
    let _ = fs::remove_file(&probe);
    made
}

fn put_apk(setup: &Setup, store: &[u8], target: &Path, r: &Report) -> Result<(), Stop> {
    r.step("game", "Making a modded copy of the game")?;
    put(&target.join("com.rustltd.h3vr2-coop.apk"), &modded_copy(setup, store, r)?, r)?;
    r.end("Modded copy made and checked: a loader, three permissions, nothing else");
    Ok(())
}

/// Files of an earlier time that do not belong to the game any more are not deleted, but named: they would be copied to the headset as well.
fn name_strangers(target: &Path, mine: &[PathBuf], r: &Report) {
    let folder = target.join(PACKAGE);
    for f in files::below(&folder).unwrap_or_default().iter().filter(|f| !mine.contains(f)) {
        r.careful(format!("This file isn't part of the game's data any more and may be left from an earlier time: {}", folder.join(f).display()));
    }
}

/// What has not come to its end is of no use to anybody.
fn or_remove<T>(part: &Path, result: Result<T, Stop>) -> Result<T, Stop> {
    result.inspect_err(|_| _ = fs::remove_file(part))
}

// -------------------------------------------------------------------- from a folder

/// Returns whether the right version had to be fetched.
fn from_folder(setup: &Setup, folder: &Path, target: &Path, fetches: Option<&dyn Fetches>, r: &Report) -> Result<bool, Stop> {
    r.step("find", "Looking for the game")?;
    match folder::find(folder, target, &setup.maker).map_err(Stop::Final)? {
        Shown::Whole(game) => {
            r.end(format!("The game is in {}", folder.display()));
            nothing_has_to_come(fetches, r)?;
            out_of(setup, &game, target, r)?;
            Ok(false)
        }
        Shown::ButNotThat(says) => {
            let Some(fetches) = fetches else { return Err(Stop::Final(says)) };
            r.line(says);
            r.end("The store's copy of the game is in this folder");
            *setup.shown.lock().unwrap() = Some(None);
            from_meta(setup, fetches, target, r)?;
            Ok(true)
        }
    }
}

/// Makes the files of these ones.
fn out_of(setup: &Setup, g: &Game, target: &Path, r: &Report) -> Result<(), Stop> {
    r.line(format!("APK: {}", g.apk.display()));
    r.line(format!("Data: {} ({} files)", g.data.display(), g.files.len()));
    let store = fs::read(&g.apk).map_err(|e| r.no(e, &g.apk))?;
    let size = |f: &PathBuf| fs::metadata(g.data.join(f)).map(|m| m.len()).map_err(|e| r.no(e, f));
    let sizes: Vec<u64> = g.files.iter().map(size).collect::<Result<_, _>>()?;
    let linked = g.files.first().is_some_and(|f| can_be_linked(&g.data.join(f), target));
    let to_come = if linked { Vec::new() } else { still_to_come(target, g.files.iter().map(PathBuf::as_path).zip(sizes.iter().copied())) };
    has_room(setup, target, &to_come, store.len() as u64)?;
    put_apk(setup, &store, target, r)?;

    r.step("data", "Copying the game's data")?;
    let total = sizes.iter().sum();
    let mut meter = r.meter(2 * total); // it is copied, and then read once more
    for (f, bytes) in g.files.iter().zip(sizes) {
        let (here, there) = (g.data.join(f), target.join(PACKAGE).join(f));
        let (part, before) = (files::unfinished(&there), meter.done());
        let folder = there.parent().unwrap();
        fs::create_dir_all(folder).map_err(|e| r.no(e, folder))?;
        let mut copied = None;
        if !there.exists() || !files::same_file(&here, &there).map_err(|e| r.no(e, &there))? {
            let _ = fs::remove_file(&part);
            // On the same drive a second name for the same file is enough: 2.4 GB less, and nobody writes into it.
            if fs::hard_link(&here, &part).is_err() {
                copied = Some(or_remove(&part, files::copy(&here, &part, &mut |n| meter.add(n)).map_err(|e| r.no(e, &there)))?);
            }
            or_remove(&part, files::put_in_place(&part, &there).map_err(|e| r.no(e, &there)))?;
        }
        meter.set(before + bytes).map_err(|_| Stop::Cancelled)?;
        let sha = files::sha256(&there, &mut |n| meter.add(n)).map_err(|e| r.no(e, &there))?;
        if copied.is_some_and(|c| c != sha) {
            return Err(format!("A copy is damaged: {}. Try again.", there.display()).into());
        }
        if f.ends_with(DATA_FILE) && sha != DATA_SHA256 && setup.maker == game::MAKER {
            r.careful(format!("{DATA_FILE} isn't the file that the store has for this build. If the game doesn't start, this may be why."));
        }
    }
    name_strangers(target, &g.files, r);
    r.end(format!("Game data copied, {} checked", size_text(total)));
    Ok(())
}

// -------------------------------------------------------------------- from the headset

/// Returns whether the right version had to be fetched, and his coop.cfg.
fn from_headset(setup: &Setup, target: &Path, fetches: Option<&dyn Fetches>, r: &Report) -> Result<(bool, Vec<u8>), Stop> {
    r.step("find", "Looking for the game")?;
    let h = Headset::connect(&setup.cable, r)?;
    let there = look(&h, setup)?;
    // The game can be gone just now, or have only a part of its data. What helps then is not what these files would need.
    if there.cut_off().is_some_and(|j| !j.only_the_save_is_left()) {
        return Err(Stop::last("Something was cut off on this headset. Press Continue first, and create the files after that."));
    }
    if there.kind() == Some(Kind::Foreign) {
        return Err(Stop::last(game_is_foreign(&there)));
    }
    let game = there.game.ok_or(Stop::last(game_is_missing()))?;
    let sizes = if game.edition.build == Some(BUILD) { exchange::sizes_in(&h, DATA)? } else { Vec::new() };
    if sizes.is_empty() {
        // Of a modded one the store's copy has been shown when it was made, as for an installation.
        let is = game.edition.name().unwrap_or("another version".into());
        let Some(fetches) = fetches else { return Err(if game.edition.build == Some(BUILD) { exchange::NO_DATA.into() } else { Stop::last(format!("The game on your headset is {is}. The mod is made for version {VERSION}.")) }) };
        let his = his_settings(&h, r)?;
        r.end(format!("The game is on this {}, {is}", h.model));
        *setup.shown.lock().unwrap() = Some(Some(his.clone()));
        from_meta(setup, fetches, target, r)?;
        return Ok((true, his));
    }
    let total = exchange::total(&sizes);
    let apk = apk_from(&h, setup, &game)?;
    has_room(setup, target, &still_to_come(target, sizes.iter().map(|(name, size)| (Path::new(name), *size))), apk.len() as u64)?;
    r.end(format!("The game is on this {}", h.model));
    nothing_has_to_come(fetches, r)?;
    if game.kind == Kind::Store {
        put_apk(setup, &apk, target, r)?;
    } else {
        // Over a modded game goes only a copy with the same signature: this one.
        r.step("game", "Copying the modded game")?;
        put(&target.join("com.rustltd.h3vr2-coop.apk"), &apk, r)?;
        r.end("The game on the headset is modded already, so its own copy was taken");
    }

    r.step("data", "Copying the game's data to this PC")?;
    r.part(0.0, size_text(total));
    let data = exchange::hashed(&h, DATA, sizes)?;
    let mut meter = r.meter(total);
    for f in &data {
        let (there, before) = (target.join(PACKAGE).join(f.name.split('/').collect::<PathBuf>()), meter.done());
        let is_it = |file: &Path| fs::metadata(file).is_ok_and(|m| m.len() == f.size) && files::sha256(file, &mut |_| r.go_on().map_err(|_| std::io::Error::other("stopped"))).is_ok_and(|sha| sha == f.sha256);
        if !is_it(&there) {
            let (part, folder) = (files::unfinished(&there), there.parent().unwrap());
            fs::create_dir_all(folder).map_err(|e| r.no(e, folder))?;
            // Half of it can lie there from an earlier time. That is not what has come now.
            let _ = fs::remove_file(&part);
            or_remove(&part, h.pull(&format!("{DATA}/{}", f.name), &part, &mut |n| _ = meter.set(before + n)))?;
            let whole = is_it(&part);
            r.go_on().inspect_err(|_| _ = fs::remove_file(&part))?;
            if !whole {
                let _ = fs::remove_file(&part);
                return Err("The game's data arrived damaged on this PC. Try again, with another cable if it stays like that.".into());
            }
            or_remove(&part, files::put_in_place(&part, &there).map_err(|e| r.no(e, &there)))?;
        }
        meter.set(before + f.size).map_err(|_| Stop::Cancelled)?;
    }
    name_strangers(target, &data.iter().map(|f| f.name.split('/').collect()).collect::<Vec<_>>(), r);
    r.end(format!("Game data copied, {} checked", size_text(total)));
    // Read last: what he changes in the game from now on is not in the files.
    Ok((false, his_settings(&h, r)?))
}

fn his_settings(h: &Headset, r: &Report) -> Result<Vec<u8>, Stop> {
    let his = h.fetch(SETTINGS)?.unwrap_or_default();
    if h.game_runs()? && !his.is_empty() {
        r.careful("The game is open on the headset. What you change in it from now on isn't in these files. Quit it and create them once more.");
    }
    Ok(his)
}
