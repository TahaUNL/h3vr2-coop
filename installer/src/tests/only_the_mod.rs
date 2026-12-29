//! The modded game is there already: another version of the mod, his name, and everything that he has set in the game.

use super::*;
use crate::parts;
use crate::paths::{DATA, FILES, LIBRARY, LOADER, MODS, OFF, SETTINGS};
use crate::pretend::{Fault, Moment};
use crate::settings::{called_in, name_in};
use crate::shapes::Shapes::{self, China, HongKong, Japan, Taiwan};

/// What a player has in his coop.cfg after some evenings, as the mod writes it, and a line of a mod that nobody knows yet.
const HIS: &str = "name=Işıl Ç\nlast_host=100.64.1.2\nrecent=100.64.1.2 Can%2C Ü, 192.168.1.20:48000 Bob\nown_body=off\nfriendly_fire=off\nport=48000   # the other one is taken\noff=sound\nof_a_later_mod=ş\n";

fn text(w: &World, path: &str) -> String {
    w.headset.inside().storage.file(path).map(|f| String::from_utf8(f.bytes.to_vec()).unwrap()).unwrap_or_default()
}

fn has_settings(text: &str) -> World {
    let w = World::modded();
    w.headset.inside().puts(SETTINGS, text.as_bytes());
    w
}

fn named(name: &str) -> Job {
    Job { name: name.into(), typed: true, ..wanted(Wanted::Install) }
}

/// Somebody has typed this name on this PC at an earlier time.
fn remembers(w: &World, name: &str) {
    crate::mod_files::remember(&w.pc.places, &named(name).in_the_field());
}

fn yes(e: &Event) -> bool {
    matches!(e, Event::Ask { .. })
}

#[test]
fn another_version_of_the_mod() {
    let w = has_settings(HIS);
    {
        let mut inside = w.headset.inside();
        inside.puts(LIBRARY, b"an older mod\x000.0.9\0");
        inside.puts(&format!("{MODS}/libother.so"), b"somebody else's");
        inside.puts(OFF, b"");
    }
    let seen = w.looks();
    let old = seen.the_mod.unwrap();
    assert_eq!((seen.game, &old.version[..], old.current, old.off, &seen.name[..]), ("modded", "0.0.9", false, true, "Işıl Ç"));

    let (save, before) = (w.save(), w.headset.inside().apk_of(crate::game::PACKAGE));
    let told = w.does(Wanted::Install);
    assert!(told.is_done().asked().is_empty(), "nothing is taken away, so nothing is asked");
    assert!(told.next().contains("choose No or Cancel. A yes deletes the modded game and its save."));
    w.is_installed();
    // Neither the game nor its data nor the save has been touched, and the save has been copied to the PC.
    let calls = w.headset.inside().calls.clone();
    assert!(!calls.iter().any(|c| c.contains("pm install") || c.contains("pm uninstall") || c.contains(" cp ") || c.starts_with("push") && c.contains("coop-restore")), "{calls:#?}");
    assert_eq!((w.save(), w.headset.inside().apk_of(crate::game::PACKAGE)), (save.clone(), before));
    assert!(w.headset.inside().written_into_the_game.is_empty());
    assert!(fs::read_dir(w.pc.places.saves()).unwrap().flatten().filter(|c| c.file_name() != "before").any(|c| is_copy(&c.path(), &save)));
    // His settings go on, byte for byte, and what is in them that is nobody's business is said nowhere.
    assert_eq!(text(&w, SETTINGS), parts::SETTINGS.text().trim_end().to_string() + "\n" + HIS);
    let all = told.all();
    assert!(all.contains("stays: last_host, recent, own_body, friendly_fire, port, off, of_a_later_mod") && all.contains("Işıl Ç"), "{}", told.story());
    assert!(all.contains("Other mods are there too, and are loaded as well: libother.so"));
    // Nor their sum: with that somebody could try addresses until it fits.
    for private in ["100.64", "192.168", "Bob", "the other one", "PRETEND0", &crate::files::sha256_of(text(&w, SETTINGS).as_bytes())[..12]] {
        assert!(!all.contains(private), "{private}");
    }
}

/// There is no room for it, or something can't be written: the mod of before goes on working, and nothing of the new one stays beside it and takes room.
#[test]
fn what_could_not_be_put_there_does_not_stay() {
    for (call, fault) in [
        ("^push .*libh3vr2-coop.so", Fault::Half),
        ("^push .*libh3vr2-coop.so", Fault::Corrupt),
        ("^push .*coop.cfg", Fault::Half),
        ("mv -f .*libh3vr2-coop.so.new", Fault::Refuse("mv: No space left on device")),
        ("mv -f .*libh3vr2-coop.so.new", Fault::One("coop.cfg")),
    ] {
        let w = has_settings(HIS);
        w.headset.inside().puts(LIBRARY, b"an older mod\x000.0.9\0");
        let save = w.save();
        w.headset.goes_wrong(call, fault.clone());
        let told = w.does(Wanted::Install);
        assert!(!told.done(), "{call}, {fault:?}: {}", told.story());
        let left: Vec<String> = w.headset.inside().storage.below(crate::paths::MOD).into_iter().filter(|f| f.ends_with(".new")).collect();
        assert_eq!((left, text(&w, SETTINGS), w.save()), (vec![], HIS.to_string(), save), "{call}, {fault:?}");
        w.does(Wanted::Install).is_done();
        w.is_installed();
    }
}

/// Everything is there already: nothing is written, but he hears that it is so.
#[test]
fn once_more_with_the_same_one() {
    let w = has_settings(HIS);
    w.does(Wanted::Install).is_done();
    w.headset.inside().calls.clear();
    w.does(Wanted::Install).is_done();
    assert!(!w.headset.inside().calls.iter().any(|c| c.starts_with("push")), "{:#?}", w.headset.inside().calls);
    w.is_installed();
}

#[test]
fn his_name() {
    // The one in the game stays, also when he has typed another one some earlier time.
    let w = has_settings(HIS);
    remembers(&w, "Eve");
    w.does(Wanted::Install).is_done();
    assert_eq!(name_in(text(&w, SETTINGS).as_bytes()), "Işıl Ç");
    // What stands in the field without his having typed it does not count: it can be from another headset.
    w.job(Job { name: "Mallory".into(), ..wanted(Wanted::Install) }, yes).is_done();
    assert_eq!(name_in(text(&w, SETTINGS).as_bytes()), "Işıl Ç");
    // What he types takes the place of his name, and of nothing else.
    for (typed, there) in [("Can Öz", "Can Öz"), ("Ada #1", "Ada #1"), ("  O'Brien \u{200b} [1] $x ", "O'Brien [1] $x"), (&"ş".repeat(32), &"ş".repeat(32))] {
        w.job(named(typed), yes).is_done();
        let now = text(&w, SETTINGS);
        assert_eq!(name_in(now.as_bytes()), there);
        assert!(HIS.lines().skip(1).all(|l| now.lines().any(|n| n == l)));
    }
    // What nobody sees and what letters look different with stays in it: in the game, in the window, and for the next time. One that looks like a folder is a name, too.
    for name in ["C:/Users/Ada/x", "\u{645}\u{6cc}\u{200c}\u{62e}\u{648}\u{627}\u{647}\u{645}", "\u{dc1}\u{dca}\u{200d}\u{dbb}\u{dd3}", "\u{1f469}\u{200d}\u{1f680} #1 \u{2764}\u{fe0f}", "\u{1f3f4}\u{e0067}\u{e0062}\u{e0065}\u{e006e}\u{e0067}\u{e007f}"] {
        let told = w.job(named(name), yes);
        let said = |e: &Event| matches!(e, Event::Line { text, .. } if *text == format!("Your name in the game: {name}"));
        assert!(told.is_done().events.iter().any(said), "{}", told.story());
        assert_eq!((&name_in(text(&w, SETTINGS).as_bytes())[..], &w.looks().name[..], &crate::mod_files::typed_before(&w.pc.places)[..]), (name, name, name));
    }
    // He empties the field: then he has none any more, as he reads there. Everything else stays.
    for nothing in ["", " \u{200b} "] {
        w.job(named("Can"), yes).is_done();
        let told = w.job(named(nothing), yes);
        assert!(told.is_done().all().contains("You have no name."), "{}", told.story());
        assert_eq!((&w.looks().name[..], &crate::mod_files::typed_before(&w.pc.places)[..]), ("", ""));
        assert_eq!(text(&w, SETTINGS), parts::SETTINGS.text().trim_end().to_string() + "\n" + &HIS.lines().skip(1).map(|l| format!("{l}\n")).collect::<String>());
    }

    // He has none in the game: then the one that he has typed an earlier time counts, and if there is none he has none.
    let w = has_settings("own_body=off\n");
    w.does(Wanted::Install).is_done();
    assert_eq!(name_in(text(&w, SETTINGS).as_bytes()), "");
    remembers(&w, "Eve");
    w.does(Wanted::Install).is_done();
    assert_eq!(name_in(text(&w, SETTINGS).as_bytes()), "Eve");

    assert_eq!(named(&"x".repeat(33)).trouble(), Some("A name can have up to 32 characters."));
    assert_eq!(named("").trouble(), None);
}

/// The PC has these languages.
fn has_languages(w: &mut World, tags: &str) {
    let all: Vec<String> = tags.split_whitespace().map(String::from).collect();
    w.pc.languages = Box::new(move || all.clone());
}

/// What is said about his name on the headset after this, and everything else is as it was. What the field has shown before is what it is then; and the first page knows it afterwards.
fn becomes(w: &World, job: Job) -> (String, Option<Shapes>) {
    w.looks();
    let shown = crate::mod_files::judged(&w.pc, &job.in_the_field());
    w.job(job.clone(), yes).is_done();
    let (file, seen) = (text(w, SETTINGS), w.looks());
    let is = called_in(file.as_bytes());
    assert_eq!((&seen.name, seen.shapes), (&is.name, is.shapes));
    assert!(HIS.lines().skip(1).all(|l| file.lines().any(|n| n == l)), "{file}");
    if crate::names::clean_name(&job.name) == is.name && is.shapes.is_some() {
        assert_eq!((shown.shapes, shown.lang.is_some()), (is.shapes, true));
    }
    (is.name, is.shapes)
}

/// Whose shapes the Chinese signs in his name have: that comes from the PC on which he types it, and no other one changes it.
#[test]
fn whose_shapes_his_name_has() {
    let (tanaka, wang) = ("田中直樹", "王小明");
    let untouched = |name: &str| Job { typed: false, ..named(name) };
    let is = |name: &str, shapes| (name.to_string(), shapes);
    let mut w = has_settings(HIS);
    // A PC with none of these languages says nothing, and the mod decides as before.
    has_languages(&mut w, "en-US tr");
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, None));
    assert!(!text(&w, SETTINGS).lines().any(|l| l.starts_with("name_shapes")));
    // He adds his language while the program is open: this is a name about which nobody has said anything yet, and he need not type it again.
    has_languages(&mut w, "en-US ja");
    assert_eq!(becomes(&w, untouched(tanaka)), is(tanaka, Some(Japan)));
    assert!(text(&w, SETTINGS).ends_with("\nname=田中直樹\nname_shapes=japan\n"));

    // A friend brings the mod up to date for him, at a PC that says something else; also one on which nobody has typed anything before.
    for (friends, tags) in [(None, "zh-CN"), (Some("Ben"), "zh-TW ja"), (Some(wang), "en-US")] {
        w.at_another_pc();
        has_languages(&mut w, tags);
        if let Some(friends) = friends {
            remembers(&w, friends);
        }
        let before = text(&w, SETTINGS);
        for name in [tanaka, "", friends.unwrap_or_default()] {
            assert_eq!(becomes(&w, untouched(name)), is(tanaka, Some(Japan)), "{tags}");
        }
        assert_eq!(text(&w, SETTINGS), before);
        // Typed once more it is the same name.
        assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(Japan)), "{tags}");
    }

    // Another name: what was said about the old one does not count for it, neither with a PC that knows it nor with one that doesn't.
    has_languages(&mut w, "zh-HK");
    assert_eq!(becomes(&w, named(wang)), is(wang, Some(HongKong)));
    has_languages(&mut w, "tr");
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, None));
    has_languages(&mut w, "ja");
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(Japan)));
    for name in ["Ada", ""] {
        assert_eq!(becomes(&w, named(name)), is(name, None));
        assert!(!text(&w, SETTINGS).contains("\nname_shapes"));
        assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(Japan)));
    }

    // In the game he has given himself another name, and the mod has emptied the line. Then somebody writes the old name into the file by hand.
    let by_hand = |name: &str| format!("{}name={name}\nname_shapes=\n", HIS.lines().skip(1).map(|l| format!("{l}\n")).collect::<String>());
    w.headset.inside().puts(SETTINGS, by_hand("Naoki").as_bytes());
    assert_eq!(becomes(&w, untouched("Naoki")), is("Naoki", None));
    w.headset.inside().puts(SETTINGS, by_hand(tanaka).as_bytes());
    assert_eq!(becomes(&w, untouched(tanaka)), is(tanaka, Some(Japan)));
    // The same at the PC of a friend who has his own name there: that one says nothing about it.
    w.headset.inside().puts(SETTINGS, by_hand(tanaka).as_bytes());
    w.at_another_pc();
    has_languages(&mut w, "zh-CN");
    remembers(&w, "Ben");
    assert_eq!(becomes(&w, untouched(tanaka)), is(tanaka, None));
}

/// What he has chosen by hand goes before everything, and is there again the next time.
#[test]
fn shapes_that_he_has_chosen() {
    let (tanaka, wang) = ("田中直樹", "王小明");
    let chooses = |shapes, job| Job { chosen: Some(shapes), ..job };
    let untouched = |name: &str| Job { typed: false, ..named(name) };
    let is = |name: &str, shapes| (name.to_string(), shapes);
    let mut w = has_settings(&HIS.replace("Işıl Ç", tanaka));
    has_languages(&mut w, "ja");
    // Nothing else has been touched: his name stays as it stands there, and it is no name of this PC.
    assert_eq!(becomes(&w, chooses(China, untouched(tanaka))), is(tanaka, Some(China)));
    assert!(text(&w, SETTINGS).ends_with(&(HIS.replace("Işıl Ç", tanaka) + "name_shapes=china\n")));
    assert_eq!(crate::mod_files::typed_before(&w.pc.places), "");
    let chosen_before = |w: &World, name: &str| crate::mod_files::judged(&w.pc, &untouched(name).in_the_field()).chosen_before;
    assert_eq!(chosen_before(&w, tanaka), Some(China));
    // Read back it holds, with the name untouched and typed again.
    for job in [untouched(tanaka), named(tanaka), untouched(tanaka)] {
        assert_eq!(becomes(&w, job), is(tanaka, Some(China)));
    }
    // He opens the program again and types on: the page gives back what it has been told, and it holds.
    assert_eq!(becomes(&w, Job { chosen: chosen_before(&w, tanaka), ..named("田中直1") }), is("田中直1", Some(China)));
    assert_eq!((chosen_before(&w, "田中直1"), chosen_before(&w, tanaka)), (Some(China), None));
    assert_eq!(becomes(&w, chooses(China, named(tanaka))), is(tanaka, Some(China)));
    // It was not about another name, nor about none.
    assert_eq!(becomes(&w, chooses(China, named("Ada"))), is("Ada", None));
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(Japan)));

    // Chosen for a name of this PC: with a headset that has none it is there again, until he types another one.
    assert_eq!(becomes(&w, chooses(Taiwan, named(tanaka))), is(tanaka, Some(Taiwan)));
    let without = HIS.lines().skip(1).map(|l| format!("{l}\n")).collect::<String>();
    let empties = |w: &World| w.headset.inside().puts(SETTINGS, without.as_bytes());
    empties(&w);
    assert_eq!(becomes(&w, untouched(tanaka)), is(tanaka, Some(Taiwan)));
    empties(&w);
    assert_eq!(becomes(&w, chooses(China, untouched(tanaka))), is(tanaka, Some(China)));
    empties(&w);
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(China)));
    assert_eq!(becomes(&w, named(wang)), is(wang, Some(Japan)));
    empties(&w);
    assert_eq!(becomes(&w, named(tanaka)), is(tanaka, Some(Japan)));
    // An older version of this program changes the name alone.
    assert_eq!(becomes(&w, chooses(China, named(tanaka))), is(tanaka, Some(China)));
    fs::write(w.pc.places.name(), wang).unwrap();
    empties(&w);
    assert_eq!(becomes(&w, untouched(wang)), is(wang, Some(Japan)));
}

/// His settings are there and cannot be read: ours would take their place, so it stops.
#[test]
fn settings_that_cannot_be_read() {
    let cases = [
        ("^pull .*coop.cfg", Fault::Refuse("adb: error: failed to copy: Permission denied")),
        ("^pull .*coop.cfg", Fault::Half),
        ("^pull .*coop.cfg", Fault::Corrupt),
        ("ls -d '/sdcard/ModData/com.rustltd.h3vr2/coop.cfg'", Fault::Refuse("ls: /sdcard/ModData/com.rustltd.h3vr2/coop.cfg: Permission denied")),
        ("^push .*coop.cfg", Fault::Half),
        ("^push .*coop.cfg", Fault::Corrupt),
    ];
    for (call, fault) in cases {
        let w = has_settings(HIS);
        w.headset.goes_wrong(call, fault.clone());
        let told = w.does(Wanted::Install);
        assert!(!told.done() && !told.sentence().is_empty(), "{call} {fault:?}");
        assert_eq!(text(&w, SETTINGS), HIS, "{call} {fault:?}");
        w.does(Wanted::Install).is_done();
        w.is_installed();
        assert!(text(&w, SETTINGS).ends_with(HIS));
    }
}

/// He changes something before he quits the game: that counts.
#[test]
fn the_game_is_open() {
    let w = has_settings(HIS);
    w.headset.opens_the_game();
    w.headset.inside().deeds.extend([Deed::Nothing, Deed::Quit]);
    w.headset.goes_on_at("pidof", |h| h.inside().puts(SETTINGS, "name=New Name\n".as_bytes()));
    assert_eq!(w.does(Wanted::Install).is_done().waited(), 1);
    assert_eq!(name_in(text(&w, SETTINGS).as_bytes()), "New Name");
}

/// The modded game is there, but its data are gone: nobody can bring those but the store.
#[test]
fn without_data_or_without_permission() {
    let w = World::modded();
    w.headset.inside().storage.remove(DATA);
    assert!(w.does(Wanted::Install).sentence().contains("choose \"Restore original game\""));

    let w = World::modded();
    w.headset.inside().storage_is_allowed = false;
    w.headset.inside().storage.remove(LOADER);
    assert!(!w.looks().the_mod.unwrap().current, "without its loader, or without the permission, no mod is whole");
    w.does(Wanted::Install).is_done();
    w.is_installed();
}

/// He has not opened the game since the mod was installed: his save still waits, and it still does afterwards.
#[test]
fn before_the_first_start() {
    let w = World::new();
    let save = w.save();
    w.does(Wanted::Install).is_done();
    let told = w.job(named("Can"), yes);
    assert!(told.is_done().next().contains("Your save is put back"));
    w.is_installed();
    w.plays_with(&save);
}

#[test]
fn switched_off_and_on() {
    let w = World::modded();
    w.does(Wanted::Off).is_done();
    assert!(w.looks().the_mod.unwrap().off);
    assert!(matches!(w.headset.opens_and_quits(), Start::Plays { the_mod: None, .. }));
    w.does(Wanted::On).is_done();
    assert!(!w.looks().the_mod.unwrap().off);
    assert!(matches!(w.headset.opens_and_quits(), Start::Plays { the_mod: Some(_), .. }));
    w.is_clean();
}

/// At every call: the old mod or the new one, and never half of it; and his settings are never gone.
#[test]
fn the_cable_comes_out() {
    let begins = || {
        let w = has_settings(HIS);
        w.headset.inside().puts(LIBRARY, b"an older mod\x000.0.9\0");
        w
    };
    let w = begins();
    w.does(Wanted::Install).is_done();
    let calls = w.headset.inside().calls.len();
    for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After, Moment::Silent].map(|m| (n, m))) {
        let w = begins();
        let save = w.save();
        w.headset.inside().pull_at = Some((n, moment));
        let told = w.does(Wanted::Install);
        let library = w.headset.inside().storage.file(LIBRARY).unwrap().bytes.clone();
        assert!(library[..] == b"an older mod\x000.0.9\0"[..] || library[..] == *parts::MOD.bytes(), "call {n}, {moment:?}");
        assert!(text(&w, SETTINGS).ends_with(HIS), "call {n}, {moment:?}");
        assert_eq!(w.save(), save);
        w.headset.inside().cable_is_out = false;
        w.headset.inside().pull_at = None;
        if !told.done() {
            w.does(Wanted::Install).is_done();
        }
        w.is_installed();
        assert!(!w.headset.inside().storage.below(FILES).is_empty());
    }
}
