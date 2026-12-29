//! Back to the original game, with the save. If this PC has kept the store's own APK of this build, nothing has to be downloaded. If not, he gets the game
//! from his library.
//!
//! In the original game there is no mod that could put the save back. What the shell writes into the folder of a freshly installed game the game may not
//! touch, so the game has to make that folder itself first: he opens it once and quits it. (Tried on a real headset on 26 December 2026.) The copy on the PC
//! stays in any case.

use crate::copies;
use crate::exchange::{self, clear, copy_data, exchange, has_room, try_apk};
use crate::files::{sha256_of, size_text};
use crate::game::{self, BUILD, Edition, Kind, VERSION};
use crate::headset::{DAMAGED, Headset};
use crate::install::{COPY, EXCHANGE, SAVE, SEND, copy_save, is_as_it_was};
use crate::job::{AS_THEY_WERE, Done, close_the_game, halfway};
use crate::journal::{Journal, Kept, What};
use crate::look::{There, game_is_foreign, game_is_missing, look, look_and_note, tidy};
use crate::mod_files;
use crate::paths::{DATA, DATA_COPY, FILES, MODDED_APK, READY, SAVE_NEWER, SAVE_ON_ITS_WAY, STORE_APK, WAITING_SAVE};
use crate::question::{self, About, Losses, Unread};
use crate::report::{Question, Report, Step, Stop, Text};
use crate::save::{self, Earlier, Handed, Judged, Lies};
use crate::setup::Setup;
use std::collections::BTreeMap;
use std::fs;
use std::path::Path;

const SAVE_BACK: Step = Step("save-back", "Put your save back", 60.0);

pub fn run(setup: &Setup, h: &Headset, r: &Report) -> Result<Done, Stop> {
    let there = look_and_note(h, setup, r)?;
    match (there.cut_off(), there.kind()) {
        (_, Some(Kind::Foreign)) => Err(Stop::last(game_is_foreign(&there))),
        (_, Some(Kind::Modded)) => whole(setup, h, &there, r),
        (Some(j), _) if j.what == What::Restore => go_on(setup, h, j, r),
        (Some(j), Some(_)) => has_got_it_himself(setup, h, &there, Some(j), r),
        (Some(j), None) => turn_back(setup, h, &there, j, r),
        // He has got the newest one himself, and his save from before still waits for that.
        (None, Some(_)) if there.save_for(there.build()).is_some() => has_got_it_himself(setup, h, &there, None, r),
        (None, Some(_)) => {
            mod_files::remove(h, r)?;
            tidy(h, &there)?;
            Ok(Done { title: "The original game is there already".into(), next: vec!["What was left of the mod is gone from the headset.".into()], ..Done::default() })
        }
        (None, None) => Err(Stop::last(game_is_missing())),
    }
}

/// "Put your save back": the last step alone.
pub fn only_the_save(setup: &Setup, h: &Headset, r: &Report) -> Result<Done, Stop> {
    let there = look_and_note(h, setup, r)?;
    match (there.cut_off().filter(Journal::only_the_save_is_left), there.kind()) {
        (_, Some(Kind::Foreign)) => Err(Stop::last(game_is_foreign(&there))),
        (None, _) => Err(Stop::last("No save is waiting to be put back.")),
        (Some(_), Some(Kind::Modded)) => Err(Stop::last(MODDED_AGAIN)),
        (Some(j), _) => go_on(setup, h, j, r),
    }
}

const MODDED_AGAIN: &str = "The game on the headset is a modded one again, so your save wasn't put into it. Choose \"Restore original game\", or press Continue to keep the mod: your save goes along.";

/// The store's own APK of this build, if this PC has kept it.
fn kept_apk(setup: &Setup, build: Option<u32>) -> Option<Vec<u8>> {
    let apk = fs::read(setup.places.store_apk(build?)).ok()?;
    game::what_is(&apk, &setup.maker).is_some_and(|c| c.kind == Kind::Store && c.edition.build == build).then_some(apk)
}

/// The save of a later version is still there, so that version has to come: this older one could not open it.
fn waits_for_a_later_one(there: &There, build: Option<u32>) -> bool {
    there.save_for(None).is_some_and(|n| build.is_some_and(|b| n.of.build.is_none_or(|of| of > b)))
}

/// The modded game is there. An exchange can have been cut off as well: then its data can lie only in the copy, and there can be a save that has not come
/// back yet.
fn whole(setup: &Setup, h: &Headset, there: &There, r: &Report) -> Result<Done, Stop> {
    let game = there.game.as_ref().ok_or(Stop::Gone)?;
    let before = there.cut_off();
    let known = before.as_ref().filter(|j| j.build.is_none_or(|b| Some(b) == there.build()) && !j.data.is_empty()).map(|j| j.data.clone());
    let data = match &known {
        Some(files) => files.iter().map(|f| (f.name.clone(), f.size)).collect(),
        None => exchange::sizes_in(h, DATA)?,
    };
    // Without its data the original game would be of no use. The store brings them.
    let store = kept_apk(setup, there.build()).filter(|_| !data.is_empty() && !waits_for_a_later_one(there, there.build()));
    let with_apk: &[Step] = if store.is_some() { &[SEND, COPY] } else { &[] };
    r.plan(&[&[SAVE], with_apk, &[EXCHANGE, SAVE_BACK]].concat());
    match &before {
        Some(j) if there.is_unfinished() => r.stands(halfway(j)),
        _ => r.stands(AS_THEY_WERE),
    }
    match &before {
        None => tidy(h, there)?,
        // The save of before, and the journal that speaks of it, stay until there is a new one. And so do the data that only lie there.
        Some(_) if known.is_none() => h.remove(&[DATA_COPY, MODDED_APK, STORE_APK])?,
        Some(_) => {}
    }
    if let Some(apk) = &store {
        has_room(h, if known.is_some() { 0 } else { exchange::total(&data) } + 2 * apk.len() as u64)?;
    }
    close_the_game(h, r)?;
    let now = copy_save(setup, h, &game.edition, r)?;
    let comes = if store.is_some() { there.build() } else { None };
    let earlier = save::earlier(h, &setup.places, there, before.as_ref().and_then(|j| j.save.as_ref()), comes, r)?;
    let lies = earlier.as_ref().map(|e| e.lies);
    let what_happens = match &store {
        Some(_) => "The modded copy and the mod are removed, and the original game comes back. Nothing has to be downloaded.",
        None => "The modded copy and the mod are removed. Then you install the game from your library in the headset.",
    };
    let his_settings = if there.settings.is_empty() { "" } else { " Your name and your settings stay on the headset, for the next time." };
    // Of several that later versions have written only one lies aside. He hears of the other one, and how large it is.
    let another = earlier.as_ref().filter(|e| e.lies == Lies::Aside).and_then(|e| save::another_later_one(&setup.places.saves(), &e.save));
    let another = another.map(|s| format!("This PC also has a save from {}, from {}: {}. You can put that one back afterwards.", save::when(&s.id), s.of.name().unwrap_or_default(), save::so_many(s.files.len())));
    let about = About {
        title: "Go back to the original game?",
        yes: "Restore it", // not "Go back": beside "Cancel" that sounds like the same
        text: vec![format!("{what_happens}{his_settings}")],
        save_comes_back: "It comes back after you have opened the original game once and quit it again.",
        takes_the_game_away: true,
        also: another.into_iter().collect(),
        others: h.other_accounts(true)?.have_played,
        ..About::default()
    };
    let choice = question::ask(about, now.clone(), earlier.map(|e| e.save), &setup.places, r)?;

    // One that lies aside stays there until it is in the game. What is laid ready of it is a second one, and of no use as long as the modded game is there: that can't
    // open it, so whoever stops here, or goes on with the mod after all, must not find it.
    let is_the_only_one = choice.is_the_earlier_one && lies != Some(Lies::Aside);
    let mut j = Journal { what: What::Restore, was: game.place.clone(), build: there.build(), apk: None, save: choice.save.as_ref().map(|s| s.kept()), save_is_an_earlier_one: is_the_only_one, data: Vec::new(), was_unfinished: there.is_unfinished(), gives_way: None, the_other_is_settled: lies == Some(Lies::Aside) && !choice.is_the_earlier_one };
    if let Some(s) = choice.save.filter(|_| !(lies == Some(Lies::Ready) && is_the_only_one)) {
        save::lay_ready(h, &s, if is_the_only_one { "" } else { &game.place }, r)?;
    }
    if let Some(apk) = &store {
        r.step("send", "Sending the original game to the headset")?;
        h.put(&[(apk, STORE_APK)], &mut r.meter(apk.len() as u64))?;
        if !try_apk(h, STORE_APK, "the modded copy", false, r)? {
            return Err("The headset has taken the original game over the modded one, which should not be possible. Look whether the game starts.".into());
        }
        j.apk = Some((STORE_APK.into(), sha256_of(apk)));
        r.end("The headset has the original game, and accepts it");
        r.step("data", "Copying the game's data on the headset")?;
        r.part(0.0, size_text(exchange::total(&data)));
        j.data = known.map_or_else(|| exchange::hashed(h, DATA, data), Ok)?;
        copy_data(h, DATA, DATA_COPY, &j.data, r)?;
        r.end(format!("Game data copied, {} checked", size_text(j.data_size())));
    }
    is_as_it_was(h, &game.place, now.as_ref())?;
    j.write(h, r)?;
    save::was_in_the_game_that_goes(now.as_ref());
    finish(setup, h, j, false, r)
}

/// An installation was cut off while the game was gone, and he does not want it any more. What lies ready on the headset for it serves the way back as well.
fn turn_back(setup: &Setup, h: &Headset, there: &There, mut j: Journal, r: &Report) -> Result<Done, Stop> {
    r.stands(halfway(&j));
    let store = kept_apk(setup, j.build).filter(|_| !waits_for_a_later_one(there, j.build));
    if let Some(apk) = &store {
        h.put(&[(apk, STORE_APK)], &mut r.no_meter())?;
    }
    // The one that the older version could not open is in no journal.
    if j.save.is_none()
        && let Some(Earlier { save, .. }) = save::earlier(h, &setup.places, there, None, if store.is_some() { j.build } else { None }, r)?
    {
        save::lay_ready(h, &save, "", r)?;
        (j.save, j.save_is_an_earlier_one) = (Some(save.kept()), true);
    }
    let j = Journal { what: What::Restore, apk: store.as_ref().map(|apk| (STORE_APK.into(), sha256_of(apk))), data: if store.is_some() { j.data } else { Vec::new() }, ..j };
    j.write(h, r)?;
    go_on(setup, h, j, r)
}

/// An installation was cut off, or the modded game has gone in some other way, and he has got the original game from his library since. Only the save can still be
/// missing.
fn has_got_it_himself(setup: &Setup, h: &Headset, there: &There, j: Option<Journal>, r: &Report) -> Result<Done, Stop> {
    r.plan(&[SAVE, SAVE_BACK]);
    r.stands(AS_THEY_WERE);
    close_the_game(h, r)?;
    let game = there.game.as_ref().ok_or(Stop::Gone)?;
    let now = copy_save(setup, h, &game.edition, r)?;
    let earlier = save::earlier(h, &setup.places, there, j.as_ref().and_then(|j| j.save.as_ref()), there.build(), r)?;
    let lies = earlier.as_ref().map(|e| e.lies);
    let about = About { title: "Stay with the original game?", yes: "Stay with it", text: vec!["What was laid ready for the mod is removed from the headset.".into()], ..About::default() };
    let choice = question::ask(about, now, earlier.map(|e| e.save), &setup.places, r)?;
    // Before the journal changes or goes: without it nobody would look for the mod any more.
    mod_files::remove(h, r)?;
    if let Some(s) = choice.save.filter(|_| choice.is_the_earlier_one) {
        if lies != Some(Lies::Ready) {
            save::lay_ready(h, &s, "", r)?;
        }
        let left = Journal::only_the_save(s.kept());
        left.write(h, r)?;
        h.remove(&[DATA_COPY, MODDED_APK])?;
        return finish(setup, h, left, true, r);
    }
    r.step("save-back", "Leaving your save as it is")?;
    clear(h)?;
    // He has taken the one in the game. The other one, which lay there for this version, is not offered to him again.
    if lies == Some(Lies::Aside) {
        save::put_aside(h, SAVE_NEWER)?;
    }
    r.end("Your save is the one in the game");
    Ok(Done { title: "The original game is there".into(), ..Done::default() })
}

/// What was cut off goes on.
pub fn go_on(setup: &Setup, h: &Headset, j: Journal, r: &Report) -> Result<Done, Stop> {
    let steps: &[Step] = if j.only_the_save_is_left() { &[SAVE_BACK] } else { &[EXCHANGE, SAVE_BACK] };
    r.plan(steps);
    finish(setup, h, j, false, r)
}

const ONLY_THE_SAVE_IS_LEFT: &str = "Your save is safe, but it still has to be put into the original game. You can do that any time later.";

/// `he_has_chosen`: this save, and no other one.
fn finish(setup: &Setup, h: &Headset, mut j: Journal, he_has_chosen: bool, r: &Report) -> Result<Done, Stop> {
    let only_the_save = j.only_the_save_is_left();
    if !only_the_save {
        close_the_game(h, r)?;
        r.step("exchange", "Exchanging the game")?;
        exchange(h, &j, r)?;
        mod_files::remove(h, r)?;
        save::put_aside(h, WAITING_SAVE)?;
        if j.the_other_is_settled {
            save::put_aside(h, SAVE_NEWER)?;
        }
        if let Some(kept) = &j.save {
            j = Journal::only_the_save(kept.clone());
            r.stands(ONLY_THE_SAVE_IS_LEFT);
            j.write(h, r)?;
            h.remove(&[DATA_COPY, STORE_APK, MODDED_APK])?;
        }
        r.end("The modded game and the mod are gone");
    }
    let is_back = match &j.save {
        Some(kept) => {
            r.stands(ONLY_THE_SAVE_IS_LEFT);
            put_the_save_back(setup, h, kept, j.gives_way.as_ref(), he_has_chosen, r)?
        }
        None => {
            r.step("save-back", "Putting your save back")?;
            r.end("There was no save to put back");
            false
        }
    };
    let saves = setup.places.saves();
    let done = if is_back {
        Done {
            // The game can have been there all the time: then nothing but the save has come back now.
            title: if only_the_save { "Your save is back in the game" } else { "The original game is back, with your save" }.into(),
            next: vec![
                "Open the game and look at your save slots before you play.".into(),
                format!("If your save isn't there, don't save anything. Quit the game, come back here and press \"Your save\", then \"Put an earlier one back\". All copies are in {}.", saves.display()),
            ],
            open: Some("saves"),
            ..Done::default()
        }
    } else if h.apk_of(game::PACKAGE)?.is_some() {
        Done { title: "The original game is back".into(), ..Done::default() }
    } else {
        Done { title: "The modded game is gone".into(), next: vec!["Install the game from your library in the headset.".into()], ..Done::default() }
    };
    exchange::is_done(h)?;
    Ok(done)
}

const OPEN_IT_ONCE: &str = "Open the original game once";

/// False: the save in the game stays, because he wants that one. `gives_way`: an earlier run was on its way into the game with this one (`Journal`).
fn put_the_save_back(setup: &Setup, h: &Headset, kept: &Kept, gives_way: Option<&BTreeMap<String, String>>, he_has_chosen: bool, r: &Report) -> Result<bool, Stop> {
    r.step("save-back", "Putting your save back")?;
    let is_there = h.apk_of(game::PACKAGE)?.is_some();
    let Some(of) = save::make_ready(h, &setup.places, kept, r)? else {
        return go_on_without(setup, r).map(|_| false);
    };
    // At another PC than the one that has copied it there is none yet. If his save isn't in the game after this, he is told to look for it here.
    let earlier = save::copy_to_pc(h, SAVE_ON_ITS_WAY, &setup.places.saves(), Some(&kept.id), &of, r)?;
    if is_there && of.is_later_than(game::BUILD) {
        is_new_enough(&look(h, setup)?, &of)?; // before he opens it for nothing
    }
    // Only when the game has made its folder now, because he was told to open it once, nobody has played with what is in it.
    let (mut he_has_chosen, mut is_new) = (he_has_chosen, false);
    if is_there && h.has(FILES)? {
        close_the_game(h, r)?;
    } else {
        (he_has_chosen, is_new) = (true, true);
        let mut is_first = true;
        r.wait_and_say(|| {
            if !std::mem::take(&mut is_first) {
                h.pause();
            }
            // The folder first: when that is there, and the game doesn't run after it, he has opened it and quit it. The other way round he could be opening it just now.
            let has_made_its_folder = h.has(FILES)?;
            Ok(match (h.apk_of(game::PACKAGE)?.is_some(), h.game_runs()?) {
                // Whoever takes the headset off leaves it open: it goes on in the background.
                (true, true) if has_made_its_folder => Some(("Quit the game", "The game is still open in the headset. Quit it from its own menu: it doesn't close when you take the headset off. Your save comes after that, by itself.")),
                (true, false) if has_made_its_folder => None,
                (true, _) => Some((OPEN_IT_ONCE, "Open it in the headset, wait for its menu, and quit it from there. Your save comes only after that: the game has to make its own folder first. This goes on by itself.")),
                (false, _) => Some((OPEN_IT_ONCE, "Install the game from your library in the headset. Then open it, wait for its menu, and quit it from there. Your save comes only after that. This goes on by itself.")),
            })
        })?;
    }
    // Whatever he has installed since: it has to be the original game.
    let there = look(h, setup)?;
    match there.kind() {
        Some(Kind::Store) => {}
        Some(Kind::Modded) => return Err(Stop::last(MODDED_AGAIN.replace("Choose", "Press Back and choose"))),
        Some(Kind::Foreign) => return Err(Stop::last(game_is_foreign(&there))),
        None => return Err(Stop::last(game_is_missing())),
    }
    is_new_enough(&there, &of)?;
    let edition = there.game.as_ref().map(|g| g.edition.clone()).unwrap_or_default();
    // It can lie there a second time, for a later version than the one that was there. This is that.
    let lay_aside = there.newer.as_ref().is_some_and(|n| n.id == kept.id);
    let is_settled = || if lay_aside { save::put_aside(h, SAVE_NEWER) } else { Ok(()) };
    // Half of the one and half of the other is no save. Nobody is asked whether he wants that, and no copy of it lies among his saves.
    let mut goes_on = match (gives_way, &earlier) {
        (Some(was), Some(save)) => save::is_only_on_its_way(h, save, was)?,
        _ => false,
    };
    loop {
        if !std::mem::take(&mut goes_on) {
            // Meta's cloud can have put an older save there by now. It is copied each time that the game was open.
            let saves = setup.places.saves();
            let now = if is_new { save::copy_of_a_new_game(h, &saves, &edition, r)? } else { save::copy_to_pc(h, FILES, &saves, None, &edition, r)? };
            let was = now.as_ref().map(|n| n.files.clone()).unwrap_or_default();
            if !he_has_chosen && !question::which(now, earlier.clone(), &setup.places, r)?.is_the_earlier_one {
                is_settled()?;
                r.end("Your save is the one in the game");
                return Ok(false);
            }
            // Before the first file of it goes.
            Journal { gives_way: Some(was), ..Journal::only_the_save(kept.clone()) }.write(h, r)?;
        }
        he_has_chosen = true;
        let files = save::put_into_the_game(h)?;
        // He may have opened the game meanwhile. It has read what was there before, and writes that when he quits it.
        if h.game_runs()? {
            close_the_game(h, r)?;
        } else if save::has_these(h, &files)? {
            is_settled()?;
            r.end(format!("Your save is back in the game, {} checked", save::so_many(files.len())));
            return Ok(true);
        }
        r.careful("The game was opened while your save was put into it, so that is done once more");
    }
}

/// An older version would lose some of it, or could not open it. So it stays where it is.
fn is_new_enough(there: &There, of: &Edition) -> Result<(), Stop> {
    match there.game.as_ref().map(|g| &g.edition) {
        Some(game) if game.build.is_some_and(|b| of.is_later_than(b)) => Err(format!(
            "The game on your headset is {}, and your save is from {}. It stays on the headset and on this PC. Get the newest version from your library in the headset and try again.",
            game.name().unwrap_or_default(),
            of.name().unwrap_or_default()
        )
        .into()),
        _ => Ok(()),
    }
}

/// The save that should come back is neither on the headset nor on this PC. Another PC has it: he can go there, or let it be.
fn go_on_without(setup: &Setup, r: &Report) -> Result<(), Stop> {
    r.stands("Your game is as it was.");
    let q = Question {
        title: "Your earlier save isn't here".into(),
        text: format!(
            "It doesn't lie on the headset any more, and this PC has no copy of it. The PC where you went back to the original game has one, in {}. Press Cancel and open this program there. Or keep the save that is in the game now.",
            setup.places.saves().display()
        )
        .into(),
        yes: "Keep the one in the game".into(),
        no: "Cancel".into(),
        ..Question::default()
    };
    if !r.ask(q)? {
        return Err(Stop::Cancelled);
    }
    r.end("Your save is the one in the game");
    Ok(())
}

/// What he reads before `copy` goes into the game: that is what the version there, `build`, can open of `whole`. `now`: the one that is in the game. `waits`: one that has not come into it yet, and
/// won't any more.
#[allow(clippy::too_many_arguments)]
fn before_it_goes_in(whole: &save::Save, copy: &save::Save, judged: &Judged, now: Option<&save::Save>, waits: Option<&save::Save>, called: &str, build: Option<u32>, saves: &Path) -> Text {
    let is_another_one = now.is_some_and(|n| n.files != copy.files);
    let goes = if is_another_one { "takes the place of the one in the game" } else if now.is_some() { "is the one that is in the game now" } else { "goes into the game" };
    let mut text = Text::from(format!("The save from {called}, {}, {}, {goes}.", copies::from(whole), save::so_many(whole.files.len())));
    let mut lost = Losses::default();
    if let Some(n) = now.filter(|_| is_another_one) {
        let copy = match (n.files.is_empty(), n.missing.is_empty()) {
            (true, _) => String::new(), // what becomes of it stands below
            (_, true) => format!("A copy of it is on this PC, in {}.", saves.display()),
            (_, false) => format!("What can be copied of it is on this PC, in {}.", saves.display()),
        };
        lost.a_save(question::THE_ONE_IN_THE_GAME_GOES, copy);
    }
    if waits.is_some_and(|w| w.files != copy.files) {
        lost.a_save("The save that waits to be put back will be replaced.", format!("A copy of it is on this PC, in {}.", saves.display()));
    }
    let is_from_later = copy.is_later_than(BUILD) && build == Some(BUILD);
    if is_from_later {
        lost.items();
    }
    if judged.has_a_run {
        lost.the_run("The run that was saved in it will be lost.", "Only the newer version can go on with it.");
    }
    lost.saved_in_a_newer_way(&[judged]);
    lost.tell(&mut text, "press Cancel");
    if is_from_later {
        text.say("The copy on this PC that you put back stays as it is.");
    }
    if !copy.missing.is_empty() {
        text.say(format!("It isn't whole: the headset didn't let this be copied then: {}.", save::all_called(&copy.missing)));
    }
    text.say(now.and_then(|n| question::cant_be_read(n, "the save in the game now", Unread::AreMovedAside)).unwrap_or_default());
    text
}

/// "Put an earlier one back": a copy on this PC takes the place of the save in the game.
pub fn from_this_pc(setup: &Setup, h: &Headset, folder: &Path, r: &Report) -> Result<Done, Stop> {
    let saves = setup.places.saves();
    // He can also have picked what is in it, or what is around it.
    let none = |says: &str| Stop::last(format!("{says} The folders with a date in {} are copies of your save.", saves.display()));
    let folder = &copies::meant_by(folder).map_err(|says| none(&says))?;
    let name = folder.file_name().unwrap_or_default().to_string_lossy().into_owned();
    let copy = save::Save::in_folder(folder, save::id_of(&name)).map_err(|e| r.no(e, folder))?;
    if copy.files.is_empty() {
        return Err(none(copies::NONE));
    }
    // By its date. He can have given it another name.
    let called = Some(save::when(&copy.id)).filter(|date| *date != copy.id).unwrap_or(format!("\"{name}\""));
    // The mod puts a save back only once under each name, and he wants this one again.
    let whole = save::Save { id: save::once_more(&copy.id), ..copy };

    let there = look_and_note(h, setup, r)?;
    // Whoever has got a later one knows that it opens what an older one has written.
    let judged = if there.build() == Some(BUILD) { save::read_and_judge(&whole, true, r) } else { Judged::fits() };
    let goes = judged.goes_along(&whole);
    let copy = goes.clone().unwrap_or_else(|| whole.clone());
    // The same one once more, after the cable had come out while it went into the game.
    let is_on_its_way = |j: &Journal| j.gives_way.is_some() && j.only_the_save_is_left() && j.save.as_ref().is_some_and(|k| k.files == copy.files);
    if let Some(j) = there.cut_off().filter(|j| is_on_its_way(j) && there.kind() == Some(Kind::Store)) {
        return go_on(setup, h, j, r);
    }
    let modded = match (there.cut_off().filter(|j| !j.only_the_save_is_left()), there.kind()) {
        (_, Some(Kind::Foreign)) => return Err(Stop::last(game_is_foreign(&there))),
        (Some(_), _) => return Err(Stop::last("Something was cut off on this headset. Press Continue first, and then put this save back.")),
        (None, None) => return Err(Stop::last(game_is_missing())),
        (None, kind) => kind == Some(Kind::Modded),
    };
    if modded && (there.off || there.library.is_none() || there.loader.is_none() || !there.storage_is_allowed) {
        return Err(Stop::last("The mod puts the save back, and it isn't ready for that. Turn it on, or install it again, and then put this save back."));
    }
    let game = there.game.as_ref().ok_or(Stop::Gone)?;
    if goes.is_none() {
        return Err(Stop::last(format!("Version {VERSION} can't open this save. It is from a newer version of the game.")));
    }
    r.plan(&[SAVE, SAVE_BACK]);
    r.stands(AS_THEY_WERE);
    close_the_game(h, r)?;
    let now = copy_save(setup, h, &game.edition, r)?;
    // One that still waits for something gives way to this one. It is copied to this PC as well.
    let waits = save::earlier(h, &setup.places, &there, None, there.build(), r)?.filter(|e| e.lies != Lies::Aside).map(|e| e.save);
    let q = Question { title: "Put this save back?".into(), text: before_it_goes_in(&whole, &copy, &judged, now.as_ref(), waits.as_ref(), &called, there.build(), &saves), yes: "Put it back".into(), no: "Cancel".into(), ..Question::default() };
    if !r.ask(q)? {
        return Err(Stop::Cancelled);
    }
    // He knows into which version it goes, and wants it there. From now on it is one for that.
    let copy = save::Save { of: game.edition.clone(), ..copy };
    save::lay_ready(h, &copy, "", r)?;
    let left = Journal::only_the_save(copy.kept());
    if !modded {
        left.write(h, r)?;
        return finish(setup, h, left, true, r);
    }
    r.step("save-back", "Laying your save ready")?;
    // It is only on its way: the game has the one that it had, and nobody has to finish anything.
    let takes_it_away = || h.remove(&[READY, SAVE_ON_ITS_WAY]);
    let handed = save::hand_over(h, &setup.places, &copy.kept(), game.edition.build, r).inspect_err(|e| if matches!(e, Stop::Say(_)) { _ = takes_it_away() })?;
    if handed != Handed::Over {
        takes_it_away()?;
        return Err(DAMAGED.into());
    }
    clear(h)?;
    r.end(format!("Your save lies ready on the headset, {} checked", save::so_many(copy.files.len())));
    Ok(Done {
        title: "Your save is ready".into(),
        next: vec!["It is put back when the game opens the next time. Look at your save slots before you play.".into()],
        open: Some("saves"),
        ..Done::default()
    })
}
