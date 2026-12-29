//! What he reads, and whether it helps him: nothing sends him in a circle, tells him to do what has just been forbidden, or keeps to itself what he should
//! know. And what a page may take for granted about the events. Most of this was found by a reader who has not written the program.

use super::*;
use crate::adb::Adb;
use crate::files::Disk;
use crate::game::BUILD;
use crate::paths::{DATA, FILES, LIBRARY, LOADER, LOGS, MODS, SETTINGS};
use crate::pretend::{Connected, Fault, Moment, Pace};

fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

fn files(w: &World) -> Job {
    Job { target: w.pc.places.target().display().to_string(), ..wanted(Wanted::Files) }
}

fn cut_off_at(call: &str, passes: usize) -> World {
    let w = World::small();
    for _ in 0..passes {
        w.headset.goes_wrong(call, Fault::None);
    }
    w.headset.goes_wrong(call, Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    w
}

fn two_saves() -> World {
    let w = cut_off_at("pm install", 1);
    w.headset.installs_from_the_store(BUILD);
    w.headset.plays();
    w
}

fn halfway_back() -> World {
    let w = World::modded();
    w.headset.goes_wrong("cp '/data/local/tmp", Fault::Refuse("cp: I/O error"));
    assert!(!w.does(Wanted::Restore).done());
    w
}

fn again(told: &Told) -> bool {
    matches!(told.events.last(), Some(Event::Failed { again: true, .. }))
}

/// The modded game without its data. "Restore original game" has to be a way, also on the PC that has kept the store's APK.
#[test]
fn the_way_out_that_he_is_told() {
    let w = World::modded();
    let save = w.save();
    w.headset.inside().storage.remove(DATA);
    w.headset.inside().the_store_brings_it = true;
    let first_page = || {
        let seen = w.looks();
        assert!(seen.game == "modded" && seen.the_mod.as_ref().is_some_and(|m| m.current), "{seen:?}");
        seen.says
    };
    // The first page says it before he presses anything, and once more when he is back from there: not that everything is up to date.
    let says = first_page();
    assert!(says.starts_with("The game's data isn't on the headset. Choose \"Restore original game\"."), "{says:?}");
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("choose \"Restore original game\"") && !again(&told));
    assert_eq!(first_page(), says);
    // Of what nobody can find out just now nothing is said.
    w.headset.goes_wrong("find .*Android/obb", Fault::Refuse("I/O error"));
    assert_eq!(first_page(), "");
    let told = w.does(Wanted::Restore);
    assert!(told.is_done().asked()[0].contains("Then you install the game from your library"), "{}", told.asked()[0]);
    w.is_clean();
    assert_eq!(w.looks().game, "store");
    w.plays_with(&save);
}

/// An older program, and a later mod on the headset: he is asked before he gets one with which he cannot join his friends.
#[test]
fn a_later_mod_than_ours() {
    let w = World::modded();
    w.headset.inside().puts(LIBRARY, b"a later mod\x009.8.7\0");
    let seen = w.looks();
    assert!(seen.the_mod.as_ref().is_some_and(|m| m.newer && !m.current && m.version == "9.8.7") && seen.says.contains("9.8.7, is newer than the one in this program"), "{seen:?}");
    let told = w.job(wanted(Wanted::Install), |_| false);
    assert!(told.sentence().starts_with("Stopped.") && told.asked()[0].contains("Get the newest program"), "{}", told.story());
    assert_eq!(w.looks().the_mod.unwrap().version, "9.8.7");
    assert_eq!(w.does(Wanted::Install).is_done().asked().len(), 1);
    w.is_installed();
    // The same when an installation goes on, and in the one question of a whole one.
    let w = cut_off_at("pm install", 1);
    w.headset.inside().puts(LIBRARY, b"a later mod\x009.8.7\0");
    assert!(w.does(Wanted::Install).is_done().asked()[0].contains("9.8.7"));
    let w = World::small();
    w.headset.inside().puts(LIBRARY, b"a later mod\x009.8.7\0");
    let told = w.does(Wanted::Install);
    assert!(told.is_done().asked().len() == 1 && told.asked()[0].contains("9.8.7"));
    // An older one gives way without a word.
    let w = World::modded();
    w.headset.inside().puts(LIBRARY, b"an older mod\x000.0.9\0");
    let seen = w.looks();
    assert!(seen.says.is_empty() && !seen.the_mod.unwrap().newer);
}

/// Mods of others stay when he goes back, with the loader that they need. His settings stay as well, and the question says so.
#[test]
fn mods_of_others_and_the_way_back() {
    for others in [true, false] {
        let w = World::modded();
        let other = format!("{MODS}/libother.so");
        if others {
            w.headset.inside().puts(&other, b"somebody else's");
        }
        w.headset.inside().puts(SETTINGS, b"name=Ada\n");
        let told = w.does(Wanted::Restore);
        assert!(told.is_done().asked()[0].contains("Your name and your settings stay on the headset, for the next time."), "{}", told.asked()[0]);
        assert_eq!(told.all().contains("Other mods stay on the headset, and the loader with them: mods/libother.so"), others);
        let inside = w.headset.inside();
        assert!(!inside.storage.exists(LIBRARY) && inside.storage.file(SETTINGS).is_some_and(|f| f.bytes[..] == b"name=Ada\n"[..]));
        assert_eq!((inside.storage.exists(&other), inside.storage.exists(LOADER)), (others, others));
    }
}

/// The installation was cut off, and he takes "Create files only": he is not told to open the game, or to get another one.
#[test]
fn the_files_while_something_is_unfinished() {
    for w in [cut_off_at("cp '/data/local/tmp", 0), cut_off_at("pm install", 1), two_saves(), halfway_back()] {
        assert_eq!(w.looks().game, "unfinished");
        let told = w.job(files(&w), yes);
        assert!(told.sentence().starts_with("Something was cut off on this headset. Press Continue first") && !again(&told), "{}", told.sentence());
    }
    // The original game is there, whole, and only the save is missing.
    let w = World::modded();
    w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
    w.job(files(&w), yes).is_done();
}

/// `again` stands there whenever the sentence says that he should try it again, and never when another button is needed.
#[test]
fn try_again() {
    let judged = |what: &str, told: &Told| {
        let says = told.sentence().to_lowercase();
        assert_eq!(again(told), says.contains("try again") || says.contains("again:"), "{what}: {}", told.sentence());
    };
    for (call, fault) in [("^pull .*base.apk", Fault::Corrupt), ("^pull .*hdog", Fault::Corrupt), ("^pull .*hdog", Fault::Half), ("^pull .*coop.cfg", Fault::Refuse("adb: error: connection reset"))] {
        let w = World::new();
        w.headset.inside().puts(SETTINGS, b"name=Ada\n");
        w.headset.goes_wrong(call, fault.clone());
        let told = w.job(files(&w), yes);
        assert!(again(&told));
        judged(call, &told);
    }
    let w = World::new();
    w.headset.inside().connected = Connected::Starting;
    let told = w.does(Wanted::Install);
    assert!(again(&told));
    judged("starting", &told);
    let w = World::modded();
    w.headset.inside().puts(&format!("{LOGS}/0001.log"), b"a log");
    w.headset.goes_wrong("^pull .*coop-logs", Fault::Half);
    // Of the logs those are saved that have come, and he reads which have not.
    assert!(w.does(Wanted::Logs).sentence() == "There are no logs yet.");

    // Nothing of this gets better by the same button.
    let w = World::new();
    judged("no save waits", &w.does(Wanted::SaveBack));
    judged("no logs", &w.does(Wanted::Logs));
    judged("no game in the folder", &w.job(Job { folder: Some(w.folder.0.display().to_string()), ..files(&w) }, yes));
    w.headset.inside().lay(apk::foreign());
    judged("foreign", &w.does(Wanted::Install));
    w.headset.inside().takes_the_game_away();
    judged("missing", &w.does(Wanted::Install));
}

/// With two saves "no" goes on as well. So what has to be ticked counts for both.
#[test]
fn two_saves_and_other_accounts() {
    let w = two_saves();
    w.headset.inside().other_accounts = 2;
    let told = w.job_until(wanted(Wanted::Install), |e| matches!(e, Event::Ask { .. }));
    assert!(told.events.iter().any(|e| matches!(e, Event::Ask { tick: Some(_), both: true, .. })), "{}", told.story());
    let w = World::small();
    w.headset.inside().other_accounts = 2;
    let told = w.job_until(wanted(Wanted::Install), |e| matches!(e, Event::Ask { .. }));
    assert!(told.events.iter().any(|e| matches!(e, Event::Ask { tick: Some(_), both: false, no, .. } if no == "Cancel")), "{}", told.story());
}

/// Whether others would lose their saves has to be known. No answer is not "nobody".
#[test]
fn the_headset_does_not_say_who_else_has_the_game() {
    for words in ["cmd: Can't find service: package", "*** SERVICE 'package' DUMP TIMEOUT (10000ms) EXPIRED ***"] {
        for (begins, wants) in [(World::small as fn() -> World, Wanted::Install), (World::modded, Wanted::Restore)] {
            let w = begins();
            w.headset.inside().other_accounts = 2;
            w.headset.goes_wrong("dumpsys package com.rustltd.h3vr2;", Fault::Refuse(words));
            let told = w.does(wants);
            assert!(told.sentence().starts_with("The headset doesn't say who else has this game on it.") && again(&told), "{}", told.sentence());
            assert!(!w.headset.inside().calls.iter().any(|c| c.contains("pm uninstall")));
            assert!(w.does(wants).is_done().asked()[0].contains("2 other accounts"));
        }
    }
}

/// Tailscale comes with an installation. When a way back goes on there is no box, so nobody wonders where it has stayed.
#[test]
fn no_box_for_tailscale_with_a_way_back() {
    let w = halfway_back();
    assert!(w.looks().says.contains("Going back") && w.looks().tailscale.is_none());
    // Also while only the save is missing, and the game is not there yet.
    let mut w = World::modded();
    w.at_another_pc();
    w.headset.inside().the_store_brings_it = true;
    w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. }));
    assert!(w.looks().game == "unfinished" && w.looks().tailscale.is_none());
    // Whoever has the original game again can install the mod, and Tailscale with it.
    w.headset.installs_from_the_store(BUILD);
    assert!(w.looks().save_waits && w.looks().tailscale.is_some());
    assert!(cut_off_at("pm install", 1).looks().tailscale.is_some());
}

/// "Nobody has tried this version" is only said of a version that nobody has tried.
#[test]
fn the_build_while_the_game_is_gone() {
    let w = cut_off_at("pm install", 1);
    let seen = w.looks();
    assert_eq!((seen.game, seen.build, seen.known), ("unfinished", Some(BUILD), true));
    let w = World::small();
    w.headset.installs_from_the_store(200733);
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    let seen = w.looks();
    assert_eq!((seen.game, seen.build, seen.known), ("unfinished", Some(200733), false));
    w.headset.inside().storage.remove(crate::paths::WORK);
    w.headset.inside().storage.remove(crate::paths::MOD);
    assert!(w.looks().known, "there is no game, so there is no version");
}

/// He stops it between the journal and the uninstall, or the headset does not let go of the game: nothing has gone, and that is what he reads. Also on the
/// page, afterwards.
#[test]
fn just_before_the_uninstall() {
    for (begins, wants, game) in [(World::small as fn() -> World, Wanted::Install, "store"), (World::modded, Wanted::Restore, "modded")] {
        for refused in [true, false] {
            let w = begins();
            let save = w.save();
            let told = if refused {
                w.headset.goes_wrong("pm uninstall", Fault::Refuse("Failure [DELETE_FAILED_INTERNAL_ERROR]"));
                w.does(wants)
            } else {
                w.job_until(wanted(wants), |e| matches!(e, Event::Step { id: "exchange", .. }))
            };
            assert!(told.sentence().ends_with("Your game and your save are as they were."), "{}", told.sentence());
            let seen = w.looks();
            assert_eq!((seen.game, &seen.says[..]), (game, ""));
            w.is_clean();
            assert_eq!(w.save(), save);
            assert_eq!(w.does(wants).is_done().asked().len(), 1);
        }
    }
}

/// He stops it at whatever word. What he reads then is so: when it says that the game is not ready, Continue is there and finishes it, and when it says that nothing has
/// changed, nothing has. Also in the middle of the uninstall, when nobody would know it.
#[test]
fn stopped_at_every_word() {
    thread_local!(static STILL_TO_COME: Cell<usize> = const { Cell::new(0) });
    let ways: [(&str, fn() -> World, Wanted); 5] = [
        ("a whole installation", World::small, Wanted::Install),
        ("only the mod", World::modded, Wanted::Install),
        ("it goes on", || cut_off_at("pm install", 1), Wanted::Install),
        ("the way back", World::modded, Wanted::Restore),
        ("it turns back", || cut_off_at("pm install", 1), Wanted::Restore),
    ];
    for (way, begins, what) in ways {
        let w = begins();
        let (began_as, lines) = (w.looks().game, w.does(what).is_done().events.iter().filter(|e| matches!(e, Event::Line { .. })).count());
        let mut halfway = 0;
        for n in 0..lines {
            let w = begins();
            let save = w.save();
            STILL_TO_COME.set(n);
            let told = w.job_until(wanted(what), |e| matches!(e, Event::Line { .. }) && STILL_TO_COME.replace(STILL_TO_COME.get().wrapping_sub(1)) == 0);
            let Some(Event::Stopped { text, again }) = told.events.last() else { continue };
            let (seen, line) = (w.looks(), told.events.iter().filter(|e| matches!(e, Event::Line { .. })).nth(n));
            let at = format!("{way}, stopped at {n}: {line:?}\n{text}\n{seen:?}");
            assert_eq!(*again, text.contains("Press Continue to finish."), "{at}");
            let has_begun = told.events.iter().any(|e| matches!(e, Event::Plan { .. })) && text != "Stopped.";
            assert!(!*again || seen.game == "unfinished", "{at}");
            // While the headset hears that only the save is left it can still say the other thing. "Any time later" is true in both cases.
            assert!(!has_begun || *again || seen.game != "unfinished" || text.ends_with("You can do that any time later."), "{at}");
            assert!(!text.contains("as they were") || seen.game == began_as && w.save() == save, "{at}");
            halfway += usize::from(*again);
        }
        assert_eq!(halfway > 0, way != "only the mod", "{way}");
    }
}

/// One of several commands in one call goes wrong: the rest of them is not done as if nothing had happened.
#[test]
fn a_file_that_does_not_get_its_name() {
    let w = World::modded();
    w.headset.inside().puts(LIBRARY, b"an older mod\x000.0.9\0");
    w.headset.inside().storage.remove(LOADER);
    w.headset.goes_wrong("mv -f .*libsl2.so", Fault::One("libsl2.so"));
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("couldn't write a file"), "{}", told.sentence());
    assert_eq!(w.looks().the_mod.unwrap().version, "0.0.9", "without its loader the new one is not put there either");
    w.does(Wanted::Install).is_done();
    w.is_installed();
}

/// The PC's own disk is full. Nothing on the headset has to be deleted for that, and no cable is to blame.
#[test]
fn the_disk_of_the_pc_is_full() {
    let full = |_: &Path| Disk { free: Some(40 << 20), largest: u64::MAX };
    for words in ["adb: error: cannot write 'C:\\Users\\Ada\\x': No space left on device", "adb: error: cannot write 'C:\\Users\\Ada\\x': Bad file descriptor"] {
        for call in ["^pull .*files/SaveData", "^pull .*base.apk"] {
            let mut w = World::small();
            if !words.contains("No space") {
                w.pc.cable.disk = full;
            }
            w.headset.goes_wrong(call, Fault::Refuse(words));
            let told = w.does(Wanted::Install);
            assert!(told.sentence().starts_with("This PC's disk is full: ") && told.sentence().contains("Make some room and try again."), "{call}, {words}: {}", told.sentence());
            assert!(!told.all().contains("Ada"));
        }
    }
    // With enough room it is the cable, and on the headset it is the headset.
    let w = World::small();
    w.headset.goes_wrong("^pull .*files/SaveData", Fault::Refuse("adb: error: cannot write 'x': Bad file descriptor"));
    assert!(w.does(Wanted::Install).sentence().contains("another cable"));
    w.headset.goes_wrong("^push .*SaveData", Fault::Half);
    assert!(w.does(Wanted::Install).sentence().contains("The headset is full"));
}

/// Over a slow cable the game's APK takes longer than a headset may stay silent. As long as it grows nobody gives up, and he hears how far it is. One that
/// does not grow any more is given up.
#[test]
fn a_slow_cable() {
    let mut w = World::small();
    w.pc.cable.patience = std::time::Duration::from_millis(400);
    let size = { let i = w.headset.inside(); i.storage.file(&i.apk_of(crate::game::PACKAGE).unwrap()).unwrap().size };
    *w.headset.pace.lock().unwrap() = Some(Pace { call: 0.0, bytes_over_the_cable: size as f64 / 1.6, bytes_inside: 1e9 });
    let heard = Arc::new(Mutex::new(Vec::new()));
    let hears = heard.clone();
    let begun = std::time::Instant::now();
    let seen = crate::look::seen(&w.pc, &Report::looking(move |part, text| hears.lock().unwrap().push((part, text))));
    assert_eq!((seen.headset, seen.game), ("there", "store"), "{}", seen.says);
    assert!(begun.elapsed() > 3 * w.pc.cable.patience);
    let heard = heard.lock().unwrap();
    assert!(heard.len() > 5 && heard.is_sorted_by(|a, b| a.0 <= b.0) && heard.last().unwrap().0 == 1.0 && heard[1].1.contains(" of "), "{heard:?}");

    let mut w = World::small();
    w.pc.cable.patience = std::time::Duration::from_millis(400);
    w.headset.goes_wrong("^pull .*base.apk", Fault::Hang);
    assert_eq!(w.looks().headset, "silent");
}

/// The app was looked at when it came. What goes onto the headset minutes later is that one, whatever has become of the file.
#[test]
fn tailscale_is_what_was_looked_at() {
    let w = World::small();
    static FILE: OnceLock<PathBuf> = OnceLock::new();
    FILE.set(w.pc.places.passing().join("tailscale.apk")).unwrap();
    w.headset.goes_on_at("pm uninstall", |_| {
        let until = std::time::Instant::now() + std::time::Duration::from_secs(20);
        while !FILE.get().unwrap().exists() && std::time::Instant::now() < until {
            std::thread::sleep(std::time::Duration::from_millis(20));
        }
        std::thread::sleep(std::time::Duration::from_millis(500));
        fs::write(FILE.get().unwrap(), apk::tailscale_of_somebody_else("1.106.7")).unwrap();
    });
    w.job(Job { tailscale: true, ..wanted(Wanted::Install) }, yes).is_done();
    let inside = w.headset.inside();
    let there = inside.storage.file(&inside.apk_of(crate::tailscale::PACKAGE).unwrap()).unwrap();
    assert!(there.bytes[..] == apk::tailscale("1.106.7")[..], "somebody else's app is on the headset");
}

/// Of a bar that has been told what lies there from an earlier time he would think that it goes back.
#[test]
fn half_a_file_from_an_earlier_time() {
    let w = World::new();
    let target = w.pc.places.target();
    let half = crate::files::unfinished(&target.join(crate::game::PACKAGE).join(crate::game::DATA_FILE));
    fs::create_dir_all(half.parent().unwrap()).unwrap();
    fs::write(&half, vec![0; 150_000]).unwrap();
    w.headset.goes_on_at("^pull .*hdog", |_| ());
    static HALF: OnceLock<PathBuf> = OnceLock::new();
    HALF.set(half).unwrap();
    let adb = LooksBefore(crate::pretend::Cable(w.headset.clone()), |call| {
        if call.contains("pull") && call.contains("hdog") && !call.contains("update") {
            assert!(!HALF.get().unwrap().exists(), "what lies there is taken for what has come");
        }
    });
    let mut w = w;
    w.pc.cable = crate::headset::Cable::new(Box::new(adb), w.pc.places.passing());
    let told = w.job(files(&w), yes);
    assert!(judge(&told.is_done().events).is_empty(), "{:?}", judge(&told.events));
}

/// Somebody who looks at the PC before each call.
struct LooksBefore(crate::pretend::Cable, fn(&str));

impl Adb for LooksBefore {
    fn exe(&self) -> Result<PathBuf, crate::report::Stop> {
        self.0.exe()
    }

    fn run(&self, arguments: &[&std::ffi::OsStr], meanwhile: crate::process::Meanwhile) -> Result<crate::process::Answer, crate::report::Stop> {
        self.1(&arguments.iter().map(|a| a.to_string_lossy()).collect::<Vec<_>>().join(" "));
        self.0.run(arguments, meanwhile)
    }
}

/// His name stands in most folders of Windows. It is in nothing that he reads, because he is asked for pictures of that.
#[test]
fn his_name_is_nowhere() {
    let mine = std::env::var("USERNAME").unwrap();
    let w = World::new();
    let mut all = String::new();
    for what in [Wanted::Install, Wanted::Restore, Wanted::Files, Wanted::CopySave, Wanted::Logs] {
        let told = w.job(Job { target: w.pc.places.target().display().to_string(), ..wanted(what) }, yes);
        all += &told.all();
    }
    all += &fs::read_to_string(w.pc.places.target().join("README.txt")).unwrap();
    assert!(all.contains("Saves") && !all.contains(&format!("Users\\\\{mine}")) && !all.contains(&format!("Users\\{mine}")), "{all}");
    let adb = dirs::data_local_dir().unwrap().join("H3VR2 Co-op").join("adb").join("28d23e79").join("adb.exe");
    let readme = crate::create::readme(&adb, true);
    assert!(readme.contains(r#"  & "$env:LOCALAPPDATA\H3VR2 Co-op\adb\28d23e79\adb.exe" install"#) && !readme.contains(&mine), "{readme}");
}

/// What a page may take for granted, over every work, in every state, with yes and with no, and with the cable coming out.
#[test]
fn the_events_in_a_sensible_order() {
    let mut wrong: BTreeMap<String, String> = BTreeMap::new();
    let begins: [(&str, fn() -> World); 9] = [
        ("store", World::small),
        ("open", || { let w = World::small(); w.headset.opens_the_game(); w }),
        ("no save", || { let w = World::small(); w.headset.inside().storage.remove(FILES); w }),
        ("modded", World::modded),
        ("modded and open", || { let w = World::modded(); w.headset.opens_the_game(); w }),
        ("cut off", || cut_off_at("pm install", 1)),
        ("cut off, and the game is open", || { let w = cut_off_at("cp '/data/local/tmp", 0); w.headset.inside().game_runs = true; w }),
        ("two saves", two_saves),
        ("save waits", || { let w = World::modded(); w.job_until(wanted(Wanted::Restore), |e| matches!(e, Event::Wait { .. })); w }),
    ];
    for (state, begin) in begins {
        for what in [Wanted::Install, Wanted::Files, Wanted::Restore, Wanted::SaveBack, Wanted::SaveFromPc, Wanted::CopySave, Wanted::Logs, Wanted::Off] {
            let job = |w: &World| {
                // A copy that he picks: the oldest one that there is.
                let copy = fs::read_dir(w.pc.places.saves()).into_iter().flatten().flatten().map(|e| e.path().display().to_string()).min();
                Job { tailscale: what == Wanted::Install, target: w.pc.places.target().display().to_string(), folder: if what == Wanted::SaveFromPc { copy } else { None }, ..wanted(what) }
            };
            let begin = || {
                let w = begin();
                w.headset.inside().the_store_brings_it = true;
                w.headset.inside().calls.clear();
                w
            };
            for answers in [yes, |_| false] as [Answers; 2] {
                let w = begin();
                let told = w.job(job(&w), answers);
                assert!(!told.all().contains("made a mistake"), "{state}, {what:?}: {}", told.story());
                for why in judge(&told.events) {
                    wrong.entry(why).or_insert(format!("{state}, {what:?}\n{}", told.story()));
                }
            }
            let w = begin();
            w.job(job(&w), yes);
            let calls = w.headset.inside().calls.len();
            for n in (1..=calls).step_by(3) {
                let w = begin();
                w.headset.inside().pull_at = Some((n, Moment::Middle));
                let told = w.job(job(&w), yes);
                for why in judge(&told.events) {
                    wrong.entry(why).or_insert(format!("{state}, {what:?}, the cable comes out at call {n}\n{}", told.story()));
                }
            }
        }
    }
    assert!(wrong.is_empty(), "{wrong:#?}");
}

/// What is wrong with the order of these events, if anything is.
pub(super) fn judge(events: &[Event]) -> Vec<String> {
    let mut wrong = Vec::new();
    let is_end = |e: &Event| matches!(e, Event::Done { .. } | Event::Failed { .. } | Event::Stopped { .. });
    let (mut plan, mut at, mut all, mut part, mut open): (Option<Vec<&str>>, i32, f64, f64, Option<&str>) = (None, -1, 0.0, 0.0, None);
    for (n, e) in events.iter().enumerate() {
        if n > 0 && is_end(&events[n - 1]) {
            wrong.push("something after the end".into());
        }
        match e {
            Event::Plan { steps } => {
                if plan.is_some() {
                    wrong.push("a second plan".into());
                }
                if let Some(first) = events[..n].iter().find(|e| !matches!(e, Event::Line { .. })) {
                    wrong.push(format!("before the plan: {}", serde_json::to_value(first).unwrap()["kind"]));
                }
                plan = Some(steps.iter().map(|s| s.id).collect());
            }
            Event::Step { id, .. } => {
                let i = plan.as_ref().and_then(|p| p.iter().position(|s| s == id)).map_or(-1, |i| i as i32);
                if i < 0 {
                    wrong.push(format!("step {id} is in no plan"));
                } else if i == at && open == Some(*id) {
                    continue; // it is only called something else from now on
                } else if i <= at {
                    wrong.push(format!("step {id} once more, or after a later one"));
                } else if i > at + 1 {
                    wrong.push(format!("left out before {id}: {:?}", &plan.as_ref().unwrap()[(at + 1) as usize..i as usize]));
                }
                if let Some(o) = open {
                    wrong.push(format!("{id} begins and {o} has not ended"));
                }
                (at, part, open) = (i, 0.0, Some(*id));
            }
            Event::End { id, .. } => {
                if open != Some(*id) {
                    wrong.push(format!("end of {id:?} while {open:?} is under way"));
                }
                open = None;
            }
            Event::Part { part: p, .. } => {
                if *p < part || *p > 1.0 {
                    wrong.push(format!("part goes from {part} to {p} in {open:?}"));
                }
                if open.is_none() {
                    wrong.push("part without a step".into());
                }
                part = *p;
            }
            Event::All { part: p } => {
                if *p < all {
                    wrong.push(format!("the whole goes back in {open:?}"));
                }
                all = *p;
            }
            _ => {}
        }
    }
    match events.last() {
        Some(Event::Done { .. }) => {
            if let Some(p) = &plan {
                if at != p.len() as i32 - 1 {
                    wrong.push(format!("done, and never begun: {:?}", &p[(at + 1) as usize..]));
                }
                if all < 1.0 {
                    wrong.push("done, and the whole is not at 1".into());
                }
            }
        }
        Some(e) if is_end(e) => {}
        _ => wrong.push("no end".into()),
    }
    wrong
}
