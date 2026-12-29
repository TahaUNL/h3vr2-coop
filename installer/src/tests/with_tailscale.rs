//! Tailscale comes along with the mod: the newest one, and only that. Whatever goes wrong with it, the mod is installed, and what he has of Tailscale stays.

use super::*;
use crate::pretend::Fault;
use crate::pretend::server::{NEWEST, Server};
use crate::tailscale::{Get, PACKAGE, Tailscale};
use std::sync::atomic::AtomicU64;

fn with() -> Job {
    Job { tailscale: true, ..wanted(Wanted::Install) }
}

fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

impl World {
    fn has_the_server(&mut self, get: Box<Get>) {
        self.pc.tailscale = Arc::new(Tailscale::new(self.pc.places.passing(), apk::tailscales_certificate(), get));
        self.has_asked.set(false);
    }

    /// The app that is on the headset.
    fn tailscale(&self) -> Option<Vec<u8>> {
        let inside = self.headset.inside();
        Some(inside.storage.file(&inside.apk_of(PACKAGE)?)?.bytes.to_vec())
    }
}

/// So much of the box, and nothing when there is none.
fn title(w: &World) -> String {
    w.looks().tailscale.map(|o| o.title).unwrap_or_default()
}

#[test]
fn he_has_none() {
    let w = World::new();
    let save = w.save();
    let offer = w.looks().tailscale.unwrap();
    assert_eq!((&offer.title[..], &offer.text[..], offer.version.as_deref()), ("Install Tailscale too", "To play from two homes. 1.106.7 from tailscale.com.", Some(NEWEST)));
    let told = w.job(with(), yes);
    assert!(told.is_done().next().contains("Open Tailscale once") && told.next().contains("sign in"));
    assert!(told.all().contains("Tailscale 1.106.7 is installed"));
    w.is_installed();
    assert_eq!(w.tailscale(), Some(apk::tailscale(NEWEST)));
    assert_eq!(w.looks().tailscale, None, "he has the newest one");
    w.plays_with(&save);
    // Whoever asks for it all the same gets nothing twice.
    w.headset.inside().calls.clear();
    let told = w.job(with(), yes);
    assert!(!told.is_done().words().contains("ailscale"));
    assert!(!w.headset.inside().calls.iter().any(|c| c.contains("tailscale.apk")));
    // And only when it is wanted.
    let w = World::new();
    w.does(Wanted::Install).is_done();
    assert_eq!(w.tailscale(), None);
}

/// It is updated over the old one, which is never uninstalled: so he stays signed in.
#[test]
fn he_has_an_older_one() {
    let w = World::modded();
    w.headset.inside().lays_tailscale(apk::tailscale("1.104.7"));
    let offer = w.looks().tailscale.unwrap();
    assert_eq!((&offer.title[..], &offer.text[..]), ("Update Tailscale to 1.106.7", "Your headset has 1.104.7. You stay signed in."));
    let told = w.job(with(), yes);
    assert!(told.is_done().next().contains("an update ends the connection") && !told.next().contains("sign in"));
    assert_eq!(w.tailscale(), Some(apk::tailscale(NEWEST)));
    assert_eq!(title(&w), "");
    assert!(!w.headset.inside().calls.iter().any(|c| c.contains("uninstall") || c.contains("pm clear")));
    w.is_installed();
}

/// Then nobody knows whether his is the newest, or it is: no box. And the same when his is newer than what the server has, or says nothing that can be read.
#[test]
fn there_is_nothing_to_offer() {
    for (his, server) in [
        (apk::tailscale(NEWEST), Server::of(NEWEST).opens()),
        (apk::tailscale("1.108.0"), Server::of(NEWEST).opens()),
        (apk::tailscale("1.104.7"), Box::new(|_: &str, _: &Path, _: u64, _: &AtomicU64, _: &Report| Err("curl: (6) Could not resolve host".into())) as Box<Get>),
    ] {
        let mut w = World::new();
        w.headset.inside().lays_tailscale(his.clone());
        w.has_the_server(server);
        assert_eq!(title(&w), "");
        let told = w.job(with(), yes);
        assert!(!told.is_done().words().contains("ailscale"));
        assert_eq!(w.tailscale(), Some(his));
        w.is_installed();
    }
}

/// Whatever the server hands out, and whether he has none or an older one: the mod is installed, he reads one sentence, and his Tailscale is as it was.
#[test]
fn what_is_not_as_it_should_be() {
    let good = Server::of(NEWEST);
    let named = |file: &str, version: &str| format!(r#"{{"APKs": {{"universal": "{file}"}}, "APKsVersion": "{version}"}}"#);
    let list = |list: String| Server { list, ..Server::of(NEWEST) }.opens();
    let app = |apk: Vec<u8>| Server::with(NEWEST, apk).opens();
    let expected = "didn't answer as expected";
    let theirs = "doesn't carry the signature that Tailscale has always used";
    let online = "When this PC is online, open this program again and choose \"Install again\".";
    let cases: Vec<(&str, Box<Get>, &str)> = vec![
        ("an older one", Server::of("1.98.3").opens(), expected),
        ("a way out of the folder", list(named("../../evil.apk", NEWEST)), expected),
        ("another file of this version", list(named("tailscale-android-tv-1.106.7.apk", NEWEST)), expected),
        ("more in the name", list(named("tailscale-android-universal-1.106.7.apk?x=1", NEWEST)), expected),
        ("a version that is none", list(named("tailscale-android-universal-1.106.7 --output x.apk", "1.106.7 --output x")), expected),
        ("a page", list("<html>We are moving</html>".into()), expected),
        ("nothing in the list", list("{}".into()), expected),
        ("no SHA-256", Server { sum: "<html>".into(), ..good.clone() }.opens(), expected),
        ("another SHA-256", Server { sum: "0".repeat(64), ..good.clone() }.opens(), "arrived damaged"),
        ("a page for the app", Server { apk: b"<html>".to_vec(), ..good.clone() }.opens(), "arrived damaged"),
        ("half of it", Server { apk: good.apk[..good.apk.len() / 2].to_vec(), ..good.clone() }.opens(), "arrived damaged"),
        ("somebody else's", app(apk::tailscale_of_somebody_else(NEWEST)), theirs),
        ("another app of theirs", app(apk::another_app_of_theirs(NEWEST)), theirs),
        ("an older one under the new name", app(apk::tailscale("1.105.1")), theirs),
        ("no app at all, with its SHA-256", app(b"<html>".to_vec()), theirs),
        ("nobody there", Box::new(|_, _, _, _, _| Err("curl: (6) Could not resolve host".into())), online),
        ("it goes away", Box::new(move |name, to, most, size, r| if name.ends_with(".apk") { Err("curl: (18) transfer closed".into()) } else { Server::of(NEWEST).opens()(name, to, most, size, r) }), online),
        ("without an end", Server { list: "x".repeat(2 << 20), ..good.clone() }.opens(), online),
        ("no room on this PC", Box::new(move |name, to, most, size, r| if name.ends_with(".apk") { Err(crate::report::disk_is_full(to).into()) } else { Server::of(NEWEST).opens()(name, to, most, size, r) }), "tailscale.apk. Make some room. Then open this program again and choose \"Install again\"."),
    ];
    for (what, server, says) in cases {
        let mut w = World::small();
        let save = w.save();
        w.has_the_server(server);
        let _ = w.looks();
        let told = w.job(with(), yes);
        assert!(told.is_done().next().contains(says), "{what}: {}", told.next());
        // At the end there is no such button any more.
        assert!(!told.next().contains("Press Install") && told.next().contains("online") == (says == online), "{what}: {}", told.next());
        assert!(told.events.iter().any(|e| matches!(e, Event::End { id: "tailscale", text } if text == "Tailscale wasn't installed")), "{what}");
        assert_eq!(w.tailscale(), None, "{what}");
        assert!(!w.pc.places.passing().join("tailscale.apk").exists(), "{what}: what cannot be used stays");
        w.is_installed();
        // The next time everything is right.
        w.has_the_server(Server::of(NEWEST).opens());
        w.job(with(), yes).is_done();
        assert_eq!(w.tailscale(), Some(apk::tailscale(NEWEST)), "{what}");
        w.plays_with(&save);
    }
}

/// An antivirus takes the app for itself as soon as it is there. It is neither damaged then nor is the PC offline, and a moment later it is free again.
#[test]
fn somebody_holds_it_for_a_moment() {
    let mut w = World::small();
    let good = Server::of(NEWEST).opens();
    w.has_the_server(Box::new(move |name, to, most, size, r| {
        good(name, to, most, size, r)?;
        let held = std::os::windows::fs::OpenOptionsExt::share_mode(fs::OpenOptions::new().read(true), 0).open(to).unwrap();
        std::thread::spawn(move || {
            std::thread::sleep(std::time::Duration::from_millis(700));
            drop(held);
        });
        Ok(())
    }));
    let _ = w.looks();
    w.job(with(), yes).is_done();
    assert_eq!(w.tailscale(), Some(apk::tailscale(NEWEST)));
}

/// Of an update: the server has named the newest one, and then something is wrong with it.
#[test]
fn an_update_that_does_not_go() {
    let old = apk::tailscale("1.104.7");
    let elsewhere = apk::tailscale_of_somebody_else("1.104.7");
    let cases: Vec<(Vec<u8>, Server, Option<Fault>, &str)> = vec![
        (old.clone(), Server { sum: "0".repeat(64), ..Server::of(NEWEST) }, None, "arrived damaged"),
        (old.clone(), Server::with(NEWEST, apk::tailscale_of_somebody_else(NEWEST)), None, "the signature that Tailscale has always used"),
        (old.clone(), Server::of(NEWEST), Some(Fault::Refuse("Failure [INSTALL_FAILED_INSUFFICIENT_STORAGE]")), "The headset didn't install Tailscale"),
        // Android itself refuses it, because somebody else has signed his.
        (elsewhere, Server::of(NEWEST), None, "comes from another source"),
    ];
    for (his, server, fault, says) in cases {
        let mut w = World::modded();
        w.headset.inside().lays_tailscale(his.clone());
        w.has_the_server(server.opens());
        assert_eq!(title(&w), "Update Tailscale to 1.106.7");
        if let Some(fault) = fault {
            w.headset.goes_wrong("pm install -r", fault);
        }
        let told = w.job(with(), yes);
        assert!(told.is_done().next().contains(says), "{}", told.next());
        assert!(told.all().contains("Tailscale is as it was"));
        assert_eq!(w.tailscale(), Some(his), "{says}");
        w.is_installed();
    }
}

/// He is offline, but Tailscale is missing: the box is there all the same, and he hears afterwards where to get it.
#[test]
fn before_the_server_has_answered() {
    let w = World::new();
    let seen = crate::look::seen(&w.pc, &Report::quiet());
    let offer = seen.tailscale.unwrap();
    assert_eq!((&offer.title[..], offer.version), ("Install Tailscale too", None));
    // The work asks by itself then.
    w.job(with(), yes).is_done();
    assert_eq!(w.tailscale(), Some(apk::tailscale(NEWEST)));
}

/// It takes too long for him, and he stops it: the mod is there all the same, and he hears so.
#[test]
fn he_does_not_want_to_wait() {
    for (his, still) in [(None, "Only Tailscale isn't on the headset yet."), (Some(apk::tailscale("1.104.7")), "Only Tailscale isn't updated yet.")] {
        let mut w = World::new();
        if let Some(his) = &his {
            w.headset.inside().lays_tailscale(his.clone());
        }
        let good = Server::of(NEWEST).opens();
        w.has_the_server(Box::new(move |name, to, most, size, r| {
            while name.ends_with(".apk") {
                r.go_on()?;
                std::thread::sleep(std::time::Duration::from_millis(5));
            }
            good(name, to, most, size, r)
        }));
        let _ = w.looks();
        let told = w.job_until(with(), |e| matches!(e, Event::Step { id: "tailscale", .. }));
        assert_eq!(told.sentence(), format!("Stopped. The mod is installed and you can play. {still}"));
        assert_eq!(w.tailscale(), his);
        w.is_installed();
    }
}

/// "Create files only" installs nothing, whatever the page says.
#[test]
fn never_with_the_files() {
    let mut w = World::new();
    w.has_the_server(Box::new(|_, _, _, _, _| panic!("nobody has a question for this server")));
    let target = w.pc.places.target().display().to_string();
    let told = w.job(Job { target, tailscale: true, ..wanted(Wanted::Files) }, |_| panic!("nothing is asked"));
    assert!(!told.is_done().words().contains("ailscale"));
    assert_eq!(w.tailscale(), None);
}
