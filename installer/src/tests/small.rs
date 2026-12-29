//! The logs, and what the page and the program have agreed on.

use super::*;
use crate::apk::archive::Archive;
use crate::look::Mod;
use crate::paths::{LOGS, SETTINGS};
use crate::pretend::Moment;
use crate::report::{Loss, Planned};
use crate::shapes::{InTheField, Shapes};
use crate::tailscale::Offer;
use serde_json::json;

const LOG: &str = "\
12-24 21:00:00.000 I/ActivityManager(  100): Start proc 4711:com.rustltd.h3vr2/u0a200 for activity
12-24 21:00:01.000 D/Unity   ( 4711): UserID=1234567890 Nonce=abcdefgh on PRETEND0HEADSET
12-24 21:00:02.000 I/h3vr2-coop( 4711): started
12-24 21:00:02.500 D/MakeEvoRequest( 4711): User [12345678901234567] does not have access to Evo call forwarding (GK: 'x'), falling back
12-24 21:00:03.000 I/Other   ( 9999): UserID=5555555
";

fn with_logs() -> World {
    let w = World::modded();
    let mut inside = w.headset.inside();
    // Five starts, some of them with three files, as the mod keeps them.
    for n in 1..=5 {
        for part in ["", "a", "b"].iter().take(if n == 2 { 1 } else { 3 }) {
            inside.puts(&format!("{LOGS}/000{n}_2026-12-2{n}_21-00{part}.log"), format!("start {n} part [{part}], hello UserID: 1234567890\ntold: Ada has joined.\ntold: You are in the game of Can Ü.\n").as_bytes());
        }
    }
    inside.puts(SETTINGS, "name=Işıl Ç\nlast_host=100.64.1.2\nown_body=off\nrecent=192.168.1.20 Can Ü\n".as_bytes());
    inside.log = LOG.into();
    drop(inside);
    w
}

/// The one file that has been made, and everything in it as one text.
fn packed(w: &World, told: &Told) -> (Vec<String>, String) {
    let zips: Vec<PathBuf> = fs::read_dir(w.pc.places.logs()).unwrap().flatten().map(|e| e.path()).collect();
    assert_eq!(told.result.as_ref(), zips.first());
    let bytes = fs::read(&zips[0]).unwrap();
    let a = Archive::new(&bytes).unwrap();
    let names = a.entries.iter().map(|e| e.name.clone()).collect::<Vec<_>>();
    let text = names.iter().map(|n| String::from_utf8(a.unpacked(n).unwrap()).unwrap()).collect::<Vec<_>>().join("\n");
    (names, text)
}

#[test]
fn logs_without_his_account() {
    let w = with_logs();
    let told = w.does(Wanted::Logs);
    told.is_done();
    let (names, text) = packed(&w, &told);
    assert_eq!(names.iter().filter(|n| n.starts_with("mod/")).count(), 13, "{names:?}");
    for private in ["1234567890", "12345678901234567", "abcdefgh", "5555555", "PRETEND0", "Işıl", "100.64", "Ada", "Can Ü", "192.168"] {
        assert!(!text.contains(private), "{private}");
    }
    for needed in ["started", "start 5 part [b]", "told: *** has joined.", "told: You are in the game of ***.", "name: there", "own_body=off", "Modded, build 200522"] {
        assert!(text.contains(needed), "{needed}\n{text}");
    }
    // With the sum of his settings somebody could try names and addresses until it fits.
    assert!(!text.contains(&crate::files::sha256_of(w.headset.inside().storage.file(SETTINGS).unwrap().bytes.as_slice())));
    assert_eq!(told.next(), "Send this one file to whoever asked for it.\nNo names and no addresses are in it, and nothing about your account.");
    w.is_clean();

    // The headset's own log has nothing of the game any more: the mod's files are packed all the same.
    let w = with_logs();
    w.headset.inside().log = "12-24 21:00:03.000 I/Other   ( 9999): UserID=5555555\n".into();
    w.headset.inside().storage.remove(SETTINGS);
    let told = w.does(Wanted::Logs);
    let text = packed(&w, told.is_done()).1;
    assert!(!text.contains("5555555") && text.contains("--- coop.cfg ---\n(nothing)"));

    // With neither of the two, and without a log of this program, there is nothing to send.
    w.headset.inside().storage.remove(LOGS);
    let w = World::modded();
    assert!(w.does(Wanted::Logs).sentence().contains("There are no logs yet."));
    assert!(!w.pc.places.logs().exists());
}

/// REAL_LOGS: a folder with logs of a headset (adb logcat -v time). The numbers of accounts are looked for here in a way of their own, and nothing of them is
/// printed, only how many there are.
#[test]
#[ignore = "only with REAL_LOGS, a folder with logs of a headset"]
fn real_logs() {
    let folder = PathBuf::from(std::env::var_os("REAL_LOGS").expect("REAL_LOGS: a folder with logs"));
    let (mut logs, mut with_one, mut lines) = (0, 0, 0);
    for file in fs::read_dir(folder).unwrap().flatten().filter(|f| f.file_name().to_string_lossy().contains("logcat")) {
        let raw = String::from_utf8_lossy(&fs::read(file.path()).unwrap()).into_owned();
        let behind = |word: &'static str| raw.split(word).skip(1).map(|rest| rest.trim_start_matches(['=', ':', ' ', '[', '"']).chars().take_while(char::is_ascii_digit).collect::<String>());
        let accounts: std::collections::BTreeSet<String> = ["UserID", "User [", "userId"].into_iter().flat_map(behind).filter(|n| n.len() >= 8).collect();
        let w = World::modded();
        w.headset.inside().log = raw.clone();
        let told = w.does(Wanted::Logs);
        if !told.done() {
            continue; // nothing of the game stands in it
        }
        let text = packed(&w, &told).1;
        logs += 1;
        with_one += u32::from(!accounts.is_empty());
        assert!(!accounts.iter().any(|a| text.contains(&a[..])), "an account is still in {:?}", file.file_name());
        lines += text.lines().count();
    }
    println!("{logs} logs, {with_one} of them with the number of an account; {lines} lines of them are packed");
    assert!(logs > 0);
}

/// Somebody can be called like a word that stands in the logs of everybody. The words are those of the mod that is in this program. Then he reads that such a name can still be there; whoever has any
/// other name is nowhere, in small letters neither.
#[test]
fn a_name_that_is_a_word_of_the_logs() {
    for (name, stays) in [("scene", true), ("Unity", true), ("benedikt", false), ("hanna", false)] {
        let w = with_logs();
        w.headset.inside().puts(&format!("{LOGS}/0006_2026-12-26_21-00.log"), format!(" 1.0 I told: Your game is open. {name} can come back into your run.\n 2.0 I scene: he goes to the hub\n 3.0 E items: no key {name} there\n").as_bytes());
        w.headset.inside().log += &format!("12-24 21:00:04.000 D/Unity   ( 4711): the scene of {name}\n");
        let told = w.does(Wanted::Logs);
        let text = packed(&w, told.is_done()).1;
        assert!(text.contains("told: Your game is open. *** can come back into your run.") && text.contains("I scene: he goes to the hub") && text.contains("D/Unity   ( 4711): the scene of"), "{text}");
        assert_eq!(text.contains(name) && text.contains(&format!("no key {name} there")), stays, "{name}\n{text}");
        assert_eq!(text.contains("words of the log as well, and are only taken out of the sentences that say them: 1"), stays, "{text}");
        assert_eq!(told.next().contains("But a player's name can still be in it: it is very short, or a word that every log has."), stays, "{}", told.next());
        assert_eq!(told.next().contains("No names and no addresses are in it"), !stays);
    }
}

/// The same for the mod's own files in that folder: of whoever has joined, by the words of the older mods, no line has the name, and hardly a line is another one than before.
#[test]
#[ignore = "only with REAL_LOGS, a folder with logs of a headset"]
fn real_logs_of_the_mod() {
    let folder = PathBuf::from(std::env::var_os("REAL_LOGS").expect("REAL_LOGS: a folder with logs"));
    let w = World::modded();
    let mut raw = Vec::new();
    for file in fs::read_dir(folder).unwrap().flatten().filter(|f| f.file_name().to_string_lossy().starts_with("000")) {
        let bytes = fs::read(file.path()).unwrap();
        w.headset.inside().puts(&format!("{LOGS}/{}", file.file_name().to_string_lossy()), &bytes);
        raw.extend(String::from_utf8_lossy(&bytes).lines().map(String::from));
    }
    let joined = raw.iter().filter_map(|l| l.split_once(" I told: ")?.1.split_once(" has joined.").map(|(name, _)| name.to_string()));
    let names: std::collections::BTreeSet<String> = joined.filter(|n| !n.starts_with("player ")).collect();
    let told = w.does(Wanted::Logs);
    let text = packed(&w, told.is_done()).1;
    assert!(!names.iter().any(|n| text.contains(&n[..])), "somebody's name is still there");
    let left: std::collections::HashSet<&str> = text.lines().collect();
    let other: Vec<&String> = raw.iter().filter(|l| !left.contains(&l[..])).collect();
    let without_a_sentence = other.iter().filter(|l| !l.contains(" told: ") && !l.contains("session: asking ")).count();
    println!("{} lines of the mod, {} names; {} lines are others than before, {without_a_sentence} of them no sentence that he has read", raw.len(), names.len(), other.len());
    assert!(raw.len() > 1000 && without_a_sentence == 0);
}

#[test]
fn the_cable_comes_out_of_the_logs() {
    let w = with_logs();
    w.does(Wanted::Logs).is_done();
    let calls = w.headset.inside().calls.len();
    for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After, Moment::Silent].map(|m| (n, m))) {
        let w = with_logs();
        w.headset.inside().pull_at = Some((n, moment));
        let told = w.does(Wanted::Logs);
        if told.done() {
            // Everything had been read by then, or it says what had not. (More about that: src/tests/the_logs.rs.)
            assert!(packed(&w, &told).0.len() == 15 || told.next().contains("in it: "), "{}", told.next());
        } else {
            assert!(!told.sentence().is_empty() && !w.pc.places.logs().exists(), "half a file in his documents");
        }
    }
}

/// What the page sends, and what it gets, letter for letter.
#[test]
fn as_agreed_with_the_page() {
    for (what, wanted) in [("install", Wanted::Install), ("files", Wanted::Files), ("restore", Wanted::Restore), ("save-back", Wanted::SaveBack), ("save-from-pc", Wanted::SaveFromPc), ("copy-save", Wanted::CopySave), ("logs", Wanted::Logs), ("off", Wanted::Off), ("on", Wanted::On)] {
        let job: Job = serde_json::from_value(json!({ "what": what })).unwrap();
        assert_eq!(job.what, wanted);
    }
    let job: Job = serde_json::from_value(json!({ "what": "files", "name": "Ada", "typed": true, "tailscale": true, "folder": "C:\\game", "target": "D:\\files" })).unwrap();
    assert_eq!((&job.name[..], job.typed, job.tailscale, job.folder.as_deref(), &job.target[..]), ("Ada", true, true, Some("C:\\game"), "D:\\files"));
    assert_eq!(Job { target: "files".into(), ..job }.trouble(), Some("Choose a folder for the files."));
    // Whose shapes his name has. The page has the words from the program, and gives them back.
    let job: Job = serde_json::from_value(json!({ "what": "install", "name": "王小明", "chosen": "hongkong" })).unwrap();
    assert_eq!((job.chosen, job.typed), (Some(Shapes::HongKong), false));
    assert_eq!(serde_json::from_value::<Job>(json!({ "what": "install", "chosen": null })).unwrap().chosen, None);
    let w = World::new();
    let judged = |chosen| serde_json::to_value(crate::mod_files::judged(&w.pc, &InTheField { name: "王小明", typed: true, chosen })).unwrap();
    assert_eq!(judged(None), json!({ "is": "fits", "shapes": "china", "lang": "zh-CN", "chosen": null, "chosen_before": null, "sides": ["japan", "china"], "next": "japan" }));
    assert_eq!(judged(Some(Shapes::Japan)), json!({ "is": "fits", "shapes": "japan", "lang": "ja", "chosen": "japan", "chosen_before": null, "sides": ["japan", "china"], "next": "china" }));
    let ada = crate::mod_files::judged(&w.pc, &InTheField { name: "Ada", typed: true, chosen: None });
    assert_eq!(serde_json::to_value(ada).unwrap(), json!({ "is": "fits", "shapes": null, "lang": null, "chosen": null, "chosen_before": null, "sides": [], "next": null }));

    let as_json = |e: Event| serde_json::to_value(e).unwrap();
    assert_eq!(as_json(Event::Plan { steps: vec![Planned { id: "save", text: "Copy".into() }] }), json!({ "kind": "plan", "steps": [{ "id": "save", "text": "Copy" }] }));
    assert_eq!(as_json(Event::Step { id: "save", text: "x".into() }), json!({ "kind": "step", "id": "save", "text": "x" }));
    assert_eq!(as_json(Event::End { id: "save", text: "x".into() }), json!({ "kind": "end", "id": "save", "text": "x" }));
    assert_eq!(as_json(Event::Part { part: 0.5, text: "1 of 2 GB".into(), percent: None }), json!({ "kind": "part", "part": 0.5, "text": "1 of 2 GB" }));
    assert_eq!(as_json(Event::Part { part: 0.5, text: "1 of 2 GB".into(), percent: Some(48) }), json!({ "kind": "part", "part": 0.5, "text": "1 of 2 GB", "percent": 48 }));
    assert_eq!(as_json(Event::All { part: 0.5 }), json!({ "kind": "all", "part": 0.5 }));
    assert_eq!(as_json(Event::Line { mark: Mark::Careful, text: "x".into() }), json!({ "kind": "line", "mark": "careful", "text": "x" }));
    assert_eq!(as_json(Event::Line { mark: Mark::Run, text: "adb devices".into() }), json!({ "kind": "line", "mark": "run", "text": "adb devices" }));
    assert_eq!(
        as_json(Event::Ask { title: "t".into(), text: "x".into(), losses: Vec::new(), yes: "Continue".into(), no: "Cancel".into(), tick: None, saves: Vec::new(), both: false }),
        json!({ "kind": "ask", "title": "t", "text": "x", "yes": "Continue", "no": "Cancel", "tick": null, "both": false })
    );
    assert_eq!(serde_json::to_value(Loss { line: 1, whole: true }).unwrap(), json!({ "line": 1, "whole": true }));
    assert_eq!(as_json(Event::Wait { title: "t".into(), text: "x".into(), other: Some("Close".into()) }), json!({ "kind": "wait", "title": "t", "text": "x", "other": "Close" }));
    assert_eq!(as_json(Event::On), json!({ "kind": "on" }));
    assert_eq!(as_json(Event::Done { title: "t".into(), next: vec!["a".into()], open: Some("saves") }), json!({ "kind": "done", "title": "t", "next": ["a"], "open": "saves" }));
    assert_eq!(as_json(Event::Failed { text: "x".into(), again: true }), json!({ "kind": "failed", "text": "x", "again": true }));
    assert_eq!(as_json(Event::Stopped { text: "x".into(), again: true }), json!({ "kind": "stopped", "text": "x", "again": true }));

    let seen = Seen { headset: "there", game: "modded", model: "Quest 3".into(), build: Some(200522), known: true, the_mod: Some(Mod { version: "0.1.3".into(), current: false, newer: false, off: true }), tailscale: Some(Offer { title: "Install Tailscale too".into(), text: "x".into(), version: Some("1.106.7".into()) }), ..Seen::default() };
    assert_eq!(
        serde_json::to_value(seen).unwrap(),
        json!({ "headset": "there", "says": "", "model": "Quest 3", "game": "modded", "build": 200522, "known": true, "mod": { "version": "0.1.3", "current": false, "newer": false, "off": true }, "name": "", "shapes": null, "tailscale": { "title": "Install Tailscale too", "text": "x", "version": "1.106.7" }, "save_waits": false, "save_to_come": false, "older": null, "closed": false, "no_data": false, "fetched": null })
    );
    let (older, fetched) = (Some(crate::look::Older { text: "x".into(), loses: "z", save: "y" }), Some(crate::look::Fetched { text: "1.4 of 2.5 GB are on this PC already.".into(), all: false }));
    let seen = serde_json::to_value(Seen { older, fetched, ..Seen::default() }).unwrap();
    assert_eq!((&seen["older"], &seen["fetched"]), (&json!({ "text": "x", "loses": "z", "save": "y" }), &json!({ "text": "1.4 of 2.5 GB are on this PC already.", "all": false })));
    let job: Job = serde_json::from_value(json!({ "what": "install", "meta": true })).unwrap();
    assert!(job.meta && !job.goes_on && !serde_json::from_value::<Job>(json!({ "what": "install" })).unwrap().meta);
    assert!(serde_json::from_value::<Job>(json!({ "what": "files", "meta": true, "goes_on": true })).unwrap().goes_on);
}

/// Whatever is told: plain English, without a word that only this program knows.
#[test]
fn every_step_has_its_words() {
    let w = World::new();
    let told = w.job(Job { tailscale: true, ..wanted(Wanted::Install) }, |e| matches!(e, Event::Ask { .. }));
    let planned: Vec<&str> = told.events.iter().find_map(|e| if let Event::Plan { steps } = e { Some(steps.iter().map(|s| s.id).collect()) } else { None }).unwrap();
    let begun: Vec<&str> = told.events.iter().filter_map(|e| if let Event::Step { id, .. } = e { Some(*id) } else { None }).collect();
    let ended: Vec<&str> = told.events.iter().filter_map(|e| if let Event::End { id, .. } = e { Some(*id) } else { None }).collect();
    assert_eq!((&planned, &planned), (&begun, &ended), "every step that is planned is done, in this order");
    let all: Vec<f64> = told.events.iter().filter_map(|e| if let Event::All { part } = e { Some(*part) } else { None }).collect();
    assert!(all.is_sorted() && all.first() == Some(&0.0) && all.last() == Some(&1.0), "{all:?}");
}
