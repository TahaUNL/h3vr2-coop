//! What somebody has found who had not written any of it, before the second try on a real headset: parts of a save that lie beside the one in the game, his name and his
//! settings on the way there and back, folders of other games, copies that are the same one, and sentences that were not so.

use super::after_his_try::*;
use super::cut_off::{NOTHING, Story, at_every_call};
use super::older_version::{asks_which, his_folder, is_put_aside, lies_in, the_one_in_the_game, weeks_later, with_the_later_one, yes};
use super::*;
use crate::copies::{self, NONE, Shown};
use crate::game::BUILD;
use crate::paths::{FILES, LIBRARY, SAVE_NEWER, SETTINGS};
use crate::pretend::apk::LATER;
use crate::pretend::{Fault, Moment, saved};

const OLD: &str = "This save is from version 20261115D of the game, build 200522.\r\n";

/// The copies that this program has made, the oldest first.
fn made(w: &World) -> Vec<PathBuf> {
    the_copies(w).into_iter().filter(|c| c.file_name().unwrap().to_string_lossy().starts_with("20")).collect()
}

fn title(told: &Told) -> &str {
    match told.events.last() {
        Some(Event::Done { title, .. }) => title,
        other => panic!("{other:?}"),
    }
}

/// He puts an earlier save back, and the one that was there has parts that only the game can read. They lie beside the save from then on, until the game goes: then he hears of
/// them once more, by name, and has to say that he knows it.
#[test]
fn what_only_the_game_can_read_lies_beside_the_save() {
    for (modded, goes) in [(false, Wanted::Install), (true, Wanted::Restore)] {
        let w = if modded { World::modded() } else { World::small() };
        w.does(Wanted::CopySave).is_done();
        let copy = made(&w).remove(0);
        w.headset.plays();
        w.headset.inside().keeps_a_part_for_itself();
        let told = w.job(from_pc(&copy), yes);
        let question = &told.is_done().asked()[0];
        assert!(question.contains("These parts of the save in the game now can't be copied") && question.contains("They stay on the headset, beside the save, until the game is exchanged."), "{question}");
        w.headset.opens_and_quits();
        // As long as the game stays nothing is lost.
        let told = w.does(Wanted::CopySave);
        assert!(!told.is_done().next().contains("can't be copied"), "{}", told.next());

        let told = w.job(wanted(goes), no);
        let question = &told.asked()[0];
        let beside = "\nParts of an earlier save will be deleted.\nThat one lies beside your save on the headset. These parts can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), save slot 3.";
        assert!(question.contains(beside) && question.ends_with("\nWhat can't be copied is lost") && !question.contains("arts of your save"), "{question}");
        let save = w.save();
        w.does(goes).is_done();
        w.plays_with(&save);
    }
}

/// Before he waits for a download of an hour, and before he uninstalls a copy of the game himself, he hears of it as well.
#[test]
fn what_only_the_game_can_read_and_what_he_does_then() {
    let w = with_the_later_one(&with_another_slot(serde_json::Value::Null));
    assert!(asked_before_the_download(&w).is_empty());
    w.headset.inside().keeps_a_part_for_itself();
    let asked = asked_before_the_download(&w);
    assert!(asked.len() == 1 && asked[0].contains("They can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), save slot 3."), "{asked:?}");

    let w = World::small();
    w.headset.inside().keeps_a_part_for_itself();
    w.headset.inside().lay(apk::foreign());
    let next = w.does(Wanted::CopySave).is_done().next();
    assert!(next.contains("They are deleted with the game, and nobody can bring them back.") && next.contains("Now uninstall the game"), "{next}");
}

/// Of the newest version, with something in the first slot as well.
fn with_another_slot(run: serde_json::Value) -> BTreeMap<String, Vec<u8>> {
    let mut save = of_the_newest(run);
    save.insert("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(0, "the first slot", &[]));
    save
}

/// What nobody could copy nobody can bring back: so no sentence says that the save is kept whole, or that he can have it back as it was.
#[test]
fn a_save_of_the_newest_version_that_is_not_whole() {
    let not_so = ["whole", "as it was", "as they were"];
    let w = with_the_later_one(&with_another_slot(serde_json::Value::Null));
    w.headset.inside().keeps_a_part_for_itself();
    let question = w.job(down(&w), no).asked().remove(0);
    for part in ["\nWhat can be copied of your save comes along.\n", "\nWhat can be copied of your save of the newer version is kept, on the headset and on this PC, in ", ": 2 files, checked. If you go back, you can have that back.\n", "They can't be copied, and nobody can bring them back: "] {
        assert!(question.contains(part), "{part}\n{question}");
    }
    assert!(!not_so.iter().any(|t| question.contains(t)), "{question}");

    // Two of them.
    lay_a_copy(&w, "2026-12-20 18.00.05", &plain(), Some(OLD));
    let question = w.job(down(&w), no).asked().remove(0);
    assert!(question.contains("The one in the game now is from a newer version.") && question.contains("What can be copied of it is kept all the same. If you go back, you can have that back.") && question.contains("Parts of the save in the game now will be deleted."), "{question}");
    assert!(!not_so.iter().any(|t| question.contains(t)), "{question}");

    // One that the older version can't open.
    let w = with_the_later_one(&BTreeMap::from([("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(1, "x", &[]))]));
    w.headset.inside().keeps_a_part_for_itself();
    let question = w.job(down(&w), no).asked().remove(0);
    assert!(question.contains("\nYou start from the beginning.\nThis version can't open your save. What can be copied of it stays on the headset and on this PC.") && question.contains("you can have that back."), "{question}");
    // And one that stays in its version.
    let w = World::small();
    w.headset.inside().keeps_a_part_for_itself();
    let question = w.job(wanted(Wanted::Install), no).asked().remove(0);
    assert!(question.contains("\nWhat can be copied of your save is safe: "), "{question}");
}

// -------------------------------------------------------------------- his name and his settings

const HIS: &str = "name=Işıl Ç\nown_body=on\nrecent=100.64.1.2 Ben\n";

fn with_his_settings() -> World {
    let w = World::modded();
    w.headset.inside().puts(SETTINGS, HIS.as_bytes());
    w.headset.inside().the_store_brings_it = true;
    w
}

/// He has them, each line as it was, and the page shows his name.
fn has_his_settings(w: &World, when: &str) {
    let text = w.headset.inside().storage.file(SETTINGS).map(|f| String::from_utf8(f.bytes.to_vec()).unwrap()).unwrap_or_default();
    assert!(HIS.lines().all(|his| text.lines().any(|l| l == his)), "{when}: {text:?}");
    assert_eq!(w.looks().name, "Işıl Ç", "{when}");
    assert!(w.headset.inside().wrong.is_empty(), "{when}: {:?}", w.headset.inside().wrong);
}

/// He goes back to the original game in every way that there is, and installs the mod again: his name and his settings are there all the time. (On a real headset only
/// "log=debug" was left.)
#[test]
fn his_name_and_his_settings_outlive_every_way() {
    let cut_off = |w: &World| {
        w.headset.installs_from_the_store(BUILD);
        w.headset.plays();
        w.headset.goes_wrong("pm install", Fault::None);
        w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
        assert!(!w.does(Wanted::Install).done());
    };
    type Way<'a> = (&'a str, &'a dyn Fn(&mut World));
    let ways: [Way; 7] = [
        ("with the package that this PC has kept", &|w| _ = w.does(Wanted::Restore).is_done()),
        ("over his library, at another PC", &|w| {
            w.at_another_pc();
            w.does(Wanted::Restore).is_done();
        }),
        ("over the newest version, as he has tried it", &|w| {
            fs::remove_file(w.pc.places.store_apk(BUILD)).unwrap();
            w.headset.inside().in_the_store = LATER;
            w.does(Wanted::Restore).is_done();
            assert_eq!(w.looks().build, Some(LATER));
        }),
        ("only halfway back", &|w| _ = w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }))),
        ("out of an installation that was cut off", &|w| {
            cut_off(w);
            w.does(Wanted::Restore).is_done();
        }),
        ("he has got the original game himself since", &|w| {
            cut_off(w);
            w.headset.installs_from_the_store(BUILD);
            w.does(Wanted::Restore).is_done();
        }),
        ("the original game is there, and something of the mod is left", &|w| {
            w.headset.installs_from_the_store(BUILD);
            w.headset.plays();
            assert!(w.headset.inside().storage.exists(LIBRARY));
            w.does(Wanted::Restore).is_done();
        }),
    ];
    for (name, way) in ways {
        let mut w = with_his_settings();
        his_folder(&w);
        for round in ["back", "back once more"] {
            way(&mut w);
            has_his_settings(&w, &format!("{name}, {round}"));
            assert!(w.looks().game != "modded", "{name}");
            let told = if w.looks().older.is_some() { w.job(down(&w), yes) } else { w.does(Wanted::Install) };
            told.is_done();
            w.is_installed();
            has_his_settings(&w, &format!("{name}, {round}, and there again"));
            w.headset.plays();
            if round == "back" && !w.pc.places.store_apk(BUILD).exists() {
                fs::create_dir_all(w.pc.places.store_apk(BUILD).parent().unwrap()).unwrap();
                fs::write(w.pc.places.store_apk(BUILD), apk::store(BUILD)).unwrap();
            }
        }
    }
}

#[test]
fn his_settings_when_the_cable_comes_out_on_the_way_back() {
    let story = Story { begins: with_his_settings, save: World::save, goes: |w| w.does(Wanted::Restore), ends: |w, save| { has_his_settings(w, "back"); w.plays_with(save); } };
    at_every_call(story, &[Moment::Middle, Moment::After], NOTHING);
}

/// The question no longer says that they go.
#[test]
fn the_question_says_that_his_settings_stay() {
    let question = with_his_settings().job(wanted(Wanted::Restore), no).asked().remove(0);
    assert!(question.contains("The modded copy and the mod are removed, and the original game comes back. Nothing has to be downloaded. Your name and your settings stay on the headset, for the next time."), "{question}");
}

// -------------------------------------------------------------------- the copies on this PC

/// Other games and programs have folders with these names as well. None of them is a copy, he reads that in one sentence, and his save stays in the game.
#[test]
fn a_folder_of_another_game() {
    let w = World::small();
    let save = w.save();
    let games = w.folder.0.join("Saved Games");
    let files = ["Other game/SaveData/slot1.sav", "Notes/Vault/diary.md", "My Games/H3VR/Vault/Objects/gun.json", "Third/SaveData/Profile1/Stores.json.gz", "Fourth/SaveData/ProfileX/footlong.base/Stores.json.gz", "Fifth/Vault/pictures/x.json.gz", "Sixth/SaveData/Profile0/footlong.base/Stores.txt"];
    for file in files {
        fs::create_dir_all(games.join(file).parent().unwrap()).unwrap();
        fs::write(games.join(file), b"x").unwrap();
    }
    let shown = files.iter().flat_map(|f| Path::new(f).ancestors().skip(1)).map(|f| games.join(f));
    for folder in shown {
        assert_eq!(copies::look_at(&folder, Some(BUILD)), Shown { copy: None, says: NONE.into() }, "{}", folder.display());
        let told = w.job(from_pc(&folder), yes);
        assert!(told.asked().is_empty() && told.sentence().starts_with(NONE), "{}: {}", folder.display(), told.story());
    }
    assert_eq!(w.save(), save);
    // Nor when somebody lays one among his copies.
    let among = w.pc.places.saves().join("2026-12-26 12.00.00").join("SaveData");
    fs::create_dir_all(&among).unwrap();
    fs::write(among.join("slot1.sav"), b"x").unwrap();
    assert!(copies::all(&w.pc.places.saves(), None).is_empty());
    // One of his lies between them, and is found.
    let his = games.join("Backup of the headset");
    for (name, bytes) in plain() {
        fs::create_dir_all(his.join(&name).parent().unwrap()).unwrap();
        fs::write(his.join(&name), bytes).unwrap();
    }
    assert_eq!(copies::meant_by(&games), Ok(his));
}

/// Whatever is done copies the save first. As long as nothing has changed that is one copy, and not one for each time that he has said no.
#[test]
fn one_copy_of_what_has_not_changed() {
    let w = World::small();
    let save = w.save();
    for _ in 0..3 {
        w.job(wanted(Wanted::Install), no);
    }
    assert_eq!(made(&w).len(), 1);
    let told = w.does(Wanted::CopySave);
    let here = made(&w)[0].file_name().unwrap().to_string_lossy().into_owned();
    assert!(told.is_done().next().starts_with("Nothing has changed since your last copy, so that one stays: ") && told.next().contains(&format!("{here}, 3 files, checked.")), "{}", told.next());
    // He has played.
    w.headset.plays();
    let (played, told) = (w.save(), w.does(Wanted::CopySave));
    assert!(told.is_done().next().starts_with("It is in ") && made(&w).len() == 2 && is_copy(&made(&w)[1], &played), "{}", told.next());
    // What lies here is not what it was: something is missing, is another one, or is there besides.
    let (stats, more) = ("SaveData/Profile0/footlong.base/PlayStats.json.gz", "SaveData/Profile2/footlong.base/Stores.json.gz");
    let damages: [&dyn Fn(&Path); 3] = [&|c| fs::remove_file(c.join(stats)).unwrap(), &|c| fs::write(c.join(stats), b"x").unwrap(), &|c| {
        fs::create_dir_all(c.join(more).parent().unwrap()).unwrap();
        fs::write(c.join(more), b"x").unwrap();
    }];
    for (n, damage) in damages.iter().enumerate() {
        damage(made(&w).last().unwrap());
        w.does(Wanted::CopySave).is_done();
        assert!(made(&w).len() == 3 + n && is_copy(made(&w).last().unwrap(), &played), "{n}");
        assert_eq!(copies::all(&w.pc.places.saves(), None)[0].files, played.len());
    }
    // The first one is in the game again. He looks for his last save by its date, so that is another copy.
    w.headset.inside().saves(&World::small().headset.inside().save_bytes());
    assert_eq!(w.save(), save);
    w.does(Wanted::CopySave).is_done();
    assert!(made(&w).len() == 6 && is_copy(made(&w).last().unwrap(), &save));
    // The same files in another version of the game.
    w.headset.installs_from_the_store(LATER);
    w.headset.inside().saves(&World::small().headset.inside().save_bytes());
    w.does(Wanted::CopySave).is_done();
    assert!(made(&w).len() == 7 && made(&w).last().unwrap().to_string_lossy().ends_with(" (20261221A)"));
}

/// Three times there and back, with a no before each. In the list stand his save, and the one that the original game has begun when he had opened it once: that one says
/// so, and nobody ever offers it to him.
#[test]
fn the_list_after_some_rounds() {
    let w = World::small();
    let save = w.save();
    for _ in 0..3 {
        for what in [Wanted::Install, Wanted::Restore] {
            w.job(wanted(what), no);
            w.does(what).is_done();
            w.plays_with(&save);
        }
    }
    let all = copies::all(&w.pc.places.saves(), Some(BUILD));
    let marks: Vec<(usize, bool, bool)> = all.iter().map(|c| (c.files, c.of_a_new_game, c.before)).collect();
    assert_eq!(marks, [(1, true, false), (3, false, true)], "{all:#?}");
    let says = fs::read_to_string(all[0].folder.join("game-version.txt")).unwrap();
    assert_eq!(says, format!("{OLD}This was in the original game when it had been opened once, before your own save went back into it.\r\n"));
    // The store brings the newest version, and he goes down again: it is his own that is offered from the older one, although the other is newer.
    w.headset.installs_from_the_store(LATER);
    w.headset.inside().saves(&of_the_newest(serde_json::Value::Null));
    his_folder(&w);
    let told = w.job(down(&w), |e| matches!(e, Event::Ask { both: false, .. }));
    assert!(told.is_done().asked()[0].starts_with("Which save do you want to keep playing?"), "{}", told.story());
    w.plays_with(&save);
}

/// He goes down to the older version a second time, after he has played in it. What this PC has from that version is what he had there the last time, and nobody says that it is
/// from before the update.
#[test]
fn the_second_time_down() {
    let w = with_the_later_one(&of_the_newest(serde_json::Value::Null));
    w.job(down(&w), yes).is_done();
    w.headset.plays();
    let in_the_older_one = w.save();
    (w.headset.inside().the_store_brings_it, w.headset.inside().in_the_store) = (true, LATER);
    w.does(Wanted::Restore).is_done();
    w.headset.plays();
    let told = w.job(down(&w), |e| matches!(e, Event::Ask { both: false, .. }));
    let Some(Event::Ask { text, no: second, .. }) = told.is_done().events.iter().find(|e| matches!(e, Event::Ask { .. })) else { panic!("{}", told.story()) };
    assert!(text.contains(", from version 20261115D, the version that comes now. Which one do you want to keep playing?") && !told.words().contains("before the update"), "{text}");
    assert_eq!(second, "The one from the older version");
    w.plays_with(&in_the_older_one);
}

/// The game was there all the time: then nobody says that it is back.
#[test]
fn only_a_save_has_come_back() {
    let w = World::small();
    w.does(Wanted::CopySave).is_done();
    w.headset.plays();
    let told = w.job(from_pc(&made(&w)[0]), yes);
    assert_eq!(title(told.is_done()), "Your save is back in the game");
    assert_eq!(title(World::modded().does(Wanted::Restore).is_done()), "The original game is back, with your save");
}

// -------------------------------------------------------------------- the first page, and the save that he has not taken

/// The line below "Install on this headset" speaks of a save only when there is one, and promises no more than can be known without reading it.
#[test]
fn what_the_first_page_says_about_the_save() {
    let says = |w: &World| { let older = w.looks().older.expect("it needs another version"); format!("{} {}", older.loses, older.save).trim().to_string() };
    assert_eq!(says(&with_the_later_one(&BTreeMap::new())), "");
    for save in [of_the_newest(a_run()), BTreeMap::from([("SaveData/Profile0/footlong.base/Stores.json.gz".into(), saved(1, "x", &[]))])] {
        assert_eq!(says(&with_the_later_one(&save)), "Items that only the newer version has will be lost. A copy of your save stays on this PC.");
    }
    // The later version is modded and has not been opened yet: the save waits for that.
    let w = with_the_later_one(&of_the_newest(serde_json::Value::Null));
    w.does(Wanted::Install).is_done();
    assert!(!w.headset.inside().storage.exists(&format!("{FILES}/SaveData")) && says(&w).ends_with("A copy of your save stays on this PC."));
}

/// He takes the save in the game. Until the game has gone he can still stop, and then the other one lies there as before, and is offered to him again.
#[test]
fn the_other_save_until_the_game_has_gone() {
    let w = weeks_later();
    let (now, other) = (w.save(), lies_in(&w, SAVE_NEWER));
    w.headset.goes_wrong("^push .*journal", Fault::Refuse("adb: error: failed to copy: remote No space left on device"));
    let told = w.job(wanted(Wanted::Restore), the_one_in_the_game);
    assert!(asks_which(&told) && told.sentence().contains("Your game and your save are as they were."), "{}", told.story());
    assert_eq!((w.save(), lies_in(&w, SAVE_NEWER)), (now.clone(), other.clone()));
    let calls = w.headset.inside().calls.len();
    assert!(asks_which(w.job(wanted(Wanted::Restore), the_one_in_the_game).is_done()));
    let calls = w.headset.inside().calls.len() - calls;
    assert!(lies_in(&w, SAVE_NEWER).is_empty() && is_put_aside(&w, &other));
    w.plays_with(&now);

    for n in 1..=calls {
        for moment in [Moment::Middle, Moment::After] {
            let w = weeks_later();
            w.headset.inside().pull_at = Some((n, moment));
            let done = w.job(wanted(Wanted::Restore), the_one_in_the_game).done();
            (w.headset.inside().cable_is_out, w.headset.inside().pull_at) = (false, None);
            let game = w.looks().game;
            assert!(game != "modded" || lies_in(&w, SAVE_NEWER) == other, "call {n}, {moment:?}");
            if !done || game == "unfinished" {
                let told = if w.looks().save_waits { w.does(Wanted::SaveBack) } else { w.job(wanted(Wanted::Restore), the_one_in_the_game) };
                assert_eq!(told.is_done().asked().iter().any(|q| q.contains("one from 30 Nov 2026, 20:05")), game == "modded", "call {n}, {moment:?}: {}", told.story());
            }
            assert!(lies_in(&w, SAVE_NEWER).is_empty() && is_put_aside(&w, &other), "call {n}, {moment:?}");
            w.plays_with(&now);
        }
    }
}
