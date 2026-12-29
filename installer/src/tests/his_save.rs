//! What belongs to the player, and every way in which it could be lost that has been thought of. Most of these stories were found by a reader who has not
//! written the program: he goes to another PC, tidies up, plays when nobody expects it, and the headset loses its power or does not answer.

use super::*;
use crate::game::{BUILD, DATA_FILE, PACKAGE};
use crate::paths::{DATA, DATA_COPY, FILES, JOURNAL, MOD, OFF, SAVE_BEING_LAID, SAVE_ON_ITS_WAY, WAITING_SAVE, WORK};
use crate::pretend::{Fault, Moment};

type Files = BTreeMap<String, String>;

fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

/// An installation was cut off right after the uninstall.
fn cut_off() -> World {
    let w = World::small();
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    w
}

/// He has gone back to the original game, and has put off the last step.
fn save_waits() -> World {
    let w = World::modded();
    w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
    assert!(w.looks().save_waits);
    w
}

fn laid_ready(w: &World) -> Files {
    let mut all = w.headset.inside().storage.contents(SAVE_ON_ITS_WAY);
    all.remove("ready");
    all
}

/// The folders with copies on this PC.
fn copies(w: &World) -> Vec<PathBuf> {
    let mut all: Vec<PathBuf> = fs::read_dir(w.pc.places.saves()).into_iter().flatten().flatten().map(|e| e.path()).collect();
    all.sort();
    all
}

fn is_on_this_pc(w: &World, save: &Files) -> bool {
    copies(w).iter().any(|c| is_copy(c, save))
}

fn asks_which(told: &Told) -> bool {
    told.asked().iter().any(|q| q.starts_with("Which save do you want to keep playing?\n"))
}

/// The answers of somebody who wants the save in the game, and to go on.
fn the_one_in_the_game(e: &Event) -> bool {
    matches!(e, Event::Ask { title, .. } if !title.starts_with("Which save"))
}

// -------------------------------------------------------------------- the earlier save

/// Cut off at the first PC, the game from the store again, and on at the second one, with the earlier save. Or at the first one, but he has moved the
/// folder with the copies.
#[test]
fn the_earlier_save_at_another_pc() {
    let changes: [(&str, fn(&mut World)); 3] = [
        ("the same PC", |_| ()),
        ("another PC", World::at_another_pc),
        ("the copies have moved", |w| fs::rename(w.pc.places.saves(), w.folder.0.join("my old saves")).unwrap()),
    ];
    for (what, change) in changes {
        for has_played in [true, false] {
            for wants in [Wanted::Install, Wanted::Restore] {
                let mut w = cut_off();
                let (before, first) = (laid_ready(&w), copies(&w)[0].file_name().unwrap().to_owned());
                w.headset.installs_from_the_store(BUILD);
                if has_played {
                    w.headset.plays();
                }
                change(&mut w);
                let told = w.does(wants);
                let story = format!("{what}, has played: {has_played}, {wants:?}\n{}", told.story());
                assert!(told.done() && asks_which(&told) == has_played, "{story}");
                // The time in the question is the one at which it was copied, and the copy on this PC is called by it.
                assert!(told.asked()[0].contains(&crate::save::when(&first.to_string_lossy().replace(' ', "_"))), "{story}");
                assert!(is_copy(&w.pc.places.saves().join(&first), &before), "{story}");
                w.is_clean();
                w.plays_with(&before);
            }
        }
    }
}

/// Halfway back to the original game, and then he installs the mod again: at another PC, or where the copies are gone.
#[test]
fn halfway_back_and_the_mod_again() {
    for at_another_pc in [true, false] {
        let mut w = save_waits();
        let save = laid_ready(&w);
        if at_another_pc { w.at_another_pc() } else { fs::remove_dir_all(w.pc.places.saves()).unwrap() }
        w.does(Wanted::Install).is_done();
        w.is_installed();
        w.plays_with(&save);
    }
}

/// He has chosen the earlier save, the cable comes out just before the uninstall, and now he would rather keep the original game. Nobody forgets what
/// he has chosen, and he is asked again.
#[test]
fn the_earlier_save_and_back() {
    let w = cut_off();
    let before = laid_ready(&w);
    w.headset.installs_from_the_store(BUILD);
    w.headset.plays();
    let now = w.save();
    w.headset.goes_wrong("pm uninstall", Fault::Refuse("the cable is out"));
    let told = w.does(Wanted::Install);
    assert!(told.sentence().ends_with("Your game and your save are as they were."), "{}", told.sentence());
    assert_eq!((laid_ready(&w), w.save()), (before.clone(), now));
    assert!(w.headset.inside().storage.below(WORK).iter().all(|p| p == JOURNAL), "2.4 GB that nobody needs any more");
    let told = w.does(Wanted::Restore);
    assert!(asks_which(told.is_done()));
    w.is_clean();
    w.plays_with(&before);
}

/// The mod is there, and his save still waits for the first start. He goes back, and the uninstall doesn't come through. The page says that going back was cut off, so
/// Continue goes back, and doesn't make him ready to play with the mod.
#[test]
fn continue_on_a_way_back_goes_back() {
    let w = World::small();
    let save = w.save();
    w.does(Wanted::Install).is_done();
    w.headset.inside().the_store_brings_it = true;
    w.headset.goes_wrong("pm uninstall", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Restore).done());
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.says.starts_with("Going back to the original game was cut off.") && seen.tailscale.is_none(), "{seen:?}");
    let told = w.does(Wanted::Install);
    assert!(told.is_done().asked()[0].starts_with("Go back to the original game?"), "{}", told.story());
    w.is_clean();
    assert_eq!(w.looks().game, "store");
    w.plays_with(&save);
}

/// A save that waits for the first start, and the store's game again: it is put aside, or it is the one that comes back.
#[test]
fn a_waiting_save_and_the_store_again() {
    let first = World::small();
    let before = first.save();
    first.does(Wanted::Install).is_done();
    first.headset.installs_from_the_store(BUILD);
    first.headset.plays();
    let now = first.save();
    for earlier in [false, true] {
        let w = World::with(first.headset.another_like_it());
        let told = w.job(wanted(Wanted::Install), if earlier { yes } else { the_one_in_the_game });
        assert!(asks_which(told.is_done()));
        w.is_installed();
        w.plays_with(if earlier { &before } else { &now });
        assert!(earlier || w.headset.inside().storage.below(MOD).iter().any(|p| p.contains("coop-restore-old-")), "it is not thrown away");
    }
}

// -------------------------------------------------------------------- he has played when nobody expects it

/// Everything was in its place but for the last touch. The game runs, and he plays for some evenings. After that he goes back, or presses Continue.
fn played_after_a_cut(has_a_save: bool, at: &str) -> (World, Files, Files) {
    let w = World::small();
    if !has_a_save {
        w.headset.inside().storage.remove(FILES);
    }
    let before = w.save();
    w.headset.goes_wrong(at, Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done(), "{at}");
    assert_eq!(w.looks().game, "unfinished");
    assert!(matches!(w.headset.plays(), Start::Plays { .. }));
    let evenings = w.save();
    assert_ne!(before, evenings);
    (w, before, evenings)
}

#[test]
fn he_plays_after_a_cut_at_the_very_end() {
    // Before his save got the name for which the mod looks, and after that: then the mod has put it back, and he has gone on with that one.
    const HANDED_OVER: &str = "coop-restore.new/ready' '/data/local/tmp/h3vr2-coop/journal';";
    const NOT_YET: &str = "mv -f '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.new'";
    for (has_a_save, at) in [(false, HANDED_OVER), (true, HANDED_OVER), (true, NOT_YET)] {
        for wants in [Wanted::Restore, Wanted::Install] {
            for answers in [yes, the_one_in_the_game] as [Answers; 2] {
                let (w, before, evenings) = played_after_a_cut(has_a_save, at);
                let told = w.job(wanted(wants), answers);
                let story = format!("a save: {has_a_save}, {at}, {wants:?}\n{}", told.story());
                assert!(told.done(), "{story}");
                // Only there are there two of which nobody knows which one he wants.
                assert_eq!(asks_which(&told), at == NOT_YET, "{story}");
                assert!(is_on_this_pc(&w, &evenings), "{story}");
                w.is_clean();
                let earlier = at == NOT_YET && told.events.iter().any(|e| matches!(e, Event::Ask { title, .. } if title.starts_with("Which") && answers(e)));
                w.plays_with(if earlier { &before } else { &evenings });
                assert_eq!(w.looks().game, if wants == Wanted::Restore { "store" } else { "modded" }, "{story}");
            }
        }
    }
}

/// He has chosen the save in the game, which was laid ready then, and it was cut off once more. He plays on. What lies there is no earlier save, only an
/// earlier state of this one: the two between which he can choose are still the same.
#[test]
fn cut_off_after_he_has_chosen() {
    for earlier in [true, false] {
        let (w, before, _) = played_after_a_cut(true, "mv -f '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.new'");
        w.headset.goes_wrong("^push .*store.apk", Fault::Refuse("the cable is out"));
        assert!(!w.job(wanted(Wanted::Restore), the_one_in_the_game).done());
        assert_ne!(laid_ready(&w), before);
        w.headset.plays();
        let now = w.save();
        let told = w.job(wanted(Wanted::Restore), if earlier { yes } else { the_one_in_the_game });
        assert!(asks_which(told.is_done()), "{}", told.story());
        w.is_clean();
        w.plays_with(if earlier { &before } else { &now });
    }
}

/// The original game is back, but not his save. He plays all the same, for weeks, and then he presses the button for the save.
#[test]
fn he_plays_before_his_save_is_back() {
    for keeps_the_new_one in [false, true] {
        let w = save_waits();
        let save = laid_ready(&w);
        w.headset.plays();
        let weeks = w.save();
        let told = w.job(wanted(Wanted::SaveBack), if keeps_the_new_one { the_one_in_the_game } else { yes });
        assert!(asks_which(told.is_done()) && told.asked()[0].contains("If you have only opened the game since then, take the earlier one."), "{}", told.story());
        assert!(is_on_this_pc(&w, &save) && is_on_this_pc(&w, &weeks));
        w.is_clean();
        assert!(!w.looks().save_waits);
        w.plays_with(if keeps_the_new_one { &weeks } else { &save });
    }
}

/// The last step at another PC: that one has a copy of his save then, because it is there that he is told to look for it.
#[test]
fn the_pc_that_puts_it_back_has_a_copy() {
    let mut w = save_waits();
    let save = laid_ready(&w);
    w.at_another_pc();
    let told = w.does(Wanted::SaveBack);
    assert!(told.is_done().next().contains("All copies are in") && !asks_which(&told));
    assert!(is_on_this_pc(&w, &save));
    w.plays_with(&save);
}

/// He opens the game while his save is being put into it. It has read what was there before, and writes that when he quits it.
#[test]
fn the_game_is_open_while_the_save_is_put_into_it() {
    for call in ["pull .*Android/data/com.rustltd.h3vr2/files/SaveData", "cp -rf .*SaveData", "Vault.*chmod 2777"] {
        for how in [|h: &Pretend| _ = h.opens_the_game(), |h: &Pretend| _ = h.opens_and_quits()] as [fn(&Pretend); 2] {
            let w = save_waits();
            let save = laid_ready(&w);
            w.headset.opens_and_quits(); // as he has been told
            w.headset.goes_on_at(call, how);
            let told = w.does(Wanted::SaveBack);
            assert!(told.is_done().done() && !w.headset.inside().game_runs, "{call}\n{}", told.story());
            assert_eq!(w.save(), save, "{call}\n{}", told.story());
            w.is_clean();
        }
    }
}

/// He opens it just between two looks at the headset, as he has been told to. Then it is open, and nobody takes it for opened and quit: his save would be put in while the game has it.
#[test]
fn the_game_opens_between_two_looks() {
    let w = save_waits();
    let save = laid_ready(&w);
    w.headset.goes_on_at("pidof", |h| _ = h.opens_the_game());
    let told = w.does(Wanted::SaveBack);
    let waits: Vec<&str> = told.is_done().events.iter().filter_map(|e| if let Event::Wait { title, .. } = e { Some(title.as_str()) } else { None }).collect();
    assert_eq!(waits, ["Open the original game once", "Quit the game"], "{}", told.story());
    assert!(!told.all().contains("The game was opened while your save was put into it"), "{}", told.story());
    assert_eq!(w.save(), save);
    w.is_clean();
}

/// On the way back it is looked at once more just before the uninstall, as in an installation.
#[test]
fn the_game_is_opened_in_the_middle_of_the_way_back() {
    let w = World::modded();
    w.headset.goes_on_at("cp '/sdcard/Android/obb", |h| _ = h.plays());
    let told = w.does(Wanted::Restore);
    assert!(told.sentence().starts_with("The game was opened while this was going on."), "{}", told.sentence());
    w.is_clean();
    assert_eq!(w.looks().game, "modded");
}

// -------------------------------------------------------------------- something on the headset is gone

/// Somebody has emptied /data/local/tmp. His save still lies in ModData, whole. To look at it does nothing to it, and the page says what he can do.
#[test]
fn the_journal_is_gone_and_the_save_is_there() {
    for by_the_store in [false, true] {
        for wants in [Wanted::Install, Wanted::SaveBack] {
            let mut w = cut_off();
            let save = laid_ready(&w);
            w.headset.inside().storage.remove(WORK);
            w.headset.inside().the_store_brings_it = true;
            w.at_another_pc();
            let seen = w.looks();
            assert_eq!(laid_ready(&w), save, "it has only been looked at");
            assert!(seen.game == "unfinished" && seen.says.contains("Install the game from your library") && seen.says.contains("your save is put into it"), "{seen:?}");
            if by_the_store {
                w.headset.installs_from_the_store(BUILD);
                let seen = w.looks();
                assert_eq!((seen.game, seen.save_waits), ("store", true));
            }
            let told = w.does(wants);
            assert!(told.done(), "{}", told.story());
            w.is_clean();
            // Without the game Continue brings the original one, for which it waits. Whoever has that gets what he presses.
            assert_eq!(w.looks().game, if by_the_store && wants == Wanted::Install { "modded" } else { "store" });
            w.plays_with(&save);
        }
    }
}

/// The game, modded, has only a part of its data, and nobody knows why: the journal is gone. The only whole copy is not thrown away, and comes back.
#[test]
fn the_journal_is_gone_and_the_data_are_there() {
    let w = World::small();
    let save = w.save();
    w.headset.goes_wrong("cp '/data/local/tmp", Fault::Half);
    assert!(!w.does(Wanted::Install).done());
    w.headset.inside().storage.remove(JOURNAL);
    for _ in 0..2 {
        assert_eq!(w.looks().game, "unfinished");
        assert!(w.headset.inside().data_is_whole(DATA_COPY));
    }
    w.does(Wanted::Install).is_done();
    w.is_installed();
    w.plays_with(&save);

    // The game is gone, and there was no save. Whoever looks leaves the copy alone until there is a game again that has its data.
    let w = World::small();
    w.headset.inside().storage.remove(FILES);
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    w.headset.inside().storage.remove(JOURNAL);
    assert_eq!(w.looks().game, "missing");
    assert!(w.headset.inside().data_is_whole(DATA_COPY));
    w.headset.installs_from_the_store(BUILD);
    assert_eq!(w.looks().game, "store");
    w.is_clean();
}

/// The journal is gone, the modded game is there, and his save lies ready. He has begun to go on, has stopped it, and has uninstalled the game himself: there
/// is no copy of it on the headset that could be installed. The page asks him where one comes from then, or he gets it from his library, and his save comes back all
/// the same.
#[test]
fn nothing_there_that_could_be_installed() {
    let (w, before, _) = played_after_a_cut(true, "mv -f '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.new'");
    w.headset.inside().storage.remove(WORK);
    assert_eq!(w.looks().game, "unfinished");
    w.job_until(wanted(Wanted::Install), |e| matches!(e, Event::Ask { .. }));
    w.headset.inside().takes_the_game_away();
    let told = w.does(Wanted::Install);
    assert!(told.sentence().starts_with("The copy of the game that was ready on the headset is gone.") && w.looks().older.is_some(), "{}", told.sentence());
    assert_eq!(laid_ready(&w), before);
    w.headset.installs_from_the_store(BUILD);
    w.headset.opens_and_quits();
    w.does(Wanted::Install).is_done();
    w.is_installed();
    w.plays_with(&before);
}

/// What an earlier work has left, and nobody needs: the game still has everything.
#[test]
fn leftovers_of_a_game_that_is_as_it_was() {
    // The cable comes out while the data are copied. He gives up, and plays on for a week.
    let w = World::small();
    let calls = { let w = World::small(); w.does(Wanted::Install).is_done(); w.headset.inside().calls.clone() };
    let at = calls.iter().position(|c| c.contains("cp '/sdcard/Android/obb")).unwrap() + 1;
    w.headset.inside().pull_at = Some((at, Moment::Middle));
    assert!(!w.does(Wanted::Install).done());
    w.headset.inside().cable_is_out = false;
    assert!(!laid_ready(&w).is_empty());
    w.headset.plays();
    let seen = w.looks();
    assert_eq!((seen.game, seen.save_waits), ("store", false), "{seen:?}");
    w.is_clean();
    let week = w.save();
    assert!(!asks_which(w.does(Wanted::Install).is_done()), "there is only one save");
    w.plays_with(&week);

    // A copy that was not finished has the name of one that was not finished.
    let w = World::small();
    w.headset.inside().puts(&format!("{SAVE_BEING_LAID}/SaveData/x"), b"half");
    assert_eq!(w.looks().game, "store");
    assert!(!w.headset.inside().storage.exists(SAVE_BEING_LAID));
}

/// A part of an earlier save, and no journal. Nothing can be done with it here, but whoever only looks does not throw it away.
#[test]
fn a_part_of_an_earlier_save() {
    let w = cut_off();
    w.headset.inside().storage.remove(WORK);
    let one = w.headset.inside().storage.below(SAVE_ON_ITS_WAY).into_iter().find(|p| p.contains("PlayStats")).unwrap();
    w.headset.inside().storage.remove(&one);
    let part = laid_ready(&w);
    for by_the_store in [false, true] {
        if by_the_store {
            w.headset.installs_from_the_store(BUILD);
        }
        let seen = w.looks();
        assert_eq!((seen.game, seen.save_waits), (if by_the_store { "store" } else { "missing" }, false));
        assert!(!part.is_empty() && laid_ready(&w) == part);
    }
}

/// The journal is empty, or full of zeros, as a file is that was not on the disk when the headset lost its power. Everything else is there, and that is
/// enough to go on, or to go back.
#[test]
fn a_damaged_journal() {
    for bytes in [&b""[..], &[0u8; 700], b"{\n  \"what\": \"install\",\n  \"wa"] {
        for wants in [Wanted::Install, Wanted::Restore] {
            // While the game is gone.
            let w = cut_off();
            let save = laid_ready(&w);
            w.headset.inside().puts(JOURNAL, bytes);
            assert_eq!(w.looks().game, "unfinished");
            assert!(w.headset.inside().data_is_whole(DATA_COPY));
            let told = w.does(wants);
            assert!(told.done(), "{}", told.story());
            w.is_clean();
            w.plays_with(&save);
            // While its data come back.
            let w = World::small();
            w.headset.goes_wrong("cp '/data/local/tmp", Fault::Half);
            assert!(!w.does(Wanted::Install).done());
            w.headset.inside().puts(JOURNAL, bytes);
            let told = w.does(wants);
            assert!(told.done(), "{}", told.story());
            w.is_clean();
            w.plays_with(&save);
        }
        // He has got the game from his library since.
        let w = cut_off();
        let save = laid_ready(&w);
        w.headset.inside().puts(JOURNAL, bytes);
        w.headset.installs_from_the_store(BUILD);
        assert!(w.looks().save_waits);
        w.does(Wanted::Install).is_done();
        w.is_installed();
        w.plays_with(&save);

        // The way back, while the original game is not there yet, and while its data come back.
        for at in ["pm install", "cp '/data/local/tmp"] {
            let w = World::modded();
            let save = w.save();
            if at == "pm install" {
                w.headset.goes_wrong(at, Fault::None);
            }
            w.headset.goes_wrong(at, if at == "pm install" { Fault::Refuse("the cable is out") } else { Fault::Half });
            assert!(!w.does(Wanted::Restore).done());
            w.headset.inside().puts(JOURNAL, bytes);
            assert!(w.looks().says.contains("Going back to the original game was cut off"), "{:?}", w.looks());
            let told = w.does(Wanted::Restore);
            assert!(told.done(), "{}", told.story());
            w.is_clean();
            assert_eq!(w.looks().game, "store");
            w.plays_with(&save);
        }
    }
}

/// He has tidied up ModData, because the mod is gone, as a whole or only in part, and then he presses the button for his save. The copy on this PC takes
/// its place. Where there is none, nothing in the game is touched, and he hears where one is.
#[test]
fn what_lay_ready_is_gone() {
    for one_file in [true, false] {
        for at_another_pc in [true, false] {
            let mut w = save_waits();
            let save = laid_ready(&w);
            w.headset.plays();
            let now = w.save();
            let gone = if one_file { w.headset.inside().storage.below(SAVE_ON_ITS_WAY).into_iter().find(|p| p.contains("PlayStats")).unwrap() } else { MOD.into() };
            w.headset.inside().storage.remove(&gone);
            if at_another_pc {
                w.at_another_pc();
            }
            assert!(w.looks().save_waits);
            if !at_another_pc {
                w.does(Wanted::SaveBack).is_done();
                w.is_clean();
                w.plays_with(&save);
                continue;
            }
            let told = w.job(wanted(Wanted::SaveBack), |_| false);
            assert_eq!(told.sentence(), "Stopped. Your game is as it was.");
            assert!(told.asked()[0].contains("this PC has no copy of it. The PC where you went back to the original game has one"), "{}", told.asked()[0]);
            assert!(w.looks().save_waits, "at the other PC it goes on");
            let told = w.does(Wanted::SaveBack);
            assert!(!told.is_done().all().contains("with your save"), "{}", told.story());
            assert!(!w.looks().save_waits);
            assert_eq!(w.save(), now);
        }
    }
    // The same before the mod could take it over.
    let mut w = cut_off();
    let save = laid_ready(&w);
    w.headset.inside().storage.remove(SAVE_ON_ITS_WAY);
    w.does(Wanted::Install).is_done();
    w.plays_with(&save);
    for one_file in [true, false] {
        w = cut_off();
        let gone = if one_file { w.headset.inside().storage.below(SAVE_ON_ITS_WAY).into_iter().find(|p| p.contains("PlayStats")).unwrap() } else { SAVE_ON_ITS_WAY.into() };
        w.headset.inside().storage.remove(&gone);
        w.at_another_pc();
        let told = w.does(Wanted::Install);
        assert!(told.is_done().next().contains("press \"Your save\", then \"Put an earlier one back\"") && !told.next().contains("Your save is put back when"), "{}", told.next());
        w.is_installed();
        // What is still there of it is not thrown away.
        assert_eq!(w.headset.inside().storage.below(MOD).iter().any(|p| p.contains("coop-restore-old-") && p.contains("Flags")), one_file);
    }
}

/// He has put his modded copy onto the headset again by hand, in the middle of the way back. That is not the original game.
#[test]
fn halfway_back_and_the_modded_copy_by_hand() {
    let begins = || {
        let w = World::modded();
        let modded = { let i = w.headset.inside(); i.storage.file(&i.apk_of(PACKAGE).unwrap()).unwrap().bytes.to_vec() };
        w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
        w.headset.inside().takes_the_game_away();
        w.headset.installs_from_the_store(BUILD);
        w.headset.inside().lay(modded);
        w
    };
    let w = begins();
    let save = laid_ready(&w);
    assert_eq!(w.looks().game, "unfinished");
    assert!(w.does(Wanted::SaveBack).sentence().contains("is a modded one again"));
    assert_eq!(laid_ready(&w), save);
    // Also when he does that while the program waits for him.
    let w2 = save_waits();
    w2.headset.goes_on_at("cat .*coop-restore.new/ready", |h| h.inside().lay(crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk));
    assert!(w2.does(Wanted::SaveBack).sentence().contains("is a modded one again"));
    assert!(w2.headset.inside().written_into_the_game.is_empty() && !laid_ready(&w2).is_empty());
    w.does(Wanted::Restore).is_done();
    w.is_clean();
    assert_eq!(w.looks().game, "store");
    w.plays_with(&save);
    // Or he wants to keep the mod after all.
    let w = begins();
    w.does(Wanted::Install).is_done();
    w.is_installed();
    w.plays_with(&save);
}

/// The headset loses its power just before the game is taken away: everything that is needed afterwards has to be on its disk. (The pretend headset looks at
/// every uninstall; here is that it does.)
#[test]
fn nothing_is_only_in_the_memory_of_the_headset() {
    let w = World::modded();
    w.headset.inside().puts(JOURNAL, b"only in the memory");
    w.headset.inside().uninstalled_by_somebody();
    assert!(w.headset.inside().wrong.iter().any(|x| x.contains("without a journal")));
    for (begins, wants) in [(World::small as fn() -> World, Wanted::Install), (World::modded, Wanted::Restore)] {
        let w = begins();
        w.does(wants).is_done();
        w.is_clean();
        let calls = w.headset.inside().calls.clone();
        let uninstall = calls.iter().position(|c| c.contains("pm uninstall")).unwrap();
        let last_write = calls[..uninstall].iter().rposition(|c| c.starts_with("push") || c.contains("mv -f")).unwrap();
        assert!(calls[last_write..uninstall].iter().any(|c| c.contains("shell sync")), "{:#?}", &calls[last_write..=uninstall]);
    }
}

// -------------------------------------------------------------------- the copy on the PC

/// Right after an installation his save is not in the game yet, because the mod puts it in at the first start. Whoever wants a copy then does not read that he has none.
#[test]
fn a_save_that_is_still_to_come() {
    let w = World::small();
    let save = w.save();
    w.does(Wanted::Install).is_done();
    let seen = w.looks();
    assert!(seen.save_to_come && !seen.save_waits, "{seen:?}");
    let told = w.does(Wanted::CopySave);
    assert_eq!(told.sentence(), "Your save isn't in the game yet: it goes into it when you open the game for the first time. After that it can be copied. Your game and your save are as they were.");
    assert_eq!(copies(&w).len(), 1, "only that of the installation");
    w.plays_with(&save);
    assert!(!w.looks().save_to_come);
    w.does(Wanted::CopySave).is_done();
    // An earlier one waits for the next start as well. But then the game has one, and that can be copied.
    w.job(from_pc(&copies(&w)[0]), yes).is_done();
    assert!(!w.looks().save_to_come);
    w.does(Wanted::CopySave).is_done();
    w.plays_with(&save);

    // He has none at all: that is still said.
    let w = World::small();
    w.headset.inside().storage.remove(FILES);
    w.does(Wanted::Install).is_done();
    assert!(!w.looks().save_to_come && w.does(Wanted::CopySave).sentence().starts_with("There is no save of this game on this headset."));
}

/// The PC is switched off in the middle of a copy. What is there looks like nothing that is whole, and goes the next time.
#[test]
fn half_a_copy_on_the_pc() {
    let w = World::new();
    let save = w.save();
    w.headset.goes_on_at("^pull .*files/SaveData", |_| panic!("the program is ended here (this is meant)"));
    let _ = w.does(Wanted::CopySave);
    let there = copies(&w);
    assert!(there.len() == 1 && there[0].to_string_lossy().ends_with(".part") && !is_copy(&there[0], &save), "{there:?}");
    let told = w.job(Job { folder: Some(there[0].display().to_string()), ..wanted(Wanted::SaveFromPc) }, yes);
    assert!(told.sentence().contains("There is no whole save in this folder"));
    w.does(Wanted::CopySave).is_done();
    let there = copies(&w);
    assert!(there.len() == 1 && !there[0].to_string_lossy().ends_with(".part") && is_copy(&there[0], &save), "{there:?}");
}

/// Windows puts something of its own into the copy. The mod counts the files, so it must not get onto the headset.
#[test]
fn windows_has_been_in_the_copy() {
    static SAVES: OnceLock<PathBuf> = OnceLock::new();
    let w = World::small();
    let save = w.save();
    SAVES.set(w.pc.places.saves()).unwrap();
    w.headset.goes_on_at("dumpsys package com.rustltd.h3vr2", |_| {
        let copy = fs::read_dir(SAVES.get().unwrap()).unwrap().flatten().next().unwrap().path();
        for name in ["desktop.ini", "Something else.txt"] {
            fs::write(copy.join("SaveData").join(name), "of Windows").unwrap();
        }
    });
    w.does(Wanted::Install).is_done();
    w.plays_with(&save);
}

/// Saves that the mod has moved aside go with the game as well, so they are copied, too.
#[test]
fn saves_that_the_mod_has_moved_aside() {
    let w = World::modded();
    w.headset.inside().puts(&format!("{FILES}/SaveData.before-x/Profile0/Old.json.gz"), b"moved aside");
    w.does(Wanted::Restore).is_done();
    assert!(copies(&w).iter().any(|c| c.join("SaveData.before-x").join("Profile0").join("Old.json.gz").is_file()));
}

/// What arrives damaged in the original game is not called his save.
#[test]
fn damaged_on_its_way_into_the_original_game() {
    let w = save_waits();
    let save = laid_ready(&w);
    w.headset.opens_and_quits();
    w.headset.goes_wrong("cp -rf", Fault::Corrupt);
    let told = w.does(Wanted::SaveBack);
    assert!(told.sentence().contains("arrived damaged") && told.sentence().contains("You can do that any time later."), "{}", told.sentence());
    assert!(w.looks().save_waits);
    w.does(Wanted::SaveBack).is_done();
    w.is_clean();
    w.plays_with(&save);
}

// -------------------------------------------------------------------- "Put an earlier one back", and "Copy it to this PC"

fn from_pc(folder: &Path) -> Job {
    Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::SaveFromPc) }
}

/// Whatever game is there: a copy on this PC comes back into it, as often as he wants, and the one that gives way is on the PC.
#[test]
fn an_earlier_save_from_this_pc() {
    for modded in [true, false] {
        let w = if modded { World::modded() } else { World::small() };
        let first = w.save();
        w.does(Wanted::CopySave).is_done();
        let copy = copies(&w).into_iter().find(|c| !c.ends_with("before")).unwrap();
        for n in 0..3 {
            w.headset.plays();
            // Not only played: there is a file that the earlier one did not have.
            w.headset.inside().storage.write(&format!("{FILES}/SaveData/Profile2/footlong.base/New{n}.json.gz"), Default::default());
            let now = w.save();
            // He can also pick what is in it. And say no.
            let job = from_pc(&if n == 1 { copy.join("SaveData") } else { copy.clone() });
            let before = w.headset.inside().storage.contents("");
            assert_eq!(w.job(job.clone(), |_| false).sentence(), "Stopped. Your game and your save are as they were.");
            assert_eq!(w.headset.inside().storage.contents(""), before);
            let told = w.job(job, yes);
            assert!(told.is_done().asked()[0].starts_with("Put this save back?\nThe save from 1 Dec 2026, ") && told.asked()[0].contains("3 files"), "{}", told.asked()[0]);
            assert_eq!(told.next().contains("when the game opens the next time"), modded);
            assert!(is_on_this_pc(&w, &now), "modded: {modded}, {n}");
            w.is_clean();
            assert_eq!((w.looks().game, w.looks().save_waits), (if modded { "modded" } else { "store" }, false));
            w.plays_with(&first);
        }
    }
}

/// Another save still waits, from another PC: that one gives way, and it is on this PC then as well.
#[test]
fn an_earlier_save_in_the_place_of_one_that_waits() {
    for state in ["store", "before the first start"] {
        let mut w = if state == "store" { save_waits() } else { let w = World::small(); w.does(Wanted::Install).is_done(); w };
        w.at_another_pc();
        let waits = { let mut all = w.headset.inside().storage.contents(if state == "store" { SAVE_ON_ITS_WAY } else { WAITING_SAVE }); all.remove("ready"); all };
        let folder = w.folder.0.join("my best save (1)");
        fs::create_dir_all(folder.join("SaveData").join("Profile0").join("footlong.base")).unwrap();
        fs::write(folder.join("SaveData").join("Profile0").join("footlong.base").join("a.json.gz"), "the best one").unwrap();
        fs::write(folder.join("SaveData").join("desktop.ini"), "of Windows").unwrap();
        w.headset.inside().pcs.push(folder.clone());
        let told = w.job(from_pc(&folder), yes);
        assert!(told.is_done().asked()[0].contains("The save from \"my best save (1)\", version not known, 1 file, ") && told.asked()[0].contains("\nThe save that waits to be put back will be replaced.\nA copy of it is on this PC, in "), "{}", told.asked()[0]);
        assert!(is_on_this_pc(&w, &waits), "{state}");
        w.is_clean();
        w.plays_with(&BTreeMap::from([("SaveData/Profile0/footlong.base/a.json.gz".to_string(), crate::files::sha256_of(b"the best one"))]));
    }
}

#[test]
fn an_earlier_save_when_that_does_not_go() {
    let w = World::modded();
    let copy = copies(&w)[0].clone();
    let says = |w: &World, folder: &Path| w.job(from_pc(folder), |_| panic!("nothing is asked")).sentence().to_string();
    assert!(says(&w, &w.folder.0).contains("There is no whole save in this folder"));
    assert!(from_pc(&copy.join("not there")).trouble().is_some() && from_pc(&copy).trouble().is_none());
    w.headset.inside().puts(OFF, b"");
    assert!(says(&w, &copy).contains("Turn it on"));
    w.headset.inside().lay(apk::foreign());
    assert!(says(&w, &copy).contains("isn't the one from the store"));
    w.headset.inside().takes_the_game_away();
    assert!(says(&w, &copy).contains("Buy the game in the Meta store and install it on your headset first."));
    let w = cut_off();
    assert!(says(&w, &copies(&w)[0]).contains("Press Continue first"));
}

/// The cable comes out at every call of it. In the end one of the two is in the game, whole, and both are on the PC.
#[test]
fn the_cable_comes_out_while_an_earlier_save_comes_back() {
    for modded in [true, false] {
        let begins = || {
            let w = if modded { World::modded() } else { World::small() };
            w.does(Wanted::CopySave).is_done();
            w.headset.plays();
            w.headset.inside().calls.clear();
            w
        };
        let w = begins();
        w.job(from_pc(&copies(&w)[0]), yes).is_done();
        let calls = w.headset.inside().calls.len();
        for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After, Moment::Silent].map(|m| (n, m))) {
            let w = begins();
            let (copy, now) = (copies(&w)[0].clone(), w.save());
            let earlier: Files = crate::files::below(&copy).unwrap().into_iter().filter(|f| f.components().count() > 1).map(|f| (f.to_string_lossy().replace('\\', "/"), crate::files::sha256_of(&fs::read(copy.join(&f)).unwrap()))).collect();
            w.headset.inside().pull_at = Some((n, moment));
            let first = w.job(from_pc(&copy), yes);
            assert!(w.has_his_save(&now), "call {n}, {moment:?}");
            w.headset.inside().cable_is_out = false;
            w.headset.inside().pull_at = None;
            let seen = w.looks();
            if seen.game == "unfinished" {
                w.does(Wanted::Install).is_done();
            } else if seen.save_waits {
                w.does(Wanted::SaveBack).is_done();
            } else if !first.done() {
                w.job(from_pc(&copy), yes).is_done();
            }
            w.is_clean();
            w.plays_with(&earlier);
        }
    }
}

/// The cable comes out while an earlier save goes into the original game. What is there then is a part of the one and of the other, and no save: nobody is asked
/// whether he wants that, it is not copied to this PC, and the next time the one is there that he has chosen. But when he has played with it he is asked.
#[test]
fn half_of_the_one_and_half_of_the_other() {
    let begins = || {
        let w = World::small();
        w.headset.inside().the_store_brings_it = true;
        let earlier = w.save();
        w.does(Wanted::CopySave).is_done();
        // He has a third profile now, and the second one not any more.
        let on = a_save().into_iter().filter(|(n, _)| !n.contains("Profile1")).map(|(n, b)| if n.contains("Profile") { let b = crate::pretend::saved(0, &format!("later {n}"), &[]); (n, b) } else { (n, b) }).collect();
        w.headset.inside().saves(&on);
        (w, earlier)
    };
    let (w, _) = begins();
    let folder = copies(&w).remove(0);
    w.headset.inside().calls.clear();
    w.job(from_pc(&folder), yes).is_done();
    let calls = w.headset.inside().calls.clone();
    let removes = calls.iter().position(|c| c.contains("rm -rf '/sdcard/Android/data")).unwrap() + 1;
    let last = calls.iter().rposition(|c| c.contains("cp -rf")).unwrap() + 1;
    for at in removes..=last + 1 {
        for moment in [Moment::Before, Moment::Middle, Moment::After] {
            for (goes_on, plays) in [(Wanted::SaveBack, false), (Wanted::SaveFromPc, false), (Wanted::SaveBack, true)] {
                let (w, earlier) = begins();
                let folder = copies(&w).remove(0);
                let now = w.save();
                w.headset.inside().calls.clear();
                w.headset.inside().pull_at = Some((at, moment));
                assert!(!w.job(from_pc(&folder), yes).done());
                {
                    let mut inside = w.headset.inside();
                    (inside.cable_is_out, inside.pull_at) = (false, None);
                    // A real cable can come out in the middle of a file.
                    let part = format!("{FILES}/SaveData/Profile0/footlong.base/PlayStats.json.gz");
                    if moment == Moment::Middle && let Some(f) = inside.storage.file(&part).filter(|f| earlier.get(&part[FILES.len() + 1..]) == Some(&f.sha256().to_string())) {
                        let half = f.bytes[..f.bytes.len() / 2].to_vec();
                        inside.puts(&part, &half);
                    }
                }
                assert!(w.looks().save_waits);
                if plays { w.headset.plays(); }
                let before = copies(&w).len();
                let told = if goes_on == Wanted::SaveBack { w.does(Wanted::SaveBack) } else { w.job(from_pc(&folder), yes) };
                assert_eq!((asks_which(told.is_done()), told.asked().len()), (plays, usize::from(plays)), "{at} {moment:?}: {}", told.story());
                w.is_clean();
                let there = w.save();
                assert!(earlier.iter().all(|(n, s)| there.get(n) == Some(s)) && there.keys().all(|n| earlier.contains_key(n) || n.starts_with("Vault/")), "{at} {moment:?}: {there:?}");
                assert!(is_on_this_pc(&w, &now) && is_on_this_pc(&w, &earlier));
                assert!(plays || copies(&w).len() == before, "a part of a save lies among the copies");
            }
        }
    }
}

/// An installation is cut off when the new copy is there and its data are not, or nobody may read them yet. He turns back, and that is cut off as well, before anything
/// has gone. The copy that is there can still not be played, and nobody says that it can.
#[test]
fn a_way_back_out_of_something_unfinished() {
    let w = World::small();
    w.headset.inside().calls.clear();
    w.does(Wanted::Install).is_done();
    let when_they_come = |w: &World| w.headset.inside().calls.iter().position(|c| c.contains("&& cp '/data/local/tmp") && c.contains("'/sdcard/Android/obb")).unwrap() + 1;
    let with_a_save = when_they_come(&w);
    let w = World::small();
    [format!("{FILES}/SaveData"), format!("{FILES}/Vault")].iter().for_each(|f| w.headset.inside().storage.remove(f));
    w.headset.inside().calls.clear();
    w.does(Wanted::Install).is_done();
    let without = when_they_come(&w);
    let all = ["the data are missing", "nobody may read them"].into_iter().flat_map(|what| [(what, true, true), (what, true, false), (what, false, true), (what, false, false)]);
    for (what, knows_the_apk, has_a_save) in all {
        let begins = || {
            let w = World::small();
            // Without a save nothing but the journal knows that there is something left to do.
            if !has_a_save { [format!("{FILES}/SaveData"), format!("{FILES}/Vault")].iter().for_each(|f| w.headset.inside().storage.remove(f)); }
            w.headset.inside().calls.clear();
            w.headset.inside().pull_at = Some((if has_a_save { with_a_save } else { without }, if what == "the data are missing" { Moment::Before } else { Moment::After }));
            assert!(!w.does(Wanted::Install).done());
            {
                let mut inside = w.headset.inside();
                (inside.cable_is_out, inside.pull_at) = (false, None);
            }
            let store = w.pc.places.store_apk(BUILD);
            if !knows_the_apk { fs::remove_file(store).unwrap(); }
            {
                let mut inside = w.headset.inside();
                (inside.the_store_brings_it, inside.in_the_store) = (true, BUILD);
                inside.calls.clear();
            }
            assert_eq!(w.looks().game, "unfinished", "{what}");
            w
        };
        let w = begins();
        w.headset.inside().calls.clear();
        w.does(Wanted::Restore).is_done();
        let goes = w.headset.inside().calls.iter().position(|c| c.contains("pm uninstall")).unwrap() + 1;
        for at in (1..=goes).filter(|n| n % 5 == 0 || n + 5 > goes) {
            for moment in [Moment::Before, Moment::After] {
                if (at, moment) == (goes, Moment::After) { continue }
                let w = begins();
                {
                    let mut inside = w.headset.inside();
                    inside.calls.clear();
                    inside.pull_at = Some((at, moment));
                }
                let told = w.does(Wanted::Restore);
                assert!(!told.done() && (at < 4 || !told.sentence().contains("as they were")), "{what} {at} {moment:?}: {}", told.sentence());
                {
                    let mut inside = w.headset.inside();
                    (inside.cable_is_out, inside.pull_at) = (false, None);
                }
                let seen = w.looks();
                assert_eq!(seen.game, "unfinished", "{what} {at} {moment:?}: {seen:?}");
                let told = w.does(if at % 2 == 0 { Wanted::Restore } else { Wanted::Install });
                // Without a save nobody has to wait until he has got the original game.
                if !knows_the_apk && !has_a_save && told.is_done().next() == "Install the game from your library in the headset." { continue }
                let start = w.headset.opens_and_quits();
                assert!(matches!(start, Start::Plays { .. }), "{what} {at} {moment:?}: {start:?}");
                w.is_clean();
            }
        }
    }
}

/// The headset says another sum once, just when his save gets its name: then it comes once more from this PC. When that arrives damaged as well he doesn't read that
/// it is ready.
#[test]
fn it_says_ready_only_when_something_lies_ready() {
    let w = World::modded();
    let folder = copies(&w).remove(0);
    let first = w.save();
    w.headset.plays();
    let now = w.save();
    const GETS_ITS_NAME: &str = "sha256sum '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.new/";
    w.headset.goes_wrong("sha256sum '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.part/", Fault::None);
    w.headset.goes_wrong("sha256sum '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.part/", Fault::WrongSum);
    w.headset.goes_wrong(GETS_ITS_NAME, Fault::WrongSum);
    let told = w.job(from_pc(&folder), yes);
    assert!(told.sentence().starts_with("A file arrived damaged on the headset and isn't used. Try again") && told.sentence().contains("as they were"), "{}", told.sentence());
    assert_eq!((w.looks().game, w.save()), ("modded", now));
    w.is_clean();
    w.headset.goes_wrong(GETS_ITS_NAME, Fault::WrongSum);
    w.job(from_pc(&folder), yes).is_done();
    w.is_clean();
    w.plays_with(&first);
}

/// A copy of the game from somewhere else: nothing is done with it, but his save does not go with it without a word.
#[test]
fn the_save_in_a_copy_from_somewhere_else() {
    let w = World::small();
    w.headset.inside().lay(apk::foreign());
    let save = w.save();
    let seen = w.looks();
    assert!(seen.game == "foreign" && seen.says.contains("First copy your save to this PC: it is deleted together with this copy."), "{}", seen.says);
    for wants in [Wanted::Install, Wanted::Restore, Wanted::SaveBack] {
        assert!(w.does(wants).sentence().contains("First copy your save"), "{wants:?}");
    }
    let told = w.does(Wanted::CopySave);
    assert!(told.is_done().next().contains("Now uninstall the game") && is_on_this_pc(&w, &save));
    // He does what he has read.
    w.headset.inside().takes_the_game_away();
    w.headset.installs_from_the_store(BUILD);
    w.headset.opens_and_quits();
    w.job(from_pc(&copies(&w)[0]), yes).is_done();
    w.plays_with(&save);

    let w = World::small();
    w.headset.inside().storage.remove(FILES);
    w.headset.inside().lay(apk::foreign());
    assert!(!w.looks().says.contains("save"));
    assert!(w.does(Wanted::CopySave).sentence().contains("There is no save"));
}

/// The question names the copies when the headset has no save, and there are some.
#[test]
fn no_save_on_the_headset_but_on_the_pc() {
    let w = World::small();
    w.does(Wanted::CopySave).is_done();
    w.headset.inside().storage.remove(FILES);
    assert!(w.does(Wanted::Install).is_done().asked()[0].contains("This PC has copies of earlier saves"));
    let w = World::small();
    w.headset.inside().storage.remove(FILES);
    assert!(!w.does(Wanted::Install).is_done().asked()[0].contains("copies of earlier saves"));
}

/// Of the data only names that the game knows count as missing in it.
#[test]
fn a_half_copy_is_not_taken_for_the_better_one() {
    let w = World::modded();
    w.headset.inside().puts(&format!("{DATA_COPY}/{DATA_FILE}"), b"the first bytes");
    assert_eq!(w.looks().game, "modded");
    w.is_clean();
    assert!(w.headset.inside().data_is_whole(DATA));
}
