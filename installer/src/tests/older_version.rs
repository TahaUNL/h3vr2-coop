//! The mod needs one version of the game, and the headset has another one. What the later version has written is the player's as well: it comes back when he
//! is at a later version again, it never gets into the older one if that could not open it, and nobody loses it on the way.

use super::cut_off::{ANOTHER_PC, NOTHING, OPENS, Story, at_every_call};
use super::*;
use crate::exchange;
use crate::game::{BUILD, DATA_FILE, Edition};
use crate::headset::{Headset, Others};
use crate::journal::{Journal, What};
use crate::look::Fetched;
use crate::paths::{DATA, DATA_BEING_SENT, DATA_COPY, FILES, JOURNAL, MOD, MODDED_APK, SAVE_NEWER, SAVE_ON_ITS_WAY, WAITING_SAVE, WORK};
use crate::pretend::apk::{EARLIER, LATER};
use crate::pretend::{Connected, Fault, Moment, data_of, in_the_vault, saved};
use crate::report::{Step, Stop};
use crate::save::{self, Fits, Rank, Save};
use crate::source::Fetches;
use std::sync::atomic::AtomicBool;

type Bytes = BTreeMap<String, Vec<u8>>;
type Files = BTreeMap<String, String>;

const X: &str = "version 20261221A";
/// When the save was copied that lies aside.
const ID: &str = "2026-11-30_20.05.00";

pub(super) fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

/// He wants the save in the game, and to go on.
pub(super) fn the_one_in_the_game(e: &Event) -> bool {
    matches!(e, Event::Ask { title, .. } if !title.starts_with("Which save"))
}

pub(super) fn asks_which(told: &Told) -> bool {
    told.asked().iter().any(|q| q.starts_with("Which save do you want to keep playing?\n"))
}

pub(super) fn sums(save: &Bytes) -> Files {
    save.iter().map(|(n, b)| (n.clone(), crate::files::sha256_of(b))).collect()
}

/// What the later version has written. `way`: how its files are saved; the older one opens only 0.
pub(super) fn of_the_later_one(way: u32) -> Bytes {
    BTreeMap::from([
        ("SaveData/Profile0/footlong.base/Inventory.json.gz".into(), saved(way, "his stash, with a new gun in it", &[0, 0])),
        ("SaveData/Profile0/footlong.base/PlayStats.json.gz".into(), saved(0, "many evenings", &[])),
        ("Vault/Objects/Keleş it's new.json.gz".into(), in_the_vault("a new gun", 0)),
    ])
}

/// The game is modded and of the version that the mod needs, as if it had taken the place of a later one some weeks ago: his save from that lies aside. The store
/// has the later one.
pub(super) fn weeks_later() -> World {
    let w = World::modded();
    lies_aside(&w, &of_the_later_one(1));
    w.headset.inside().the_store_brings_it = true;
    w.headset.inside().in_the_store = LATER;
    w
}

/// It was copied to a PC then, but nobody knows to which.
fn lies_aside(w: &World, save: &Bytes) {
    let mut inside = w.headset.inside();
    for (name, bytes) in save {
        inside.puts(&format!("{SAVE_NEWER}/{name}"), bytes);
    }
    inside.puts(&format!("{SAVE_NEWER}/ready"), format!("{ID}\n{}\n\n{LATER} 20261221A\n", save.len()).as_bytes());
    let elsewhere = w.folder.0.join("another PC").join(ID);
    for (name, bytes) in save {
        fs::create_dir_all(elsewhere.join(name).parent().unwrap()).unwrap();
        fs::write(elsewhere.join(name), bytes).unwrap();
    }
    inside.pcs.push(w.folder.0.join("another PC"));
}

/// The files of the save that lies in this folder of the headset.
pub(super) fn lies_in(w: &World, folder: &str) -> Files {
    let mut all = w.headset.inside().storage.contents(folder);
    all.remove("ready");
    all
}

/// Is this one still somewhere in the folder of the mod, under a name for which nobody looks?
pub(super) fn is_put_aside(w: &World, save: &Files) -> bool {
    let inside = w.headset.inside();
    let names: std::collections::BTreeSet<String> = inside.storage.below(MOD).iter().filter_map(|p| p[MOD.len() + 1..].split('/').next().filter(|n| n.starts_with("coop-restore-old-")).map(String::from)).collect();
    names.iter().any(|n| {
        let mut there = inside.storage.contents(&format!("{MOD}/{n}"));
        there.remove("ready");
        there == *save
    })
}

fn the_copies(w: &World) -> Vec<PathBuf> {
    fs::read_dir(w.pc.places.saves()).into_iter().flatten().flatten().map(|e| e.path()).collect()
}

/// This PC has a copy of it, which says from which version it is.
fn is_on_this_pc(w: &World, save: &Files, of: &str) -> bool {
    the_copies(w).iter().any(|c| is_copy(c, save) && fs::read_to_string(c.join("game-version.txt")).is_ok_and(|text| text.contains(of)))
}

/// The original game is there, in this version, and can be played.
fn is_back(w: &World, build: u32) {
    w.is_clean();
    let seen = w.looks();
    assert_eq!((seen.game, seen.build, seen.save_waits), ("store", Some(build), false), "{seen:?}");
    assert!(w.headset.inside().data_is_whole(DATA));
}

// -------------------------------------------------------------------- the way back

/// Weeks after the older version has come he goes back. The newest version comes, although this PC has kept the older one, and he is asked which save he wants.
#[test]
fn back_to_the_newest_version() {
    for at_another_pc in [false, true] {
        for wants_the_earlier_one in [true, false] {
            let mut w = weeks_later();
            let (now, before) = (w.save(), sums(&of_the_later_one(1)));
            if at_another_pc {
                w.at_another_pc();
            }
            let told = w.job(wanted(Wanted::Restore), if wants_the_earlier_one { yes } else { the_one_in_the_game });
            let story = told.story();
            assert!(told.done() && told.asked().len() == 1 && asks_which(&told), "{story}");
            let question = &told.asked()[0];
            assert!(question.contains(&format!("There are two saves: one from 30 Nov 2026, 20:05, from {X}, and the one in the game now. Which one do you want to keep playing? Both stay on this PC")), "{question}");
            assert!(question.contains("Then you install the game from your library"), "{question}");
            assert!(is_on_this_pc(&w, &before, "version 20261221A") && is_on_this_pc(&w, &now, "version 20261115D"), "{story}");
            is_back(&w, LATER);
            w.plays_with(if wants_the_earlier_one { &before } else { &now });
            // Nobody asks about it again, and nobody has thrown it away.
            assert!(!w.headset.inside().storage.exists(SAVE_NEWER) && is_put_aside(&w, &before), "{story}");
            assert!(!asks_which(w.does(Wanted::Install).is_done()));
        }
    }
}

/// Without a save of a later version the kept one comes back as ever. A copy of a later save on this PC can be another person's, and is not offered.
#[test]
fn nobody_elses_save_is_offered() {
    let w = World::modded();
    let save = w.save();
    let theirs = w.pc.places.saves().join("2026-11-30 20.05.00");
    for (name, bytes) in of_the_later_one(0) {
        fs::create_dir_all(theirs.join(&name).parent().unwrap()).unwrap();
        fs::write(theirs.join(&name), bytes).unwrap();
    }
    fs::write(theirs.join("game-version.txt"), "This save is from version 20261221A of the game, build 200609.\r\n").unwrap();
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked().len() == 1 && !asks_which(&told) && told.asked()[0].contains("Nothing has to be downloaded"), "{}", told.story());
    is_back(&w, BUILD);
    w.plays_with(&save);
}

/// He has not played since, or has no save in the older version: the one that lies aside is the only one.
#[test]
fn only_the_one_that_lies_aside() {
    let w = weeks_later();
    w.headset.inside().storage.remove(FILES);
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked()[0].contains("Your save from 30 Nov 2026, 20:05 is safe: 3 files, checked."), "{}", told.asked()[0]);
    is_back(&w, LATER);
    w.plays_with(&sums(&of_the_later_one(1)));
}

/// An older version was on its way when the cable came out, and his save could not go into that: no journal knows of it. He turns back, or has got the newest version
/// from his library since.
fn cut_off_without_the_save() -> World {
    let w = World::small();
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    let mut inside = w.headset.inside();
    let j = Journal::read(&String::from_utf8_lossy(&inside.storage.file(JOURNAL).unwrap().bytes)).ok().flatten().unwrap();
    inside.puts(JOURNAL, serde_json::to_string(&Journal { save: None, ..j }).unwrap().as_bytes());
    inside.storage.remove(SAVE_ON_ITS_WAY);
    (inside.the_store_brings_it, inside.in_the_store) = (true, LATER);
    drop(inside);
    lies_aside(&w, &of_the_later_one(1));
    w.headset.inside().calls.clear();
    w
}

fn aside(_: &World) -> Files {
    sums(&of_the_later_one(1))
}

fn goes_back(w: &World) -> Told {
    w.does(if w.looks().save_waits { Wanted::SaveBack } else { Wanted::Restore })
}

fn back_with_it() -> Story {
    Story {
        begins: weeks_later,
        save: aside,
        goes: goes_back,
        ends: |w, save| {
            is_back(w, LATER);
            w.plays_with(save);
            assert!(!w.headset.inside().storage.exists(SAVE_NEWER), "it would be offered once more");
        },
    }
}

#[test]
fn turned_back_in_the_middle() {
    let w = cut_off_without_the_save();
    let told = w.does(Wanted::Restore);
    assert!(!told.is_done().all().contains("There was no save to put back"), "{}", told.story());
    (back_with_it().ends)(&w, &aside(&w));
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(Story { begins: cut_off_without_the_save, ..back_with_it() }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

#[test]
fn the_cable_comes_out_on_the_way_back_to_the_newest_version() {
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(back_with_it(), &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// He has got the newest version from his library, has begun to play, and stays with it. With a journal of what was cut off, and without one: he has uninstalled
/// the modded game himself.
#[test]
fn he_stays_with_the_newest_version() {
    for (begins, has_a_journal) in [(cut_off_without_the_save as fn() -> World, true), (weeks_later, false)] {
        for wants_the_earlier_one in [true, false] {
            let w = begins();
            w.headset.installs_from_the_store(LATER);
            w.headset.plays();
            let (now, before) = (w.save(), sums(&of_the_later_one(1)));
            assert_eq!(w.looks().game, if has_a_journal { "unfinished" } else { "store" });
            let told = w.job(wanted(Wanted::Restore), if wants_the_earlier_one { yes } else { the_one_in_the_game });
            assert!(asks_which(told.is_done()), "{}", told.story());
            is_back(&w, LATER);
            w.plays_with(if wants_the_earlier_one { &before } else { &now });
            assert!(!w.headset.inside().storage.exists(SAVE_NEWER) && is_put_aside(&w, &before));
        }
        // The version that is there is an older one all the same. Nothing is said of a save that it could not open, and that stays where it is.
        let w = begins();
        w.headset.installs_from_the_store(BUILD);
        w.headset.plays();
        let now = w.save();
        assert!(!asks_which(w.does(Wanted::Restore).is_done()));
        assert_eq!(lies_in(&w, SAVE_NEWER), sums(&of_the_later_one(1)));
        w.plays_with(&now);
    }
}

/// The modded game goes, and what comes from the library is, for whatever reason, not the version that has written his save. It is not put into that.
#[test]
fn never_into_an_older_version() {
    let w = weeks_later();
    w.headset.inside().in_the_store = BUILD;
    let told = w.does(Wanted::Restore);
    assert!(
        told.sentence().starts_with(&format!("The game on your headset is version 20261115D, and your save is from {X}. It stays on the headset and on this PC. Get the newest version from your library in the headset and try again.")),
        "{}",
        told.sentence()
    );
    assert!(matches!(told.events.last(), Some(Event::Failed { again: true, .. })));
    assert!(w.headset.inside().written_into_the_game.is_empty() && w.has_his_save(&aside(&w)));
    // The next time he hears it at once, and does not have to open the game for that.
    let told = w.does(Wanted::SaveBack);
    assert!(told.sentence().starts_with("The game on your headset is version 20261115D") && told.waited() == 0, "{}", told.story());
    w.headset.installs_from_the_store(LATER);
    assert!(w.looks().save_waits);
    w.does(Wanted::SaveBack).is_done();
    is_back(&w, LATER);
    w.plays_with(&aside(&w));
}

/// He installs the mod again after he has got the newest version himself: he is asked which of the two goes along.
#[test]
fn installing_once_more() {
    for wants_the_earlier_one in [true, false] {
        let w = weeks_later();
        w.headset.installs_from_the_store(LATER);
        w.headset.plays();
        let (now, before) = (w.save(), sums(&of_the_later_one(1)));
        let told = w.job(wanted(Wanted::Install), if wants_the_earlier_one { yes } else { the_one_in_the_game });
        assert!(asks_which(told.is_done()), "{}", told.story());
        w.is_installed();
        w.plays_with(if wants_the_earlier_one { &before } else { &now });
    }
}

/// An installation without his save goes on at another PC. The last page says where that is, and it is so.
#[test]
fn what_he_reads_when_his_save_stays_behind() {
    let mut w = cut_off_without_the_save();
    w.at_another_pc();
    let told = w.does(Wanted::Install);
    assert!(told.is_done().next().contains(&format!("You start from the beginning. Your save from {X} is safe on the headset and on this PC.")), "{}", told.next());
    assert!(!told.next().contains("Your save is put back when"));
    assert!(is_on_this_pc(&w, &aside(&w), "build 200609") && lies_in(&w, SAVE_NEWER) == aside(&w));
    w.is_installed();
    // When this PC can't take it nothing has to wait for that.
    let w = cut_off_without_the_save();
    fs::remove_dir_all(w.pc.places.saves()).unwrap();
    fs::write(w.pc.places.saves(), "no folder").unwrap();
    let told = w.does(Wanted::Install);
    assert!(told.is_done().next().contains(&format!("Your save from {X} is safe on the headset.")), "{}", told.next());
}

// -------------------------------------------------------------------- what lies aside

fn copy_of(w: &World, name: &str, save: &Bytes, of: Option<u32>) -> Save {
    let folder = w.folder.0.join(name);
    for (file, bytes) in save {
        fs::create_dir_all(folder.join(file).parent().unwrap()).unwrap();
        fs::write(folder.join(file), bytes).unwrap();
    }
    w.headset.inside().pcs.push(w.folder.0.clone());
    Save { of: Edition::new(of, None), ..Save::in_folder(&folder, save::id_of(name)).unwrap() }
}

/// Two of them: only what he has chosen takes the place of the one that lies there, and neither is thrown away.
#[test]
fn which_one_lies_aside() {
    let (a, b) = (of_the_later_one(1), of_the_later_one(2));
    let w = World::small();
    let Ok(h) = Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
    let r = Report::quiet();
    let (first, second) = (copy_of(&w, "first", &a, Some(LATER)), copy_of(&w, "second", &b, Some(LATER)));
    let keep = |s: &Save, from: &str, rank: Rank| save::keep_for_later(&h, s, from, rank, &r).unwrap();
    keep(&first, "", Rank::IfFree);
    assert_eq!(lies_in(&w, SAVE_NEWER), first.files);
    let ready = { let i = w.headset.inside(); String::from_utf8(i.storage.file(&format!("{SAVE_NEWER}/ready")).unwrap().bytes.to_vec()).unwrap() };
    assert_eq!(ready, "first\n3\n\n200609\n");
    keep(&first, "", Rank::First);
    assert!(!is_put_aside(&w, &first.files), "it is there already");
    keep(&second, "", Rank::IfFree);
    assert!(lies_in(&w, SAVE_NEWER) == first.files && is_put_aside(&w, &second.files));
    keep(&second, "", Rank::First);
    assert!(lies_in(&w, SAVE_NEWER) == second.files && is_put_aside(&w, &first.files));
    // The same game once more: what lies there was only an earlier state of its save, from an exchange that has not come.
    let place = w.headset.inside().apk_of(crate::game::PACKAGE).unwrap();
    let w = World::small();
    let Ok(h) = Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
    let (first, second) = (copy_of(&w, "first", &a, Some(LATER)), copy_of(&w, "second", &b, Some(LATER)));
    for one in [&first, &second] {
        save::keep_for_later(&h, one, &place, Rank::IfFree, &r).unwrap();
    }
    assert!(lies_in(&w, SAVE_NEWER) == second.files && !is_put_aside(&w, &first.files));
    assert!(w.headset.inside().wrong.is_empty(), "{:?}", w.headset.inside().wrong);
}

/// As long as the game is there from which it was copied it is of no use, and goes. Nobody is asked about it.
#[test]
fn laid_aside_for_nothing() {
    let w = World::small();
    w.headset.installs_from_the_store(LATER);
    w.headset.inside().saves(&of_the_later_one(1));
    lies_aside(&w, &of_the_later_one(1));
    let place = w.headset.inside().apk_of(crate::game::PACKAGE).unwrap();
    w.headset.inside().puts(&format!("{SAVE_NEWER}/ready"), format!("{ID}\n3\n{place}\n{LATER} 20261221A\n").as_bytes());
    w.headset.plays();
    let now = w.save();
    let told = w.does(Wanted::Install);
    assert!(!asks_which(told.is_done()), "{}", told.story());
    assert!(!w.headset.inside().storage.exists(SAVE_NEWER));
    w.is_clean();
    w.plays_with(&now);
}

// -------------------------------------------------------------------- can the older version open it?

#[test]
fn whether_a_save_fits() {
    let w = World::small();
    let judged = |name: &str, save: Bytes| save::judge(&copy_of(&w, name, &save, Some(LATER)), &Report::quiet());
    let says = |name: &str, save: Bytes| judged(name, save).fits;
    let with = |file: &str, bytes: Vec<u8>| { let mut all = of_the_later_one(0); all.insert(file.into(), bytes); all };
    let of_a_profile = |file: &str| format!("SaveData/Profile2/footlong.base/{file}.json.gz");
    assert_eq!(says("all are 0", of_the_later_one(0)), Fits::Yes);
    assert_eq!(says("one file", with(&of_a_profile("Stores"), saved(1, "x", &[]))), Fits::No);
    assert_eq!(says("a thing in a file", with(&of_a_profile("Cosmetics"), saved(0, "x", &[0, 3]))), Fits::NotAllOfIt);
    assert_eq!(says("a thing in the vault", with("Vault/Loadouts/x.json.gz", in_the_vault("x", 1))), Fits::NotAllOfIt);
    // Both: what it can't open counts.
    assert_eq!(says("a file and a thing", { let mut all = with("Vault/Loadouts/x.json.gz", in_the_vault("x", 1)); all.insert(of_a_profile("Flags"), saved(7, "x", &[])); all }), Fits::No);
    // Nobody opens a kind of file that the older version doesn't know, and nothing that lies elsewhere.
    for elsewhere in [of_a_profile("Smells"), "SaveData/Global/Flags.json.gz".into(), "SaveData/Profile0/another.pack/Flags.json.gz".into(), "SaveData/Profile0/footlong.base/Flags.json.gz.old".into()] {
        assert_eq!(says(&format!("elsewhere {}", elsewhere.replace('/', " ")), with(&elsewhere, saved(7, "x", &[7]))), Fits::Yes, "{elsewhere}");
    }
    // Damaged is not newer: it goes along as it is.
    let told = Arc::new(Mutex::new(Vec::new()));
    let hears = told.clone();
    let r = Report::new(move |e| hears.lock().unwrap().push(format!("{e:?}")));
    let whole = saved(1, "x", &[]);
    for (name, bytes) in [("no gzip", b"no gzip".to_vec()), ("half", whole[..whole.len() / 2].to_vec()), ("empty", Vec::new())] {
        let copy = copy_of(&w, name, &with(&of_a_profile("Flags"), bytes), Some(LATER));
        assert_eq!(save::judge(&copy, &r).fits, Fits::Yes, "{name}");
        assert!(told.lock().unwrap().pop().unwrap().contains("Flags.json.gz can't be read"), "{name}");
    }
}

/// Not every kept save is one of this game's versions: what the game really has written is like that. SAVES: a folder with copies of a save, which is only read.
#[test]
#[ignore = "only with SAVES, a folder with copies of a real save"]
fn real_saves() {
    let folder = PathBuf::from(std::env::var_os("SAVES").expect("SAVES: a folder with copies of a save"));
    for c in crate::copies::all(&folder, Some(BUILD)) {
        println!("{} | {} | {} files | {} | {} | {}", c.when, c.from, c.files, c.says, c.before, c.missing);
    }
    let mut copies = 0;
    for copy in fs::read_dir(folder).unwrap().flatten().filter(|c| c.path().join("SaveData").is_dir()) {
        let told = Arc::new(Mutex::new(0));
        let hears = told.clone();
        let save = Save::in_folder(&copy.path(), "x".into()).unwrap();
        assert_eq!(save::read_and_judge(&save, true, &Report::new(move |_| *hears.lock().unwrap() += 1)).fits, Fits::Yes);
        assert!(*told.lock().unwrap() == 0 && save.files.len() > 5, "one of its files can't be read");
        copies += 1;
    }
    assert!(copies > 0);
}

/// "Put an earlier one back", and the game on the headset is an older one than that save.
#[test]
fn a_later_save_from_this_pc() {
    let from = |folder: &Path| Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::SaveFromPc) };
    for modded in [true, false] {
        let w = if modded { World::modded() } else { World::small() };
        let before = w.headset.inside().storage.contents("");
        let copy = copy_of(&w, "too new", &of_the_later_one(1), None);
        let told = w.job(from(&copy.folder), |_| panic!("nothing is asked"));
        assert_eq!(told.sentence(), "Version 20261115D can't open this save. It is from a newer version of the game.");
        assert!(matches!(told.events.last(), Some(Event::Failed { again: false, .. })) && w.headset.inside().storage.contents("") == before);

        // One that it can open, and in it a gun that is saved in a newer way.
        let mut save = of_the_later_one(0);
        save.insert("Vault/Objects/x.json.gz".into(), in_the_vault("x", 1));
        let copy = copy_of(&w, "newer", &save, None);
        fs::write(copy.folder.join("game-version.txt"), "This save is from version 20261221A of the game, build 200609.\r\n").unwrap();
        let told = w.job(from(&copy.folder), yes);
        let question = &told.is_done().asked()[0];
        assert!(question.contains(&format!("from {X}, 4 files, takes the place of the one in the game.")) && question.contains("\nItems that only the newer version has will be lost") && question.contains("Some of your things can come back changed, or not at all."), "{question}");
        w.headset.opens_and_quits();
        assert!(sums(&save).iter().all(|(name, sha)| w.save().get(name) == Some(sha)), "in the vault both stay");
    }
    // The newest version opens whatever there is.
    let w = World::small();
    w.headset.installs_from_the_store(LATER);
    w.headset.plays();
    let copy = copy_of(&w, "too new", &of_the_later_one(1), Some(LATER));
    let told = w.job(from(&copy.folder), yes);
    assert!(!told.is_done().asked()[0].contains("Things that only"));
    w.headset.opens_and_quits();
    assert!(copy.files.iter().all(|(name, sha)| w.save().get(name) == Some(sha)));
}

/// Whatever copies a save says from which version it is, also when that save has travelled over the headset.
#[test]
fn every_copy_says_from_which_version_it_is() {
    for (build, says) in [(BUILD, "This save is from version 20261115D of the game, build 200522.\r\n"), (LATER, "This save is from version 20261221A of the game, build 200609.\r\n"), (EARLIER, "This save is from version 20270401A of the game, build 200401.\r\n")] {
        let mut w = World::small();
        w.headset.installs_from_the_store(build);
        w.headset.plays();
        let save = w.save();
        w.does(Wanted::Install).is_done();
        let read = |w: &World| the_copies(w).iter().find(|c| is_copy(c, &save)).map(|c| fs::read_to_string(c.join("game-version.txt")).unwrap());
        // And that the game has gone after it.
        assert_eq!(read(&w), Some(format!("{says}This is the save as it was when this program exchanged the game.\r\n")));
        // It waits for the first start, and is copied to another PC by its name.
        w.at_another_pc();
        assert!(w.headset.inside().storage.exists(WAITING_SAVE));
        w.headset.inside().the_store_brings_it = true;
        w.headset.inside().in_the_store = build;
        w.does(Wanted::Restore).is_done();
        assert_eq!(read(&w).as_deref(), Some(says));
    }
}

// -------------------------------------------------------------------- files of this PC, and what the headset says to an older APK

/// It is not read into the memory and has no copy on the PC; what has come is compared, and nothing else is called his file.
#[test]
fn a_large_file_goes_over_the_cable() {
    let w = World::small();
    let bytes: Vec<u8> = (0..3_000_000u32).map(|n| (n.wrapping_mul(2654435761) >> 9) as u8).collect();
    let (here, sha, there) = (w.folder.0.join("Ke\u{15f}'s big file.hdog"), crate::files::sha256_of(&bytes), format!("{DATA_BEING_SENT}/a/b.hdog"));
    fs::write(&here, &bytes).unwrap();
    let told = Arc::new(Mutex::new(Vec::new()));
    let hears = told.clone();
    let r = Report::new(move |e| hears.lock().unwrap().push(e));
    let Ok(h) = Headset::connect(&w.pc.cable, &r) else { panic!() };
    let send = || h.send_file(&here, &there, &sha, &mut r.meter(2 * bytes.len() as u64));
    send().unwrap();
    assert!(w.headset.inside().storage.file(&there).unwrap().bytes[..] == bytes[..]);
    let parts: Vec<f64> = told.lock().unwrap().iter().filter_map(|e| if let Event::Part { part, .. } = e { Some(*part) } else { None }).collect();
    assert!(parts.is_sorted() && parts.last() == Some(&0.5), "{parts:?}");
    assert!(format!("{:?}", told.lock().unwrap()).contains("adb push \\\"Ke\u{15f}'s big file.hdog\\\" /data/local/tmp/h3vr2-coop/obb.new/a/b.hdog"));
    assert!(!w.pc.places.passing().join("b.hdog").exists());
    for (fault, says) in [(Fault::Corrupt, "arrived damaged on the headset"), (Fault::Half, "The headset is full"), (Fault::Refuse("adb: error: failed to copy: remote couldn't create file: Permission denied"), "couldn't write a file")] {
        w.headset.goes_wrong("^push .*hdog", fault);
        assert!(matches!(send(), Err(Stop::Say(text)) if text.contains(says)), "{says}");
    }
    send().unwrap();
    fs::remove_file(&here).unwrap();
    assert!(matches!(send(), Err(Stop::Say(text)) if text.starts_with("This file is gone")));
}

/// Data that were being sent when the cable came out belong to nobody. Whoever looks throws them away, whatever else is there, and nothing else.
#[test]
fn what_was_being_sent() {
    let states: [(&str, fn() -> World); 6] = [
        ("store", World::small),
        ("modded", World::modded),
        ("missing", || { let w = World::small(); w.headset.inside().takes_the_game_away(); w }),
        ("cut off", || { let w = World::small(); w.headset.goes_wrong("pm install", Fault::None); w.headset.goes_wrong("pm install", Fault::Refuse("x")); w.does(Wanted::Install); w }),
        ("the save waits", || { let w = World::modded(); w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. })); w }),
        ("a copy of data, and nobody knows whose", || { let w = World::small(); w.headset.goes_wrong("pm install", Fault::None); w.headset.goes_wrong("pm install", Fault::Refuse("x")); w.does(Wanted::Install); w.headset.inside().storage.remove(JOURNAL); w }),
    ];
    for (state, begins) in states {
        let w = begins();
        let seen = w.looks();
        let before = w.headset.inside().storage.contents("");
        w.headset.inside().puts(&format!("{DATA_BEING_SENT}/{}", crate::game::DATA_FILE), b"half of it");
        assert_eq!(w.looks(), seen, "{state}");
        assert_eq!(w.headset.inside().storage.contents(""), before, "{state}");
        assert!(w.headset.inside().storage.exists(WORK) || before.keys().all(|p| !p.starts_with(&WORK[1..])), "{state}");
        assert!(w.headset.inside().wrong.is_empty(), "{state}: {:?}", w.headset.inside().wrong);
    }
}

/// The data get their name in the same call as the journal. When only the first half of that is done, and there is no game, nobody needs them: 2.4 GB.
#[test]
fn between_the_data_and_the_journal() {
    for has_the_game in [true, false] {
        for moment in [Moment::Before, Moment::Middle, Moment::After, Moment::Silent] {
            let w = World::small();
            if !has_the_game {
                w.headset.inside().takes_the_game_away();
            }
            let Ok(h) = Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
            w.headset.inside().puts(&format!("{DATA_BEING_SENT}/{}", crate::game::DATA_FILE), b"all of it");
            let place = w.headset.inside().apk_of(crate::game::PACKAGE).unwrap_or_default();
            let j = Journal { what: What::Install, was: place, build: Some(BUILD), apk: Some((MODDED_APK.into(), String::new())), save: None, save_is_an_earlier_one: false, data: Vec::new(), was_unfinished: false, gives_way: None, the_other_is_settled: false };
            let calls = w.headset.inside().calls.len();
            w.headset.inside().pull_at = Some((calls + 5, moment));
            assert!(j.write_with_the_data(&h, &Report::quiet()).is_err());
            assert!(w.headset.inside().calls.last().unwrap().contains("obb.new' '/data/local/tmp/h3vr2-coop/obb' && mv -f '/data/local/tmp/h3vr2-coop/journal.new'"), "{:?}", w.headset.inside().calls.last());
            drop(h);
            w.headset.inside().cable_is_out = false;
            let is_written = [Moment::After, Moment::Silent].contains(&moment);
            assert_eq!(w.headset.inside().storage.exists(JOURNAL), is_written);
            assert!(w.headset.inside().storage.exists(DATA_COPY) || moment == Moment::Before);
            w.looks();
            assert_eq!(w.headset.inside().storage.exists(WORK), is_written && !has_the_game, "game: {has_the_game}, {moment:?}");
        }
    }
}

/// The APK that comes is an older one than that of the game that is there. Android can say no for two reasons then, and both of them are the right one.
#[test]
fn the_headset_says_no_in_other_words() {
    let modded = crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk;
    let r = Report::quiet();
    let with = |there: Vec<u8>| {
        let w = World::small();
        w.headset.inside().lay(there);
        w.headset.inside().puts(MODDED_APK, &modded);
        w
    };
    let tries = |w: &World, is_older: bool| {
        let Ok(h) = Headset::connect(&w.pc.cable, &r) else { panic!() };
        exchange::try_apk(&h, MODDED_APK, "the store's copy", is_older, &r)
    };
    let w = with(apk::store(LATER));
    assert_eq!(tries(&w, true), Ok(true));
    assert!(matches!(tries(&w, false), Err(Stop::Say(text)) if text.contains("doesn't accept this copy")), "without an older one that is no answer");
    w.headset.goes_wrong("pm install", Fault::Refuse("Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: Existing package com.rustltd.h3vr2 signatures do not match newer version; ignoring!]"));
    assert_eq!(tries(&w, true), Ok(true));
    for (words, says) in [("Failure [INSTALL_FAILED_INSUFFICIENT_STORAGE]", "too full"), ("Failure [INSTALL_PARSE_FAILED_NO_CERTIFICATES: no certificates]", "doesn't accept this copy")] {
        w.headset.goes_wrong("pm install", Fault::Refuse(words));
        assert!(matches!(tries(&w, true), Err(Stop::Say(text)) if text.contains(says)), "{words}");
    }
    // An earlier one than ours: there it is only the signature.
    assert_eq!(tries(&with(apk::store(EARLIER)), false), Ok(true));
}

#[test]
fn others_have_the_game_and_he_has_not() {
    let w = World::small();
    let others = |w: &World, is_here: bool| { let Ok(h) = Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() }; h.other_accounts(is_here) };
    let n = |have_it, have_played| Ok(Others { have_it, have_played });
    assert_eq!(others(&w, true), n(0, 0));
    w.headset.goes_wrong("dumpsys", Fault::Refuse("cmd: Can't find service: package"));
    assert!(others(&w, true).is_err(), "no answer is not nobody, when something can be lost");
    w.headset.inside().takes_the_game_away();
    assert_eq!(others(&w, false), n(0, 0), "nobody has it");
    w.headset.inside().other_accounts = 2;
    assert_eq!(others(&w, false), n(2, 2));
    // It lies on another account, where it has never been opened: that is in the way of another copy, and nobody has a save there.
    w.headset.inside().never_opened = 1;
    assert_eq!(others(&w, false), n(3, 2));
    w.headset.goes_wrong("dumpsys", Fault::Refuse("something that nobody has seen yet"));
    assert_eq!(others(&w, false), n(0, 0));
}

#[test]
fn how_much_room_it_needs() {
    let (apk, data) = (110_786_172, 2_564_252_738);
    let says = |its_data: u64| crate::files::size_text(exchange::needed_from_a_pc(apk, data, its_data) + (1 << 30));
    assert_eq!((says(data + 1), says(0)), ("3.6 GB".into(), "6.0 GB".into()));
}

// -------------------------------------------------------------------- the version that the mod needs comes from this PC

/// The files of that version lie in a folder that he has, as on a stick: he takes it along to every PC.
pub(super) fn his_folder(w: &World) -> PathBuf {
    let folder = w.folder.0.join("Games & [H3VR2] 100%");
    if !folder.exists() {
        fs::create_dir_all(folder.join("obb")).unwrap();
        fs::write(folder.join("game.apk"), apk::store(BUILD)).unwrap();
        fs::write(folder.join("obb").join(DATA_FILE), data_of(BUILD)).unwrap();
        w.headset.inside().has_files_on_a_pc();
    }
    folder
}

fn out_of(folder: &Path) -> Job {
    Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::Install) }
}

/// As on the page: he is asked where that version comes from as long as the headset needs it, and else not.
fn installs(w: &World) -> Told {
    installs_and_says(w, yes)
}

fn installs_and_says(w: &World, answers: Answers) -> Told {
    let folder = his_folder(w);
    let seen = w.looks();
    w.job(if seen.older.is_some() { out_of(&folder) } else { wanted(Wanted::Install) }, answers)
}

/// The store's later version, with this save in it.
pub(super) fn with_the_later_one(save: &Bytes) -> World {
    let w = World::small();
    w.headset.installs_from_the_store(LATER);
    if save.is_empty() {
        w.headset.inside().storage.remove(FILES);
    } else {
        w.headset.inside().saves(save);
    }
    his_folder(&w);
    w
}

/// A modded copy of the later version, signed by a PC with this key.
pub(super) fn with_a_modded_later_one(key: &crate::key::Key) -> World {
    let w = with_the_later_one(&of_the_later_one(0));
    w.headset.inside().lay(crate::game::modded(&apk::store(LATER), key).unwrap().apk);
    w
}

pub(super) fn without_a_game() -> World {
    let w = World::small();
    w.headset.inside().takes_the_game_away();
    his_folder(&w);
    w
}

/// An installation was cut off when the old game was away already, and what lay ready for it is gone: the APK and the data. The save is there.
pub(super) fn cut_off_and_nothing_lies_ready() -> World {
    let w = cut_off_at("pm install", 1);
    w.headset.inside().a_pc_has_the_data = true;
    [MODDED_APK, DATA_COPY].iter().for_each(|p| w.headset.inside().storage.remove(p));
    his_folder(&w);
    w
}

/// He presses Continue, and says that the version is in his folder as long as the page asks for that.
pub(super) fn it_goes_on_with_his_folder(w: &World) -> Told {
    if w.looks().older.is_some() { installs(w) } else { w.does(Wanted::Install) }
}

/// The version that the mod needs is there with the mod, whole, and nothing is left lying around.
pub(super) fn has_the_older_one(w: &World) {
    w.is_installed();
    let seen = w.looks();
    assert!(seen.build == Some(BUILD) && seen.known && seen.older.is_none(), "{seen:?}");
    let inside = w.headset.inside();
    assert!(inside.written_into_the_game.is_empty(), "{:?}", inside.written_into_the_game);
    assert!(inside.storage.contents(DATA).contains_key(DATA_FILE));
}

/// He opens it for the first time, and it begins with nothing of his.
pub(super) fn begins_anew(w: &World) {
    assert!(matches!(w.headset.opens_and_quits(), Start::Plays { save: None, .. }));
    assert!(w.headset.inside().wrong.is_empty(), "{:?}", w.headset.inside().wrong);
}

#[test]
fn a_later_version_gives_way() {
    let w = with_the_later_one(&of_the_later_one(0));
    let save = w.save();
    let seen = w.looks();
    assert_eq!((seen.game, seen.build, seen.known), ("store", Some(LATER), false));
    let told = installs(&w);
    assert!(told.is_done().asked().len() == 1 && told.waited() == 0, "{}", told.story());
    let question = &told.asked()[0];
    let saves = crate::report::without_his_name(&w.pc.places.saves().display().to_string());
    assert!(
        question.starts_with(&format!("Exchange the game now?\nVersion 20261221A of the game is removed, and version 20261115D with the mod is installed. This takes a few minutes.\nItems that only the newer version has will be lost.\nIf you don't want to lose them, press Cancel.\nYour save comes along: money, level, stash, merchants and statistics.\nYour save of the newer version is kept whole, on the headset and on this PC, in {saves}: 3 files, checked. If you go back, you can have it back as it was.\n")),
        "{question}"
    );
    assert!(!question.contains("newer way") && !question.contains("pre-order") && !question.contains("account"), "{question}");
    has_the_older_one(&w);
    assert!(told.next().contains("Your save is put back when the game opens for the first time.") && !told.next().contains("from the beginning"));
    // What the later version has written lies there twice: ready for the first start, and aside until a version like that is back.
    assert_eq!((lies_in(&w, WAITING_SAVE), lies_in(&w, SAVE_NEWER)), (save.clone(), save.clone()));
    assert!(is_on_this_pc(&w, &save, "version 20261221A"));
    // The way back leads to the newest version, so this one is not kept for it. And the folder is as it was.
    assert!(!w.pc.places.store_apk(BUILD).exists() && !w.pc.places.store_apk(LATER).exists());
    assert_eq!(fs::read(his_folder(&w).join("game.apk")).unwrap(), apk::store(BUILD));
    w.plays_with(&save);
    // Only once has the headset let go of the game, and after that nothing has come over the cable.
    let calls = w.headset.inside().calls.clone();
    let uninstall = calls.iter().position(|c| c.contains("pm uninstall")).unwrap();
    assert!(calls.iter().filter(|c| c.contains("pm uninstall")).count() == 1 && !calls[uninstall..].iter().take_while(|c| !c.contains("coop-restore.new' '/sdcard")).any(|c| c.starts_with("push") || c.starts_with("pull")));
    assert!(super::what_he_reads::judge(&told.events).is_empty(), "{:?}", super::what_he_reads::judge(&told.events));
}

#[test]
fn a_save_that_the_older_version_cant_open() {
    let w = with_the_later_one(&of_the_later_one(1));
    let save = w.save();
    let told = installs(&w);
    let question = &told.is_done().asked()[0];
    assert!(question.contains("\nYou start from the beginning.\nThis version can't open your save. A copy stays on the headset and on this PC.") && question.contains("If you go back to the newest version later, you can have it back."), "{question}");
    assert!(told.next().contains(&format!("You start from the beginning. Your save from {X} is safe on the headset and on this PC.")) && !told.next().contains("Your save is put back"), "{}", told.next());
    has_the_older_one(&w);
    assert!(lies_in(&w, SAVE_NEWER) == save && !w.headset.inside().storage.exists(WAITING_SAVE) && is_on_this_pc(&w, &save, "20261221A"));
    begins_anew(&w);
    // Weeks later, and also when he has installed the mod again in between, he goes back: both saves are there.
    w.headset.plays();
    installs(&w).is_done();
    let now = w.save();
    assert_ne!(now, save);
    w.headset.inside().the_store_brings_it = true;
    w.headset.inside().in_the_store = LATER;
    let told = w.does(Wanted::Restore);
    assert!(asks_which(told.is_done()) && told.asked()[0].contains(&format!("from {X}, and the one in the game now")), "{}", told.story());
    is_back(&w, LATER);
    w.plays_with(&save);
    assert!(is_on_this_pc(&w, &now, "20261115D"));
}

/// Something in it is saved in a newer way: it goes along, and he hears what that can mean.
#[test]
fn a_save_of_which_not_everything_fits() {
    let mut save = of_the_later_one(0);
    save.insert("Vault/Objects/x.json.gz".into(), in_the_vault("x", 2));
    let w = with_the_later_one(&save);
    let told = installs(&w);
    assert!(told.is_done().asked()[0].contains("\nSome of your things can come back changed, or not at all.\n"), "{}", told.asked()[0]);
    has_the_older_one(&w);
    w.plays_with(&sums(&save));
}

#[test]
fn every_other_beginning() {
    // No save at all.
    let w = with_the_later_one(&Bytes::new());
    let told = installs(&w);
    assert!(told.is_done().asked()[0].contains("There is no save of this game on this headset. If you have played it here, press Cancel"), "{}", told.asked()[0]);
    assert!(!told.next().contains("Your save") && !w.headset.inside().storage.exists(SAVE_NEWER));
    has_the_older_one(&w);
    begins_anew(&w);

    // What was cut off goes on without a game: nothing is tried before the data are there, because it would be installed.
    let w = cut_off_and_nothing_lies_ready();
    let told = installs(&w);
    assert!(told.is_done().asked()[0].starts_with("Finish the installation now?"), "{}", told.asked()[0]);
    let calls = w.headset.inside().calls.clone();
    let at = |what: &str| calls.iter().position(|c| c.contains(what)).unwrap_or_else(|| panic!("never: {what}"));
    assert!(at("pm install") > at("obb.new' '") && !calls.iter().any(|c| c.contains("pm uninstall")));
    assert_eq!(calls.iter().filter(|c| c.contains("pm install")).count(), 1);
    has_the_older_one(&w);
    assert!(super::what_he_reads::judge(&told.events).is_empty(), "{:?}", super::what_he_reads::judge(&told.events));

    // A modded copy of the later version. Over one that this PC has signed Android would install a later one, so nothing is tried there.
    for (key, tries) in [(apk::key(), 0), (apk::other_pcs_key(), 1)] {
        let w = with_a_modded_later_one(&key);
        let save = w.save();
        let seen = w.looks();
        assert_eq!((seen.game, seen.build), ("modded", Some(LATER)));
        let told = installs(&w);
        assert!(told.is_done().asked()[0].contains("Version 20261221A of the game is removed"), "{}", told.asked()[0]);
        assert_eq!(w.headset.inside().calls.iter().filter(|c| c.contains("pm install")).count(), tries + 1);
        has_the_older_one(&w);
        w.plays_with(&save);
        assert_eq!(lies_in(&w, SAVE_NEWER), save);
    }

    // The game is older than the one that the mod needs: nothing disappears, and nothing lies aside.
    for modded in [false, true] {
        let w = World::small();
        w.headset.installs_from_the_store(EARLIER);
        if modded {
            w.headset.inside().lay(crate::game::modded(&apk::store(EARLIER), &apk::key()).unwrap().apk);
        }
        let save = w.save_of(a_save());
        let told = installs(&w);
        let question = &told.is_done().asked()[0];
        assert!(question.contains("Version 20270401A of the game is removed") && question.contains("Your save is safe: 28 files, copied to this PC and checked. It is back in the game when you first open it.") && !question.contains("disappear"), "{question}");
        has_the_older_one(&w);
        w.plays_with(&save);
        assert!(!w.headset.inside().storage.exists(SAVE_NEWER));
    }
}

impl World {
    fn save_of(&self, save: Bytes) -> Files {
        self.headset.inside().saves(&save);
        self.save()
    }
}

/// What the page shows, and where it asks for the source.
#[test]
fn what_the_page_hears_of_another_version() {
    let hears = |w: &World| { let seen = w.looks(); (seen.game, seen.older.map(|o| o.text)) };
    let needs = "This mod is made for version 20261115D, so your headset needs that one.";
    assert_eq!(hears(&World::small()), ("store", None));
    assert_eq!(hears(&World::modded()), ("modded", None));
    assert_eq!(hears(&with_the_later_one(&Bytes::new())), ("store", Some(format!("Your game is {X}. {needs}"))));
    assert_eq!(hears(&with_a_modded_later_one(&apk::key())), ("modded", Some(format!("The modded game on your headset is {X}. {needs}"))));
    assert_eq!(hears(&without_a_game()), ("missing", None));
    let w = World::small();
    w.headset.inside().lay(apk::without_a_number());
    assert_eq!(hears(&w), ("store", Some("The version of your game can't be read. This mod is made for version 20261115D.".into())));
    w.headset.inside().lay(apk::foreign());
    assert_eq!(hears(&w), ("foreign", None));
    assert_eq!(hears(&weeks_later()), ("modded", None));

    // Cut off: whether it asks depends on what lies ready.
    let w = cut_off_at("pm install", 1);
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.older.is_none() && seen.says.ends_with("Version 20261115D lies ready on the headset."), "{seen:?}");
    w.headset.installs_from_the_store(LATER);
    let seen = w.looks();
    assert!(seen.older.is_none() && seen.says == "An installation was cut off, and the game was installed from the store again since. Your earlier save is still there. Version 20261115D lies ready on the headset.", "{seen:?}");
    w.headset.inside().storage.remove(MODDED_APK);
    let seen = w.looks();
    assert!(seen.game == "unfinished" && !seen.says.contains("lies ready") && seen.older.is_some_and(|o| o.text.starts_with(&format!("Your game is {X}."))));
    w.headset.inside().takes_the_game_away();
    assert!(w.looks().older.is_some_and(|o| o.text.starts_with("The game isn't on this headset.")));
    // While its data come back, and they are gone.
    let w = cut_off_at("cp '/data/local/tmp", 0);
    assert!(w.looks().older.is_none());
    w.headset.inside().a_pc_has_the_data = true;
    w.headset.inside().storage.remove(DATA_COPY);
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.older.is_some_and(|o| o.text.starts_with("The data of the game isn't on this headset as a whole.")));
    // Going back needs no other version, and neither does whoever only waits for his save.
    let w = weeks_later();
    w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
    assert_eq!(hears(&w), ("unfinished", None));
    w.headset.installs_from_the_store(BUILD);
    assert!(w.looks().save_waits && w.looks().older.is_none());

    // Another account has it: there is nothing that could be done here.
    let w = without_a_game();
    w.headset.inside().other_accounts = 1;
    let seen = w.looks();
    assert!(seen.game == "missing" && seen.older.is_none() && seen.says.starts_with("Another account on this headset has the game. Two versions of it can't be on one headset."), "{seen:?}");
    // There it has never been opened: nobody loses a save by that.
    (w.headset.inside().other_accounts, w.headset.inside().never_opened) = (0, 1);
    assert!(w.looks().says.ends_with("Uninstall it there: nothing is lost by that. Come back here afterwards: this page goes on by itself."), "{}", w.looks().says);
    (w.headset.inside().other_accounts, w.headset.inside().never_opened) = (1, 0);
    let before = w.headset.inside().storage.contents("");
    let told = w.job(out_of(&his_folder(&w)), yes);
    assert!(told.sentence().starts_with("Another account on this headset has the game.") && w.headset.inside().storage.contents("") == before);
}

fn cut_off_at(call: &str, passes: usize) -> World {
    let w = World::small();
    for _ in 0..passes {
        w.headset.goes_wrong(call, Fault::None);
    }
    w.headset.goes_wrong(call, Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    w.headset.inside().calls.clear();
    w
}

// -------------------------------------------------------------------- the cable comes out

const MOMENTS: [Moment; 4] = [Moment::Before, Moment::Middle, Moment::After, Moment::Silent];

/// The save fits, and goes along.
fn it_goes_along() -> Story {
    Story {
        begins: || with_the_later_one(&of_the_later_one(0)),
        save: World::save,
        goes: installs,
        ends: |w, save| {
            has_the_older_one(w);
            w.plays_with(save);
            assert_eq!(&lies_in(w, SAVE_NEWER), save);
        },
    }
}

/// It does not, and stays behind.
fn it_stays_behind() -> Story {
    Story {
        begins: || with_the_later_one(&of_the_later_one(1)),
        ends: |w, save| {
            has_the_older_one(w);
            assert_eq!(&lies_in(w, SAVE_NEWER), save);
            // It can have come to its end at the first PC, although the cable was out: it has waited for that.
            let pcs = w.headset.inside().pcs.clone();
            assert!(pcs.iter().flat_map(|saves| fs::read_dir(saves).into_iter().flatten().flatten()).any(|c| is_copy(&c.path(), save)), "it is on no PC");
        },
        ..it_goes_along()
    }
}

#[test]
fn the_cable_comes_out_while_the_older_version_comes() {
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(it_goes_along(), &MOMENTS, between);
    }
}

#[test]
fn the_cable_comes_out_and_the_save_stays_behind() {
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(it_stays_behind(), &MOMENTS, between);
    }
}

#[test]
fn the_cable_comes_out_and_there_is_no_game() {
    let story = || Story {
        begins: cut_off_and_nothing_lies_ready,
        save: |w| lies_in(w, SAVE_ON_ITS_WAY),
        goes: it_goes_on_with_his_folder,
        ends: |w, _| has_the_older_one(w),
    };
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(story(), &MOMENTS, between);
    }
    // Whoever only looks after that finds no 2.4 GB that nobody needs, as long as the journal is not there.
    let w = cut_off_and_nothing_lies_ready();
    installs(&w).is_done();
    for (n, moment) in (1..=w.headset.inside().calls.len()).flat_map(|n| MOMENTS.map(|m| (n, m))) {
        let w = cut_off_and_nothing_lies_ready();
        w.headset.inside().pull_at = Some((n, moment));
        installs(&w);
        w.headset.inside().cable_is_out = false;
        let seen = w.looks();
        assert!(seen.game != "missing" || !w.headset.inside().storage.exists(WORK), "call {n}, {moment:?}: {:?}", w.headset.inside().storage.below(WORK));
    }
}

#[test]
fn the_cable_comes_out_and_a_modded_copy_gives_way() {
    at_every_call(Story { begins: || with_a_modded_later_one(&apk::key()), ..it_goes_along() }, &MOMENTS, NOTHING);
    at_every_call(Story { begins: || with_a_modded_later_one(&apk::other_pcs_key()), ..it_goes_along() }, &[Moment::Middle, Moment::After], ANOTHER_PC);
}

/// The game is away, and he gets it from his library: that is the later version. What comes in the end is the one that was agreed, never the mod on the later one.
#[test]
fn his_library_brings_the_later_version_in_the_middle() {
    let gets_it: super::cut_off::Between = |w| {
        if w.headset.inside().apk_of(crate::game::PACKAGE).is_none() {
            w.headset.installs_from_the_store(LATER);
        }
    };
    let gets_it_and_plays: super::cut_off::Between = |w| {
        if w.headset.inside().apk_of(crate::game::PACKAGE).is_none() {
            w.headset.installs_from_the_store(LATER);
            w.headset.plays();
        }
    };
    let gets_it_and_tidies_up: super::cut_off::Between = |w| {
        if w.headset.inside().apk_of(crate::game::PACKAGE).is_none() {
            w.headset.installs_from_the_store(LATER);
            w.headset.inside().storage.remove(MODDED_APK);
        }
    };
    for between in [gets_it, gets_it_and_plays, gets_it_and_tidies_up] {
        at_every_call(it_goes_along(), &[Moment::Middle, Moment::After], between);
        at_every_call(it_stays_behind(), &[Moment::Middle, Moment::After], between);
    }
}

/// The same with the store's game of the version that the mod needs: also there the library brings the later one, and an exchange that has begun goes on with what
/// lies ready. Nobody needs a folder for that.
#[test]
fn a_later_version_in_the_middle_of_an_exchange_as_ever() {
    for wants_the_earlier_one in [true, false] {
        let w = cut_off_at("pm install", 1);
        let before = lies_in(&w, SAVE_ON_ITS_WAY);
        w.headset.installs_from_the_store(LATER);
        w.headset.plays();
        let now = w.save();
        let told = w.job(wanted(Wanted::Install), if wants_the_earlier_one { yes } else { the_one_in_the_game });
        assert!(asks_which(told.is_done()) && told.asked()[0].contains(&format!("Version {} of the game is removed", "20261221A")), "{}", told.story());
        has_the_older_one(&w);
        assert!(!w.headset.inside().calls.iter().any(|c| c.starts_with("push") && c.contains(".apk")), "the APK lies there already");
        w.plays_with(if wants_the_earlier_one { &before } else { &now });
        // What he has played in the later version is not lost, whatever he has chosen.
        assert!(is_put_aside(&w, &now) || lies_in(&w, SAVE_NEWER) == now);
        assert!(is_on_this_pc(&w, &now, "20261221A"));
        assert!(super::what_he_reads::judge(&told.events).is_empty(), "{:?}", super::what_he_reads::judge(&told.events));
    }
}

/// What lay ready is gone, or it is not what was laid there. He hears it before anything is taken away, and the next time the page asks where that version comes from.
#[test]
fn what_lay_ready_is_not_whole_any_more() {
    let states: [(&str, fn() -> World); 3] = [
        ("the game is away", || cut_off_at("pm install", 1)),
        ("a later version has come", || { let w = cut_off_at("pm install", 1); w.headset.installs_from_the_store(LATER); w }),
        ("its data come back", || cut_off_at("cp '/data/local/tmp", 0)),
    ];
    let damages: [(&str, fn(&World)); 4] = [
        ("the APK is gone", |w| w.headset.inside().storage.remove(MODDED_APK)),
        ("the data are gone", |w| w.headset.inside().storage.remove(DATA_COPY)),
        ("one bit of the APK", |w| spoil(w, MODDED_APK)),
        ("one bit of the data", |w| spoil(w, &format!("{DATA_COPY}/{DATA_FILE}"))),
    ];
    for (state, begins) in states {
        for (damage, happens) in damages {
            let w = begins();
            let save = lies_in(&w, SAVE_ON_ITS_WAY);
            w.headset.inside().a_pc_has_the_data = true;
            happens(&w);
            if state == "its data come back" && damage.contains("APK") {
                continue; // nobody needs that any more
            }
            let at = format!("{state}, {damage}");
            if w.looks().older.is_none() {
                let told = w.does(Wanted::Install);
                assert!(told.sentence().starts_with("The copy of the game that was ready on the headset is gone. Press Back, then press the button once more, and it is made anew."), "{at}: {}", told.story());
                assert!(matches!(told.events.last(), Some(Event::Failed { again: false, .. })), "{at}");
                assert!(!w.headset.inside().calls.iter().any(|c| c.contains("pm uninstall")), "{at}");
            }
            assert!(w.looks().older.is_some(), "{at}: {:?}", w.looks());
            // Without a word where it comes from nothing is done, and above all not with the later version.
            let told = w.does(Wanted::Install);
            assert!(told.sentence().starts_with("The copy of the game that was ready on the headset is gone."), "{at}: {}", told.story());
            assert_eq!(lies_in(&w, SAVE_ON_ITS_WAY), save, "{at}");
            let told = installs(&w);
            assert!(told.done(), "{at}: {}", told.story());
            has_the_older_one(&w);
            w.plays_with(&save);
        }
    }
}

/// The headset says a wrong sum once, or can't read a file for a while. That may be all that there is of the game, so nothing of it is thrown away.
#[test]
fn what_lay_ready_and_cant_be_read_for_a_while() {
    for (call, file) in [("sha256sum .*modded.apk", MODDED_APK.to_string()), ("sha256sum .*obb/footlong", format!("{DATA_COPY}/{DATA_FILE}"))] {
        for later_has_come in [true, false] {
            for fault in [Fault::WrongSum, Fault::Refuse("sha256sum: I/O error")] {
                if !later_has_come && call.contains("obb") {
                    continue; // there it is only read again when a copy of it has failed
                }
                let w = cut_off_at("pm install", 1);
                if later_has_come {
                    w.headset.installs_from_the_store(LATER);
                }
                let twice = fault != Fault::WrongSum;
                for _ in 0..if twice { 3 } else { 1 } {
                    w.headset.goes_wrong(call, fault.clone());
                }
                let told = w.does(Wanted::Install);
                assert_eq!(told.done(), !twice, "{call}, {later_has_come}, {fault:?}: {}", told.story());
                assert!(told.done() || told.sentence().starts_with("What lies ready on the headset can't be read. Restart the headset and try again.") && w.headset.inside().storage.exists(&file), "{}", told.story());
                w.headset.inside().faults.clear();
                w.does(Wanted::Install).is_done();
                has_the_older_one(&w);
            }
        }
    }
}

fn spoil(w: &World, path: &str) {
    let mut inside = w.headset.inside();
    let other = inside.storage.file(path).unwrap().spoiled();
    inside.storage.write(path, other);
}

// -------------------------------------------------------------------- whoever fetches it

/// Stands for whoever fetches the files: that takes an hour, and meanwhile all kinds of things happen.
pub(super) struct Fetcher {
    folder: PathBuf,
    pub(super) is_here: AtomicBool,
    pub(super) is_done: AtomicBool,
    pub(super) asked: AtomicU32,
    meanwhile: Box<dyn Fn() + Send + Sync>,
}

impl Fetches for Fetcher {
    fn steps(&self) -> Vec<Step> {
        vec![Step("sign-in", "Sign in", 1.0), Step("fetch", "Download the game", 10.0)]
    }

    fn here(&self) -> String {
        "1.4 of 2.5 GB are on this PC already.".into()
    }

    fn is_here(&self) -> bool {
        self.is_here.load(Ordering::Relaxed)
    }

    fn get(&self, r: &Report) -> Result<PathBuf, Stop> {
        self.asked.fetch_add(1, Ordering::Relaxed);
        for (id, text) in [("sign-in", "Signing in"), ("fetch", "Downloading")] {
            r.step(id, text)?;
            r.end("");
        }
        (self.meanwhile)();
        self.is_here.store(true, Ordering::Relaxed);
        Ok(self.folder.clone())
    }

    fn stays(&self) -> String {
        "What has come stays.".into()
    }

    fn is_done(&self) -> Option<String> {
        self.is_done.store(true, Ordering::Relaxed);
        None
    }
}

/// Adds somebody who fetches to this PC.
pub(super) fn fetches(w: &mut World, meanwhile: impl Fn(&Pretend) + Send + Sync + 'static) -> Arc<Fetcher> {
    let headset = w.headset.clone();
    let fetcher = Arc::new(Fetcher { folder: his_folder(w), is_here: false.into(), is_done: false.into(), asked: 0.into(), meanwhile: Box::new(move || meanwhile(&headset)) });
    w.pc.fetches = Some(fetcher.clone());
    fetcher
}

pub(super) fn from_meta() -> Job {
    Job { meta: true, ..wanted(Wanted::Install) }
}

/// While it is fetched the cable is out, and he plays. When it is here the headset is waited for, and what he has played goes along.
#[test]
fn he_plays_while_it_is_fetched() {
    for unplugged in [true, false] {
        let mut w = with_the_later_one(&of_the_later_one(0));
        let before = w.save();
        let it = fetches(&mut w, move |h| {
            h.plays();
            h.inside().cable_is_out = unplugged;
        });
        let seen = w.looks();
        assert_eq!((seen.older.is_some(), seen.fetched.unwrap()), (true, Fetched { text: "1.4 of 2.5 GB are on this PC already.".into(), all: false }));
        let told = w.job(from_meta(), yes);
        assert_eq!((told.is_done().waited(), told.asked().len()), (usize::from(unplugged), 1), "{}", told.story());
        if unplugged {
            assert!(told.all().contains("Plug the cable in and wake the headset."));
        }
        assert!(it.is_done.load(Ordering::Relaxed) && it.asked.load(Ordering::Relaxed) == 1);
        has_the_older_one(&w);
        w.headset.opens_and_quits();
        assert_ne!(w.save(), before);
        assert_eq!(w.save(), lies_in(&w, SAVE_NEWER), "what he has played meanwhile is in both");
        assert!(super::what_he_reads::judge(&told.events).is_empty(), "{:?}", super::what_he_reads::judge(&told.events));
    }
}

/// What the headset has when the files are here is all that counts: nothing that was seen an hour before.
#[test]
fn the_second_look() {
    let goes = |begins: fn() -> World, meanwhile: fn(&Pretend)| {
        let mut w = begins();
        let it = fetches(&mut w, meanwhile);
        let told = w.job(from_meta(), yes);
        if !told.done() {
            assert!(!it.is_done.load(Ordering::Relaxed) && !w.headset.inside().calls.iter().any(|c| c.contains("pm uninstall")));
            w.looks();
            w.is_clean();
        }
        (w, told)
    };
    let fits: fn() -> World = || with_the_later_one(&of_the_later_one(0));
    let stays = " What was downloaded stays on this PC.";
    // His save did fit, and by now it does not.
    let (w, told) = goes(fits, |h| h.inside().saves(&of_the_later_one(1)));
    assert!(told.is_done().asked()[0].contains("can't open your save") && lies_in(&w, SAVE_NEWER) == sums(&of_the_later_one(1)));
    has_the_older_one(&w);
    // It did not, he is warned, and then there is another headset on the cable: with another save, and other accounts.
    let (w, told) = goes(|| with_the_later_one(&of_the_later_one(1)), |h| {
        let another = with_the_later_one(&of_the_later_one(0));
        let mut there = another.headset.inside().clone();
        there.other_accounts = 1;
        there.pcs = h.inside().pcs.clone();
        *h.inside() = there;
    });
    let asked = told.is_done().asked();
    assert!(asked.len() == 2 && asked[0].starts_with("Before you download\nIf you go on, version 20261115D of the game is downloaded first.") && asked[0].contains("\nThis version can't open your save.") && asked[1].contains("Your save comes along: money, level, stash, merchants and statistics.") && asked[1].contains("1 other account"), "{asked:?}");
    has_the_older_one(&w);
    w.plays_with(&sums(&of_the_later_one(0)));
    // The store has updated the game. (That it is gone: src/tests/without_the_game.rs.)
    let (w, told) = goes(fits, |h| { let save = h.inside().save_bytes(); h.installs_from_the_store(LATER + 100); h.inside().saves(&save); });
    assert!(told.is_done().asked()[0].contains("Version 20270709A of the game is removed"), "{}", told.asked()[0]);
    has_the_older_one(&w);
    // Nothing of all this is meant for that.
    let (_, told) = goes(fits, |h| h.inside().lay(apk::foreign()));
    assert!(told.sentence().starts_with("This copy of the game isn't the one from the store") && told.sentence().ends_with(stays), "{}", told.sentence());
    let (_, told) = goes(fits, |h| { let modded = World::modded(); let mut there = modded.headset.inside().clone(); there.pcs = h.inside().pcs.clone(); *h.inside() = there; });
    assert!(told.sentence().starts_with("Version 20261115D with a mod is on this headset already, so nothing was done.") && told.sentence().ends_with(stays), "{}", told.sentence());
    let (_, told) = goes(fits, |h| h.inside().connected = Connected::TwoHeadsets);
    assert_eq!(told.sentence(), format!("More than one headset is connected. Unplug the ones you don't mean. Your game and your save are as they were.{stays}"));
    // One on which something was cut off. That is not tidied up, and goes on when he says so.
    let mut w = fits();
    let it = fetches(&mut w, |h| { let other = cut_off_at("pm install", 1); let mut there = other.headset.inside().clone(); there.pcs = h.inside().pcs.clone(); *h.inside() = there; });
    let told = w.job(from_meta(), yes);
    assert!(told.sentence().starts_with("Something was cut off on this headset, and that has to be finished first. Press Back, and then Continue."), "{}", told.sentence());
    assert!(!it.is_done.load(Ordering::Relaxed));
    w.does(Wanted::Install).is_done();
    w.is_installed();
}

/// He is only warned when he would lose something, and before anybody is asked for anything. What he has already needs no warning.
#[test]
fn the_early_warning() {
    let warns = |save: Bytes, others: usize, is_here: bool| {
        let mut w = with_the_later_one(&save);
        w.headset.inside().other_accounts = others;
        let it = fetches(&mut w, |_| ());
        it.is_here.store(is_here, Ordering::Relaxed);
        let told = w.job(from_meta(), |_| false);
        w.looks();
        w.is_clean();
        (told.asked().first().cloned().unwrap_or_default(), it.asked.load(Ordering::Relaxed), told.sentence().to_string())
    };
    for (save, others, is_here, says) in [(of_the_later_one(0), 0, false, None), (Bytes::new(), 0, false, None), (of_the_later_one(1), 0, true, None), (of_the_later_one(1), 0, false, Some("You start from the beginning.")), (of_the_later_one(0), 2, false, Some("They lose the game and their saves"))] {
        let (asked, times, sentence) = warns(save, others, is_here);
        assert_eq!((asked.starts_with("Before you download\n"), times), (says.is_some(), u32::from(says.is_none())), "{asked}");
        assert!(says.is_none_or(|s| asked.contains(s)), "{asked}");
        assert!(sentence.starts_with("Stopped. Your game and your save are as they were."), "{sentence}");
    }
    // A save that could not be copied afterwards is one of the things that nobody should hear after an hour.
    let mut save = of_the_later_one(0);
    save.insert("Vault/Objects/AK: fast?.json.gz".into(), in_the_vault("x", 0));
    let mut w = with_the_later_one(&save);
    let it = fetches(&mut w, |_| ());
    assert!(w.job(from_meta(), yes).sentence().contains("whose name Windows can't store: AK: fast?."));
    assert_eq!(it.asked.load(Ordering::Relaxed), 0);
}

/// The game went from every account, and before he goes on another one gets it from the store again: then the headset refuses ours, and to restart it doesn't help. He reads who has it, and when it is
/// gone there "Continue" finishes everything.
#[test]
fn another_account_has_got_it_meanwhile() {
    for (others, never_opened, what) in [(1, 0, "the save of that account is deleted"), (0, 1, "nothing is lost by that")] {
        for wants in [Wanted::Install, Wanted::Restore] {
            let w = if wants == Wanted::Install { World::small() } else { World::modded() };
            let save = w.save();
            w.headset.goes_wrong("pm install", Fault::None);
            w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
            assert!(!w.does(wants).done() && w.looks().game == "unfinished");
            (w.headset.inside().other_accounts, w.headset.inside().never_opened) = (others, never_opened);
            let told = w.does(wants);
            assert!(told.sentence().starts_with("Another account on this headset has the game") && told.sentence().contains(what) && !told.sentence().contains("Restart"), "{}", told.sentence());
            assert!(told.sentence().ends_with("The game isn't ready yet, so don't open it. Your save is safe. Press Continue to finish.") && matches!(told.events.last(), Some(Event::Failed { again: true, .. })), "{}", told.sentence());
            (w.headset.inside().other_accounts, w.headset.inside().never_opened) = (0, 0);
            w.does(wants).is_done();
            assert!(w.has_his_save(&save));
        }
    }
}

/// Whoever has nothing to say where it comes from gets what is here already. And without anybody who fetches, and without a folder, it is as it was before.
#[test]
fn where_it_comes_from() {
    let mut w = with_the_later_one(&of_the_later_one(0));
    let it = fetches(&mut w, |_| ());
    it.is_here.store(true, Ordering::Relaxed);
    w.does(Wanted::Install).is_done();
    has_the_older_one(&w);
    assert_eq!(it.asked.load(Ordering::Relaxed), 1);
    let w = with_the_later_one(&of_the_later_one(0));
    let told = w.job(from_meta(), yes);
    assert!(told.is_done().asked()[0].contains("Your game is build 200609. The mod is made for build 200522, and nobody has tried it with another one."), "{}", told.asked()[0]);
    assert_eq!(w.looks().build, Some(LATER));
    // The version that the mod needs is there: neither a folder nor anybody else is asked.
    let mut w = World::small();
    let it = fetches(&mut w, |_| ());
    w.job(Job { folder: Some(his_folder(&w).display().to_string()), ..from_meta() }, yes).is_done();
    assert_eq!(it.asked.load(Ordering::Relaxed), 0);
}

// -------------------------------------------------------------------- the folder

/// He can have several versions there, and other things. Exactly the right one is found, or he reads what is there instead.
#[test]
fn only_the_right_version_out_of_a_folder() {
    let w = with_the_later_one(&of_the_later_one(0));
    let folder = w.folder.0.join("games");
    fs::create_dir_all(folder.join("later")).unwrap();
    let says = |what: &str| {
        let before = w.headset.inside().storage.contents("");
        let told = w.job(out_of(&folder), |_| panic!("nothing is asked"));
        assert!(told.sentence().starts_with(what) && told.sentence().ends_with("Your game and your save are as they were."), "{}", told.sentence());
        assert!(matches!(told.events.last(), Some(Event::Failed { again: false, .. })));
        assert_eq!(w.headset.inside().storage.contents(""), before);
    };
    says("The game's APK isn't in this folder.");
    fs::write(folder.join("modded.apk"), crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk).unwrap();
    says("The APK in this folder is modded already.");
    fs::write(folder.join("later").join("game.apk"), apk::store(LATER)).unwrap();
    fs::write(folder.join("later").join(DATA_FILE), data_of(LATER)).unwrap();
    says(&format!("The game in this folder is {X}. The mod is made for version 20261115D."));
    fs::write(folder.join("game.apk"), apk::store(BUILD)).unwrap();
    fs::remove_file(folder.join("later").join(DATA_FILE)).unwrap();
    says("The game's APK is there, but not its data (footlong.base.hdog).");
    fs::write(folder.join(DATA_FILE), "another size").unwrap();
    says("The game's APK is there, but its data (footlong.base.hdog) isn't that of version 20261115D.");
    fs::write(folder.join(DATA_FILE), data_of(LATER)).unwrap();
    says("The game's APK is there, but its data (footlong.base.hdog) isn't that of version 20261115D.");
    // As large as it should be, but damaged: that is seen when it is read.
    let mut damaged = data_of(BUILD);
    damaged[70_000] ^= 1;
    fs::write(folder.join(DATA_FILE), damaged).unwrap();
    says("The game's data in this folder (footlong.base.hdog) isn't as the game's makers have made it, so it isn't used. Choose another folder.");
    // And there is the right one as well.
    fs::create_dir_all(folder.join("the right one")).unwrap();
    fs::write(folder.join("the right one").join(DATA_FILE), data_of(BUILD)).unwrap();
    w.headset.inside().has_files_on_a_pc();
    let told = w.job(out_of(&folder), yes);
    assert!(told.is_done().all().contains("and it is genuine: 2 files, checked"));
    has_the_older_one(&w);
    assert_eq!(out_of(&folder.join("not there")).trouble(), Some("Choose the folder with the game."));
}

/// STORE_FILES: a folder with the store's own files of the version that the mod needs. LATER_FILES: one with those of a later version. Both are only read.
#[test]
#[ignore = "only with STORE_FILES and LATER_FILES, folders with the store's own files"]
fn the_real_files() {
    let folder = |name: &str| PathBuf::from(std::env::var_os(name).unwrap_or_else(|| panic!("{name}: a folder with the store's own files")));
    let mut w = World::small();
    (w.pc.right, w.pc.maker) = (crate::source::Right::real(), crate::game::MAKER.into());
    let gets = |from: &Path| { let job = out_of(from); crate::source::Source::of(&w.pc, &job).unwrap().get(&w.pc, &job, &Report::quiet()) };
    let files = gets(&folder("STORE_FILES")).unwrap();
    assert_eq!((files.apk.len() as u64, fs::metadata(&files.data).unwrap().len()), (crate::game::APK_SIZE, crate::game::DATA_SIZE));
    assert!(matches!(gets(&folder("LATER_FILES")), Err(Stop::Final(says)) if says.starts_with("The game in this folder is version 2026") && says.ends_with("The mod is made for version 20261115D.")));
    // And as "Create files only" takes them: of the later one the makers' signature is enough.
    let shown = |name: &str| crate::folder::find(&folder(name), Path::new(""), crate::game::MAKER).unwrap();
    assert!(matches!(shown("STORE_FILES"), crate::folder::Shown::Whole(_)) && matches!(shown("LATER_FILES"), crate::folder::Shown::ButNotThat(says) if says.starts_with("The game in this folder is version 2026")));
}

// -------------------------------------------------------------------- what else can be wrong

#[test]
fn too_little_room_for_it() {
    // Said before anybody has to fetch anything. Without a game the data lie there twice in the end, and nothing gives anything back.
    for (begins, needs) in [((|| with_the_later_one(&of_the_later_one(0))) as fn() -> World, 1), (cut_off_and_nothing_lies_ready, 2)] {
        for enough in [true, false] {
            let mut w = begins();
            let it = fetches(&mut w, |_| ());
            let right = &w.pc.right;
            let left = { let i = w.headset.inside(); i.storage.below(WORK).iter().map(|f| i.storage.file(f).unwrap().size).sum::<u64>() }; // what an earlier time has left goes first
            let needed = (1 << 30) + needs * right.data.size + 2 * right.apk.size - left;
            let used = w.headset.inside().storage.used();
            w.headset.inside().capacity = used + needed + 1023 - u64::from(!enough) * 2048;
            let told = w.job(from_meta(), yes);
            assert_eq!(told.done(), enough, "{needs}: {}", told.story());
            if !enough {
                assert!(told.sentence().starts_with("The headset needs 1.0 GB of free space for this and has 1.0 GB. Delete something there and try again."), "{}", told.sentence());
                assert_eq!(it.asked.load(Ordering::Relaxed), 0);
            }
        }
    }
}

/// He stops it while the data are on their way: nothing of them stays, also when there is no game.
#[test]
fn stopped_while_the_data_are_sent() {
    for (begins, stands) in [((|| with_the_later_one(&of_the_later_one(0))) as fn() -> World, "Your game and your save are as they were."), (cut_off_and_nothing_lies_ready, "The game isn't ready yet, so don't open it. Your save is safe. Press Continue to finish.")] {
        let w = begins();
        let before = w.looks();
        let told = w.job_until(out_of(&his_folder(&w)), |e| matches!(e, Event::Step { id: "data", .. }));
        assert_eq!(told.sentence(), format!("Stopped. {stands}"));
        // The journal of what was cut off before stays, and the small one of the two files.
        let left: Vec<String> = w.headset.inside().storage.below(WORK).into_iter().filter(|f| before.game != "unfinished" || ![JOURNAL, MODDED_APK].contains(&&f[..])).collect();
        assert!(left.is_empty(), "{left:?}");
        assert_eq!(w.looks().game, before.game);
        installs(&w).is_done();
        has_the_older_one(&w);
    }
}

/// The older version is on its way, the later one is gone, and he does not want it any more. This PC has kept the older one from an earlier time. The newest version comes
/// all the same, because his save is from that, and it is in it again, whether it could have gone along or not.
#[test]
fn turned_back_while_the_older_version_comes() {
    for way in [0, 1] {
        for at_another_pc in [false, true] {
            let mut w = with_the_later_one(&of_the_later_one(way));
            let kept = w.pc.places.store_apk(BUILD);
            fs::create_dir_all(kept.parent().unwrap()).unwrap();
            fs::write(kept, apk::store(BUILD)).unwrap();
            let save = w.save();
            w.headset.goes_wrong("pm install", Fault::None);
            w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
            assert!(installs(&w).sentence().contains("Press Continue to finish."));
            w.headset.inside().the_store_brings_it = true;
            w.headset.inside().in_the_store = LATER;
            if at_another_pc {
                w.at_another_pc();
            }
            let told = w.does(Wanted::Restore);
            assert!(told.is_done().next().contains("look at your save slots") && !told.all().contains("There was no save to put back"), "{}", told.story());
            is_back(&w, LATER);
            w.plays_with(&save);
            assert!(!w.headset.inside().storage.exists(SAVE_NEWER) && is_on_this_pc(&w, &save, "20261221A"));
        }
    }
}

/// He stops it at whatever word, and what he reads then is so.
#[test]
fn stopped_at_every_word_of_it() {
    thread_local!(static STILL_TO_COME: Cell<usize> = const { Cell::new(0) });
    for begins in [(|| with_the_later_one(&of_the_later_one(1))) as fn() -> World, cut_off_and_nothing_lies_ready] {
        let w = begins();
        let (began_as, lines) = (w.looks().game, installs(&w).is_done().events.iter().filter(|e| matches!(e, Event::Line { .. })).count());
        let mut halfway = 0;
        for n in 0..lines {
            let w = begins();
            let save = w.save();
            STILL_TO_COME.set(n);
            let told = w.job_until(out_of(&his_folder(&w)), |e| matches!(e, Event::Line { .. }) && STILL_TO_COME.replace(STILL_TO_COME.get().wrapping_sub(1)) == 0);
            let Some(Event::Stopped { text, again }) = told.events.last() else { continue };
            let seen = w.looks();
            let at = format!("stopped at {n}: {text}\n{seen:?}");
            assert_eq!(*again, text.contains("Press Continue to finish."), "{at}");
            assert!(*again == (seen.game == "unfinished") || text == "Stopped.", "{at}");
            assert!(*again || seen.game == began_as && w.save() == save && (began_as == "unfinished" || !w.headset.inside().storage.exists(WORK)), "{at}");
            assert!(!text.contains("Your save is safe") || w.has_his_save(&save), "{at}");
            halfway += usize::from(*again);
            installs(&w).is_done();
            has_the_older_one(&w);
        }
        assert!(halfway > 0);
    }
}

/// The headset refuses it when there is no game that it could have been tried over. Nothing is lost, and nobody claims that it had accepted it.
#[test]
fn refused_without_a_game() {
    let w = cut_off_and_nothing_lies_ready();
    w.headset.goes_wrong("pm install", Fault::Refuse("Failure [INSTALL_FAILED_USER_RESTRICTED]"));
    let told = installs(&w);
    assert!(told.sentence().starts_with("The headset doesn't accept this copy of the game. What it says is under Details."), "{}", told.sentence());
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.older.is_none());
    w.does(Wanted::Install).is_done();
    has_the_older_one(&w);
}

/// Things from a pre-order are in none of the two files.
#[test]
fn what_he_has_ordered_before() {
    let w = with_the_later_one(&of_the_later_one(0));
    w.headset.inside().puts(&format!("{DATA}/footlong.preorder_meta.hdog"), b"a hat");
    let told = installs(&w);
    assert!(told.is_done().asked()[0].contains("\nThings from your pre-order will be lost.\nThis version doesn't have them.\n"), "{}", told.asked()[0]);
    // When the headset's own data come along, that comes along as well.
    let w = World::small();
    w.headset.inside().puts(&format!("{DATA}/footlong.preorder_meta.hdog"), b"a hat");
    assert!(!w.does(Wanted::Install).is_done().asked()[0].contains("pre-order"));
}

/// The mod is on a later version, and the save waits for its first start there: the mod puts it into whatever game comes. If the older one can't open it, that must
/// not happen.
#[test]
fn a_save_that_waits_for_the_first_start() {
    for way in [0, 1] {
        let w = with_the_later_one(&of_the_later_one(way));
        let save = w.save();
        w.does(Wanted::Install).is_done();
        assert_eq!((w.looks().build, lies_in(&w, WAITING_SAVE)), (Some(LATER), save.clone()));
        let told = installs(&w);
        assert!(told.is_done().asked()[0].contains(if way == 0 { "comes along: money" } else { "This version can't open your save from " }), "{}", told.asked()[0]);
        has_the_older_one(&w);
        assert_eq!(lies_in(&w, SAVE_NEWER), save);
        if way == 0 { w.plays_with(&save) } else { begins_anew(&w) }
        assert!(!w.headset.inside().storage.exists(WAITING_SAVE));
    }
}

/// Two saves, of which the older version can open one, or none. Then there is nothing to choose, and what can't go along stays.
#[test]
fn two_saves_and_not_both_of_them_fit() {
    // The earlier one lies aside, from a time when the older version was there. What he has played since he is back at the newest one is in the game.
    let begins = |aside: u32, now: u32| {
        let w = with_the_later_one(&{ let mut all = of_the_later_one(now); all.insert("Vault/Objects/of these days.json.gz".into(), in_the_vault("x", 0)); all });
        lies_aside(&w, &of_the_later_one(aside));
        w
    };
    for (aside, now, goes) in [(1, 0, "now"), (0, 1, "earlier"), (1, 1, "none")] {
        let w = begins(aside, now);
        let (first, second) = (lies_in(&w, SAVE_NEWER), w.save());
        let told = installs(&w);
        let question = &told.is_done().asked()[0];
        assert!(told.asked().len() == 1 && !asks_which(&told) && question.contains("on the headset and on this PC"), "{question}");
        let says = match goes {
            "now" => "\nYour earlier save doesn't come along.\nIt is from 30 Nov 2026, 20:05. This version can't open it.",
            "earlier" => "\nThe save in the game now doesn't come along.\nThis version can't open it.",
            _ => "\nYou start from the beginning.\nThis version can't open your saves, the one from 30 Nov 2026, 20:05 and the one in the game now.",
        };
        assert!(question.contains(says), "{question}");
        has_the_older_one(&w);
        match goes {
            "now" => w.plays_with(&second),
            "earlier" => w.plays_with(&first),
            _ => begins_anew(&w),
        }
        // Nobody has chosen between the two. What goes along he has all the same, so the other one is offered again some day; and when neither does, the one that was
        // played last. None of them is thrown away, and he hears that there is another one.
        let (offered, other) = if goes == "now" { (&first, &second) } else { (&second, &first) };
        assert!(&lies_in(&w, SAVE_NEWER) == offered && is_put_aside(&w, other) && is_on_this_pc(&w, &first, "20261221A") && is_on_this_pc(&w, &second, "20261221A"), "{goes}");
        w.headset.inside().the_store_brings_it = true;
        w.headset.inside().in_the_store = LATER;
        let told = w.does(Wanted::Restore);
        let files = other.len();
        assert!(told.is_done().asked()[0].contains(&format!("from {X}: {files} files. You can put that one back afterwards.")), "{}", told.asked()[0]);
        w.plays_with(offered);
    }
    // Both fit: he chooses, and the one that he has chosen is the one that he is offered again some day.
    for wants_the_earlier_one in [true, false] {
        let w = begins(0, 0);
        let (first, second) = (lies_in(&w, SAVE_NEWER), w.save());
        let told = installs_and_says(&w, if wants_the_earlier_one { yes } else { the_one_in_the_game });
        assert!(asks_which(told.is_done()) && told.asked()[0].contains("\nBoth are from a newer version.\nItems that only the newer version has"), "{}", told.asked()[0]);
        has_the_older_one(&w);
        let (chosen, other) = if wants_the_earlier_one { (&first, &second) } else { (&second, &first) };
        w.plays_with(chosen);
        assert!(&lies_in(&w, SAVE_NEWER) == chosen && is_put_aside(&w, other));
    }
}

/// His save could not go into the older version. Some weeks later he wants the original game back, with that save, and it ends before anything has gone. Whatever
/// he presses then, the older version never gets that save, and nothing on the page speaks of an installation that was cut off.
#[test]
fn a_way_back_that_ends_before_it_begins() {
    for plays in [true, false] {
        let begins = || {
            let w = with_the_later_one(&of_the_later_one(1));
            {
                let mut inside = w.headset.inside();
                (inside.the_store_brings_it, inside.in_the_store) = (true, LATER);
            }
            let save = w.save();
            installs(&w).is_done();
            w.headset.opens_and_quits();
            if plays { w.headset.plays(); } else { w.headset.inside().storage.remove(FILES); }
            w.headset.inside().calls.clear();
            (w, save)
        };
        let (w, _) = begins();
        w.does(Wanted::Restore).is_done();
        let calls = w.headset.inside().calls.clone();
        let laid = calls.iter().position(|c| c.contains("coop-restore.part' '/sdcard/ModData/com.rustltd.h3vr2/coop-restore.new'")).unwrap();
        let goes = calls.iter().position(|c| c.contains("pm uninstall")).unwrap();
        for at in laid + 2..=goes + 1 {
            for again in [Wanted::Install, Wanted::Restore] {
                let (w, save) = begins();
                let now = w.save();
                w.headset.inside().pull_at = Some((at, Moment::Before));
                assert!(!w.does(Wanted::Restore).done());
                {
                    let mut inside = w.headset.inside();
                    (inside.cable_is_out, inside.pull_at) = (false, None);
                }
                let seen = w.looks();
                assert!(seen.game == "modded" && seen.says.is_empty() && seen.the_mod.unwrap().current, "{at}: {}", seen.says);
                assert_eq!((w.save(), lies_in(&w, SAVE_NEWER)), (now.clone(), save.clone()));
                w.does(again).is_done();
                if again == Wanted::Install {
                    assert_eq!(w.save(), now);
                    let start = w.headset.opens_and_quits();
                    assert!(start.with_a_save() == plays && matches!(start, Start::Plays { .. }), "{at}: {start:?}");
                } else {
                    is_back(&w, LATER);
                    w.plays_with(&save);
                }
                assert!(w.headset.inside().wrong.is_empty(), "{at}: {:?}", w.headset.inside().wrong);
            }
        }
    }
}

/// Whatever has laid it there: through the last door no save gets into a version that can't open it. It lies aside then, and the last page says so.
#[test]
fn the_last_door() {
    for (has_a_journal, plays) in [(true, false), (false, false), (true, true), (false, true)] {
        // The older version is in its place with the mod, and a save lies ready for it that it can't open: as an older program has left it.
        let w = World::modded();
        let save = of_the_later_one(1);
        if !plays { w.headset.inside().storage.remove(FILES); }
        let now = w.save();
        {
            let mut inside = w.headset.inside();
            for (name, bytes) in &save {
                inside.puts(&format!("{SAVE_ON_ITS_WAY}/{name}"), bytes);
            }
            inside.puts(&format!("{SAVE_ON_ITS_WAY}/ready"), format!("{ID}\n{}\n", save.len()).as_bytes());
            if has_a_journal {
                let kept = crate::journal::Kept { id: ID.into(), files: sums(&save) };
                let j = Journal { what: What::Install, was: "/data/app/gone".into(), build: Some(BUILD), ..Journal::only_the_save(kept) };
                inside.puts(JOURNAL, serde_json::to_string(&j).unwrap().as_bytes());
            }
            // Nothing is taken away here, and the copies are those of whoever has laid it there.
            let elsewhere = w.folder.0.join("another PC").join(ID);
            for (name, bytes) in &save {
                fs::create_dir_all(elsewhere.join(name).parent().unwrap()).unwrap();
                fs::write(elsewhere.join(name), bytes).unwrap();
            }
            inside.pcs.push(w.folder.0.join("another PC"));
        }
        assert_eq!(w.looks().game, "unfinished");
        let told = w.does(Wanted::Install);
        assert!(told.is_done().asked().is_empty(), "nobody is asked about a save that can't come: {}", told.story());
        assert_eq!(lies_in(&w, SAVE_NEWER), sums(&save));
        let next = told.next();
        assert!(next.contains("Your earlier save is safe on the headset and on this PC.") && next.contains("You start from the beginning.") != plays && !next.contains("Your save is put back when"), "journal: {has_a_journal}, plays: {plays}\n{next}\n{}", told.story());
        w.is_installed();
        if plays { w.plays_with(&now) } else { begins_anew(&w) }
    }
}

/// A modded copy of another version gives way, and an earlier save goes along. The cable comes out after the journal, and nothing has gone. He plays the game that is
/// still there, and then he presses Continue on the flag, where nobody looks first: he is asked again, and gets the save that he takes.
#[test]
fn continue_while_the_modded_copy_is_still_there() {
    for build in [LATER, EARLIER] {
        let begins = || {
            let w = World::small();
            w.headset.installs_from_the_store(build);
            w.headset.inside().lay(crate::game::modded(&apk::store(build), &apk::key()).unwrap().apk);
            let before = of_the_later_one(0);
            let mut inside = w.headset.inside();
            inside.storage.remove(FILES);
            for (name, bytes) in &before {
                inside.puts(&format!("{WAITING_SAVE}/{name}"), bytes);
            }
            inside.puts(&format!("{WAITING_SAVE}/ready"), format!("{ID}\n{}\n\n{build} x\n", before.len()).as_bytes());
            drop(inside);
            (w, sums(&before))
        };
        let job = |w: &World| out_of(&his_folder(w));
        let (w, _) = begins();
        w.job(job(&w), yes).is_done();
        let goes = w.headset.inside().calls.iter().position(|c| c.contains("pm uninstall")).unwrap() + 1;
        for (at, wants_the_earlier_one) in [(goes - 1, true), (goes - 1, false), (goes, true), (goes, false)] {
            let (w, before) = begins();
            let job = job(&w);
            w.headset.inside().pull_at = Some((at, Moment::Before));
            assert!(!w.job(job.clone(), yes).done());
            {
                let mut inside = w.headset.inside();
                (inside.cable_is_out, inside.pull_at) = (false, None);
            }
            w.headset.plays();
            let now = w.save();
            let told = w.job(job, if wants_the_earlier_one { yes } else { the_one_in_the_game });
            assert!(asks_which(told.is_done()), "{}", told.story());
            has_the_older_one(&w);
            w.plays_with(if wants_the_earlier_one { &before } else { &now });
            if build == LATER {
                assert!([&before, &now].iter().all(|s| lies_in(&w, SAVE_NEWER) == **s || is_put_aside(&w, s)), "both of them stay on the headset");
            }
        }
    }
}

/// The installation was cut off after the new copy had come, and its data are gone since. Whoever stops then reads that this can't be played.
#[test]
fn stopped_before_a_game_without_its_data() {
    let w = cut_off_at("cp '/data/local/tmp", 0);
    w.headset.inside().storage.remove(DATA_COPY);
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.older.is_some(), "{seen:?}");
    let told = w.job(out_of(&his_folder(&w)), |_| false);
    assert_eq!(told.sentence(), "Stopped. The game isn't ready yet, so don't open it. Your save is safe. Press Continue to finish.");
    assert!(told.asked()[0].contains("The unfinished copy of the game is removed, and version 20261115D with the mod is installed."), "{}", told.asked()[0]);
    // He goes on, and the cable comes out just before the unfinished copy goes. It is still there, and still of no use: nobody says that the mod is ready.
    [FILES, WAITING_SAVE, SAVE_ON_ITS_WAY].iter().for_each(|f| w.headset.inside().storage.remove(f));
    w.headset.goes_wrong("pm uninstall", Fault::Refuse("Failure [DELETE_FAILED_INTERNAL_ERROR]"));
    assert!(!installs(&w).done());
    let seen = w.looks();
    assert_eq!((seen.game, seen.says.is_empty()), ("unfinished", false), "{seen:?}");
    installs(&w).is_done();
    has_the_older_one(&w);
}

/// Everything that he can read in all this: no word that says "he", and "try again" only where the same button helps.
#[test]
fn the_words_of_it() {
    let mut all = String::new();
    for begins in [(|| with_the_later_one(&of_the_later_one(0))) as fn() -> World, || with_the_later_one(&of_the_later_one(1)), cut_off_and_nothing_lies_ready, || with_a_modded_later_one(&apk::key()), || cut_off_at("pm install", 1)] {
        let w = begins();
        all += &format!("{:?}", w.looks());
        let told = installs(&w);
        all += &told.is_done().events.iter().filter(|e| !matches!(e, Event::Line { .. })).map(|e| format!("{e:?}\n")).collect::<String>();
    }
    let words: std::collections::BTreeSet<String> = all.split(|c: char| !c.is_alphabetic()).map(str::to_lowercase).collect();
    for never in ["he", "him", "his", "please", "successfully"] {
        assert!(!words.contains(never), "{never}");
    }
}
