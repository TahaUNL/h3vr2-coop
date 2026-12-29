//! The version of the game that the mod needs comes from Meta and goes onto the headset, or into a folder: everything from the button to the end, with the pretend
//! headset and the made-up Meta (src/pretend/meta.rs). What each of the two can do wrong by itself is told in older_version.rs and in from_meta.rs.

use super::older_version::{begins_anew, has_the_older_one, his_folder, lies_in, of_the_later_one, sums, with_a_modded_later_one, with_the_later_one, cut_off_and_nothing_lies_ready, yes};
use super::what_he_reads::judge;
use super::*;
use crate::files::{Disk, below};
use crate::game::{BUILD, DATA_FILE, PACKAGE};
use crate::look::Fetched;
use crate::paths::{DATA_COPY, JOURNAL, MODDED_APK, SAVE_NEWER};
use crate::pretend::meta::{Meta, SECRETS, SignIn};
use crate::pretend::{Connected, Fault, Moment};
use std::thread;
use std::time::Duration;

/// This PC can fetch it. Whatever has come of that at another one is not here.
fn can_fetch(w: &mut World) -> Arc<Meta> {
    let meta = Meta::new();
    let venture = Arc::new(meta.venture(&w.pc.places));
    w.pc.fetches = Some(venture.clone());
    (w.pc.right, w.pc.venture) = (meta.right(), venture);
    w.headset.inside().has_on_a_pc(&w.pc.right.data.sha256);
    meta
}

fn with(mut w: World) -> (World, Arc<Meta>) {
    let meta = can_fetch(&mut w);
    (w, meta)
}

fn later() -> World {
    with_the_later_one(&of_the_later_one(0))
}

/// As the page does it: Meta is named as long as the headset needs another version.
fn installs(w: &World) -> Told {
    w.job(Job { meta: w.looks().older.is_some(), ..wanted(Wanted::Install) }, yes)
}

fn stops_at(w: &World, meta: &Arc<Meta>, seconds: u64) -> Told {
    let own: Arc<Mutex<Option<Report>>> = Arc::default();
    let (events, stops) = (Arc::new(Mutex::new(Vec::new())), own.clone());
    let heard = events.clone();
    let r = Report::new(move |e| heard.lock().unwrap().push(e));
    *own.lock().unwrap() = Some(r.clone());
    meta.clock.at(meta.clock.now() + Duration::from_secs(seconds), move || stops.lock().unwrap().as_ref().unwrap().stop());
    let (end, result) = job::run(&w.pc, &Job { meta: true, ..wanted(Wanted::Install) }, &r);
    *own.lock().unwrap() = None;
    r.tell(end);
    let events = std::mem::take(&mut *events.lock().unwrap());
    Told { calls: vec![0; events.len()], events, result }
}

/// What this program has kept of it, below its folder.
fn stays(w: &World) -> Vec<PathBuf> {
    below(&w.pc.places.fetch()).unwrap_or_default()
}

/// Neither he nor anybody who gets a file of this PC or of the headset reads anything of his account.
fn nothing_of_the_account(w: &World, meta: &Meta, told: &Told) {
    assert!(!meta.inside().link_is_ours && !w.pc.places.fetch().join("account").exists());
    let holds = |bytes: &[u8]| SECRETS.iter().find(|s| bytes.windows(s.len()).any(|b| b == s.as_bytes()));
    assert_eq!(holds(told.all().as_bytes()), None, "{}", told.story());
    for file in below(&w.folder.0).unwrap().iter().filter(|f| f.extension().is_none_or(|e| e != "apk" && e != "hdog")) {
        assert_eq!(holds(&fs::read(w.folder.0.join(file)).unwrap()), None, "{}", file.display());
    }
    let inside = w.headset.inside();
    for file in inside.storage.below("/sdcard").iter().chain(&inside.storage.below("/data/local")) {
        assert_eq!(holds(&inside.storage.file(file).unwrap().bytes), None, "{file}");
    }
}

/// From every beginning the version comes that the mod needs. The account is gone before anything is done with the headset, and in the end nothing of all that stays.
#[test]
fn it_comes_from_meta() {
    let beginnings: [(fn() -> World, bool); 4] =
        [(later, true), (|| with_the_later_one(&of_the_later_one(1)), false), (|| with_a_modded_later_one(&apk::key()), true), (|| with_a_modded_later_one(&apk::other_pcs_key()), true)];
    for (begins, goes_along) in beginnings {
        let (w, meta) = with(begins());
        let save = w.save();
        assert_eq!(w.looks().fetched, Some(Fetched::default()));
        let told = installs(&w);
        assert!(judge(told.is_done().events.as_slice()).is_empty(), "{:?}", judge(&told.events));
        let opened = meta.inside().opened.len();
        assert_eq!((opened, meta.downloads().len(), told.waited()), (1, 1, 1), "{}", told.story());
        let at = |what: &str| told.events.iter().position(|e| format!("{e:?}").contains(what)).unwrap_or_else(|| panic!("{what}: {}", told.story()));
        let (gone, asked) = (at("The key that Meta gave back is deleted from this PC"), at("adb shell getprop"));
        let touches = told.events.iter().position(|e| matches!(e, Event::Line { mark: Mark::Run, text } if text.starts_with("adb push") || text.contains(" rm ") || text.contains("mkdir"))).unwrap();
        assert!(asked < gone && gone < touches && gone < at("Exchange") + touches, "{}", told.story());
        has_the_older_one(&w);
        nothing_of_the_account(&w, &meta, &told);
        assert!(!w.pc.places.fetch().exists(), "{:?}", stays(&w));
        if goes_along { w.plays_with(&save) } else { begins_anew(&w) }
    }
}

/// Before anybody signs in he hears what would stop it afterwards: a headset without room, a PC without room, a save that he would lose.
#[test]
fn nobody_signs_in_for_nothing() {
    let (w, meta) = with(later());
    let used = w.headset.inside().storage.used();
    w.headset.inside().capacity = used + (100 << 20);
    let told = installs(&w);
    assert!(told.sentence().contains("free space") && told.sentence().contains("Your game and your save are as they were."), "{}", told.sentence());
    let (mut w, it) = with(later());
    let mut parts = it.parts(w.pc.places.fetch());
    parts.disk = |_| Disk { free: Some(1 << 20), largest: u64::MAX };
    w.pc.fetches = Some(Arc::new(crate::venture::Venture::new(w.pc.places.fetch(), parts)));
    let told = installs(&w);
    assert!(told.sentence().starts_with("This needs ") && told.sentence().contains(" of free space on drive "), "{}", told.sentence());
    let (w, warned) = with(with_the_later_one(&of_the_later_one(1)));
    let told = w.job(Job { meta: true, ..wanted(Wanted::Install) }, |_| false);
    assert!(told.asked()[0].starts_with("Before you download") && told.sentence().starts_with("Stopped."), "{}", told.story());
    for meta in [meta, it, warned] {
        let inside = meta.inside();
        assert_eq!((inside.reached, inside.opened.len()), (0, 0));
    }
}

/// He stops it at the page, in the download, and when all of it is here. What has come is there the next time, and he hears of it.
#[test]
fn he_stops_it() {
    const AS_IT_WAS: &str = "Stopped. Your game and your save are as they were.";
    let (w, meta) = with(later());
    let told = stops_at(&w, &meta, 10);
    assert_eq!(told.sentence(), AS_IT_WAS);
    nothing_of_the_account(&w, &meta, &told);
    assert!(stays(&w).is_empty());
    let told = stops_at(&w, &meta, 29);
    let (sentence, some) = (told.sentence().to_string(), w.looks().fetched.unwrap());
    assert!(some.text.ends_with(" are on this PC already.") && !some.all, "{some:?}");
    let much = some.text.trim_end_matches(" are on this PC already.");
    assert_eq!(sentence, format!("{AS_IT_WAS} {much} stay on this PC for 14 days, so next time only the rest is downloaded. The key that Meta gave back is deleted, so you sign in once more the next time."));
    nothing_of_the_account(&w, &meta, &told);
    // The rest comes, and he says no to the question. Then nobody has to sign in any more.
    let told = w.job(Job { meta: true, ..wanted(Wanted::Install) }, |_| false);
    assert_eq!(told.sentence(), format!("{AS_IT_WAS} What was downloaded stays on this PC."));
    assert_eq!(meta.inside().came, w.pc.right.apk.size + w.pc.right.data.size, "nothing has come twice");
    assert_eq!(w.looks().fetched, Some(Fetched { text: "Version 20261115D is on this PC already.".into(), all: true }));
    let before = meta.inside().reached;
    // Also when he says something else about where it comes from: it is here.
    let told = w.job(Job { folder: Some(w.folder.0.display().to_string()), ..wanted(Wanted::Install) }, yes);
    assert_eq!((told.is_done().waited(), meta.inside().reached), (0, before));
    assert!(told.all().contains("No sign-in needed") && !told.words().contains("Sign in at Meta\" }, All"), "{}", told.story());
    has_the_older_one(&w);
    assert!(stays(&w).is_empty());
}

/// He closes the window in the middle of it. What he reads then is so at that moment: whether anything has come, whether he has to sign in once more, and how it
/// stands with his game.
#[test]
fn what_it_means_to_close_the_window() {
    let asks = |w: World, meta: Arc<Meta>, job: Job, when: fn(&Event) -> bool, seconds: Option<u64>| {
        let (own, says): (Arc<Mutex<Option<Report>>>, Arc<Mutex<Option<String>>>) = Default::default();
        let World { pc, folder: _stays, .. } = w;
        let pc = Arc::new(pc);
        let (inner, heard, setup) = (own.clone(), says.clone(), pc.clone());
        let closes = move || {
            let r = inner.lock().unwrap().clone().unwrap();
            heard.lock().unwrap().get_or_insert_with(|| job::if_he_leaves(&setup, &r));
            r.stop();
        };
        let at_this = closes.clone();
        let r = Report::new(move |e| if when(&e) { at_this() });
        *own.lock().unwrap() = Some(r.clone());
        if let Some(seconds) = seconds {
            meta.clock.at(Duration::from_secs(seconds), closes);
        }
        job::run(&pc, &job, &r);
        *own.lock().unwrap() = None;
        says.lock().unwrap().clone().expect("he has closed it")
    };
    let install = || Job { meta: true, ..wanted(Wanted::Install) };
    let never: fn(&Event) -> bool = |_| false;
    let as_it_is = "Your game and your save stay as they are.";
    let (w, meta) = with(later());
    assert_eq!(asks(w, meta, install(), never, Some(10)), as_it_is, "at Meta's page");
    let (w, meta) = with(later());
    meta.inside().speed = 100_000.0;
    let part = asks(w, meta, install(), never, Some(45));
    assert!(part.starts_with(&format!("{as_it_is} ")) && part.ends_with(" stay on this PC for 14 days, so next time only the rest is downloaded. The key that Meta gave back is deleted, so you sign in once more the next time."), "{part}");
    let (w, meta) = with(later());
    let checking = asks(w, meta, install(), |e| matches!(e, Event::Part { text, .. } if text.ends_with(", checking the files")), None);
    assert_eq!(checking, format!("{as_it_is} All of the game stays on this PC for 14 days, so next time nothing is downloaded. The key that Meta gave back is deleted."));
    const WORKS: &str = "Something is still being done. It stops at the next safe place, then the window closes. You can go on later.";
    let (w, meta) = with(later());
    let question = asks(w, meta, install(), |e| matches!(e, Event::Ask { .. }), None);
    assert_eq!(question, format!("{WORKS} {as_it_is} All of the game stays on this PC for 14 days, so next time nothing is downloaded."));
    // For the files nothing is said of a game on a headset.
    let (w, meta) = with(later());
    let files = Job { meta: true, target: w.folder.0.join("elsewhere").display().to_string(), ..wanted(Wanted::Files) };
    assert_eq!(asks(w, meta, files, never, Some(10)), "Nothing has been downloaded yet.");
    // And without Meta as ever.
    let (w, meta) = with(World::small());
    assert_eq!(asks(w, meta, wanted(Wanted::Install), |e| matches!(e, Event::Ask { .. }), None), format!("{WORKS} {as_it_is}"));
}

/// An installation that was cut off, and nothing lies ready for it any more: until the game is there he reads that it isn't, whatever Meta or he has done.
#[test]
fn what_was_cut_off_comes_from_meta() {
    let begins = || {
        let w = World::small();
        w.headset.goes_wrong("pm install", Fault::None);
        w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
        assert!(!w.does(Wanted::Install).done());
        [DATA_COPY, MODDED_APK].iter().for_each(|p| w.headset.inside().storage.remove(p));
        with(w)
    };
    let (w, meta) = begins();
    let seen = w.looks();
    assert!(seen.game == "unfinished" && seen.older.is_some_and(|o| o.text.starts_with("The game isn't on this headset.")), "{}", seen.says);
    let told = stops_at(&w, &meta, 29);
    assert!(matches!(told.events.last(), Some(Event::Stopped { again: true, .. })));
    assert!(told.sentence().starts_with("Stopped. The game isn't ready yet, so don't open it. Your save is safe. Press Continue to finish. ") && told.sentence().contains(" stay on this PC for 14 days"), "{}", told.sentence());
    installs(&w).is_done();
    has_the_older_one(&w);
    let (w, meta) = begins();
    meta.becomes("not-owned");
    let told = installs(&w);
    assert!(told.sentence().starts_with("Meta doesn't list this game") && told.sentence().ends_with("The game isn't ready yet, so don't open it. Your save is safe. Press Continue to finish."), "{}", told.sentence());
}

/// The cable comes out at every call. The game is downloaded once, and when the headset has everything Meta is not asked again, nor is he.
#[test]
fn the_cable_comes_out_and_meta_is_asked_once() {
    thread::scope(|all| {
        for (begins, has_a_game, another_pc) in [(later as fn() -> World, true, false), (cut_off_and_nothing_lies_ready, false, false), (later, true, true)] {
            all.spawn(move || {
                let (w, _) = with(begins());
                installs(&w).is_done();
                let calls = w.headset.inside().calls.len();
                for (n, moment) in (1..=calls).flat_map(|n| [Moment::Middle, Moment::After].map(|m| (n, m))) {
                    let (mut w, first) = with(begins());
                    let save = w.save();
                    w.headset.inside().pull_at = Some((n, moment));
                    let told = installs(&w);
                    nothing_of_the_account(&w, &first, &told);
                    {
                        let mut inside = w.headset.inside();
                        (inside.cable_is_out, inside.pull_at) = (false, None);
                    }
                    let is_ready = w.headset.inside().storage.exists(JOURNAL) && w.looks().older.is_none();
                    let meta = if another_pc {
                        w.at_another_pc();
                        can_fetch(&mut w)
                    } else {
                        first.clone()
                    };
                    let before = (first.downloads().len(), meta.downloads().len());
                    if !told.done() || w.looks().game == "unfinished" {
                        installs(&w).is_done();
                    }
                    has_the_older_one(&w);
                    if has_a_game {
                        w.plays_with(&save);
                    }
                    assert!(first.downloads().len() <= 1, "call {n}, {moment:?}: it was downloaded {} times", first.downloads().len());
                    assert!(!is_ready || meta.downloads().len() == before.1, "call {n}, {moment:?}: the headset had everything");
                    assert!(meta.downloads().len() == 0 || !w.pc.places.fetch().exists() || another_pc && before.0 > 0, "call {n}, {moment:?}: {:?}", stays(&w));
                }
            });
        }
    });
}

/// "Create files only": where the files go.
fn made(w: &World) -> PathBuf {
    w.folder.0.join("elsewhere").join("H3VR2 Co-op")
}

/// And the job for them, as the page sends it when the right version has to come from Meta. Without a folder he shows the game on the headset.
fn files(w: &World, folder: Option<&Path>) -> Job {
    Job { meta: true, folder: folder.map(|f| f.display().to_string()), target: made(w).display().to_string(), ..wanted(Wanted::Files) }
}

/// A folder in which only this APK is.
fn only_the_apk(w: &World, bytes: &[u8]) -> PathBuf {
    let folder = w.folder.0.join("his APK");
    fs::create_dir_all(&folder).unwrap();
    fs::write(folder.join("base.apk"), bytes).unwrap();
    folder
}

fn steps(told: &Told) -> Vec<&'static str> {
    told.events.iter().filter_map(|e| if let Event::Step { id, .. } = e { Some(*id) } else { None }).collect()
}

/// The files are those of the right version, and nothing of the account or of the download is left.
fn made_of_the_right_one(w: &World, meta: &Meta, told: &Told) {
    assert!(judge(told.is_done().events.as_slice()).is_empty(), "{:?}", judge(&told.events));
    assert_eq!(crate::files::sha256(&made(w).join(PACKAGE).join(DATA_FILE), &mut |_| Ok(())).unwrap(), w.pc.right.data.sha256);
    assert_eq!(fs::read(made(w).join("com.rustltd.h3vr2-coop.apk")).unwrap(), crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk);
    nothing_of_the_account(w, meta, told);
    assert!(!w.pc.places.fetch().exists(), "{:?}", stays(w));
}

/// As a line of its own: in every coop.cfg it stands as an example as well.
fn his_settings_are_in(w: &World) -> bool {
    fs::read_to_string(made(w).join("ModData").join(PACKAGE).join("coop.cfg")).unwrap().lines().any(|l| l == "own_body=off")
}

fn nobody_was_asked(meta: &Meta) {
    let inside = meta.inside();
    assert_eq!((inside.reached, inside.opened.len()), (0, 0));
}

/// He has shown the store's copy, but of another version, or the right one without its data: on the headset or in a folder, where the APK alone is enough. Then the right one comes from Meta. Of what he
/// has shown on the headset his settings go along, and it isn't changed; for a folder no headset is asked for anything.
#[test]
fn files_of_the_right_version_after_another_one_was_shown() {
    let without_its_data = || {
        let w = World::small();
        w.headset.inside().storage.remove(crate::paths::DATA);
        w
    };
    // The store's copy of a modded one has been shown when that was made.
    let modded_without_its_data = || {
        let w = World::modded();
        w.headset.inside().storage.remove(crate::paths::DATA);
        w
    };
    for begins in [later as fn() -> World, || with_a_modded_later_one(&apk::key()), without_its_data, modded_without_its_data] {
        let (w, meta) = with(begins());
        w.headset.inside().puts(crate::paths::SETTINGS, b"name=Ada\nown_body=off\n");
        let (seen, before) = (w.looks(), w.headset.inside().storage.contents(""));
        assert!(!seen.known || seen.no_data, "{seen:?}");
        let told = w.job(files(&w, None), yes);
        made_of_the_right_one(&w, &meta, &told);
        assert_eq!((steps(&told), meta.downloads().len()), (vec!["find", "sign-in", "fetch", "game", "data", "mod"], 1), "{}", told.story());
        assert!(w.headset.inside().storage.contents("") == before && !told.next().contains("aren't in these files"), "{}", told.next());
        assert!(his_settings_are_in(&w));
    }
    for (apk, data) in [(apk::store(crate::pretend::apk::LATER), true), (apk::store(crate::pretend::apk::LATER), false), (apk::store(BUILD), false), (apk::without_a_number(), false)] {
        let (w, meta) = with(later());
        w.headset.inside().connected = Connected::Nothing;
        let folder = only_the_apk(&w, &apk);
        if data {
            fs::write(folder.join(DATA_FILE), "the data of that version").unwrap();
        }
        let (calls, before) = (w.headset.inside().calls.len(), below(&folder).unwrap());
        let told = w.job(files(&w, Some(&folder)), yes);
        made_of_the_right_one(&w, &meta, &told);
        assert_eq!((steps(&told), w.headset.inside().calls.len()), (vec!["find", "sign-in", "fetch", "game", "data", "mod"], calls), "{}", told.story());
        assert!(below(&folder).unwrap() == before && told.next().contains("Your settings on the headset aren't in these files"), "{}", told.next());
    }
}

/// The right version and its data are there: files are made of these, and Meta is not asked. So it is, too, when the page has seen another one a moment before.
#[test]
fn files_of_the_right_version_that_was_shown() {
    for from_a_folder in [false, true] {
        for meta_was_named in [false, true] {
            let (w, meta) = with(World::small());
            let folder = from_a_folder.then(|| his_folder(&w));
            let told = w.job(Job { meta: meta_was_named, ..files(&w, folder.as_deref()) }, yes);
            assert!(judge(told.is_done().events.as_slice()).is_empty() && made(&w).join("com.rustltd.h3vr2-coop.apk").is_file(), "{}", told.story());
            assert_eq!(steps(&told).contains(&"fetch"), meta_was_named);
            assert!(!meta_was_named || told.all().contains("Not needed: the right version is there"));
            nobody_was_asked(&meta);
        }
    }
}

/// Whoever has not shown the store's copy gets nothing from Meta: he reads why what he has shown can't be used, and nobody signs in. So it is for the files, and for an installation.
#[test]
fn nothing_comes_without_the_stores_copy() {
    let mut damaged = apk::store(crate::pretend::apk::LATER);
    let at = damaged.windows(11).position(|x| x == b"classes.dex").unwrap() + 60;
    damaged[at] ^= 4;
    let whole = apk::store(crate::pretend::apk::LATER);
    let modded = crate::game::modded(&whole, &apk::key()).unwrap().apk;
    for (apk, says) in [
        (&apk::foreign()[..], "The APK in this folder isn't the copy from the store: somebody else has signed it."),
        (&damaged, "The APK in this folder is damaged, or somebody has changed it, so it can't be used."),
        (&whole[..whole.len() / 2], "The APK in this folder can't be read: it is damaged, or only a part of it is there."),
        (&apk::other_app(), "The APK in this folder isn't H3VR2. It is another app."),
        (&modded, "The APK in this folder is modded already. It has to be the game's own, as it comes from the store."),
    ] {
        let (w, meta) = with(later());
        let told = w.job(files(&w, Some(&only_the_apk(&w, apk))), yes);
        assert_eq!(told.sentence(), says);
        assert!(matches!(told.events.last(), Some(Event::Failed { again: false, .. })) && !made(&w).exists());
        nobody_was_asked(&meta);
    }
    // An empty folder, no headset, one without the game, and one with a copy that somebody else has signed.
    let (w, meta) = with(later());
    let empty = w.folder.0.join("empty");
    fs::create_dir_all(&empty).unwrap();
    assert_eq!(w.job(files(&w, Some(&empty)), yes).sentence(), "The game's APK isn't in this folder.");
    w.headset.inside().lay(apk::foreign());
    for job in [files(&w, None), Job { meta: true, ..wanted(Wanted::Install) }] {
        assert!(w.job(job, yes).sentence().starts_with("This copy of the game isn't the one from the store, so nothing is changed on it."));
    }
    w.headset.inside().takes_the_game_away();
    for job in [files(&w, None), Job { meta: true, ..wanted(Wanted::Install) }] {
        assert!(w.job(job, yes).sentence().starts_with("H3VR2 isn't on this headset. Buy the game in the Meta store"));
    }
    w.headset.inside().connected = Connected::Nothing;
    assert!(!w.job(files(&w, None), yes).done());
    // And nobody can say that he goes on with something that has never begun.
    let told = w.job(Job { goes_on: true, ..files(&w, None) }, yes);
    assert_eq!(told.sentence(), "Nothing of the download is on this PC any more. Press Back, and choose the headset or a folder on this PC.");
    assert!(!made(&w).exists());
    nobody_was_asked(&meta);
}

/// What an earlier time has begun goes on, and what it has brought is used, without a headset and without a folder: he has shown the game then.
#[test]
fn files_out_of_the_last_download() {
    let (w, meta) = with(later());
    stops_at(&w, &meta, 29);
    assert!(w.looks().fetched.unwrap().text.ends_with(" are on this PC already."));
    w.headset.inside().connected = Connected::Nothing;
    let goes_on = Job { goes_on: true, ..files(&w, None) };
    let calls = w.headset.inside().calls.len();
    let told = w.job_until(goes_on.clone(), |e| matches!(e, Event::Step { id: "game", .. }));
    assert_eq!(told.sentence(), "Stopped. What was downloaded stays on this PC.");
    assert_eq!(meta.inside().came, w.pc.right.apk.size + w.pc.right.data.size, "nothing has come twice");
    // Now all of it is here, and nobody has to sign in.
    assert!(w.looks().fetched.unwrap().all);
    let before = meta.inside().reached;
    let told = w.job(goes_on, yes);
    made_of_the_right_one(&w, &meta, &told);
    assert_eq!((steps(&told), meta.inside().reached), (vec!["sign-in", "fetch", "game", "data", "mod"], before));
    assert!(told.all().contains("No sign-in needed") && w.headset.inside().calls.len() == calls);
}

/// It breaks off when he has shown the game, before the first byte or later. "Continue" goes on without the headset and without his folder, and his settings go along when he has shown it on the headset.
#[test]
fn the_files_go_on_when_it_breaks_off() {
    const NAME_AND_BODY: &[u8] = b"name=Ada\nown_body=off\n";
    for (from_a_folder, breaks) in [(false, "breaks-for-good"), (false, "no-player"), (true, "breaks-for-good"), (true, "no-player")] {
        let (w, meta) = with(later());
        w.headset.inside().puts(crate::paths::SETTINGS, NAME_AND_BODY);
        let folder = from_a_folder.then(|| only_the_apk(&w, &apk::store(crate::pretend::apk::LATER)));
        let job = files(&w, folder.as_deref());
        meta.becomes(breaks).unwrap();
        let told = w.job(job.clone(), yes);
        assert!(matches!(told.events.last(), Some(Event::Failed { again: true, .. })), "{}", told.story());
        assert_eq!(w.looks().fetched.unwrap().text.is_empty(), breaks == "no-player");
        w.headset.inside().connected = Connected::Nothing;
        folder.map(fs::remove_dir_all).transpose().unwrap();
        meta.becomes("good").unwrap();
        let told = w.job(Job { goes_on: true, ..job }, yes);
        made_of_the_right_one(&w, &meta, &told);
        assert_eq!(steps(&told), ["sign-in", "fetch", "game", "data", "mod"]);
        assert_eq!((his_settings_are_in(&w), told.next().contains("aren't in these files")), (!from_a_folder, from_a_folder));
    }
    // Something else has been done with the headset since: his settings can be other ones there, so those of before don't go along any more.
    let (w, meta) = with(later());
    w.headset.inside().puts(crate::paths::SETTINGS, NAME_AND_BODY);
    meta.becomes("breaks-for-good").unwrap();
    assert!(!w.job(files(&w, None), yes).done());
    w.job(wanted(Wanted::CopySave), yes).is_done();
    w.headset.inside().connected = Connected::Nothing;
    meta.becomes("good").unwrap();
    let told = w.job(Job { goes_on: true, ..files(&w, None) }, yes);
    made_of_the_right_one(&w, &meta, &told);
    assert!(!his_settings_are_in(&w) && told.next().contains("Your settings on the headset aren't in these files"), "{}", told.next());
}

/// Windows doesn't let him look into the folder: then nobody can say that the game isn't there.
#[test]
fn a_folder_that_may_not_be_read() {
    let (w, meta) = with(later());
    let folder = only_the_apk(&w, &apk::store(crate::pretend::apk::LATER));
    let rights = |what: &[&str]| assert!(std::process::Command::new("icacls").arg(&folder).args(what).output().unwrap().status.success());
    let everybody = "*S-1-1-0"; // by its number: its name is another one in every language
    rights(&["/deny", &format!("{everybody}:(OI)(CI)(RX)")]);
    let told = w.job(files(&w, Some(&folder)), yes);
    let to_install = crate::folder::exact(&folder, Path::new(""), &w.pc.maker, &w.pc.right).err();
    rights(&["/remove:d", everybody]);
    assert_eq!(told.sentence(), "Windows doesn't let this program read this folder. Copy the game to another folder and choose that one.");
    assert_eq!(to_install.as_deref(), Some(told.sentence()));
    nobody_was_asked(&meta);
}

/// He has no room for the files, or Meta says no, or he stops it. Whether they have room is said before anybody signs in, and on one drive nothing is there twice.
#[test]
fn what_stops_the_files() {
    let (mut w, meta) = with(later());
    let his = only_the_apk(&w, &apk::store(crate::pretend::apk::LATER));
    let files = files(&w, Some(&his));
    w.pc.disk = |_| Disk { free: Some(10 << 20), largest: u64::MAX };
    let told = w.job(files.clone(), yes);
    assert!(told.sentence().starts_with("The files need ") && meta.inside().reached == 0, "{}", told.sentence());
    w.pc.disk = crate::files::disk;
    meta.becomes("not-handed-out");
    let told = w.job(files.clone(), yes);
    assert_eq!(told.sentence(), "Meta doesn't hand out version 20261115D to this account any more. If you have it in a folder on this PC, choose \"a folder on this PC\".");
    meta.becomes("good");
    let told = w.job_until(files.clone(), |e| matches!(e, Event::Step { id: "game", .. }));
    assert_eq!(told.sentence(), "Stopped. What was downloaded stays on this PC.");
    // It is here now. Whoever shows the right version all the same gets the files out of that, and the download stays.
    w.job(Job { meta: false, folder: Some(his_folder(&w).display().to_string()), ..files.clone() }, yes).is_done();
    assert!(w.looks().fetched.unwrap().all);
    let before = meta.inside().reached;
    w.job(files.clone(), yes).is_done();
    assert_eq!(meta.inside().reached, before);
    // A program that can't fetch anything says so. And without a word about Meta it only says which version it is.
    assert_eq!(w.job(Job { meta: false, ..files.clone() }, yes).sentence(), "The game in this folder is version 20261221A. The mod is made for version 20261115D.");
    w.pc.fetches = None;
    assert_eq!(w.job(files, yes).sentence(), "This program can't fetch the game. Choose where else to take it from.");
    assert_eq!(w.looks().fetched, None);
}

/// Somebody holds a file of the account until everything is done: he reads that at the end, and only then.
#[test]
fn something_of_the_account_is_still_there() {
    use std::os::windows::fs::OpenOptionsExt;
    let (w, meta) = with(later());
    let account = w.pc.places.fetch().join("account");
    let held: Arc<Mutex<Option<fs::File>>> = Arc::default();
    let holds = held.clone();
    meta.clock.at(Duration::from_secs(26), move || *holds.lock().unwrap() = fs::OpenOptions::new().read(true).share_mode(3).open(account.join("accounts").join("index.json")).ok());
    let told = installs(&w);
    assert!(held.lock().unwrap().is_some(), "{}", told.story());
    assert!(told.is_done().next().ends_with(crate::venture::words::STILL_THERE), "{}", told.next());
    has_the_older_one(&w);
    drop(held.lock().unwrap().take());
    w.pc.venture.begins();
    w.pc.venture.is_quiet();
    assert!(!w.pc.places.fetch().exists(), "{:?}", stays(&w));
}

/// Meta says no after a good sign-in, and he has the version in a folder: that is a way, with the same headset.
#[test]
fn the_folder_stays_as_a_way() {
    let (mut w, meta) = with(later());
    meta.inside().sign_in = SignIn::Refused("error: Request failed (HTTP 403, code 368 subcode 1357031). Try signing in again.\n");
    let told = installs(&w);
    assert!(told.sentence().contains("choose \"a folder on this PC\"") && matches!(told.events.last(), Some(Event::Failed { again: false, .. })), "{}", told.sentence());
    let folder = his_folder(&w);
    w.pc.right = crate::pretend::right();
    w.headset.inside().has_files_on_a_pc();
    let save = w.save();
    w.job(Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::Install) }, yes).is_done();
    has_the_older_one(&w);
    assert_eq!(lies_in(&w, SAVE_NEWER), save);
    assert_eq!(save, sums(&of_the_later_one(0)));
    assert_eq!(w.looks().build, Some(BUILD));
}

/// Everything that he can read on the way: nobody is called "he", and "try again" stands only where the same button helps.
#[test]
fn the_words_of_it() {
    let mut all = String::new();
    for state in crate::pretend::meta::STATES {
        let (w, meta) = with(later());
        meta.becomes(state);
        let told = installs(&w);
        assert!(judge(&told.events).is_empty(), "{state}: {:?}", judge(&told.events));
        nothing_of_the_account(&w, &meta, &told);
        all += &told.events.iter().filter(|e| !matches!(e, Event::Line { .. })).map(|e| format!("{e:?}\n")).collect::<String>();
        if let Some(Event::Failed { text, again }) = told.events.last() {
            assert_eq!(text.to_lowercase().contains("try again"), *again, "{state}: {text}");
            assert!(text.contains("Your game and your save are as they were."), "{state}: {text}");
        } else {
            has_the_older_one(&w);
        }
    }
    let words: std::collections::BTreeSet<String> = all.split(|c: char| !c.is_alphabetic()).map(str::to_lowercase).collect();
    for never in ["he", "him", "his", "please", "successfully"] {
        assert!(!words.contains(never), "{never}");
    }
    assert!(!all.contains("signed out") && !all.contains("sign-in is deleted"));
}
