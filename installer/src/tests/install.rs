//! The whole installation, over the store's copy of the game.

use super::*;
use crate::files::sha256_of;
use crate::game::BUILD;
use crate::parts;
use crate::paths::{DATA, FILES, LIBRARY, MOD, MODDED_APK, SETTINGS, WAITING_SAVE};
use crate::pretend::Fault;
use crate::settings::name_in;

fn ali() -> Job {
    Job { name: "Ali Veli".into(), typed: true, ..wanted(Wanted::Install) }
}

fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

#[test]
fn from_the_beginning_to_the_first_start() {
    let w = World::new();
    let save = w.save();
    assert_eq!(w.looks().game, "store");
    let told = w.job(ali(), yes);
    told.is_done();
    w.is_installed();
    assert_eq!(w.looks().name, "Ali Veli");

    // One question, with everything in it.
    let [question] = &told.asked()[..] else { panic!("{:#?}", told.asked()) };
    assert!(question.contains("28 files") && question.contains(&crate::report::without_his_name(&w.pc.places.saves().display().to_string())), "{question}");
    assert!(!question.contains("build") && !question.contains("account"), "{question}");
    assert_eq!(told.waited(), 0);

    // The copy on the PC is whole, and the save waits for the mod.
    let copies: Vec<PathBuf> = fs::read_dir(w.pc.places.saves()).unwrap().flatten().map(|e| e.path()).collect();
    assert!(copies.len() == 1 && is_copy(&copies[0], &save));
    assert!(w.headset.inside().storage.exists(&format!("{WAITING_SAVE}/ready")));
    assert!(told.next().contains("Your save is put back") && told.next().contains(crate::job::NOT_FROM_THE_STORE));

    // Nothing has been written into the folder of the game: what the shell writes there the game may not touch.
    assert!(w.headset.inside().written_into_the_game.is_empty(), "{:?}", w.headset.inside().written_into_the_game);
    w.plays_with(&save);
    // The store's own APK is kept for the way back.
    assert_eq!(fs::read(w.pc.places.store_apk(BUILD)).unwrap(), apk::store(BUILD));
}

/// Nothing is taken away before everything that is needed afterwards lies on the headset.
#[test]
fn in_the_right_order() {
    let w = World::new();
    w.does(Wanted::Install).is_done();
    let calls = w.headset.inside().calls.clone();
    let first = |what: &str| calls.iter().position(|c| c.contains(what)).unwrap_or_else(|| panic!("never: {what}\n{calls:#?}"));
    let last = |what: &str| calls.iter().rposition(|c| c.contains(what)).unwrap();
    let uninstall = first("pm uninstall");
    let order = [first("pull /sdcard/Android/data"), first("pm install"), first("cp '/sdcard/Android/obb"), first("mv -f '/data/local/tmp/h3vr2-coop/journal.new'"), uninstall, last("pm install"), last("appops set"), last("cp '/data/local/tmp"), last("coop-restore.new' '/sdcard"), last("coop-restore.new/ready' '/data/local/tmp/h3vr2-coop/journal'")];
    assert!(order.is_sorted(), "{order:?}\n{calls:#?}");
    assert_eq!(calls.iter().filter(|c| c.contains("pm uninstall")).count(), 1);
    // Afterwards nothing comes over the cable any more.
    assert!(!calls[uninstall..].iter().any(|c| c.starts_with("push") || c.starts_with("pull")), "{:#?}", &calls[uninstall..]);
}

#[test]
fn he_says_no() {
    let w = World::new();
    let before = w.headset.inside().storage.contents("");
    let told = w.job(wanted(Wanted::Install), |_| false);
    assert_eq!(told.sentence(), "Stopped. Your game and your save are as they were.");
    assert_eq!(w.headset.inside().storage.contents(""), before);
    w.is_clean();
}

#[test]
fn the_game_is_open() {
    for closes_it_himself in [true, false] {
        let w = World::new();
        w.headset.opens_the_game();
        let save = w.save();
        if closes_it_himself {
            w.headset.inside().deeds.extend([Deed::Nothing, Deed::Nothing, Deed::Quit]);
        }
        let told = w.job(wanted(Wanted::Install), if closes_it_himself { yes } else { |_| true });
        told.is_done();
        assert_eq!((told.waited(), told.asked().len()), (1, 1));
        let forced = w.headset.inside().calls.iter().any(|c| c.contains("force-stop"));
        assert_eq!(forced, !closes_it_himself);
        w.is_installed();
        w.plays_with(&save);
    }
}

/// He opens the game between the copy of his save and the exchange: what he saves then is in no copy.
#[test]
fn the_game_is_opened_in_the_middle() {
    let w = World::new();
    w.headset.goes_on_at("cp '/sdcard/Android/obb", |h| _ = h.plays());
    let told = w.does(Wanted::Install);
    assert!(told.sentence().starts_with("The game was opened while this was going on."), "{}", told.sentence());
    w.is_clean();
    assert_eq!(w.looks().game, "store");
    let save = w.save();
    w.does(Wanted::Install).is_done();
    w.plays_with(&save);
}

#[test]
fn no_vault_and_no_save() {
    let w = World::new();
    w.headset.inside().storage.remove(&format!("{FILES}/Vault"));
    let save = w.save();
    assert!(w.does(Wanted::Install).is_done().asked()[0].contains("24 files"));
    w.plays_with(&save);

    // Whoever has deleted his save still has his vault.
    let w = World::new();
    w.headset.inside().storage.remove(&format!("{FILES}/SaveData"));
    let vault = w.save();
    assert!(w.does(Wanted::Install).is_done().asked()[0].contains("4 files"));
    w.headset.opens_and_quits();
    assert!(vault.iter().all(|f| w.save().get(f.0) == Some(f.1)));

    let w = World::new();
    for part in ["SaveData", "Vault"] {
        w.headset.inside().storage.remove(&format!("{FILES}/{part}"));
    }
    let told = w.does(Wanted::Install);
    told.is_done();
    assert!(told.asked()[0].contains("There is no save of this game on this headset") && !told.next().contains("Your save"), "{told:?}", told = told.asked());
    w.is_installed();
    assert!(!w.headset.inside().storage.exists(WAITING_SAVE));
    assert!(matches!(w.headset.opens_and_quits(), Start::Plays { save: None, .. }));
}

/// A save that is only half seen, or half copied, would be lost with the uninstall.
#[test]
fn a_save_that_cannot_be_copied_as_a_whole() {
    let refuse = |w: &World, words: &'static str| w.headset.goes_wrong("find .*/files/SaveData' ", Fault::Refuse(words));
    let cases: [(&dyn Fn(&World), &str); 5] = [
        (&|w| w.headset.goes_wrong("^pull .*/files/SaveData", Fault::Corrupt), "Your save arrived damaged on this PC"),
        (&|w| w.headset.goes_wrong("^pull .*/files/Vault", Fault::Half), "couldn't be copied from the headset"),
        (&|w| refuse(w, "find: /sdcard/Android/data/com.rustltd.h3vr2/files/SaveData/Profile1: I/O error"), "can't be read as a whole"),
        (&|w| w.headset.goes_wrong("sha256sum .*/files/SaveData", Fault::WrongSum), "Your save arrived damaged on this PC"),
        (&|w| w.headset.inside().storage.rename(&format!("{FILES}/Vault/Objects/My AK 5.45.json.gz"), &format!("{FILES}/Vault/Objects/AK: fast?.json.gz")), "whose name Windows can't store: AK: fast?."),
    ];
    for (goes_wrong, says) in cases {
        let w = World::new();
        goes_wrong(&w);
        let before = w.headset.inside().storage.contents("");
        let told = w.does(Wanted::Install);
        assert!(told.sentence().contains(says) && told.sentence().ends_with("Your game and your save are as they were."), "{}", told.sentence());
        assert_eq!(w.headset.inside().storage.contents(""), before, "nothing on the headset has changed");
        assert_eq!(fs::read_dir(w.pc.places.saves()).into_iter().flatten().count(), 0, "half a copy looks like a whole one later");
    }
}

/// Whatever goes wrong before the uninstall: it stops, says why, and the game is there as it was. The next time everything goes.
#[test]
fn before_the_uninstall() {
    let cases: [(&str, Fault, &str); 13] = [
        ("pm install", Fault::Refuse("Failure [INSTALL_PARSE_FAILED_NO_CERTIFICATES: no certificates]"), "doesn't accept this copy"),
        ("pm install", Fault::Refuse("Failure [INSTALL_FAILED_USER_RESTRICTED]"), "doesn't accept this copy"),
        ("pm install", Fault::Refuse("Failure [INSTALL_FAILED_INSUFFICIENT_STORAGE]"), "too full"),
        ("^push .*modded.apk", Fault::Corrupt, "arrived damaged on the headset"),
        ("^push .*modded.apk", Fault::Half, "The headset is full"),
        ("^push .*SaveData", Fault::Corrupt, "arrived damaged on the headset"),
        ("^push .*coop.cfg", Fault::Corrupt, "arrived damaged on the headset"),
        ("^push .*journal", Fault::Half, "The headset is full"),
        ("^push .*SaveData", Fault::Refuse("adb: error: failed to copy: remote couldn't create file: Permission denied"), "couldn't write a file"),
        ("cp '/sdcard/Android/obb", Fault::Corrupt, "arrived damaged on the headset"),
        ("cp '/sdcard/Android/obb", Fault::Half, "The headset is full"),
        ("mkdir -p '/data/local/tmp/h3vr2-coop/obb' ", Fault::Refuse("mkdir: '/data/local/tmp/h3vr2-coop/obb': Permission denied"), "couldn't write a file"),
        ("df -k", Fault::Refuse("df: /data/local/tmp: Permission denied"), "doesn't say how much room it has"),
    ];
    for (call, fault, says) in cases {
        let w = World::new();
        let save = w.save();
        w.headset.goes_wrong(call, fault.clone());
        let told = w.does(Wanted::Install);
        assert!(told.sentence().contains(says) && told.sentence().ends_with("Your game and your save are as they were."), "{call}, {fault:?}: {}", told.sentence());
        assert!(matches!(told.events.last(), Some(Event::Failed { again: true, .. })));
        assert_eq!(w.looks().game, "store");
        assert!(!w.headset.inside().calls.iter().any(|c| c.contains("pm uninstall")));
        w.is_clean();
        w.does(Wanted::Install).is_done();
        w.is_installed();
        w.plays_with(&save);
    }
}

/// And after it: it stops, everything that is needed is still there, and the same button finishes it.
#[test]
fn after_the_uninstall() {
    let cases: [(&str, Fault, usize, &str); 4] = [
        ("cp '/data/local/tmp", Fault::Corrupt, 0, "arrived damaged"),
        ("cp '/data/local/tmp", Fault::Half, 0, "The headset is full"),
        ("pm install", Fault::Refuse("Failure [INSTALL_PARSE_FAILED_NO_CERTIFICATES: no certificates]"), 1, "now refuses the copy"),
        ("appops set", Fault::Refuse("Error: Permission Denial"), 0, "doesn't let the game read"),
    ];
    for (call, fault, passes, says) in cases {
        let w = World::new();
        let save = w.save();
        for _ in 0..passes {
            w.headset.goes_wrong(call, Fault::None);
        }
        w.headset.goes_wrong(call, fault.clone());
        let told = w.does(Wanted::Install);
        assert!(told.sentence().contains(says) && told.sentence().ends_with("Your save is safe. Press Continue to finish."), "{call}: {}", told.sentence());
        assert!(w.has_his_save(&save));
        let seen = w.looks();
        assert_eq!(seen.game, "unfinished", "{seen:?}");
        let told = w.does(Wanted::Install);
        assert_eq!(told.is_done().asked().len(), 0, "he has agreed already");
        w.is_installed();
        w.plays_with(&save);
    }
}

/// A newer program goes on with what an older one has begun, and brings its own mod.
#[test]
fn with_another_program_afterwards() {
    let w = World::new();
    let save = w.save();
    w.headset.goes_wrong("cp '/data/local/tmp", Fault::Corrupt);
    w.does(Wanted::Install);
    w.headset.inside().puts(LIBRARY, b"what the older program has brought\x000.0.9\0");
    assert_eq!(w.looks().game, "unfinished");
    w.does(Wanted::Install).is_done();
    w.is_installed();
    w.plays_with(&save);
}

#[test]
fn too_little_room() {
    let w = World::new();
    let used = w.headset.inside().storage.used();
    w.headset.inside().capacity = used + (900 << 20);
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("The headset needs 1.0 GB of free space for this and has 900 MB."), "{}", told.sentence());
    assert!(told.asked().is_empty());
    w.is_clean();
}

#[test]
fn others_have_the_game_too() {
    let w = World::new();
    w.headset.inside().other_accounts = 2;
    let told = w.job(wanted(Wanted::Install), |_| false);
    assert!(told.asked()[0].contains("2 other accounts on this headset have the game too. They lose the game and their saves"), "{}", told.asked()[0]);
    assert!(told.asked()[0].ends_with("The saves of the other accounts will be deleted"));
    w.does(Wanted::Install).is_done();
    w.is_installed();
}

#[test]
fn another_build_of_the_game() {
    let w = World::new();
    w.headset.installs_from_the_store(200733);
    w.headset.opens_and_quits();
    let seen = w.looks();
    assert_eq!((seen.build, seen.known), (Some(200733), false));
    let told = w.does(Wanted::Install);
    told.is_done();
    assert!(told.asked()[0].contains("Your game is build 200733. The mod is made for build 200522"), "{}", told.asked()[0]);
    assert!(w.pc.places.store_apk(200733).is_file());
}

#[test]
fn a_copy_that_is_not_from_the_store() {
    let w = World::new();
    w.headset.inside().lay(apk::foreign());
    let before = w.headset.inside().storage.contents("");
    assert_eq!(w.looks().game, "foreign");
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("isn't the one from the store") && matches!(told.events.last(), Some(Event::Failed { again: false, .. })));
    assert_eq!(w.headset.inside().storage.contents(""), before);

    w.headset.does(Deed::Nothing);
    w.headset.inside().takes_the_game_away();
    assert!(w.does(Wanted::Install).sentence().contains("Buy the game in the Meta store and install it on your headset first."));
}

/// It is what the headset has got that counts, not what this program believes to have sent.
#[test]
fn what_lies_on_the_headset_in_the_end() {
    let w = World::new();
    let told = w.job(ali(), yes);
    told.is_done();
    let inside = w.headset.inside();
    let file = |path: &str| inside.storage.file(path).unwrap().bytes.to_vec();
    assert_eq!(sha256_of(&file(LIBRARY)), parts::MOD.sha256);
    assert_eq!(sha256_of(&file(&format!("{MOD}/Modloader/libsl2.so"))), parts::LOADER.sha256);
    assert_eq!(name_in(&file(SETTINGS)), "Ali Veli");
    let installed = file(&inside.apk_of(crate::game::PACKAGE).unwrap());
    assert_eq!(installed, crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk);
    assert!(!inside.storage.exists(MODDED_APK) && inside.storage.exists(&format!("{DATA}/update files/it's 1 (new).hdog")));
    // No name and no number of the headset in anything that has been told.
    assert!(!told.all().contains("PRETEND0") && !told.all().contains("192.168"));
}

/// Without its key this PC could never put anything over a game that it has modded. So a damaged one is not thrown away by itself.
#[test]
fn a_key_that_cannot_be_used() {
    let w = World::new();
    let key = w.pc.places.key().join("h3vr2-coop.p12");
    fs::write(&key, "damaged").unwrap();
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("The key that this PC signs with can't be used") && told.sentence().ends_with("Your game and your save are as they were."), "{}", told.sentence());
    assert_eq!(fs::read(&key).unwrap(), b"damaged");
    fs::rename(w.pc.places.key(), w.folder.0.join("somewhere else")).unwrap();
    w.does(Wanted::Install).is_done();
    w.is_installed();
}
