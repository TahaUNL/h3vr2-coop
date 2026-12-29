//! What this program writes down about itself, and "Save logs": everything that there is, with a headset or without one, in one file, and nothing in it that says who anybody is.

use super::older_version::{cut_off_and_nothing_lies_ready, without_a_game, yes};
use super::*;
use crate::apk::archive::Archive;
use crate::own_log::{OwnLog, of_the_last_starts};
use crate::paths::{LIBRARY, LOGS, SETTINGS};
use crate::pretend::{Connected, Fault, Moment};

const HIS: &str = "name=Işıl Ç\nlast_host=100.64.1.2\nrecent=192.168.1.20 Can Ü\nown_body=off\n";
/// What belongs to somebody, wherever it stands. The first is the pretend headset's number.
const PRIVATE: [&str; 11] = ["PRETEND0", "1234567890", "12345678901234567", "abcdefgh", "Işıl", "Can Ü", "100.64", "192.168", "fe80::1ff", "someone@", "Lovelace"];

/// The program has been opened at this PC.
fn opened(w: World) -> World {
    w.pc.log.begins(&w.pc.places.own_logs(), "installer 0.3.0");
    w
}

fn with_everything() -> World {
    let w = opened(World::modded());
    let mut inside = w.headset.inside();
    inside.puts(&format!("{LOGS}/0001_2026-12-25_21-00.log"), "co-op mod\ntold: Can Ü has joined.\n".as_bytes());
    inside.puts(SETTINGS, HIS.as_bytes());
    inside.log = "12-24 21:00:00.000 I/ActivityManager(  100): Start proc 4711:com.rustltd.h3vr2/u0a200 for activity\n12-24 21:00:01.000 D/Unity   ( 4711): UserID=1234567890 on PRETEND0HEADSET\n".into();
    drop(inside);
    w
}

/// Everything in the file that has been made: each name with its text.
fn packed(told: &Told) -> BTreeMap<String, String> {
    let bytes = fs::read(told.is_done().result.as_ref().unwrap()).unwrap();
    let a = Archive::new(&bytes).unwrap();
    a.entries.iter().map(|e| (e.name.clone(), String::from_utf8(a.unpacked(&e.name).unwrap()).unwrap())).collect()
}

fn is_nobodys(text: &str) {
    for private in PRIVATE {
        assert!(!text.contains(private), "{private}\n{text}");
    }
}

// -------------------------------------------------------------------- what the program writes down itself

/// Each line is in the file at once, before anything else is done, and the next start has a file of its own. The last five of them stay.
#[test]
fn line_by_line() {
    let folder = Folder::new();
    let logs = folder.0.join("logs");
    let mut first = String::new();
    for n in 1..=7 {
        let log = OwnLog::default();
        log.line("before it has begun");
        log.begins(&logs, &format!("start {n}"));
        let all = of_the_last_starts(&logs);
        assert!(all.last().unwrap().1.ends_with(&format!(" start {n}\r\n")), "{all:?}");
        log.line("one\ntwo");
        let all = of_the_last_starts(&logs);
        assert!(all.last().unwrap().1.ends_with("one\r\n         two\r\n") && !all.last().unwrap().1.contains("before it"), "{all:?}");
        assert_eq!(all.len(), n.min(5));
        first = all[0].1.clone();
    }
    assert!(first.contains(" start 3\r\n"), "the oldest ones go: {first}");
    // Something in the place of the folder: then there is no log, and nothing else happens.
    fs::write(folder.0.join("a file"), "x").unwrap();
    let log = OwnLog::default();
    log.begins(&folder.0.join("a file").join("logs"), "x");
    log.line("y");
}

/// One that gets too large keeps how it began and what was last.
#[test]
fn never_larger_than_a_megabyte() {
    let folder = Folder::new();
    let log = OwnLog::default();
    log.begins(&folder.0, "how it began");
    for n in 0..15_000 {
        log.line(&format!("line {n} {}", "x".repeat(100)));
    }
    let (_, text) = of_the_last_starts(&folder.0).remove(0);
    assert!(text.len() <= 1 << 20 && text.len() > 1 << 19, "{}", text.len());
    assert!(text.lines().next().unwrap().ends_with("how it began") && text.contains(" line 0 ") && text.contains(" line 14999 ") && text.contains("... what was here is left out"), "{}", &text[..200]);
    assert!(text.lines().all(|l| l.contains(" line ") || l.contains("left out") || l.contains("began")), "no half of a line");
    assert_eq!(fs::read_dir(&folder.0).unwrap().count(), 1);
}

/// A whole installation stands there as under Details. His name, which Details shows him, does not.
#[test]
fn everything_that_stands_under_details() {
    let w = opened(World::small());
    w.headset.inside().puts(SETTINGS, HIS.as_bytes());
    let told = w.job(Job { name: "ada".into(), typed: true, tailscale: true, ..wanted(Wanted::Install) }, yes);
    assert!(told.is_done().all().contains("Your name in the game: ada"));
    let (_, text) = of_the_last_starts(&w.pc.places.own_logs()).remove(0);
    for e in &told.events {
        match e {
            Event::Step { text: says, .. } | Event::End { text: says, .. } | Event::Line { mark: Mark::Run | Mark::Careful, text: says } if !says.contains("Saves") => assert!(text.contains(&says[..]), "{says}\n{text}"),
            _ => {}
        }
    }
    assert!(text.contains(" + Your name in the game: ***\r\n") && !text.contains(": ada") && text.contains(" ? Exchange the game now?\r\n") && text.contains("== the end: Ready to play"), "{text}");
    assert!(text.contains(r"%USERPROFILE%\") && !text.to_lowercase().contains(r":\users\"), "{text}");
    is_nobodys(&text);
}

/// The disk doesn't take a line, because it is full for a moment or because another program has the file: what comes after that is there again, and it says that something is missing. That is just
/// the case for which somebody sends the logs.
#[test]
fn a_line_that_the_disk_does_not_take() {
    let folder = Folder::new();
    let log = OwnLog::default();
    log.begins(&folder.0, "it begins");
    let file = fs::read_dir(&folder.0).unwrap().next().unwrap().unwrap().path();
    log.line("before");
    let another = fs::File::open(&file).unwrap();
    another.lock().unwrap();
    log.line("lost");
    log.line("lost, too");
    another.unlock().unwrap();
    for n in 1..=3 {
        log.line(&format!("after {n}"));
    }
    let (_, text) = of_the_last_starts(&folder.0).remove(0);
    let says: Vec<&str> = text.lines().map(|l| l.split_once(' ').unwrap_or_default().1).collect();
    assert_eq!(says, ["it begins", "before", "... some lines are missing here: this PC didn't take them", "after 1", "after 2", "after 3"], "{text}");

    // It could not even begin: there was no room for the file, or something lay in its place.
    let place = folder.0.join("in its place");
    fs::write(&place, "x").unwrap();
    let log = OwnLog::default();
    log.begins(&place, "it begins");
    log.line("lost");
    fs::remove_file(&place).unwrap();
    log.line("after");
    let (_, text) = of_the_last_starts(&place).remove(0);
    assert!(text.lines().count() == 2 && text.contains("some lines are missing here") && text.ends_with(" after\r\n"), "{text}");
}

/// Whatever comes along: before it is written it is looked through.
#[test]
fn nothing_of_anybody() {
    let folder = Folder::new();
    let log = OwnLog::default();
    log.begins(&folder.0, "x");
    log.knows("Zephyrine");
    let lines = r#"adb: UserID=1234567890 Nonce=abcdefgh, user [12345678901234567] serial=PRETEND0HEADSET
C:\Users\Ada Lovelace\Documents\H3VR2 Co-op\Saves: no, "D:/Users/ADALOV~1/x", someone@example.com
at 192.168.1.20:47777 or fe80::1ff:fe23:4567:890a, ssid: "Işıl's", for Zephyrine
sha 28d23e79aa 2.4 GB, version 20261115D, 1.106.7, 12:34:56"#;
    log.line(lines);
    let (_, text) = of_the_last_starts(&folder.0).remove(0);
    is_nobodys(&text);
    assert!(!text.contains("Zephyrine") && !text.contains("ADALOV"), "{text}");
    for there in [r"%USERPROFILE%\Documents\H3VR2 Co-op\Saves: no", r"%USERPROFILE%\x", "UserID=***", "sha 28d23e79aa 2.4 GB, version 20261115D, 1.106.7, 12:34:56"] {
        assert!(text.contains(there), "{there}\n{text}");
    }
    // A name in small letters is one, too; one that every log has as a word stays where no sentence says that it is a name.
    ["zephyrine", "scene"].iter().for_each(|n| log.knows(n));
    assert_eq!(log.clean(r"'zephyrine' was not there, C:\Users\Ada\OneDrive - Contoso Law Office\Documents: the scene"), r"'***' was not there, %USERPROFILE%\OneDrive - ***\Documents: the scene");
    // What he copies out of the window, which shows him his name: a name can be a word like any other.
    assert_eq!(log.clean("  \u{2713} Your name in the game: the\r\nthe end\r\n"), "  \u{2713} Your name in the game: ***\r\nthe end\r\n");
    assert_eq!(log.clean("Documents\\H3VR2 Co-op"), "Documents\\H3VR2 Co-op");
}

// -------------------------------------------------------------------- "Save logs"

const ALL: [&str; 2] = ["Send this one file to whoever asked for it.", "No names and no addresses are in it, and nothing about your account."];

/// With the mod on the headset all of it is there: of this start and the ones before.
#[test]
fn everything_in_one_file() {
    let w = with_everything();
    w.pc.log.begins(&w.pc.places.own_logs(), "the second start");
    let told = w.does(Wanted::Logs);
    let all = packed(&told);
    let names: Vec<&str> = all.keys().map(|n| n.split('/').next().unwrap()).collect();
    assert_eq!(names, ["about.txt", "headset.log", "installer", "installer", "mod"], "{:?}", all.keys());
    assert!(!all["about.txt"].contains("in it: the") && all["about.txt"].contains("in it: 2 starts of the installer, 1 file of the mod, 2 lines of the headset's log about the game") && all["about.txt"].contains("own_body=off"), "{}", all["about.txt"]);
    assert_eq!(told.next(), ALL.join("\n"));
    is_nobodys(&format!("{all:?}"));
}

/// Without anything to ask: no headset, none that answers, one without the mod or without the game, and after an installation that has stopped. It takes what there is, says what is missing and why, and
/// asks nobody for anything.
#[test]
fn it_takes_what_there_is() {
    let (mod_and_game, more) = ("The logs of the mod and of the game aren't in it: ", ". If they are needed too, connect the headset and save the logs once more.");
    let connected = |c: Connected| { let w = with_everything(); w.headset.inside().connected = c; w };
    let without_the_mod = || { let w = opened(World::small()); w.headset.inside().log.clear(); w };
    let never_opened = || { let w = with_everything(); w.headset.inside().storage.remove(LOGS); w };
    let stopped = || { let w = opened(World::small()); w.headset.goes_wrong("pm install", Fault::None); w.headset.goes_wrong("pm install", Fault::Refuse("Failure [INSTALL_FAILED_INTERNAL_ERROR]")); assert!(!w.does(Wanted::Install).done()); w };
    let cases: Vec<(&str, World, String)> = vec![
        ("no headset", connected(Connected::Nothing), format!("{mod_and_game}no headset was connected{more}")),
        ("it asks", connected(Connected::Unauthorized), format!("{mod_and_game}the headset hasn't allowed this PC yet{more}")),
        ("it is silent", connected(Connected::Offline), format!("{mod_and_game}the headset didn't answer{more}")),
        ("two of them", connected(Connected::TwoHeadsets), format!("{mod_and_game}more than one headset was connected{more}")),
        ("it is still starting", { let w = connected(Connected::Starting); let mut inside = w.headset.inside(); inside.storage.remove(LOGS); inside.log.clear(); drop(inside); w }, format!("{mod_and_game}the headset was still starting. If they are needed too, wait until it has started and save the logs once more.")),
        ("without the mod", without_the_mod(), "The logs of the mod aren't in it: the mod isn't on the headset.\nThe log of the game isn't in it: the headset has none. It forgets them soon, so save them right after the game was open.".into()),
        ("never opened", never_opened(), "The logs of the mod aren't in it: the mod has written none yet.".into()),
        ("without the game", { let w = opened(without_a_game()); w.headset.inside().log.clear(); w }, "The logs of the mod aren't in it: the mod isn't on the headset.\nThe log of the game isn't in it: the headset has none. It forgets them soon, so save them right after the game was open.".into()),
        ("an installation has stopped", stopped(), String::new()),
        ("cut off", opened(cut_off_and_nothing_lies_ready()), String::new()),
    ];
    for (what, w, missing) in cases {
        let told = w.job(wanted(Wanted::Logs), |_| panic!("{}", "nothing is asked"));
        assert_eq!(told.waited(), 0, "{what}");
        let all = packed(&told);
        assert!(all.keys().any(|n| n.starts_with("installer/")), "{what}: {:?}", all.keys());
        assert!(told.next().starts_with(&ALL.join("\n")), "{what}: {}", told.next());
        if !missing.is_empty() {
            assert_eq!(told.next(), format!("{}\n{missing}", ALL.join("\n")), "{what}");
            let reason = missing.split(". ").next().unwrap().split(".\n").next().unwrap();
            assert!(all["about.txt"].contains(reason), "{what}: {}", all["about.txt"]);
        }
        is_nobodys(&format!("{all:?}"));
        // Why it has stopped is what somebody looks for.
        if what.contains("stopped") {
            assert!(all.iter().any(|(n, text)| n.starts_with("installer/") && text.contains("== it stopped here: ")), "{all:?}");
        }
    }
}

/// The cable comes out at every call: what has come by then is in the file, and it says what is missing. Nothing of it is left on this PC beside that.
#[test]
fn the_cable_comes_out() {
    let calls = { let w = with_everything(); let n = w.headset.inside().calls.len(); packed(&w.does(Wanted::Logs)); w.headset.inside().calls.len() - n };
    for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After, Moment::Silent].map(|m| (n, m))) {
        let w = with_everything();
        let begun = w.headset.inside().calls.len();
        w.headset.inside().pull_at = Some((begun + n, moment));
        let told = w.does(Wanted::Logs);
        let all = packed(&told);
        let lacks = [("mod/", "The logs of the mod"), ("headset.log", "of the game")].iter().any(|(name, says)| !all.keys().any(|k| k.starts_with(name)) && !told.next().contains(says));
        assert!(all.keys().any(|k| k.starts_with("installer/")) && !lacks, "call {n}, {moment:?}: {:?}\n{}", all.keys(), told.next());
        is_nobodys(&format!("{all:?}"));
        w.is_clean();
    }
}

/// He stops it: nothing is made.
#[test]
fn stopped_before_the_file() {
    for step in ["read", "hide"] {
        let w = with_everything();
        let told = if step == "read" { w.job_until(wanted(Wanted::Logs), |e| matches!(e, Event::Step { id: "read", .. })) } else { w.job_until(wanted(Wanted::Logs), |e| matches!(e, Event::End { id: "read", .. })) };
        assert!(told.sentence().starts_with("Stopped.") && !w.pc.places.logs().exists(), "{}", told.story());
    }
    // An older mod is on it: that is the mod as well.
    let w = with_everything();
    w.headset.inside().puts(LIBRARY, b"an older mod\x000.0.9\0");
    assert!(packed(&w.does(Wanted::Logs)).keys().any(|n| n.starts_with("mod/")));
}
