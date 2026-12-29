//! What only a real headset has shown, on the evening when he tried the program on his own: who may read what the game makes anew, for whom the game is installed, a
//! save of the newest version, and what he has to know while he has the headset on his head.

use super::older_version::{cut_off_and_nothing_lies_ready, has_the_older_one, his_folder, lies_in, sums, with_the_later_one, yes};
use super::*;
use crate::copies::{self, Copy, FITS, LATER as ONLY_LATER, LOSES, NONE};
use crate::game::BUILD;
use crate::paths::{FILES, SAVE_NEWER, SAVE_ON_ITS_WAY, WAITING_SAVE};
use crate::pretend::apk::LATER;
use crate::pretend::{Fault, in_the_vault, saved};

type Bytes = BTreeMap<String, Vec<u8>>;
type Files = BTreeMap<String, String>;

const PRESENTS: &str = "SaveData/Profile1/footlong.base/MeatmasGifts2026.json.gz";
const THE_RUN: &str = "SaveData/Profile1/footlong.base/FacilityRunInProgress.json.gz";

pub(super) fn no(_: &Event) -> bool {
    false
}

pub(super) fn the_copies(w: &World) -> Vec<PathBuf> {
    let mut all: Vec<PathBuf> = fs::read_dir(w.pc.places.saves()).into_iter().flatten().flatten().map(|e| e.path()).collect();
    all.sort();
    all
}

pub(super) fn from_pc(folder: &Path) -> Job {
    Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::SaveFromPc) }
}

pub(super) fn down(w: &World) -> Job {
    Job { folder: Some(his_folder(w).display().to_string()), ..wanted(Wanted::Install) }
}

/// The titles and texts of what he has been asked to do in the headset.
fn has_to_do(told: &Told) -> Vec<String> {
    told.events.iter().filter_map(|e| if let Event::Wait { title, text, .. } = e { Some(format!("{title}: {text}")) } else { None }).collect()
}

// -------------------------------------------------------------------- what the game makes anew

/// The original game is back with his save, and he plays: the game makes files that were not there, and a whole new slot. All of that can be copied afterwards.
#[test]
fn what_the_game_makes_in_a_save_that_was_put_back() {
    let w = World::modded();
    w.does(Wanted::Restore).is_done();
    w.headset.plays();
    for name in [PRESENTS, "SaveData/Profile2/footlong.base/Stores.json.gz", "Vault/Objects/a new one.json.gz"] {
        w.headset.inside().writes(name, &saved(0, name, &[]));
    }
    let save = w.save();
    let told = w.does(Wanted::CopySave);
    assert!(!told.is_done().next().contains("can't be copied"), "{}", told.next());
    assert!(the_copies(&w).iter().any(|c| is_copy(c, &save)), "{}", told.story());
    w.does(Wanted::Install).is_done();
    w.plays_with(&save);
}

/// What can be copied of it.
pub(super) fn open_part(w: &World) -> Files {
    let inside = w.headset.inside();
    inside.save().into_iter().filter(|(n, _)| inside.storage.the_shell_may(&format!("{FILES}/{n}"), 4)).collect()
}

const NAMED: &str = "can't be copied: MeatmasGifts2026 (save slot 2), save slot 3.";

#[test]
fn what_only_the_game_can_read() {
    // He only wants a copy: he gets the rest, whole, and reads what is not in it.
    let w = World::small();
    w.headset.inside().keeps_a_part_for_itself();
    let open = open_part(&w);
    let told = w.does(Wanted::CopySave);
    assert!(told.is_done().next().contains(NAMED) && told.next().contains("can't be copied") && !told.next().contains("They are deleted with the game"), "{}", told.next());
    let copy = the_copies(&w).remove(0);
    let there = crate::files::below(&copy).unwrap();
    assert!(is_copy(&copy, &open) && there.len() == open.len() + 1, "an empty file looks like one of his: {there:?}");
    let says = fs::read_to_string(copy.join("game-version.txt")).unwrap();
    assert!(says.starts_with("This save is from version 20261115D of the game, build 200522.\r\n") && says.contains(PRESENTS), "{says}");
    let listed = copies::all(&w.pc.places.saves(), Some(BUILD)).remove(0);
    assert_eq!((listed.missing.as_str(), listed.files), ("MeatmasGifts2026 (save slot 2), save slot 3", open.len()));

    // The game goes: he hears it before, by name, and has to say that he knows it.
    let w = World::small();
    w.headset.inside().keeps_a_part_for_itself();
    let (open, before) = (open_part(&w), w.save());
    let told = w.job(wanted(Wanted::Install), no);
    let question = &told.asked()[0];
    assert!(question.contains("They can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), save slot 3.") && question.ends_with("What can't be copied is lost"), "{question}");
    assert_eq!((told.sentence(), w.save()), ("Stopped. Your game and your save are as they were.", before));
    w.does(Wanted::Install).is_done();
    w.is_installed();
    w.plays_with(&open);

    // Another save goes into the game: nothing of the one that is there is thrown away, because of a part of it there is no copy.
    let w = World::small();
    w.does(Wanted::CopySave).is_done();
    let (copy, first) = (the_copies(&w).remove(0), w.save());
    w.headset.plays();
    w.headset.inside().keeps_a_part_for_itself();
    let told = w.job(from_pc(&copy), yes);
    assert!(told.is_done().asked()[0].contains(NAMED) && told.asked()[0].contains("They stay on the headset, beside the save, until the game is exchanged."), "{}", told.asked()[0]);
    w.plays_with(&first);
    let inside = w.headset.inside();
    let kept: Vec<String> = inside.storage.below(FILES).into_iter().filter(|p| p.contains("/SaveData.before-")).collect();
    assert!(["MeatmasGifts2026.json.gz", "Stores.json.gz"].iter().all(|n| kept.iter().any(|p| p.ends_with(n))), "{kept:?}");
}

/// Nothing of it can be read. He is not stopped for good, and nobody tells him that there is no save.
#[test]
fn nothing_of_it_can_be_read() {
    let w = World::small();
    w.headset.inside().keeps_all_for_itself();
    let told = w.does(Wanted::CopySave);
    assert!(told.sentence().starts_with("This part of your save can't be copied: save slot 1."), "{}", told.sentence());
    let told = w.does(Wanted::Install);
    let question = &told.is_done().asked()[0];
    assert!(question.contains("\nYour save will be deleted.\n") && question.contains("You start from the beginning.") && !question.contains("There is no save"), "{question}");
    w.is_installed();
}

// -------------------------------------------------------------------- the accounts of the headset

/// Only his own account gets the game. So the next exchange doesn't ask about the saves of others who have never had one.
#[test]
fn only_for_his_own_account() {
    let w = World::small();
    w.does(Wanted::Install).is_done();
    assert_eq!(w.headset.inside().never_opened, 0);
    let installs: Vec<String> = w.headset.inside().calls.iter().filter(|c| c.contains("pm install")).cloned().collect();
    assert!(installs.len() == 2 && installs.iter().all(|c| c.contains("pm install --user 0 ")), "{installs:?}");
    // An earlier version of this program has put it onto another account as well. There it was never opened.
    let w = World::modded();
    w.headset.inside().never_opened = 1;
    let told = w.does(Wanted::Restore);
    assert!(!told.is_done().asked()[0].contains("account"), "{}", told.asked()[0]);
    // With one who has played it is another thing.
    let w = World::modded();
    (w.headset.inside().never_opened, w.headset.inside().other_accounts) = (1, 1);
    assert!(w.does(Wanted::Restore).is_done().asked()[0].contains("1 other account on this headset has the game too. It loses the game and its save"));
}

// -------------------------------------------------------------------- a save of the newest version

/// As the later version really leaves it: one file with another number, mostly without a run in it, one that the older one has never heard of, and everything else
/// as ever.
pub(super) fn of_the_newest(run: serde_json::Value) -> Bytes {
    let pack = |all: serde_json::Value| {
        let mut gz = flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::fast());
        std::io::Write::write_all(&mut gz, all.to_string().as_bytes()).and_then(|_| gz.finish()).unwrap()
    };
    BTreeMap::from([
        ("SaveData/Profile1/footlong.base/Inventory.json.gz".into(), saved(0, "his stash", &[0, 0])),
        ("SaveData/Profile1/footlong.base/PlayStats.json.gz".into(), pack(serde_json::json!({ "Version": 0, "Data": { "CampaignDeployCount": 3 } }))),
        (PRESENTS.into(), saved(0, "opened", &[])),
        (THE_RUN.into(), pack(serde_json::json!({ "Version": 1, "Data": { "run": run } }))),
        ("Vault/Objects/AK.json.gz".into(), in_the_vault("AK", 0)),
    ])
}

/// What of that the older one gets.
pub(super) fn without_what_stays(save: &Bytes) -> Files {
    sums(&save.iter().filter(|(n, _)| ![PRESENTS, THE_RUN].contains(&&n[..])).map(|(n, b)| (n.clone(), b.clone())).collect())
}

pub(super) fn a_run() -> serde_json::Value {
    serde_json::json!({ "seed": 7, "isMultiLevelRun": true })
}

#[test]
fn a_save_of_the_newest_version_goes_along() {
    for (run, has_a_run) in [(serde_json::Value::Null, false), (a_run(), true)] {
        let save = of_the_newest(run);
        let w = with_the_later_one(&save);
        let told = w.job(down(&w), yes);
        let question = &told.is_done().asked()[0];
        assert!(question.contains("Your save comes along: money, level, stash, merchants and statistics.") && !question.contains("from the beginning"), "{question}");
        assert_eq!(question.contains("The run that you have saved will be lost."), has_a_run, "{question}");
        has_the_older_one(&w);
        // The older one gets what it can open; all of it is on the headset for the way back, and on this PC.
        assert_eq!((lies_in(&w, WAITING_SAVE), lies_in(&w, SAVE_NEWER)), (without_what_stays(&save), sums(&save)));
        assert!(the_copies(&w).iter().any(|c| is_copy(c, &sums(&save))));
        w.plays_with(&without_what_stays(&save));
        // Back to the newest version: as it was.
        (w.headset.inside().the_store_brings_it, w.headset.inside().in_the_store) = (true, LATER);
        w.does(Wanted::Restore).is_done();
        w.plays_with(&sums(&save));
    }
}

/// What he is asked before the version that the mod needs is fetched.
pub(super) fn asked_before_the_download(w: &World) -> Vec<String> {
    let Ok(h) = crate::headset::Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
    let seen = crate::save::at_first_sight(&h, &w.pc.places, &Report::quiet()).unwrap();
    let (heard, answers): (Arc<Mutex<Vec<String>>>, Arc<Mutex<Option<Report>>>) = Default::default();
    let (hears, own) = (heard.clone(), answers.clone());
    let r = Report::new(move |e| {
        if let Event::Ask { text, .. } = e {
            hears.lock().unwrap().push(text);
            own.lock().unwrap().as_ref().unwrap().answer(true);
        }
    });
    *answers.lock().unwrap() = Some(r.clone());
    crate::question::before_the_download(seen, 0, false, &r).unwrap();
    *answers.lock().unwrap() = None;
    std::mem::take(&mut *heard.lock().unwrap())
}

/// Whoever has it fetched hears of his run before that, and not after an hour.
#[test]
fn the_run_is_named_before_the_download() {
    assert!(asked_before_the_download(&with_the_later_one(&of_the_newest(serde_json::Value::Null))).is_empty());
    let asked = asked_before_the_download(&with_the_later_one(&of_the_newest(a_run())));
    assert!(asked.len() == 1 && asked[0].contains("\nThe run that you have saved will be lost."), "{asked:?}");
}

/// The cable comes out at every call of it.
#[test]
fn the_cable_comes_out_while_a_part_of_it_stays_behind() {
    use super::cut_off::{ANOTHER_PC, NOTHING, Story, at_every_call};
    use crate::pretend::Moment;
    let story = || Story {
        begins: || with_the_later_one(&of_the_newest(a_run())),
        save: World::save,
        goes: |w| if w.looks().older.is_some() { w.job(down(w), yes) } else { w.does(Wanted::Install) },
        ends: |w, save| {
            has_the_older_one(w);
            assert_eq!(&lies_in(w, SAVE_NEWER), save);
            w.plays_with(&without_what_stays(&of_the_newest(a_run())));
        },
    };
    at_every_call(story(), &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], NOTHING);
    at_every_call(story(), &[Moment::Middle, Moment::After], ANOTHER_PC);
}

/// "Put an earlier one back" with one of the newest version, also with one of which nobody has noted that: what the older one can't open stays out of it.
#[test]
fn an_earlier_save_of_the_newest_version() {
    for noted in [true, false] {
        for modded in [true, false] {
            let w = if modded { World::modded() } else { World::small() };
            let save = of_the_newest(a_run());
            let folder = lay_a_copy(&w, "2026-12-26_1553_newer-version", &save, noted.then_some("This save is from version 20261221A of the game, build 200609.\r\n"));
            let told = w.job(from_pc(&folder), yes);
            let question = &told.is_done().asked()[0];
            let which = if noted { "from version 20261221A" } else { "from version 20261221A or a later one" };
            assert!(question.contains(&format!("The save from 26 Dec 2026, 15:53, {which}, 5 files,")) && question.contains("Items that only the newer version has will be lost") && question.contains("The run that was saved in it will be lost."), "{question}");
            w.headset.opens_and_quits();
            let there = w.save();
            assert!(without_what_stays(&save).iter().all(|(n, s)| there.get(n) == Some(s)) && !there.contains_key(THE_RUN) && !there.contains_key(PRESENTS), "{there:?}");
            assert!(w.headset.inside().wrong.is_empty(), "{:?}", w.headset.inside().wrong);
            assert!(is_copy(&folder, &sums(&save)), "the copy is only read");
        }
    }
}

/// An earlier version of this program has laid all of it ready for the older one. Through the last door only that goes which it can open.
#[test]
fn a_save_that_an_earlier_program_has_laid_ready() {
    let w = World::modded();
    w.headset.inside().storage.remove(FILES);
    let save = of_the_newest(serde_json::Value::Null);
    {
        let mut inside = w.headset.inside();
        save.iter().for_each(|(name, bytes)| inside.puts(&format!("{SAVE_ON_ITS_WAY}/{name}"), bytes));
        inside.puts(&format!("{SAVE_ON_ITS_WAY}/ready"), format!("2026-12-26_15.53.00\n{}\n\n200609 20261221A\n", save.len()).as_bytes());
    }
    lay_a_copy(&w, "elsewhere", &save, None);
    w.does(Wanted::Install).is_done();
    w.is_installed();
    assert_eq!(lies_in(&w, SAVE_NEWER), sums(&save));
    w.plays_with(&without_what_stays(&save));
}

/// The mod is on the later version, and all of the save waits for its first start there. Then the older version comes: what waits has the same name as what goes along, and
/// it is not the same. (Found by random walks.)
#[test]
fn what_waits_for_the_later_version_is_not_what_the_older_one_gets() {
    let save = of_the_newest(a_run());
    let w = with_the_later_one(&save);
    w.does(Wanted::Install).is_done();
    assert_eq!((w.looks().build, lies_in(&w, WAITING_SAVE)), (Some(LATER), sums(&save)));
    w.job(down(&w), yes).is_done();
    has_the_older_one(&w);
    assert_eq!((lies_in(&w, WAITING_SAVE), lies_in(&w, SAVE_NEWER)), (without_what_stays(&save), sums(&save)));
    w.plays_with(&without_what_stays(&save));
}

/// This PC also has what he had in the version that comes. Both are offered with date and version, that of the later one first, and whichever he takes: on the way back it is
/// the newest one that he finds.
#[test]
fn the_save_of_the_older_version_is_offered_too() {
    for takes_the_newer_one in [true, false] {
        let w = with_the_later_one(&of_the_newest(serde_json::Value::Null));
        let (now, before) = (w.save(), BTreeMap::from([("SaveData/Profile1/footlong.base/Inventory.json.gz".to_string(), saved(0, "before the update", &[]))]));
        lay_a_copy(&w, "2026-12-20 18.00.05", &before, Some("This save is from version 20261115D of the game, build 200522.\r\n"));
        lay_a_copy(&w, "2026-12-19 18.00.05 (20261115D)", &of_the_newest(serde_json::Value::Null), Some("This save is from version 20261115D of the game, build 200522.\r\n"));
        let told = w.job(down(&w), if takes_the_newer_one { yes } else { |e| matches!(e, Event::Ask { both: false, .. }) });
        let Some(Event::Ask { title, text, yes: first, no: second, saves, both: true, .. }) = told.is_done().events.iter().find(|e| matches!(e, Event::Ask { .. })) else { panic!("{}", told.story()) };
        assert_eq!((&title[..], &first[..], &second[..]), ("Which save do you want to keep playing?", "The save in the game now", "The one from the older version"));
        assert!(text.contains("Two saves can go along: the one in the game now, from version 20261221A, and one on this PC from 20 Dec 2026, 18:00, from version 20261115D, the version that comes now."), "{text}");
        let offered: Vec<(&str, &str, usize, &str)> = saves.iter().map(|s| (&s.when[..], &s.from[..], s.files, &s.says[..])).collect();
        assert_eq!(offered, [("In the game now", "from version 20261221A", 5, LOSES), ("20 Dec 2026, 18:00", "from version 20261115D", 1, "")]);
        has_the_older_one(&w);
        assert_eq!(lies_in(&w, SAVE_NEWER), now);
        w.plays_with(&if takes_the_newer_one { without_what_stays(&of_the_newest(serde_json::Value::Null)) } else { sums(&before) });
        w.headset.plays();
        (w.headset.inside().the_store_brings_it, w.headset.inside().in_the_store) = (true, LATER);
        let told = w.does(Wanted::Restore);
        assert!(told.is_done().asked()[0].contains("from version 20261221A, and the one in the game now"), "{}", told.asked()[0]);
        w.plays_with(&now);
    }
}

// -------------------------------------------------------------------- while he has the headset on his head

/// He opens the original game once, as he was told, takes the headset off and waits: the game goes on in the background, and nothing comes. He reads why.
#[test]
fn the_game_is_still_open() {
    let mut w = World::modded();
    let save = w.save();
    w.at_another_pc();
    w.headset.inside().the_store_brings_it = true;
    w.headset.inside().deeds.extend([Deed::Nothing, Deed::Install, Deed::Nothing, Deed::Open, Deed::Nothing, Deed::Nothing, Deed::Quit]);
    let told = w.does(Wanted::Restore);
    let does = has_to_do(told.is_done());
    assert!(told.asked()[0].contains("It comes back after you have opened the original game once and quit it again."), "{}", told.asked()[0]);
    assert_eq!(does.len(), 3, "{does:?}");
    assert!(does[0].starts_with("Open the original game once: Install the game from your library in the headset.") && does[1].starts_with("Open the original game once: Open it in the headset, wait for its menu, and quit it from there. Your save comes only after that"), "{does:?}");
    assert!(does[2].starts_with("Quit the game: The game is still open in the headset. Quit it from its own menu"), "{does:?}");
    w.plays_with(&save);
}

// -------------------------------------------------------------------- the copies on this PC

pub(super) fn lay_a_copy(w: &World, name: &str, save: &Bytes, says: Option<&str>) -> PathBuf {
    let folder = w.pc.places.saves().join(name);
    for (file, bytes) in save {
        fs::create_dir_all(folder.join(file).parent().unwrap()).unwrap();
        fs::write(folder.join(file), bytes).unwrap();
    }
    says.map(|s| fs::write(folder.join("game-version.txt"), s).unwrap());
    folder
}

pub(super) fn plain() -> Bytes {
    BTreeMap::from([("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(0, "x", &[]))])
}

#[test]
fn the_list_of_the_copies() {
    let w = World::small();
    let (old, new) = ("This save is from version 20261115D of the game, build 200522.\r\n", "This save is from version 20261221A of the game, build 200609.\r\n");
    lay_a_copy(&w, "2026-12-26 15.43.06", &plain(), Some(old));
    lay_a_copy(&w, "2026-12-26 15.43.06-2 (20261221A)", &of_the_newest(a_run()), Some(new));
    lay_a_copy(&w, "2026-12-24 09.05.00", &plain(), None);
    lay_a_copy(&w, "2026-12-26_1553", &of_the_newest(a_run()), None);
    lay_a_copy(&w, "my best save (1)", &plain(), Some(old));
    let too_new = BTreeMap::from([("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(2, "x", &[]))]);
    lay_a_copy(&w, "2026-12-27 10.00.00 (20270101A)", &too_new, Some("This save is from version 20270101A of the game, build 200700.\r\n"));
    lay_a_copy(&w, "2026-12-28 10.00.00.part", &plain(), None);
    fs::create_dir_all(w.pc.places.saves().join("something else")).unwrap();
    let says = |there: Option<u32>| copies::all(&w.pc.places.saves(), there).into_iter().map(|c| (c.when, c.from, c.says)).collect::<Vec<_>>();
    let line = |when: &str, from: &str, says: &'static str| (when.to_string(), from.to_string(), says);
    let (x, y) = ("from version 20261221A", "from version 20261115D");
    assert_eq!(says(Some(BUILD)), [
        line("27 Dec 2026, 10:00", "from version 20270101A", ONLY_LATER),
        line("26 Dec 2026, 15:53", "from version 20261221A or a later one", LOSES),
        line("26 Dec 2026, 15:43", x, LOSES),
        line("26 Dec 2026, 15:43", y, FITS),
        line("24 Dec 2026, 09:05", "version not known", FITS),
        line("my best save (1)", y, FITS),
    ]);
    // The newest version opens whatever there is from before it, and without a headset nobody knows.
    assert!(says(Some(LATER)).iter().skip(1).all(|c| c.2 == FITS) && says(Some(LATER))[0].2 == LOSES);
    assert!(says(None).iter().all(|c| c.2.is_empty()));
    assert!(copies::all(&w.pc.places.saves(), None).iter().all(|c| !c.before), "none of them is from before an exchange");
}

/// The one from before the last exchange is named, and new copies carry the version in their name.
#[test]
fn the_copy_from_before_the_exchange() {
    let w = World::small();
    w.does(Wanted::CopySave).is_done();
    w.does(Wanted::Install).is_done();
    w.headset.plays();
    w.does(Wanted::CopySave).is_done();
    let all: Vec<Copy> = copies::all(&w.pc.places.saves(), Some(BUILD));
    assert_eq!(all.iter().map(|c| c.before).collect::<Vec<_>>(), [false, true]);
    assert!(all.iter().all(|c| c.folder.file_name().unwrap().to_string_lossy().ends_with(" (20261115D)") && c.from == "from version 20261115D"), "{all:?}");
    // He is stopped before anything goes: that was no exchange.
    let w = World::small();
    w.job(wanted(Wanted::Install), no);
    assert!(copies::all(&w.pc.places.saves(), None).iter().all(|c| !c.before));
}

/// "2026-12-26 15.43.06 (20261115D)" on this PC, "2026-12-26_15.43.06_20261115D" on the headset, and the names of earlier programs are still read.
#[test]
fn a_copy_and_its_name_on_the_headset() {
    let w = World::small();
    let saves = w.pc.places.saves();
    for (folder, id) in [
        ("2026-12-26 15.43.06 (20261115D)", "2026-12-26_15.43.06_20261115D"),
        ("2026-12-26 15.43.07-2 (20261115D)", "2026-12-26_15.43.07-2_20261115D"),
        ("2026-12-26 15.43.08 (build 200609)", "2026-12-26_15.43.08_build_200609"),
        ("2026-12-26 15.43.09", "2026-12-26_15.43.09"),
        ("2026-12-26_1553_newer-version-20261221A", "2026-12-26_1553_newer-version-20261221A"),
        ("my best save (1)", "my_best_save_1"),
    ] {
        let copy = lay_a_copy(&w, folder, &plain(), None);
        assert_eq!(crate::save::id_of(folder), id);
        for id in [id.to_string(), crate::save::once_more(id), crate::save::once_more(&crate::save::once_more(id))] {
            assert!(id.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b)), "the mod takes nothing else: {id}");
            let known = crate::save::Save::known(&saves, &crate::journal::Kept { id: id.clone(), files: sums(&plain()) });
            assert_eq!(known.map(|k| k.folder), Some(copy.clone()), "{id}");
        }
    }
    // The other way round, at a PC that has never had it.
    w.does(Wanted::Install).is_done();
    let first = the_copies(&w).into_iter().find(|c| is_copy(c, &w.headset.inside().storage.contents(WAITING_SAVE).into_iter().filter(|(n, _)| n != "ready").collect())).unwrap();
    let mut w = w;
    w.at_another_pc();
    w.headset.inside().the_store_brings_it = true;
    w.does(Wanted::Restore).is_done();
    assert!(the_copies(&w).iter().any(|c| c.file_name() == first.file_name()), "{:?}", the_copies(&w));
}

/// He shows a folder that has something to do with a copy, whichever it is.
#[test]
fn the_copy_that_he_means() {
    let w = World::small();
    let saves = w.pc.places.saves();
    let copy = lay_a_copy(&w, "2026-12-26 15.43.06", &of_the_newest(a_run()), None);
    fs::create_dir_all(copy.join("SaveData.before-x").join("Profile0")).unwrap();
    let documents = saves.parent().unwrap().parent().unwrap().to_path_buf();
    for shown in ["", "SaveData", "Vault", "SaveData/Profile1", "SaveData/Profile1/footlong.base", "Vault/Objects"].map(|p| if p.is_empty() { copy.clone() } else { copy.join(p) }).into_iter().chain([saves.clone(), saves.parent().unwrap().into(), documents]) {
        assert_eq!(copies::meant_by(&shown), Ok(copy.clone()), "{}", shown.display());
        let found = copies::look_at(&shown, Some(BUILD));
        assert!(found.copy.is_some_and(|c| c.folder == copy && c.says == LOSES) && found.says.is_empty());
    }
    // What the mod has moved aside is another save, and nothing of the program's.
    assert_eq!(copies::meant_by(&copy.join("SaveData.before-x")), Err(NONE.into()));
    lay_a_copy(&w, "2026-12-26 15.43.07", &plain(), None);
    assert_eq!(copies::meant_by(&saves), Err("There are 2 saves in this folder. Choose the folder of one of them.".into()));
    let elsewhere = w.folder.0.join("Vault");
    fs::create_dir_all(elsewhere.join("pictures")).unwrap();
    for nothing in [elsewhere.join("pictures"), elsewhere.join("not there")] {
        assert_eq!(copies::look_at(&nothing, None), copies::Shown { copy: None, says: NONE.into() }, "{}", nothing.display());
    }
    // The work finds it in the same way.
    let told = w.job(from_pc(&copy.join("SaveData").join("Profile1")), yes);
    assert!(told.is_done().asked()[0].contains("The save from 26 Dec 2026, 15:43, from version 20261221A or a later one, 5 files"), "{}", told.asked()[0]);
    let told = w.job(from_pc(&elsewhere.join("pictures")), yes);
    assert!(told.sentence().starts_with(&format!("{NONE} The folders with a date in ")), "{}", told.sentence());
}

// -------------------------------------------------------------------- what is known after a work

/// Does a work as the window does it. Returns what the page gets at once afterwards.
pub(super) fn does_and_knows(w: &World, job: &Job) -> Option<Seen> {
    let answers: Arc<Mutex<Option<Report>>> = Arc::default();
    let (own, headset) = (answers.clone(), w.headset.clone());
    let r = Report::new(move |e| {
        if matches!(e, Event::Wait { .. }) {
            headset.does_what_is_wanted();
        }
        if matches!(e, Event::Ask { .. }) {
            own.lock().unwrap().as_ref().unwrap().answer(true);
        }
    });
    *answers.lock().unwrap() = Some(r.clone());
    job::run_and_look(&w.pc, job, &r);
    *answers.lock().unwrap() = None;
    w.pc.seen.lock().unwrap().clone()
}

/// "Done" brings the first page back at once: it knows what the work has left there, and the look that comes after it says the same, without the game's package being
/// read again.
#[test]
fn the_first_page_is_there_at_once() {
    let library = || { let w = World::modded(); (w.headset.inside().the_store_brings_it, w.headset.inside().in_the_store) = (true, LATER); fs::remove_file(w.pc.places.store_apk(BUILD)).unwrap(); w };
    let works: Vec<(&str, World, Job)> = vec![
        ("install", World::small(), wanted(Wanted::Install)),
        ("the older version", with_the_later_one(&of_the_newest(a_run())), Job::clone(&down(&World::small()))),
        ("cut off, and nothing lies ready", cut_off_and_nothing_lies_ready(), Job::clone(&down(&World::small()))),
        ("back", World::modded(), wanted(Wanted::Restore)),
        ("back from the library", library(), wanted(Wanted::Restore)),
        ("copy", World::small(), wanted(Wanted::CopySave)),
        ("off", World::modded(), wanted(Wanted::Off)),
        ("on", World::modded(), wanted(Wanted::On)),
    ];
    for (name, w, job) in works {
        w.looks(); // so it was before he has pressed anything
        let job = if job.folder.is_some() { down(&w) } else { job };
        let knows = does_and_knows(&w, &job).unwrap_or_else(|| panic!("{name}: nothing is known"));
        let from = w.headset.inside().calls.len();
        assert_eq!(w.looks(), knows, "{name}");
        let calls = w.headset.inside().calls[from..].to_vec();
        assert!(!calls.iter().any(|c| c.starts_with("pull") || c.contains("base.apk")), "{name}: {calls:#?}");
    }
    // It has stopped in the middle: the page knows that as well.
    let w = World::small();
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert_eq!(does_and_knows(&w, &wanted(Wanted::Install)).map(|s| s.game), Some("unfinished"));
    // The cable is out: that is what the page says. And one that doesn't answer is not asked again, because he waits for the end.
    let w = World::small();
    w.headset.goes_on_at("cp '/sdcard/Android/obb", |h| h.inside().cable_is_out = true);
    assert!(does_and_knows(&w, &wanted(Wanted::Install)).is_none());
    // Files out of a folder: no headset hears of it.
    let w = World::small();
    let files = Job { target: w.folder.0.join("made").display().to_string(), folder: Some(his_folder(&w).display().to_string()), ..wanted(Wanted::Files) };
    assert!(does_and_knows(&w, &files).is_none() && w.headset.inside().calls.is_empty());
}

/// The same headset the next time that the program is opened: the package of the game is not read again. Another headset, or another game, is.
#[test]
fn the_next_time_the_program_is_opened() {
    let w = World::small();
    let first = w.looks();
    // When the program ends it puts away the package that it has fetched.
    let again = |w: &World| { let _ = fs::remove_dir_all(w.pc.places.passing()); let mut other = World::with(w.headset.clone()); other.pc = pretend::pc(&w.headset, &w.folder.0.join("PC 1 (Çağrı's)")); other };
    let pulls = |w: &World| w.headset.inside().calls.iter().filter(|c| c.starts_with("pull /data/app")).count();
    assert_eq!(pulls(&w), 1);
    let next = again(&w);
    assert_eq!((next.looks().game, next.looks().build, pulls(&w)), (first.game, first.build, 1));
    w.headset.installs_from_the_store(LATER);
    assert_eq!((again(&w).looks().build, pulls(&w)), (Some(LATER), 2));
    // What another version of this program has thought of it doesn't count, and neither does something else in its place.
    for damage in ["{\"program\":\"0.0.1\",\"copies\":[]}", "no list"] {
        fs::write(w.pc.places.known(), damage).unwrap();
        let before = pulls(&w);
        assert_eq!((again(&w).looks().build, pulls(&w)), (Some(LATER), before + 1));
    }
}
