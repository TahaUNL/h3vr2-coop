//! What the page sees of a headset, whatever state it is in.

use super::*;
use crate::journal::{Journal, What};
use crate::paths::{JOURNAL, WORK};
use crate::pretend::{Connected, Fault, Moment};
use std::time::Instant;

#[test]
fn every_kind_of_connection() {
    let w = World::new();
    let cases = [
        (Connected::Nothing, "none"),
        (Connected::Unauthorized, "asks"),
        (Connected::Offline, "silent"),
        (Connected::TwoHeadsets, "several"),
        (Connected::PhoneOnly, "none"),
        (Connected::PhoneFirst, "asks"),
        (Connected::Starting, "silent"),
        (Connected::Headset, "there"),
        (Connected::PhoneToo, "there"),
        (Connected::Twice, "there"),
    ];
    for (connected, headset) in cases {
        w.headset.inside().connected = connected;
        w.headset.inside().calls.clear();
        let seen = w.looks();
        assert_eq!(seen.headset, headset, "{connected:?}: {seen:?}");
        assert_eq!(seen.says.is_empty(), headset == "there", "{connected:?}: {seen:?}");
        assert!(!format!("{seen:?}").contains("PRETEND0"));
        if headset != "there" {
            let told = w.does(Wanted::Install);
            assert!(!told.done() && !told.sentence().is_empty(), "{connected:?}");
            assert!(!w.headset.inside().calls.iter().any(|c| c.contains("push") || c.contains("rm ") || c.contains("pm install")), "{connected:?}");
        }
    }
    assert!(w.does(Wanted::Install).is_done().all().contains("Quest 3"));
}

/// To look changes nothing, neither on the headset nor on the PC.
#[test]
fn to_look_changes_nothing() {
    let w = World::new();
    let before = w.headset.inside().storage.contents("");
    let seen = w.looks();
    assert_eq!((seen.headset, seen.game, &seen.model[..], seen.build, seen.known, seen.the_mod, &seen.name[..], seen.tailscale.is_some(), seen.save_waits), ("there", "store", "Quest 3", Some(200522), true, None, "", true, false));
    assert_eq!(w.headset.inside().storage.contents(""), before);
    assert!(!w.pc.places.saves().exists() && !w.pc.places.store_apk(200522).exists());
    // The game's APK comes to the PC once, not every other second.
    for _ in 0..3 {
        w.looks();
    }
    assert_eq!(w.headset.inside().calls.iter().filter(|c| c.starts_with("pull")).count(), 1);
}

#[test]
fn every_state_of_the_game() {
    let w = World::new();
    w.headset.inside().takes_the_game_away();
    let seen = w.looks();
    assert_eq!((seen.game, seen.build), ("missing", None));
    assert!(seen.says.contains("Buy the game in the Meta store and install it on your headset first."));

    let w = World::modded();
    let seen = w.looks();
    assert_eq!((seen.game, seen.says.is_empty(), seen.save_waits), ("modded", true, false));
    // The cable had come out before an earlier work could put away its things: whoever looks next does it.
    for w in [World::new(), World::modded()] {
        w.headset.inside().puts(&format!("{WORK}/obb/{}", crate::game::DATA_FILE), b"half of it");
        assert!(["store", "modded"].contains(&w.looks().game));
        w.is_clean();
    }

    // A journal of a program that is newer than this one.
    w.headset.inside().puts(JOURNAL, b"{\"what\": \"fly\"}");
    let seen = w.looks();
    assert!(seen.says.contains("newer version of this program"), "{seen:?}");
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("newer version of this program"));
    assert!(w.headset.inside().storage.exists(JOURNAL), "and it is not thrown away");
}

/// "Your save and settings stay." stands on the first page only when that is so: of a save in which something can't be copied he hears in the question that it is deleted. That is looked at once, and
/// again after each work.
#[test]
fn a_save_that_can_not_stay() {
    let is_closed = |w: &World| serde_json::to_value(w.looks()).unwrap()["closed"] == true;
    for keeps in [|w: &World| w.headset.inside().keeps_a_part_for_itself(), |w: &World| w.headset.inside().keeps_all_for_itself()] {
        let w = World::small();
        keeps(&w);
        assert!(is_closed(&w));
        // With the mod nothing is exchanged: there it does stay.
        let w = World::modded();
        keeps(&w);
        assert!(!is_closed(&w));
    }
    let w = World::small();
    assert!(!is_closed(&w));
    let asks = |w: &World| { let from = w.headset.inside().calls.len(); w.looks(); w.headset.inside().calls.len() - from };
    let usual = asks(&w);
    w.headset.inside().keeps_a_part_for_itself();
    assert!(!is_closed(&w) && asks(&w) == usual, "not every other second");
    assert!(!w.job(wanted(Wanted::Install), |_| false).done());
    crate::look::seen_after_a_work(&w.pc);
    assert!(is_closed(&w));
}

/// Whether there is a journal has to be certain: without one everything in that folder may be thrown away.
#[test]
fn a_journal_that_cannot_be_read() {
    let w = World::new();
    w.headset.inside().puts(&format!("{WORK}/obb/data"), b"the only copy");
    let j = Journal { what: What::Install, was: "/data/app/gone".into(), build: Some(1), apk: None, save: None, save_is_an_earlier_one: false, data: Vec::new(), was_unfinished: false, gives_way: None, the_other_is_settled: false };
    w.headset.inside().puts(JOURNAL, serde_json::to_string(&j).unwrap().as_bytes());
    w.headset.goes_wrong("cat /data/local/tmp/h3vr2-coop/journal", Fault::Unreadable("/data/local/tmp/h3vr2-coop/journal"));
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("can't be read"), "{}", told.sentence());
    assert!(w.headset.inside().storage.exists(&format!("{WORK}/obb/data")));
}

/// A call that never comes back is given up, and somebody else gets his turn.
#[test]
fn a_call_that_never_comes_back() {
    let mut w = World::new();
    w.pc.cable.patience = std::time::Duration::from_millis(300);
    w.headset.goes_wrong("getprop", Fault::Hang);
    let begun = Instant::now();
    assert_eq!(w.looks().headset, "silent");
    assert!(begun.elapsed().as_secs() < 10);
    assert_eq!(w.looks().headset, "there");
}

#[test]
fn the_cable_comes_out_while_somebody_looks() {
    let w = World::modded();
    let whole = w.looks();
    let calls = w.headset.inside().calls.len();
    for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::After, Moment::Silent].map(|m| (n, m))) {
        let w = World::modded();
        w.headset.inside().pull_at = Some((n, moment));
        let seen = w.looks();
        assert!(["none", "silent"].contains(&seen.headset), "call {n}, {moment:?}: {seen:?}");
        w.headset.inside().cable_is_out = false;
        assert_eq!(w.looks(), whole);
    }
}

/// While nobody has pressed anything there is no button for "try again" on the pad: the page looks by itself.
#[test]
fn it_goes_on_by_itself() {
    let says = |prepare: &dyn Fn(&World)| {
        let w = World::new();
        prepare(&w);
        let seen = w.looks();
        assert_eq!(seen.headset, "silent");
        assert!(!seen.says.to_lowercase().contains("try again"), "{}", seen.says);
        seen.says
    };
    assert_eq!(says(&|w| w.headset.inside().connected = Connected::Starting), "The headset is still starting. Wait a moment. This goes on by itself.");
    assert_eq!(says(&|w| w.headset.goes_wrong("^pull .*base.apk", Fault::Corrupt)), "The game's APK arrived damaged on this PC. This is tried again by itself. If it stays like that, take another cable.");
    assert_eq!(says(&|w| w.headset.goes_wrong("sha256sum .*base.apk", Fault::Refuse("sha256sum: I/O error"))), "The game's APK can't be read on the headset. Restart the headset. This goes on by itself.");
    // Whoever has pressed a button presses it again.
    let w = World::new();
    w.headset.inside().connected = Connected::Starting;
    assert_eq!(w.does(Wanted::Install).sentence(), "The headset is still starting. Wait a moment and try again.");
}
