//! The mod on the headset: its loader, itself, and its settings.

use crate::files;
use crate::headset::{Headset, quoted};
use crate::names::clean_name;
use crate::parts;
use crate::paths::{LIBRARY, LOADER, LOGS, MOD, MODS, OFF, SETTINGS};
use crate::places::Places;
use crate::report::{Meter, Report, Stop};
use crate::settings;
use crate::setup::Setup;
use crate::shapes::{self, Anew, Called, InTheField, Judged, Known};
use std::fs;

/// Everything by which it is decided what he is called, and whose shapes that has. `there`: what the game has now.
fn known(there: Called, setup: &Setup) -> Known {
    Known { there, typed_before: typed_before(&setup.places), chosen_before: chosen_before(&setup.places), languages: shapes::of_languages(&(setup.languages)()) }
}

/// The headset as the page has seen it last.
fn seen(setup: &Setup) -> Called {
    setup.seen.lock().unwrap().as_ref().map(|s| Called { name: s.name.clone(), shapes: s.shapes }).unwrap_or_default()
}

/// What is said anew in the coop.cfg for him, whose own is `his`. None: nobody has read his. Then it is what the field shows, by the headset as the page has seen it last.
pub fn anew(his: Option<&[u8]>, setup: &Setup, field: &InTheField) -> Anew {
    match his {
        Some(his) => known(settings::called_in(his), setup).anew(field),
        None => known(seen(setup), setup).as_shown(field),
    }
}

/// What the page is told about the name in the field: by the headset as it has seen it last, so it comes at once.
pub fn judged(setup: &Setup, field: &InTheField) -> Judged {
    known(seen(setup), setup).judged(field)
}

/// The name that he has typed the last time. One that was read from a headset never comes here.
pub fn typed_before(places: &Places) -> String {
    clean_name(&fs::read_to_string(places.name()).unwrap_or_default())
}

/// The shapes that somebody has chosen by hand here the last time, and the name for which he has done it.
fn chosen_before(places: &Places) -> Called {
    settings::called_in(&fs::read(places.chosen_shapes()).unwrap_or_default())
}

/// For the next time. Whoever empties the field takes it back. What he has chosen by hand stays with the name for which he has done it, until he types another one.
pub fn remember(places: &Places, field: &InTheField) {
    let name = clean_name(field.name);
    if field.typed {
        let _ = files::write(&places.name(), name.as_bytes());
    }
    if let Some(chosen) = field.chosen {
        let _ = files::write(&places.chosen_shapes(), &settings::joined("", b"", Some(&name), Some(chosen)));
    } else if field.typed && chosen_before(places).name != name {
        let _ = fs::remove_file(places.chosen_shapes());
    }
}

/// The coop.cfg for him, out of ours and his, and what there is to say about it.
pub fn settings_for(his: &[u8], anew: &Anew, r: &Report) -> Vec<u8> {
    let ours = parts::SETTINGS.text();
    let (mut kept, left) = settings::kept(ours, his);
    kept.retain(|key| !["name", "name_shapes"].contains(&&key[..]));
    if !kept.is_empty() {
        r.good(format!("What you have set in the game stays: {}", kept.join(", ")));
    }
    if left > 0 {
        r.careful(format!("Your coop.cfg is too large: the mod reads up to 64 KB. Its {left} longest lines were left out."));
    }
    let file = settings::joined(ours, his, anew.name.as_deref(), anew.shapes);
    match &settings::name_in(&file)[..] {
        "" => r.line("You have no name. In the game you are \"Player\" and a number."),
        name => r.good_with_his_name(name),
    }
    file
}

/// How much there is to send. His settings are a few lines.
pub fn size() -> u64 {
    (parts::LOADER.bytes().len() + parts::MOD.bytes().len()) as u64
}

/// Puts everything there that is not there already. Each file changes from one moment to the next: a cable that comes out now leaves the old one or the
/// new one, and never half of it.
pub fn put(h: &Headset, setup: &Setup, field: &InTheField, meter: &mut Meter, r: &Report) -> Result<(), Stop> {
    let his = h.fetch(SETTINGS)?.unwrap_or_default();
    let file = settings_for(&his, &anew(Some(&his), setup, field), r);
    h.put(&[(parts::LOADER.bytes(), LOADER), (parts::MOD.bytes(), LIBRARY), (&file, SETTINGS)], meter)?;
    // Whoever installs the mod wants to play with it: it is switched on.
    let there = h.shell(&format!("rm -rf {}; ls {}", quoted(OFF), quoted(MODS)))?.out;
    let others: Vec<String> = there.lines().filter(|l| l.ends_with(".so") && !LIBRARY.ends_with(&format!("/{l}"))).map(String::from).collect();
    if !others.is_empty() {
        r.careful(format!("Other mods are there too, and are loaded as well: {}", others.join(", ")));
    }
    r.good(format!("Mod {} and its loader are on the headset", parts::MOD_VERSION));
    Ok(())
}

/// Everything of this mod but the copies of his saves, and his coop.cfg: his name, what he has set, and with whom he has played are his, and the next installation takes them
/// over. The original game doesn't look into that folder. (On a real headset they had gone on the way back, and nobody could bring them back.) Mods of others stay, and with
/// them the loader, which they need as well.
pub fn remove(h: &Headset, r: &Report) -> Result<(), Stop> {
    let folder = format!("{MOD}/Modloader");
    let others: Vec<String> = h.files_below(&folder)?.into_iter().filter(|f| ![LIBRARY, LOADER].contains(&&format!("{folder}/{f}")[..])).collect();
    if !others.is_empty() {
        r.careful(format!("Other mods stay on the headset, and the loader with them: {}", others.join(", ")));
    }
    h.remove(&[if others.is_empty() { &folder } else { LIBRARY }, LOGS, OFF])
}

pub fn switch(h: &Headset, off: bool, r: &Report) -> Result<(), Stop> {
    if off { h.put(&[(b"", OFF)], &mut r.no_meter()) } else { h.remove(&[OFF]) }
}
