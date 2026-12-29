//! Takes one copy of the game away and puts the other one in its place. Android installs a copy that somebody else has signed in no other way, and with the
//! old one it deletes the data and the save.
//!
//! Everything that is needed afterwards lies on the headset before, compared. Each step looks first whether it has been done already. So a second run goes on
//! where the first one was cut off, from any PC.

use crate::files::size_text;
use crate::game::PACKAGE;
use crate::headset::{DAMAGED, Headset, quoted};
use crate::job::{AS_THEY_WERE, halfway};
use crate::journal::{DataFile, Journal, What};
use crate::look::another_has_it;
use crate::paths::{DATA, DATA_COPY, JOURNAL, READY, SAVE_BEING_LAID, SAVE_ON_ITS_WAY, WORK};
use crate::report::{Report, Stop};

/// Everything that an exchange has laid onto the headset, in the order in which it goes: what is left without the journal, or without `ready`, nobody takes
/// for anything.
pub const ALL: [&str; 5] = [READY, JOURNAL, WORK, SAVE_ON_ITS_WAY, SAVE_BEING_LAID];

/// Everything is in its place. If the cable comes out in the middle of this, the next look at the headset does the rest.
pub fn is_done(h: &Headset) -> Result<(), Stop> {
    h.remove(&[READY, JOURNAL])?;
    let _ = clear(h);
    Ok(())
}

/// Only for whoever has come to the end of it, or knows that nothing there counts any more. `look::tidy` finds that out by itself.
pub fn clear(h: &Headset) -> Result<(), Stop> {
    h.remove(&ALL)
}

/// The files in this folder of data and their sizes. None of them when there is nothing in it.
pub fn sizes_in(h: &Headset, folder: &str) -> Result<Vec<(String, u64)>, Stop> {
    let names = h.files_below(folder)?;
    let sizes = h.sizes(&names.iter().map(|n| format!("{folder}/{n}")).collect::<Vec<_>>())?;
    let files: Vec<(String, u64)> = names.into_iter().map(|n| (n.clone(), sizes.get(&format!("{folder}/{n}")).copied().unwrap_or_default())).collect();
    Ok(if total(&files) > 0 { files } else { Vec::new() })
}

pub const NO_DATA: &str = "The game's data isn't on the headset. Open the game once in the headset, wait for its menu, quit it and try again.";

/// The files of the game's data. An error when there are none.
pub fn data_sizes(h: &Headset) -> Result<Vec<(String, u64)>, Stop> {
    let files = sizes_in(h, DATA)?;
    if files.is_empty() { Err(NO_DATA.into()) } else { Ok(files) }
}

/// Has the copy something that the game does not have, or only in part? So it is when the data were on their way back into the game.
pub fn copy_is_needed(h: &Headset) -> Result<bool, Stop> {
    let game = sizes_in(h, DATA)?;
    Ok(sizes_in(h, DATA_COPY)?.iter().any(|(name, size)| game.iter().find(|(n, _)| n == name).is_none_or(|(_, there)| there < size)))
}

/// The same files with the SHA-256 of each.
pub fn hashed(h: &Headset, folder: &str, files: Vec<(String, u64)>) -> Result<Vec<DataFile>, Stop> {
    let hashes = h.hashes(&files.iter().map(|(n, _)| format!("{folder}/{n}")).collect::<Vec<_>>())?;
    let all: Option<Vec<DataFile>> = files.into_iter().map(|(name, size)| Some(DataFile { sha256: hashes.get(&format!("{folder}/{name}"))?.clone(), name, size })).collect();
    all.ok_or_else(|| "The game's data can't be read on the headset. Restart the headset and try again.".into())
}

pub fn total(files: &[(String, u64)]) -> u64 {
    files.iter().map(|(_, size)| size).sum()
}

/// How much an exchange needs on the headset, when APK and data come from this PC. They lie there twice in the end, in the game and beside it, until everything has
/// been compared. A game that goes gives back what its own data have taken; `its_data`: so much, and 0 without a game.
pub fn needed_from_a_pc(apk: u64, data: u64, its_data: u64) -> u64 {
    data + 2 * apk + data.saturating_sub(its_data)
}

/// Is there room for this many bytes, and some more?
pub fn has_room(h: &Headset, needed: u64) -> Result<(), Stop> {
    let (needed, free) = (needed + (1 << 30), h.free_space()?);
    if free >= needed {
        return Ok(());
    }
    Err(format!("The headset needs {} of free space for this and has {}. Delete something there and try again.", size_text(needed), size_text(free)).into())
}

/// Copies the data from one folder of the headset to another and compares each file there. What is there already, whole, is not copied again.
pub fn copy_data(h: &Headset, from: &str, to: &str, files: &[DataFile], r: &Report) -> Result<(), Stop> {
    if files.is_empty() {
        return Ok(());
    }
    let mut meter = r.meter(files.iter().map(|f| f.size).sum());
    let missing = not_whole(h, to, files)?;
    for f in files {
        let before = meter.done();
        if missing.contains(f) {
            h.copy(&format!("{from}/{}", f.name), &format!("{to}/{}", f.name), &mut meter)?;
        }
        meter.set(before + f.size).map_err(|_| Stop::Cancelled)?;
    }
    if let Some(bad) = not_whole(h, to, &missing)?.first() {
        r.line(format!("not the same after copying: {}", bad.name));
        return Err(DAMAGED.into());
    }
    // A copy has the rights of what it was made of, and then the game may not read what the shell has made. This is done for every file, also for one that
    // an earlier run has copied: the cable can have come out before it got here. And nothing may be only in the memory of the headset any more, because
    // what the data were copied from goes next.
    let all = files.iter().map(|f| quoted(&format!("{to}/{}", f.name))).collect::<Vec<_>>().join(" ");
    // The folders in the same way as those of a save (`save::put_into_the_game`): one day the store lays an update of its data in there.
    let mut folders = vec![to.to_string()];
    for name in files.iter().map(|f| &f.name) {
        folders.extend(name.match_indices('/').map(|(at, _)| format!("{to}/{}", &name[..at])));
    }
    folders.sort();
    folders.dedup();
    let folders = folders.iter().map(|f| quoted(f)).collect::<Vec<_>>().join(" ");
    h.shell(&format!("chmod 2777 {folders}; chmod 666 {all}; sync"))?;
    Ok(())
}

/// Those that are not there as they should be.
fn not_whole(h: &Headset, folder: &str, files: &[DataFile]) -> Result<Vec<DataFile>, Stop> {
    let path = |f: &DataFile| format!("{folder}/{}", f.name);
    let sizes = h.sizes(&files.iter().map(path).collect::<Vec<_>>())?;
    let right: Vec<String> = files.iter().filter(|f| sizes.get(&path(f)) == Some(&f.size)).map(path).collect();
    let hashes = h.hashes(&right)?;
    Ok(files.iter().filter(|f| hashes.get(&path(f)) != Some(&f.sha256)).cloned().collect())
}

/// Would the headset take this APK? Over the copy that is there Android never installs it, because somebody else has signed that; but it says so only after
/// it has read the APK and found its signature valid. Any other reason would come after the uninstall too, and then he would sit there without the game.
/// False: it has been installed after all, so the copy that is there has the same signature, and nothing has to go. `there`: how that one is called.
/// `is_older`: this APK has a lower build than that copy. Then Android can say no because of that, and it may not have looked at the signature by then. That proves
/// less; but it has read the APK, and copies made in the same way run.
pub fn try_apk(h: &Headset, apk: &str, there: &str, is_older: bool, r: &Report) -> Result<bool, Stop> {
    r.line(format!("Asking whether the headset would take this copy. It has to say no while {there} is still there."));
    match h.install(apk)? {
        Err(words) if words.contains("UPDATE_INCOMPATIBLE") || words.contains("signatures do not match") => Ok(true),
        Err(words) if is_older && words.contains("VERSION_DOWNGRADE") => Ok(true),
        Err(words) if words.contains("INSUFFICIENT_STORAGE") => Err("The headset is too full to install the game. Delete something there and try again.".into()),
        Err(_) => Err("The headset doesn't accept this copy of the game. What it says is under Details.".into()),
        Ok(()) => Ok(false),
    }
}

/// What lay ready for an exchange that was cut off can't be used any more. The page asks him then where that version comes from.
pub const GONE: &str = "The copy of the game that was ready on the headset is gone. Press Back, then press the button once more, and it is made anew.";

/// Does everything lie ready for this exchange, as it was compared then? What does not is of no use to anybody, and goes: as long as it lies there it would be
/// taken for something. But it can be all that there is of the game. So it goes only when the headset has said twice that it is something else, and never because
/// it can't be read.
pub fn lies_whole(h: &Headset, j: &Journal, r: &Report) -> Result<bool, Stop> {
    let mut bad: Vec<(String, &String)> = j.data.iter().map(|f| (format!("{DATA_COPY}/{}", f.name), &f.sha256)).chain(j.apk.iter().map(|(apk, sha)| (apk.clone(), sha))).collect();
    let paths = |of: &[(String, &String)]| of.iter().map(|(path, _)| path.clone()).collect::<Vec<_>>();
    let mut hashes = Default::default();
    for _ in 0..2 {
        hashes = h.hashes(&paths(&bad))?;
        bad.retain(|(path, sha)| hashes.get(path) != Some(sha));
        if bad.is_empty() {
            return Ok(true);
        }
    }
    let there = h.sizes(&paths(&bad))?;
    if bad.iter().any(|(path, _)| there.contains_key(path) && !hashes.contains_key(path)) {
        return Err("What lies ready on the headset can't be read. Restart the headset and try again.".into());
    }
    r.careful(format!("Not as it was when it was laid there: {}", paths(&bad).join(", ")));
    h.remove(&paths(&bad).iter().map(String::as_str).collect::<Vec<_>>())?;
    Ok(false)
}

/// From the uninstall until the data are back.
pub fn exchange(h: &Headset, j: &Journal, r: &Report) -> Result<(), Stop> {
    let mut place = h.apk_of(PACKAGE)?;
    r.go_on()?;
    r.stands(halfway(j));
    if place.as_ref() == Some(&j.was) {
        // When it says no, nothing has gone. When it says nothing, nobody knows.
        h.uninstall_game().inspect_err(|e| if matches!(e, Stop::Say(_)) { r.stands(AS_THEY_WERE) })?;
        r.good("The copy that was there is uninstalled");
        place = None;
    }
    let ours = match (&j.apk, place) {
        (Some((apk, sha)), None) => {
            if h.hash(apk)?.as_ref() != Some(sha) {
                if j.what == What::Restore {
                    return Err("The original game that was ready on the headset is gone. Install the game from your library in the headset, open it once, quit it, and press Continue.".into());
                }
                if !lies_whole(h, &Journal { data: Vec::new(), ..j.clone() }, r)? {
                    return Err(Stop::last(GONE));
                }
            }
            if h.install(apk)?.is_err() {
                // The uninstall has taken it from every account. Another one can have got it from the store again since: then to restart the headset doesn't help.
                let others = h.other_accounts(false)?;
                if others.have_it > 0 {
                    return Err(another_has_it(others).into());
                }
                // Without a game there was nothing over which it could have been tried.
                if j.was.is_empty() {
                    return Err("The headset doesn't accept this copy of the game. What it says is under Details.".into());
                }
                return Err("The headset now refuses the copy of the game that it had accepted. Restart it and press Continue. If it stays like that, press Back and choose \"Restore original game\".".into());
            }
            r.good("The new copy is installed");
            true
        }
        (Some((_, sha)), Some(place)) => h.hash(&place)?.as_ref() == Some(sha),
        (None, None) if j.what == What::Install => return Err(Stop::last(GONE)),
        (None, None) => return Ok(()),
        (None, Some(_)) => false,
    };
    if j.what == What::Install {
        h.allow_storage()?;
    }
    // Whoever has got another copy in the meantime has got its data with it. Unless there are none.
    if !ours && !sizes_in(h, DATA)?.is_empty() {
        return Ok(());
    }
    let come = copy_data(h, DATA_COPY, DATA, &j.data, r);
    if let Err(Stop::Say(_)) = come
        && j.what == What::Install
    {
        // Is it the way there, or was the copy damaged itself? Then to try it again would not help, and neither is of use to anybody.
        let missing = not_whole(h, DATA, &j.data)?;
        if !lies_whole(h, &Journal { apk: None, data: missing.clone(), ..j.clone() }, r)? {
            h.remove(&missing.iter().map(|f| format!("{DATA}/{}", f.name)).collect::<Vec<_>>().iter().map(String::as_str).collect::<Vec<_>>())?;
            return Err(Stop::last(GONE));
        }
    }
    come
}
