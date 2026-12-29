//! What he loses by a yes. It stands in lines of their own, which the page shows large, and once below them how he keeps it. Whoever loses nothing sees no such line.

use super::after_his_try::*;
use super::older_version::{of_the_later_one, weeks_later, with_the_later_one};
use super::*;
use crate::game::BUILD;
use crate::paths::{DATA, FILES};
use crate::pretend::{Fault, in_the_vault, saved};

/// All questions, as the page gets them: "## " stands before a line about a whole save, "# " before one about something else that he loses. The folder of the copies is "<saves>".
fn read(w: &World, told: &Told) -> Vec<String> {
    let saves = crate::report::without_his_name(&w.pc.places.saves().display().to_string());
    told.events.iter().filter(|e| matches!(e, Event::Ask { .. })).map(|e| as_he_reads_it(e).replace(&saves, "<saves>")).collect()
}

fn as_he_reads_it(e: &Event) -> String {
    let e = serde_json::to_value(e).unwrap();
    let losses = e["losses"].as_array().cloned().unwrap_or_default();
    let mark = |n: usize| losses.iter().find(|l| l["line"] == n).map_or("", |l| if l["whole"] == true { "## " } else { "# " });
    e["text"].as_str().unwrap().lines().enumerate().map(|(n, line)| format!("{}{line}\n", mark(n))).collect()
}

/// The only question that comes. He stops there.
fn asked(w: &World, job: Job) -> String {
    let mut all = read(w, &w.job_until(job, |e| matches!(e, Event::Ask { .. })));
    assert_eq!(all.len(), 1, "{all:?}");
    all.remove(0)
}

fn exactly(what: &str, says: &str, lines: &[&str]) {
    assert_eq!(says.lines().collect::<Vec<_>>(), lines, "{what}");
}

const GOES: &str = "Version 20261221A of the game is removed, and version 20261115D with the mod is installed. This takes a few minutes.";
const KEPT: &str = "Your save of the newer version is kept whole, on the headset and on this PC, in <saves>: 5 files, checked. If you go back, you can have it back as it was.";
const ALONG: &str = "Your save comes along: money, level, stash, merchants and statistics.";
const ITEMS: &str = "# Items that only the newer version has will be lost.";
const NOT_ALL: &str = "If you don't want that, press Cancel.";

#[test]
fn a_whole_save() {
    // Nothing of it can be copied, on the way there and on the way back.
    let w = World::small();
    w.headset.inside().keeps_all_for_itself();
    let gone = ["## Your save will be deleted.", "It can't be copied, and nobody can bring it back. If you don't want that, press Cancel.", "You start from the beginning."];
    exactly("there", &asked(&w, wanted(Wanted::Install)), &[&["The copy from the store is removed and a modded copy of it is installed. This takes a few minutes."], &gone[..]].concat());
    let w = World::modded();
    w.headset.inside().keeps_all_for_itself();
    let back = asked(&w, wanted(Wanted::Restore));
    assert!(back.lines().skip(1).eq(gone), "{back}");

    // The older version can't open it. It is not deleted, so nobody says that.
    let w = with_the_later_one(&of_the_later_one(1));
    let kept = "The copy on this PC is in <saves>. If you go back to the newest version later, you can have it back.";
    exactly("it can't be opened", &asked(&w, down(&w)), &[GOES, "## You start from the beginning.", "This version can't open your save. A copy stays on the headset and on this PC. If you don't want that, press Cancel.", kept]);

    // Other accounts have it as well. How many they are stands there.
    for (others, what, why) in [
        (1, "## The save of the other account will be deleted.", "1 other account on this headset has the game too. It loses the game and its save. Nothing can copy that. If you don't want that, press Cancel."),
        (2, "## The saves of the other accounts will be deleted.", "2 other accounts on this headset have the game too. They lose the game and their saves. Nothing can copy those. If you don't want that, press Cancel."),
    ] {
        for (begins, wants) in [(World::small as fn() -> World, Wanted::Install), (World::modded, Wanted::Restore)] {
            let w = begins();
            w.headset.inside().other_accounts = others;
            let told = w.job(wanted(wants), no);
            let says = read(&w, &told).remove(0);
            // What he ticks is the same sentence, and no weaker one.
            assert!(told.asked()[0].ends_with(&format!("\n{}", what.trim_start_matches("## ").trim_end_matches('.'))), "{}", told.asked()[0]);
            assert!(says.lines().skip(1).take(2).eq([what, why]) && says.lines().nth(3).unwrap().starts_with("Your save is safe: "), "{says}");
        }
    }
}

#[test]
fn a_part_of_it() {
    let w = with_the_later_one(&of_the_newest(serde_json::Value::Null));
    exactly("the items", &asked(&w, down(&w)), &[GOES, ITEMS, "If you don't want to lose them, press Cancel.", ALONG, KEPT]);

    let w = with_the_later_one(&of_the_newest(a_run()));
    let run = ["# The run that you have saved will be lost.", "Finish it first if you want to keep it."];
    exactly("and the run", &asked(&w, down(&w)), &[GOES, ITEMS, run[0], run[1], "If you don't want to lose them, press Cancel.", ALONG, KEPT]);

    let mut save = of_the_newest(serde_json::Value::Null);
    save.insert("Vault/Objects/AK.json.gz".into(), in_the_vault("AK", 2));
    let w = with_the_later_one(&save);
    let changed = ["# Some of your things can come back changed, or not at all.", "The newer version has saved them in a new way."];
    exactly("and what is saved in a newer way", &asked(&w, down(&w)), &[GOES, ITEMS, changed[0], changed[1], "If you don't want to lose them, press Cancel.", ALONG, KEPT]);

    // The same game comes back, but a part of the save can't be copied.
    let w = World::small();
    w.headset.inside().keeps_a_part_for_itself();
    let says = asked(&w, wanted(Wanted::Install));
    let parts = ["# Parts of your save will be deleted.", "They can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), save slot 3. If you don't want to lose them, press Cancel."];
    assert!(says.lines().skip(1).take(2).eq(parts) && says.lines().nth(3).unwrap().starts_with("What can be copied of your save is safe: "), "{says}");

    // Things from a pre-order are in none of the files that come from this PC.
    let w = with_the_later_one(&of_the_newest(serde_json::Value::Null));
    w.headset.inside().puts(&format!("{DATA}/footlong.preorder_meta.hdog"), b"a hat");
    let order = ["# Things from your pre-order will be lost.", "This version doesn't have them."];
    exactly("and the pre-order", &asked(&w, down(&w)), &[GOES, ITEMS, order[0], order[1], "If you don't want to lose them, press Cancel.", ALONG, KEPT]);
}

/// The longest case: one block, the whole saves first, and only once how he keeps it.
#[test]
fn all_of_it_at_once() {
    let w = with_the_later_one(&{ let mut save = of_the_newest(a_run()); save.insert("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(0, "the first slot", &[])); save });
    w.headset.inside().keeps_a_part_for_itself();
    w.headset.inside().other_accounts = 2;
    let told = w.job(down(&w), no);
    exactly("all of it", &read(&w, &told)[0], &[
        GOES,
        "## The saves of the other accounts will be deleted.",
        "2 other accounts on this headset have the game too. They lose the game and their saves. Nothing can copy those.",
        ITEMS,
        "# Parts of your save will be deleted.",
        "They can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), save slot 3.",
        NOT_ALL,
        "What can be copied of your save comes along.",
        "What can be copied of your save of the newer version is kept, on the headset and on this PC, in <saves>: 2 files, checked. If you go back, you can have that back.",
    ]);
    assert!(told.asked()[0].ends_with("\nThe other accounts' saves and what can't be copied are lost"));
}

/// Two saves, and one of them is from a newer version: what is lost depends on which one he takes, and the way out has another name.
#[test]
fn one_of_two_saves() {
    let w = with_the_later_one(&of_the_newest(a_run()));
    lay_a_copy(&w, "2026-12-20 18.00.05", &plain(), Some("This save is from version 20261115D of the game, build 200522.\r\n"));
    let says = asked(&w, down(&w));
    let block = [
        "The one in the game now is from a newer version. If you take that one:", ITEMS, "# The run that you have saved will be lost.", "Finish it first if you want to keep it.",
        "If you don't want to lose them, take the other one, or press Stop.", "It is kept whole all the same. If you go back, you can have it back as it was.",
    ];
    assert!(says.lines().nth(1).unwrap().starts_with("Two saves can go along: ") && says.lines().skip(2).eq(block), "{says}");
    // What is so with either of them comes first, and the other one is no way around it.
    w.headset.inside().other_accounts = 1;
    let says = asked(&w, down(&w));
    assert!(says.lines().nth(2) == Some("## The save of the other account will be deleted.") && says.lines().skip(4).take(5).eq([&block[..4], &["If you don't want that, press Stop."]].concat()), "{says}");
}

/// Of two saves only one can be opened. The other one doesn't come along, and he reads which.
#[test]
fn one_of_two_that_does_not_come_along() {
    let w = with_the_later_one(&of_the_later_one(1));
    w.does(Wanted::CopySave).is_done();
    w.headset.inside().saves(&of_the_newest(serde_json::Value::Null));
    lay_the_copy_ready(&w, &of_the_later_one(1));
    let says = asked(&w, down(&w));
    let lines: Vec<&str> = says.lines().collect();
    assert!(lines[1] == "## Your earlier save doesn't come along." && lines[2].starts_with("It is from ") && lines[2].ends_with(". This version can't open it. A copy stays on the headset and on this PC."), "{says}");
    assert!(lines[3..].starts_with(&[ITEMS, NOT_ALL, "The save in the game now comes along: 5 files, checked."]) && lines.len() == 7, "{says}");
}

/// It waits for its first start in the game that is there.
fn lay_the_copy_ready(w: &World, save: &BTreeMap<String, Vec<u8>>) {
    let mut inside = w.headset.inside();
    for (name, bytes) in save {
        inside.puts(&format!("{}/{name}", crate::paths::WAITING_SAVE), bytes);
    }
    inside.puts(&format!("{}/ready", crate::paths::WAITING_SAVE), format!("2026-12-20_18.00.05\n{}\n\n200609 20261221A\n", save.len()).as_bytes());
}

/// Before the download, which can take an hour. Which version is meant stands there, because nothing has spoken of it yet.
#[test]
fn before_he_waits_for_a_download() {
    let first = "If you go on, version 20261115D of the game is downloaded first. You are asked once more before your headset is changed.";
    let hears = |save: &BTreeMap<String, Vec<u8>>, more: fn(&World)| {
        let w = with_the_later_one(save);
        more(&w);
        let Ok(h) = crate::headset::Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
        let (seen, others) = (crate::save::at_first_sight(&h, &w.pc.places, &Report::quiet()).unwrap(), h.other_accounts(true).unwrap().have_played);
        let (heard, own): (Arc<Mutex<Vec<String>>>, Arc<Mutex<Option<Report>>>) = Default::default();
        let (hears, answers) = (heard.clone(), own.clone());
        let r = Report::new(move |e| if matches!(e, Event::Ask { .. }) { hears.lock().unwrap().push(as_he_reads_it(&e)); answers.lock().unwrap().as_ref().unwrap().answer(true); });
        *own.lock().unwrap() = Some(r.clone());
        crate::question::before_the_download(seen, others, false, &r).unwrap();
        *own.lock().unwrap() = None;
        let all = heard.lock().unwrap().join("|");
        all
    };
    exactly("the run", &hears(&of_the_newest(a_run()), |_| ()), &[first, ITEMS, "# The run that you have saved will be lost.", "Finish it first if you want to keep it.", "If you don't want to lose them, press Cancel."]);
    exactly("it can't be opened", &hears(&of_the_later_one(1), |_| ()), &[first, "## You start from the beginning.", "This version can't open your save. A copy stays on the headset and on this PC. If you don't want that, press Cancel."]);
    exactly("nothing can be read", &hears(&of_the_later_one(0), |w| w.headset.inside().keeps_all_for_itself()), &[first, "## Your save will be deleted.", "It can't be copied, and nobody can bring it back. If you don't want that, press Cancel."]);
    assert_eq!(hears(&of_the_newest(serde_json::Value::Null), |_| ()), "", "of the items the first page has spoken");
}

/// The same from the button on: whatever he would lose he hears before he signs in and waits, and not after an hour. Also what the newer version has saved in a new way, and what he has got with a
/// pre-order.
#[test]
fn nothing_is_said_too_late() {
    use super::older_version::{fetches, from_meta};
    let changed = || { let mut save = of_the_newest(serde_json::Value::Null); save.insert("Vault/Objects/AK.json.gz".into(), in_the_vault("AK", 2)); save };
    let hat = |w: &World| w.headset.inside().puts(&format!("{DATA}/footlong.preorder_meta.hdog"), b"a hat");
    let (new_way, order) = (["# Some of your things can come back changed, or not at all.", "The newer version has saved them in a new way."], ["# Things from your pre-order will be lost.", "This version doesn't have them."]);
    let hears = |save: &BTreeMap<String, Vec<u8>>, with_a_hat: bool| {
        let mut w = with_the_later_one(save);
        if with_a_hat {
            hat(&w);
        }
        let it = fetches(&mut w, |_| ());
        let told = w.job(from_meta(), no);
        (read(&w, &told).remove(0), told.asked().remove(0), it.asked.load(Ordering::Relaxed))
    };
    let first = "If you go on, version 20261115D of the game is downloaded first. You are asked once more before your headset is changed.";
    let out = "If you don't want to lose them, press Cancel.";
    for (what, save, with_a_hat, lines) in [
        ("saved in a newer way", changed(), false, [&[first, ITEMS][..], &new_way, &[out]].concat()),
        ("a pre-order", of_the_newest(serde_json::Value::Null), true, [&[first, ITEMS][..], &order, &[out]].concat()),
        ("both", changed(), true, [&[first, ITEMS][..], &new_way, &order, &[out]].concat()),
        ("a pre-order, and no save", BTreeMap::new(), true, vec![first, order[0], "This version doesn't have them. If you don't want to lose them, press Cancel."]),
    ] {
        let (says, asked, fetched) = hears(&save, with_a_hat);
        assert!(asked.starts_with("Before you download\n") && fetched == 0, "{what}: {asked}");
        exactly(what, &says, &lines);
    }
}

/// He has got the original game himself, and nobody but the game can read the save in it. The one that waited takes its place: he reads that large, as with "Put an earlier one back".
#[test]
fn one_that_nobody_can_read_gives_way() {
    let w = World::small();
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("adb is gone"));
    assert!(!w.does(Wanted::Install).done());
    w.headset.installs_from_the_store(BUILD);
    w.headset.inside().keeps_all_for_itself();
    let says = asked(&w, wanted(Wanted::Restore));
    let lines: Vec<&str> = says.lines().collect();
    assert_eq!(lines[..3], ["What was laid ready for the mod is removed from the headset.", "## The save in the game now will be replaced.", "If you don't want that, press Cancel."], "{says}");
    assert!(lines[3].starts_with("Your save from ") && lines[4] == "This part of the save in the game now can't be copied: save slot 1. It stays on the headset, beside the save, until the game is exchanged." && lines.len() == 5, "{says}");
    // Nothing of it is deleted, so there is no box to tick.
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked()[0].ends_with(" until the game is exchanged.\n"), "{}", told.asked()[0]);
}

/// "Put an earlier one back": the save that is in the game goes, and it is as whole a save as any.
#[test]
fn another_save_takes_its_place() {
    for modded in [true, false] {
        let begins = || if modded { World::modded() } else { World::small() };
        let w = begins();
        let plain = lay_a_copy(&w, "2026-12-20 18.00.05", &plain(), Some("This save is from version 20261115D of the game, build 200522.\r\n"));
        let (first, now) = ("takes the place of the one in the game.", "## The save in the game now will be replaced.");
        let says = asked(&w, from_pc(&plain));
        let lines: Vec<&str> = says.lines().collect();
        assert!(lines.len() == 3 && lines[0].starts_with("The save from 20 Dec 2026, 18:00, from version 20261115D, ") && lines[0].ends_with(first), "{says}");
        assert_eq!(lines[1..], [now, "A copy of it is on this PC, in <saves>. If you don't want that, press Cancel."]);

        let newer = lay_a_copy(&w, "2026-12-26 15.53.00", &of_the_newest(a_run()), Some("This save is from version 20261221A of the game, build 200609.\r\n"));
        let says = asked(&w, from_pc(&newer));
        assert!(says.lines().skip(1).eq([now, "A copy of it is on this PC, in <saves>.", ITEMS, "# The run that was saved in it will be lost.", "Only the newer version can go on with it.", NOT_ALL, "The copy on this PC that you put back stays as it is."]), "{says}");

        // The same one once more, or none in the game: nothing is lost.
        let w = begins();
        w.does(Wanted::CopySave).is_done();
        let copy = the_copies(&w).into_iter().find(|c| is_copy(c, &w.save())).unwrap();
        let says = asked(&w, from_pc(&copy));
        assert!(says.lines().count() == 1 && says.trim_end().ends_with("is the one that is in the game now."), "{says}");
        w.headset.inside().storage.remove(FILES);
        let says = asked(&w, from_pc(&copy));
        assert!(says.lines().count() == 1 && says.trim_end().ends_with("goes into the game."), "{says}");
    }
}

/// Whoever loses nothing sees no large line, also on the way back and when it goes on.
#[test]
fn nothing_is_lost() {
    let cut_off = || { let w = World::small(); w.headset.goes_wrong("pm install", Fault::None); w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out")); assert!(!w.does(Wanted::Install).done()); w };
    let two_saves = || { let w = cut_off(); w.headset.installs_from_the_store(BUILD); w.headset.plays(); w };
    let old = || { let w = World::small(); w.headset.installs_from_the_store(crate::pretend::apk::EARLIER); w };
    for (what, w, wants) in [("there", World::small(), Wanted::Install), ("back", World::modded(), Wanted::Restore), ("back, and two saves", weeks_later(), Wanted::Restore), ("two saves", two_saves(), Wanted::Install), ("an older version", old(), Wanted::Install)] {
        let told = w.job(wanted(wants), no);
        assert!(!told.asked().is_empty(), "{what}");
        for says in read(&w, &told) {
            assert!(!says.contains("# ") && !says.contains("If you don't want"), "{what}: {says}");
        }
    }
}
