//! The headset has no game. Whoever has never had it there buys it and installs it first: nothing is installed, fetched or asked. What this program has begun itself goes on all the same.

use super::cut_off::{ANOTHER_PC, NOTHING, at_every_call};
use super::older_version::{cut_off_and_nothing_lies_ready, fetches, from_meta, has_the_older_one, his_folder, it_goes_on_with_his_folder, lies_in, of_the_later_one, with_the_later_one, without_a_game, yes};
use super::*;
use crate::game::BUILD;
use crate::paths::SAVE_ON_ITS_WAY;
use crate::pretend::Moment;
use std::sync::atomic::Ordering;

const FIRST: &str = "H3VR2 isn't on this headset. Buy the game in the Meta store and install it on your headset first.";

/// No way leads to an installation: not the button, not a folder with the right version, not Meta, and not a version that is on this PC already.
#[test]
fn nothing_is_installed() {
    for is_here in [false, true] {
        let mut w = without_a_game();
        let it = fetches(&mut w, |_| ());
        it.is_here.store(is_here, Ordering::Relaxed);
        let seen = w.looks();
        assert_eq!((seen.game, &seen.says[..], seen.older), ("missing", &format!("{FIRST} This page goes on by itself when it is there.")[..], None));
        let before = w.headset.inside().storage.contents("");
        for job in [wanted(Wanted::Install), from_meta(), Job { folder: Some(his_folder(&w).display().to_string()), ..wanted(Wanted::Install) }] {
            let told = w.job(job, |_| panic!("nothing is asked"));
            assert_eq!(told.sentence(), FIRST);
            assert!(matches!(told.events.last(), Some(Event::Failed { again: false, .. })) && !told.events.iter().any(|e| matches!(e, Event::Plan { .. })), "{}", told.story());
        }
        assert!(w.headset.inside().storage.contents("") == before && it.asked.load(Ordering::Relaxed) == 0);
        w.is_clean();
    }
}

/// He installs it from the store, and everything is as ever.
#[test]
fn when_it_is_there() {
    let w = without_a_game();
    w.looks();
    w.headset.installs_from_the_store(BUILD);
    assert_eq!((w.looks().game, w.looks().says), ("store", String::new()));
    w.does(Wanted::Install).is_done();
    w.is_installed();
}

/// It was there when he began, and is gone when the files have come. Or another headset is on the cable then, which has never had it.
#[test]
fn gone_while_it_was_fetched() {
    let mut w = with_the_later_one(&of_the_later_one(0));
    let it = fetches(&mut w, |h| h.inside().takes_the_game_away());
    let told = w.job(from_meta(), yes);
    assert_eq!(told.sentence(), format!("{FIRST} Nothing on your headset has changed. What was downloaded stays on this PC."));
    assert!(told.asked().is_empty() && !it.is_done.load(Ordering::Relaxed) && !w.headset.inside().calls.iter().any(|c| c.contains("pm install")), "{}", told.story());
    w.is_clean();
}

/// Files for a PC need no headset, and so no game on one.
#[test]
fn files_all_the_same() {
    let w = without_a_game();
    let target = w.folder.0.join("made");
    w.job(Job { target: target.display().to_string(), folder: Some(his_folder(&w).display().to_string()), ..wanted(Wanted::Files) }, yes).is_done();
    assert!(target.join("com.rustltd.h3vr2-coop.apk").is_file());
}

/// An installation of ours was cut off when the old game was away already, and nothing of it lies ready any more. That goes on, out of a folder too, with what it is called then; and at every call the
/// cable can come out once more, and he can go to another PC.
#[test]
fn what_was_begun_here_goes_on() {
    let w = cut_off_and_nothing_lies_ready();
    let (seen, save) = (w.looks(), lies_in(&w, SAVE_ON_ITS_WAY));
    assert!(seen.game == "unfinished" && !save.is_empty() && seen.older.is_some_and(|o| o.text == "The game isn't on this headset. The installer can get version 20261115D, for which this mod is made."), "{}", seen.says);
    let told = it_goes_on_with_his_folder(&w);
    let question = &told.is_done().asked()[0];
    assert!(question.starts_with("Finish the installation now?\nVersion 20261115D with the mod is installed. This takes a few minutes.\nYour save from ") && question.contains(" is safe: "), "{question}");
    has_the_older_one(&w);
    w.plays_with(&save);
    // The save is gone from the headset as well. It was begun at this PC, so this one has it.
    let w = cut_off_and_nothing_lies_ready();
    w.headset.inside().storage.remove(SAVE_ON_ITS_WAY);
    assert!(it_goes_on_with_his_folder(&w).is_done().asked()[0].contains(" is safe: "));

    for between in [NOTHING, ANOTHER_PC] {
        at_every_call(super::cut_off::Story { begins: cut_off_and_nothing_lies_ready, save: |w| lies_in(w, SAVE_ON_ITS_WAY), goes: it_goes_on_with_his_folder, ends: |w, save| { has_the_older_one(w); w.plays_with(save); } }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// Whoever is sent to his library reads the same words everywhere.
#[test]
fn from_the_library_in_one_wording() {
    let sources = [include_str!("../create.rs"), include_str!("../exchange.rs"), include_str!("../install.rs"), include_str!("../job.rs"), include_str!("../look.rs"), include_str!("../restore.rs")];
    let mut times = 0;
    for source in sources {
        for (at, _) in source.match_indices("from your library") {
            let (before, behind) = (&source[..at], &source[at + "from your library".len()..]);
            let line = before.rsplit('\n').next().unwrap();
            // To open it, and to get a newer one, is something else.
            if before.ends_with("open {} ") || before.ends_with("Get the newest version ") {
                continue;
            }
            assert!((before.ends_with("nstall the game ")) && behind.starts_with(" in the headset"), "{line}from your library{}", behind.lines().next().unwrap());
            times += 1;
        }
    }
    assert_eq!(times, 8);
}
