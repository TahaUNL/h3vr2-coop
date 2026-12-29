//! Back to the original game, with the save.

use super::*;
use crate::game::{BUILD, Kind};
use crate::paths::{DATA, FILES, JOURNAL, LIBRARY, LOGS, MOD, WAITING_SAVE};
use crate::pretend::{Fault, Moment};

/// He has the original game again, whole, with this save in it, and can play.
fn is_back(w: &World, save: &BTreeMap<String, String>) {
    w.is_clean();
    let seen = w.looks();
    assert_eq!((seen.game, seen.save_waits), ("store", false), "{seen:?}");
    let inside = w.headset.inside();
    assert!(inside.data_is_whole(DATA));
    for gone in [LIBRARY, LOGS, WAITING_SAVE, JOURNAL] {
        assert!(!inside.storage.exists(gone), "still there: {gone}");
    }
    drop(inside);
    assert!(w.headset.opens_and_quits().with_a_save());
    assert_eq!(&w.save(), save);
}

#[test]
fn with_the_apk_that_this_pc_has_kept() {
    let w = World::modded();
    w.headset.inside().puts(&format!("{LOGS}/0001.log"), b"a log");
    let save = w.save();
    let told = w.does(Wanted::Restore);
    told.is_done();
    assert_eq!((told.asked().len(), told.waited()), (1, 2), "open it, and quit it");
    assert!(told.asked()[0].contains("Nothing has to be downloaded") && told.asked()[0].contains("3 files"), "{}", told.asked()[0]);
    assert!(matches!(told.events.last(), Some(Event::Done { open: Some("saves"), .. })));
    is_back(&w, &save);
    // The copies of his saves that the mod has put away stay.
    assert!(w.headset.inside().storage.below(MOD).iter().any(|p| p.contains("coop-restored-")));
}

/// Another PC, or the store has another build by now: he gets the game from his library.
#[test]
fn with_the_game_from_his_library() {
    let mut w = World::modded();
    let save = w.save();
    w.at_another_pc();
    w.headset.inside().the_store_brings_it = true;
    w.headset.inside().deeds.extend([Deed::Nothing, Deed::Install, Deed::Open, Deed::CloudSave, Deed::Quit]);
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked()[0].contains("you install the game from your library"));
    is_back(&w, &save);
}

/// He closes the window while it waits for him. The next time the page offers the last step, and that is all that is done, at any PC.
#[test]
fn the_last_step_another_day() {
    for another_pc in [false, true] {
        let mut w = World::modded();
        let save = w.save();
        // The window is closed in the middle of the waiting.
        let told = w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
        assert!(told.sentence().contains("Your save is safe, but it still has to be put into the original game"), "{}", told.sentence());
        assert!(w.has_his_save(&save));
        if another_pc {
            w.at_another_pc();
        }
        let seen = w.looks();
        assert_eq!((seen.game, seen.save_waits), ("store", true), "{seen:?}");
        // Meta's cloud has put an older save there by then.
        for deed in [Deed::Open, Deed::CloudSave, Deed::Quit] {
            w.headset.does(deed);
        }
        let told = w.does(Wanted::SaveBack);
        assert_eq!(told.is_done().waited(), 0);
        is_back(&w, &save);
        // The older one is on the PC.
        let older = BTreeMap::from([("SaveData/Profile0/footlong.base/Old.json.gz".to_string(), crate::files::sha256_of(b"an older one"))]);
        assert!(w.has_his_save(&older));
        assert!(w.does(Wanted::SaveBack).sentence().contains("No save is waiting"));
    }
}

#[test]
fn he_says_no() {
    let w = World::modded();
    let before = w.headset.inside().storage.contents("");
    let told = w.job(wanted(Wanted::Restore), |_| false);
    assert_eq!(told.sentence(), "Stopped. Your game and your save are as they were.");
    assert_eq!(w.headset.inside().storage.contents(""), before);
    w.is_clean();
}

#[test]
fn before_the_first_start_and_without_a_save() {
    // The save still waits for the mod. It is the one that comes back.
    let w = World::new();
    let save = w.save();
    w.does(Wanted::Install).is_done();
    w.does(Wanted::Restore).is_done();
    is_back(&w, &save);

    // There is none at all: then nobody has to open the game for it, and nothing is said about one, also when the cable comes out.
    for has_the_apk in [true, false] {
        let begins = || {
            let mut w = World::modded();
            w.headset.inside().storage.remove(FILES);
            if !has_the_apk {
                w.at_another_pc();
                w.headset.inside().the_store_brings_it = true;
            }
            w
        };
        let w = begins();
        let told = w.does(Wanted::Restore);
        assert_eq!(told.is_done().waited(), 0);
        assert!(told.asked()[0].contains("There is no save of this game on this headset"));
        w.is_clean();
        assert_eq!((w.looks().game, w.looks().save_waits), (if has_the_apk { "store" } else { "missing" }, false));
        for n in 1..=w.headset.inside().calls.len() {
            let w = begins();
            w.headset.inside().pull_at = Some((n, Moment::After));
            let told = w.does(Wanted::Restore);
            assert!(told.done() || !told.sentence().contains("Your save is safe"), "call {n}: {}", told.sentence());
            w.headset.inside().cable_is_out = false;
            w.headset.inside().pull_at = None;
            assert!(!w.looks().save_waits && !w.looks().says.contains("save"), "call {n}: {:?}", w.looks());
            if ["modded", "unfinished"].contains(&w.looks().game) {
                w.does(Wanted::Restore).is_done();
            }
            w.is_clean();
            assert_eq!(w.looks().game, if has_the_apk { "store" } else { "missing" }, "call {n}");
        }
    }
}

#[test]
fn others_have_the_game_too() {
    let w = World::modded();
    w.headset.inside().other_accounts = 1;
    let told = w.job(wanted(Wanted::Restore), |_| false);
    assert!(told.asked()[0].ends_with("The save of the other account will be deleted"), "{}", told.asked()[0]);
}

/// The headset has accepted the modded copy before the uninstall, and refuses it afterwards. The original game comes back, with data and save.
#[test]
fn out_of_an_installation_that_does_not_go() {
    for has_the_apk in [true, false] {
        let mut w = World::new();
        let save = w.save();
        w.headset.goes_wrong("pm install", Fault::None);
        for _ in 0..2 {
            w.headset.goes_wrong("pm install", Fault::Refuse("Failure [INSTALL_PARSE_FAILED_NO_CERTIFICATES: no certificates]"));
        }
        for _ in 0..2 {
            assert!(w.does(Wanted::Install).sentence().contains("press Back and choose \"Restore original game\""));
        }
        assert_eq!(w.looks().game, "unfinished");
        if !has_the_apk {
            w.at_another_pc();
            w.headset.inside().the_store_brings_it = true;
            w.headset.inside().deeds.extend([Deed::Install, Deed::Open, Deed::Quit]);
        }
        w.does(Wanted::Restore).is_done();
        is_back(&w, &save);
    }
}

/// An installation is cut off at every call from the uninstall on, and then he does not want it any more.
#[test]
fn out_of_an_installation_that_was_cut_off() {
    let w = World::small();
    w.does(Wanted::Install).is_done();
    let calls = w.headset.inside().calls.clone();
    let from = calls.iter().position(|c| c.contains("mv -f '/data/local/tmp/h3vr2-coop/journal.new'")).unwrap();
    for (n, moment) in (from..=calls.len()).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After].map(|m| (n, m))) {
        let w = World::small();
        let save = w.save();
        w.headset.inside().pull_at = Some((n, moment));
        w.does(Wanted::Install);
        w.headset.inside().cable_is_out = false;
        w.headset.inside().pull_at = None;
        if w.looks().game == "store" {
            continue; // nothing had been taken away yet
        }
        let told = w.does(Wanted::Restore);
        assert!(told.done(), "call {n}, {moment:?}: {}\n{}", calls[n - 1], told.story());
        is_back(&w, &save);
    }
}

/// He has gone back only halfway, and installs the mod again.
#[test]
fn and_the_mod_again() {
    let w = World::modded();
    let save = w.save();
    w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
    assert!(w.looks().save_waits);
    // He has not opened the original game: his save is the one that lies ready.
    let told = w.does(Wanted::Install);
    assert_eq!(told.is_done().asked().len(), 1);
    assert!(told.asked()[0].contains("Your save from") && told.asked()[0].contains("3 files"), "{}", told.asked()[0]);
    w.is_installed();
    w.plays_with(&save);
}

/// An installation was cut off, he has got the game from his library again, has begun to play, and does not want the mod any more.
#[test]
fn he_has_got_the_original_game_himself() {
    for earlier in [true, false] {
        let w = World::small();
        w.headset.goes_wrong("pm install", Fault::None);
        w.headset.goes_wrong("pm install", Fault::Refuse("adb is gone"));
        let before = w.save();
        assert!(!w.does(Wanted::Install).done());
        w.headset.installs_from_the_store(BUILD);
        w.headset.plays();
        let now = w.save();
        assert!(w.looks().says.contains("installed from the store again since"));
        let told = w.job(wanted(Wanted::Restore), if earlier { |e| matches!(e, Event::Ask { .. }) } else { |_| false });
        assert!(told.is_done().asked()[0].starts_with("Which save do you want to keep playing?"));
        assert!(w.has_his_save(&before) && w.has_his_save(&now));
        is_back(&w, if earlier { &before } else { &now });
    }
}

#[test]
fn the_original_game_is_there_already() {
    let w = World::new();
    w.headset.inside().puts(LIBRARY, b"left behind");
    let save = w.save();
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked().is_empty());
    is_back(&w, &save);
}

/// An APK on this PC that is not the store's, or of another build, is not used.
#[test]
fn a_kept_apk_that_is_not_the_right_one() {
    for wrong in [apk::foreign(), apk::store(200733), b"half a file".to_vec()] {
        let w = World::modded();
        fs::write(w.pc.places.store_apk(BUILD), wrong).unwrap();
        let told = w.job(wanted(Wanted::Restore), |_| false);
        assert!(told.asked()[0].contains("you install the game from your library"));
    }
    let w = World::modded();
    let there = crate::look::look(&crate::headset::Headset::connect(&w.pc.cable, &Report::quiet()).unwrap(), &w.pc).unwrap();
    assert_eq!(there.kind(), Some(Kind::Modded));
}
