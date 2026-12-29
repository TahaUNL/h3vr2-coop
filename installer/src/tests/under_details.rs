//! What stands under Details: every command, before it is run, and what adb has answered. And nothing in it that says whose headset or whose PC this is.

use super::*;
use crate::command::shown;
use crate::headset::Headset;
use crate::paths::{DATA, DATA_COPY, LOGS, MODDED_APK, STORE_APK};
use crate::pretend::{Fault, Moment, Pace};
use std::ffi::OsStr;

impl Told {
    /// Mark and text of each line, and how many calls had been made by then.
    fn lines(&self) -> Vec<(Mark, &str, usize)> {
        self.events.iter().zip(&self.calls).filter_map(|(e, calls)| if let Event::Line { mark, text } = e { Some((*mark, &text[..], *calls)) } else { None }).collect()
    }

    fn commands(&self) -> Vec<(&str, usize)> {
        self.lines().into_iter().filter(|l| l.0 == Mark::Run).map(|(_, text, calls)| (text, calls)).collect()
    }

    /// The line behind the first one that is this.
    fn after(&self, line: &str) -> &str {
        let lines = self.lines();
        let at = lines.iter().position(|l| l.1 == line).unwrap_or_else(|| panic!("nobody has said \"{line}\": {}", self.story()));
        lines[at + 1].1
    }
}

/// One work after the other, each with everything that it can do.
fn works() -> Vec<(&'static str, World, Job)> {
    let kept = |w: &World| fs::read_dir(w.pc.places.saves()).unwrap().flatten().next().unwrap().path().display().to_string();
    let all = [
        ("install", World::new(), Job { tailscale: true, name: "Ada".into(), typed: true, ..wanted(Wanted::Install) }),
        ("only the mod", World::modded(), wanted(Wanted::Install)),
        ("restore", World::modded(), wanted(Wanted::Restore)),
        ("files", World::new(), wanted(Wanted::Files)),
        ("logs", World::modded(), wanted(Wanted::Logs)),
        ("copy", World::new(), wanted(Wanted::CopySave)),
        ("from this PC", World::modded(), wanted(Wanted::SaveFromPc)),
        ("off", World::modded(), wanted(Wanted::Off)),
        ("on", World::modded(), wanted(Wanted::On)),
    ];
    let given = |(name, w, job): (&'static str, World, Job)| {
        let (target, folder) = (w.pc.places.target().display().to_string(), (job.what == Wanted::SaveFromPc).then(|| kept(&w)));
        w.headset.inside().puts(&format!("{LOGS}/0001_2026-12-25_21-00.log"), b"co-op mod\n");
        (name, w, Job { target, folder, ..job })
    };
    all.into_iter().map(given).collect()
}

#[test]
fn every_command_is_said_before_it_is_run() {
    for (name, w, job) in works() {
        let begins = w.headset.inside().calls.len();
        let told = w.job(job, |e| matches!(e, Event::Ask { .. }));
        told.is_done();
        let (calls, commands) = (w.headset.inside().calls.clone(), told.commands());
        for (n, call) in calls.iter().enumerate().skip(begins) {
            let said: Vec<&str> = commands.iter().filter(|c| c.1 == n).map(|c| c.0).filter(|c| *c != "adb devices").collect();
            let expected = match call.strip_prefix("shell ") {
                Some(line) => shown(&["-s", "PRETEND0HEADSET", "shell", line].map(OsStr::new)),
                None => vec![format!("adb {}", call.split(' ').next().unwrap())],
            };
            // While he is waited for the same is asked again and again, and is said once.
            let is_known = || expected.iter().all(|e| commands.iter().any(|c| c.1 < n && c.0 == e));
            assert!(said.len() == expected.len() && said.iter().zip(&expected).all(|(s, e)| s.starts_with(&e[..])) || said.is_empty() && is_known(), "{name}, call {n}, {call}: {said:?}");
        }
        assert!(commands.len() >= 3, "{name}: {commands:?}");
        assert_eq!(commands[0], ("adb devices", begins), "{name}");
    }
}

#[test]
fn nothing_says_whose_it_is() {
    let his_pc = std::env::var("USERNAME").unwrap();
    for (name, w, job) in works() {
        let told = w.job(job, |e| matches!(e, Event::Ask { .. }));
        for (mark, text, _) in told.lines() {
            for never in ["PRETEND0", "end-of-answer", "next-answer", " -s ", "Users", &his_pc] {
                assert!(!text.contains(never), "{name}, {mark:?}: {never} in {text}");
            }
            // Of a file on this PC a command only has the name.
            assert!(mark != Mark::Run || !text.contains("PC 1") && !text.contains(['\\', ':']) || text.contains(r"'\''"), "{name}: {text}");
            assert!(text.len() < 700 && !text.contains('\n'), "{name}: {} letters: {text}", text.len());
            assert!(mark != Mark::Run || text.starts_with("adb "), "{name}: {text}");
        }
    }
}

/// The headset has to refuse the try. Whoever reads that has to know it, or he takes it for the end.
#[test]
fn the_refusal_that_has_to_come() {
    let install = |apk: &str| format!("adb shell pm install --user 0 {apk}");
    for (w, what, there, apk) in [(World::new(), Wanted::Install, "the store's copy", MODDED_APK), (World::modded(), Wanted::Restore, "the modded copy", STORE_APK)] {
        let told = w.does(what);
        told.is_done();
        assert_eq!(told.after(&format!("Asking whether the headset would take this copy. It has to say no while {there} is still there.")), install(apk));
        assert!(told.after(&install(apk)).starts_with("adb: Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: "), "{}", told.after(&install(apk)));
        assert_eq!(told.after("adb shell pm uninstall com.rustltd.h3vr2"), "adb: Success");
        let lines = told.lines();
        let last = lines.iter().rposition(|l| l.1 == install(apk)).unwrap();
        assert_eq!((lines[last + 1].0, lines[last + 1].1), (Mark::Plain, "adb: Success"), "and the second time it is taken");
    }
}

#[test]
fn what_adb_answers() {
    let told = World::new().does(Wanted::Install);
    let texts: Vec<&str> = told.is_done().lines().iter().map(|l| l.1).collect();
    let says = |begin: &str, end: &str| assert!(texts.iter().any(|t| t.starts_with(begin) && t.ends_with(end)), "{begin} ... {end}: {texts:#?}");
    says("adb: 24 files pulled, 0 skipped. ", "s)");
    says("adb: 1 file pushed, 0 skipped. ", "s)");
    says("adb: package:/data/app/", "base.apk");
    says("adb: Uid mode: MANAGE_EXTERNAL_STORAGE: allow", "");
    says("adb shell sha256sum /sdcard/", "more");
}

/// He is waited for, and the headset is asked every second whether he has done it. That is said once, and what comes of it as well.
#[test]
fn what_is_asked_again_and_again() {
    let w = World::modded();
    w.headset.inside().game_runs = true;
    w.headset.inside().deeds.extend([Deed::Nothing, Deed::Nothing, Deed::Nothing, Deed::Quit]);
    let told = w.does(Wanted::Install);
    told.is_done();
    let waits = told.events.iter().position(|e| matches!(e, Event::Wait { .. })).unwrap();
    let on = told.events.iter().position(|e| *e == Event::On).unwrap();
    let asked: Vec<&Event> = told.events[waits..on].iter().filter(|e| matches!(e, Event::Line { .. })).collect();
    assert_eq!(asked, [&Event::Line { mark: Mark::Run, text: "adb shell pidof com.rustltd.h3vr2".into() }]);
    assert!(told.calls[on] - told.calls[waits] >= 4);
    let again = told.events[on..].iter().filter(|e| matches!(e, Event::Line { text, .. } if text == "adb shell cat /sdcard/ModData/com.rustltd.h3vr2/coop.cfg")).count();
    assert!(again > 0, "and after that everything is said again");
}

/// How much of a file is there by now is asked twice a second as long as it is copied.
#[test]
fn how_far_a_copy_is() {
    let w = World::new();
    let (from, size) = { let i = w.headset.inside(); let p = i.storage.below(DATA).into_iter().max_by_key(|p| i.storage.file(p).unwrap().size).unwrap(); let n = i.storage.file(&p).unwrap().size; (p, n) };
    *w.headset.pace.lock().unwrap() = Some(Pace { call: 0.0, bytes_over_the_cable: 1e9, bytes_inside: size as f64 / 1.8 });
    let heard = Arc::new(Mutex::new(Vec::new()));
    let hears = heard.clone();
    let r = Report::new(move |e| if let Event::Line { text, .. } = e { hears.lock().unwrap().push(text) });
    let Ok(h) = Headset::connect(&w.pc.cable, &r) else { panic!() };
    heard.lock().unwrap().clear();
    let begins = w.headset.inside().calls.len();
    let to = format!("{DATA_COPY}/a");
    assert!(h.copy(&from, &to, &mut r.meter(size)).is_ok());
    assert!(w.headset.inside().calls.len() - begins >= 3);
    assert_eq!(*heard.lock().unwrap(), [format!("adb shell mkdir -p {DATA_COPY} && cp {from} {to}"), format!("adb shell stat -c %s {to}")]);
}

/// It has failed. What is put away then stands there; what is asked for that does not, because the reason should stay in sight.
#[test]
fn after_a_failure() {
    let w = World::new();
    w.headset.goes_wrong("^push .*modded.apk", Fault::Refuse("adb: error: failed to copy 'C:\\Users\\Ada\\x': remote write failed: Read-only file system"));
    let told = w.does(Wanted::Install);
    assert!(told.sentence().contains("couldn't write a file"), "{}", told.sentence());
    let lines = told.lines();
    let [.., reason, away] = &lines[..] else { panic!() };
    assert_eq!(reason.1, "adb: adb: error: failed to copy 'x': remote write failed: Read-only file system");
    assert!(away.0 == Mark::Run && away.1.starts_with("adb shell rm -rf /data/local/tmp/h3vr2-coop"), "{away:?}");
    w.is_clean();
    // The cable is out: there is nothing that could be put away.
    let w = World::new();
    w.headset.inside().pull_at = Some((40, Moment::Before));
    let told = w.does(Wanted::Install);
    assert!(!told.done() && told.calls.iter().max() == Some(&40), "{}", told.story());
    assert_eq!(told.commands().last().unwrap().1, 39);
}
