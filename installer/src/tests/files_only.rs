//! "Create files only", out of the headset and out of a folder.

use super::*;
use crate::files::below;
use crate::game::{BUILD, DATA_FILE, PACKAGE};
use crate::parts;
use crate::paths::{DATA, SETTINGS};
use crate::pretend::{Fault, Moment};
use crate::settings::name_in;
use crate::shapes::Shapes::{HongKong, Japan};

const APK: &str = "com.rustltd.h3vr2-coop.apk";

fn files(w: &World, folder: Option<&Path>) -> Job {
    Job { folder: folder.map(|f| f.display().to_string()), target: target(w).display().to_string(), ..wanted(Wanted::Files) }
}

fn target(w: &World) -> PathBuf {
    w.folder.0.join("Çıktı & 100% [1]").join("H3VR2 Co-op")
}

fn no(_: &Event) -> bool {
    panic!("nothing is asked, and nobody waits")
}

/// Everything in the folder is what it has to be, and nothing else is there.
fn is_whole(w: &World, apk: &[u8], settings: &str) {
    let folder = target(w);
    let read = |name: &str| fs::read(folder.join(name)).unwrap_or_else(|e| panic!("{name}: {e}"));
    assert_eq!(read(APK), apk);
    let inside = w.headset.inside();
    let data = inside.storage.contents(DATA);
    for (name, sha) in &data {
        assert_eq!(&crate::files::sha256_of(&read(&format!("{PACKAGE}/{name}"))), sha, "{name}");
    }
    let of_the_mod = format!("ModData/{PACKAGE}");
    assert_eq!(read(&format!("{of_the_mod}/Modloader/libsl2.so")), parts::LOADER.bytes());
    assert_eq!(read(&format!("{of_the_mod}/Modloader/mods/libh3vr2-coop.so")), parts::MOD.bytes());
    assert_eq!(String::from_utf8(read(&format!("{of_the_mod}/coop.cfg"))).unwrap(), format!("{}\n{settings}", parts::SETTINGS.text().trim_end()));
    assert_eq!(read("LICENSES.txt"), parts::LICENCES.bytes());
    let readme = String::from_utf8(read("README.txt")).unwrap();
    assert!(readme.contains(&format!("H3VR2 co-op {}", parts::MOD_VERSION)) && !readme.contains('{') && readme.contains(r"& 'C:\Pretend\adb.exe' install"), "{readme}");
    assert_eq!(below(&folder).unwrap().len(), 1 + data.len() + 3 + 2, "{:#?}", below(&folder));
}

fn modded() -> Vec<u8> {
    crate::game::modded(&apk::store(BUILD), &apk::key()).unwrap().apk
}

/// The store's own files, as somebody has them on his PC.
fn game_in(w: &World, folder: &Path) {
    fs::create_dir_all(folder.join("obb").join("update files")).unwrap();
    fs::write(folder.join("game.apk"), apk::store(BUILD)).unwrap();
    let inside = w.headset.inside();
    for name in inside.storage.contents(DATA).keys() {
        fs::write(folder.join("obb").join(name), &inside.storage.file(&format!("{DATA}/{name}")).unwrap().bytes[..]).unwrap();
    }
}

#[test]
fn out_of_the_headset() {
    let mut w = World::new();
    w.headset.inside().puts(SETTINGS, "name=Işıl Ç\nown_body=off\n".as_bytes());
    let before = w.headset.inside().storage.contents("");
    let told = w.job(files(&w, None), no);
    told.is_done();
    is_whole(&w, &modded(), "name=Işıl Ç\nown_body=off\n");
    assert_eq!(told.result, Some(target(&w)));
    assert_eq!(w.headset.inside().storage.contents(""), before, "nothing on the headset has changed");
    assert!(!w.headset.inside().calls.iter().any(|c| ["push", " rm ", " cp ", " mv ", "mkdir", "pm install", "force-stop"].iter().any(|x| c.contains(x))));
    let readme = fs::read_to_string(target(&w).join("README.txt")).unwrap();
    assert!(!readme.contains("IF THE MOD IS ON YOUR HEADSET ALREADY") && !told.next().contains("aren't in these files"));

    // Once more, with another name: the data are there already.
    w.headset.inside().calls.clear();
    w.job(Job { name: "Ada #1".into(), typed: true, ..files(&w, None) }, no).is_done();
    assert!(!w.headset.inside().calls.iter().any(|c| c.starts_with("pull") && c.contains(DATA_FILE)));
    is_whole(&w, &modded(), "own_body=off\nname=Ada\u{a0}#1\n");

    // And with one whose signs this PC knows.
    w.pc.languages = Box::new(|| vec!["zh-TW".into()]);
    w.job(Job { name: "王小明".into(), typed: true, ..files(&w, None) }, no).is_done();
    is_whole(&w, &modded(), "own_body=off\nname=王小明\nname_shapes=taiwan\n");

    // Out of a folder his settings don't come along. But the field shows this name as the headset on the cable has it, and so it is in the files.
    let folder = w.folder.0.join("the game");
    game_in(&w, &folder);
    w.headset.inside().puts(SETTINGS, "name=王小明\nname_shapes=hongkong\n".as_bytes());
    w.looks();
    let job = Job { name: "王小明".into(), typed: true, ..files(&w, Some(&folder)) };
    assert_eq!(crate::mod_files::judged(&w.pc, &job.in_the_field()).shapes, Some(HongKong));
    w.job(job.clone(), no).is_done();
    is_whole(&w, &modded(), "name=王小明\nname_shapes=hongkong\n");
    w.job(Job { chosen: Some(Japan), ..job.clone() }, no).is_done();
    is_whole(&w, &modded(), "name=王小明\nname_shapes=japan\n");
    w.job(Job { name: "王小".into(), ..job.clone() }, no).is_done();
    is_whole(&w, &modded(), "name=王小\nname_shapes=taiwan\n");
    // Also when nobody has typed it, and this PC knows another name: the one that is shown is written, and not that of this PC.
    let untouched = Job { typed: false, ..job };
    w.job(untouched.clone(), no).is_done();
    is_whole(&w, &modded(), "name=王小明\nname_shapes=hongkong\n");
    w.headset.inside().puts(SETTINGS, "name=王小明\n".as_bytes());
    w.looks();
    w.job(untouched, no).is_done();
    is_whole(&w, &modded(), "name=王小明\n");
    w.headset.inside().puts(SETTINGS, "name=Işıl Ç\nown_body=off\n".as_bytes());

    // The data on the PC are damaged: they come anew. What does not belong there is named, and stays.
    let data = target(&w).join(PACKAGE);
    fs::write(data.join(DATA_FILE), "damaged").unwrap();
    fs::write(data.join("old.hdog"), "of an earlier build").unwrap();
    let told = w.job(files(&w, None), no);
    assert!(told.is_done().all().contains("old.hdog"));
    fs::remove_file(data.join("old.hdog")).unwrap();
    is_whole(&w, &modded(), "name=Işıl Ç\nown_body=off\n");
}

/// Over a modded game goes only a copy with the same signature: its own.
#[test]
fn out_of_a_headset_that_is_modded() {
    let w = World::modded();
    let its_own = {
        let inside = w.headset.inside();
        inside.storage.file(&inside.apk_of(PACKAGE).unwrap()).unwrap().bytes.to_vec()
    };
    let told = w.job(files(&w, None), no);
    assert!(told.is_done().all().contains("modded already, so its own copy was taken"));
    is_whole(&w, &its_own, "");
}

#[test]
fn while_the_game_is_open() {
    let w = World::new();
    w.headset.inside().puts(SETTINGS, b"name=Ada\n");
    w.headset.opens_the_game();
    assert!(w.job(files(&w, None), no).is_done().all().contains("The game is open on the headset"));
    // Where there are no settings nothing of them can be missing.
    w.headset.inside().storage.remove(SETTINGS);
    assert!(!w.job(files(&w, None), no).is_done().all().contains("The game is open"));
}

#[test]
fn another_build_or_no_game_or_no_data() {
    // Here nobody can fetch the right one: with that it is told in older_version_meta.rs.
    let w = World::new();
    assert!(w.looks().known && !w.looks().no_data);
    w.headset.installs_from_the_store(200733);
    assert_eq!(w.job(files(&w, None), no).sentence(), "The game on your headset is version 20270733A. The mod is made for version 20261115D.");
    assert!(!w.looks().known && !target(&w).exists());

    let w = World::new();
    w.headset.inside().storage.remove(DATA);
    assert!(w.looks().known && w.looks().no_data);
    assert!(w.job(files(&w, None), no).sentence().contains("The game's data isn't on the headset"));
    w.headset.inside().takes_the_game_away();
    assert!(w.job(files(&w, None), no).sentence().contains("Buy the game in the Meta store and install it on your headset first."));
    w.headset.inside().lay(apk::foreign());
    assert!(w.job(files(&w, None), no).sentence().contains("isn't the one from the store"));
}

/// A file arrives damaged, or half; or the cable comes out, at every call. Nothing unfinished is left, and what is there looks like nothing that is ready.
#[test]
fn what_does_not_arrive() {
    for (call, fault) in [("^pull .*base.apk", Fault::Corrupt), ("^pull .*base.apk", Fault::Half), ("^pull .*hdog", Fault::Corrupt), ("^pull .*hdog", Fault::Half), ("^pull .*coop.cfg", Fault::Corrupt)] {
        let w = World::new();
        w.headset.inside().puts(SETTINGS, b"name=Ada\n");
        w.headset.goes_wrong(call, fault.clone());
        let told = w.job(files(&w, None), no);
        assert!(!told.sentence().is_empty(), "{call} {fault:?}");
        nothing_unfinished(&w);
        w.job(files(&w, None), no).is_done();
        is_whole(&w, &modded(), "name=Ada\n");
    }
    let w = World::new();
    w.job(files(&w, None), no).is_done();
    let calls = w.headset.inside().calls.len();
    for (n, moment) in (1..=calls).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After, Moment::Silent].map(|m| (n, m))) {
        let w = World::new();
        let before = w.headset.inside().storage.contents("");
        w.headset.inside().pull_at = Some((n, moment));
        if !w.job(files(&w, None), no).done() {
            nothing_unfinished(&w);
        }
        assert_eq!(w.headset.inside().storage.contents(""), before);
    }
}

fn nothing_unfinished(w: &World) {
    let there = below(&target(w)).unwrap_or_default();
    assert!(!there.iter().any(|f| f.to_string_lossy().ends_with(".part") || f.ends_with("README.txt")), "{there:?}");
}

#[test]
fn out_of_a_folder() {
    let w = World::new();
    let folder = w.folder.0.join("Games & [H3VR2] 100%");
    game_in(&w, &folder);
    // Other things lie around, and a modded copy.
    fs::write(folder.join("obb").join("notes.txt"), "nothing of the game").unwrap();
    fs::write(folder.join("other.apk"), apk::other_app()).unwrap();
    fs::write(folder.join("no.apk"), "no APK at all").unwrap();
    fs::write(folder.join("modded.apk"), modded()).unwrap();
    fs::write(folder.join("the same.apk"), apk::store(BUILD)).unwrap();
    let before = below(&folder).unwrap();
    let told = w.job(Job { name: "Ada".into(), typed: true, ..files(&w, Some(&folder)) }, no);
    told.is_done();
    is_whole_from_folder(&w, "name=Ada\n");
    assert!(w.headset.inside().calls.is_empty(), "no headset has been asked for anything");
    assert_eq!(below(&folder).unwrap(), before);
    // The big file is there once, under two names.
    assert!(crate::files::same_file(&folder.join("obb").join(DATA_FILE), &target(&w).join(PACKAGE).join(DATA_FILE)).unwrap());
    // Whoever has the mod already hears that his settings are not in it, and what he copies instead.
    assert!(told.next().contains("Your settings on the headset aren't in these files"));
    let readme = fs::read_to_string(target(&w).join("README.txt")).unwrap();
    assert!(readme.contains("IF THE MOD IS ON YOUR HEADSET ALREADY") && readme.contains("push ModData/com.rustltd.h3vr2/Modloader /sdcard/ModData/com.rustltd.h3vr2/"));
}

fn is_whole_from_folder(w: &World, settings: &str) {
    is_whole(w, &modded(), settings);
}

/// The result inside the folder of the game, three times: its own result does not confuse it. And a copy of the headset's own folder is taken whole.
#[test]
fn the_result_lies_in_the_folder_of_the_game() {
    let w = World::new();
    let folder = target(&w).parent().unwrap().to_path_buf();
    game_in(&w, &folder);
    for _ in 0..3 {
        w.job(files(&w, Some(&folder)), no).is_done();
        is_whole_from_folder(&w, "");
    }

    let w = World::new();
    let folder = w.folder.0.join("copy");
    game_in(&w, &folder);
    fs::rename(folder.join("obb"), folder.join(PACKAGE)).unwrap();
    fs::write(folder.join(PACKAGE).join("new.bin"), "something of the game that nobody knows yet").unwrap();
    w.job(files(&w, Some(&folder)), no).is_done();
    assert!(target(&w).join(PACKAGE).join("new.bin").is_file());
}

/// If he changes nothing: a folder beside the program, which is made when the work begins and not before.
#[test]
fn beside_the_program() {
    let w = World::new();
    let target = w.pc.places.target();
    assert!(target.ends_with(r"Program\H3VR2 Co-op") && !target.exists());
    w.job(Job { target: target.display().to_string(), ..wanted(Wanted::Files) }, no).is_done();
    assert!(target.join("README.txt").is_file());
}

/// The drive is too small, or of a kind that takes no large files. Both is said before anything has begun.
#[test]
fn a_drive_that_does_not_take_them() {
    use crate::files::Disk;
    let game = |w: &World| {
        let folder = w.folder.0.join("game");
        game_in(w, &folder);
        folder
    };
    let kinds: [(fn(&Path) -> Disk, &str); 2] = [
        (|_| Disk { free: Some(10 << 20), largest: u64::MAX }, "The files need 300 MB of free space, and the drive of"),
        (|_| Disk { free: Some(10 << 30), largest: 1000 }, "because it is formatted with FAT32. Choose a folder on another drive."),
    ];
    for (disk, says) in kinds {
        let mut w = World::new();
        w.pc.disk = disk;
        let told = w.job(files(&w, None), no);
        assert!(told.sentence().contains(says), "{}", told.sentence());
        assert!(!target(&w).exists() && !w.headset.inside().calls.iter().any(|c| c.starts_with("pull") && c.contains(DATA_FILE)), "nothing has begun");
        // The same out of a folder, when what lies there cannot have a second name here; if it can, nothing is copied.
        let folder = game(&w);
        let there = Path::new(r"\\?\nowhere\H3VR2 Co-op");
        let told = w.job(Job { folder: Some(folder.display().to_string()), target: there.display().to_string(), ..wanted(Wanted::Files) }, no);
        assert!(told.sentence().contains(says), "{}", told.sentence());
    }
    // What is there already needs no room.
    let mut w = World::new();
    w.job(files(&w, None), no).is_done();
    w.pc.disk = |_| Disk { free: Some(400 << 20), largest: 1000 };
    w.job(files(&w, None), no).is_done();
    is_whole(&w, &modded(), "");
}

/// He takes the folder of the game itself: his files stay as they are, and nothing is copied over itself.
#[test]
fn into_the_folder_of_the_game() {
    let w = World::new();
    game_in(&w, &target(&w));
    fs::rename(target(&w).join("obb"), target(&w).join(PACKAGE)).unwrap();
    for _ in 0..2 {
        w.job(files(&w, Some(&target(&w))), no).is_done();
        assert_eq!(fs::read(target(&w).join("game.apk")).unwrap(), apk::store(BUILD));
        fs::rename(target(&w).join("game.apk"), w.folder.0.join("game.apk")).unwrap();
        is_whole_from_folder(&w, "");
        fs::rename(w.folder.0.join("game.apk"), target(&w).join("game.apk")).unwrap();
    }
}

/// The lines of README.txt go as they stand there, in the PowerShell of Windows, wherever adb lies.
#[test]
fn the_lines_of_the_readme() {
    let w = World::new();
    w.job(files(&w, None), no).is_done();
    // In the place of adb: something that writes down what it is told.
    let adb = w.folder.0.join("Users").join("O'Brien\u{2019}s $x `y & Çağrı").join("adb.cmd");
    fs::create_dir_all(adb.parent().unwrap()).unwrap();
    fs::write(&adb, "@echo off\r\necho %*>>\"%~dp0told.txt\"\r\n").unwrap();
    // Where the program really has its adb Windows knows the folder by another name, and his own stands nowhere.
    let of_windows = dirs::data_local_dir().unwrap().join(adb.file_name().unwrap());
    let script = w.folder.0.join("lines.ps1");
    for (named, local) in [(&adb, w.folder.0.clone()), (&of_windows, adb.parent().unwrap().to_path_buf())] {
        let readme = crate::create::readme(named, false);
        let lines: Vec<&str> = readme.lines().filter(|l| l.starts_with("  & ")).collect();
        fs::write(&script, format!("\u{feff}{}", lines.join("\r\n"))).unwrap();
        let run = std::process::Command::new("powershell").args(["-NoProfile", "-ExecutionPolicy", "Bypass", "-File"]).arg(&script).env("LOCALAPPDATA", local).current_dir(target(&w)).output().unwrap();
        assert!(run.status.success() && run.stderr.is_empty(), "{}", String::from_utf8_lossy(&run.stderr));
        let told = fs::read_to_string(adb.with_file_name("told.txt")).unwrap();
        fs::remove_file(adb.with_file_name("told.txt")).unwrap();
        let told: Vec<&str> = told.lines().map(str::trim).collect();
        assert_eq!(
            told,
            [
            "install com.rustltd.h3vr2-coop.apk",
            "push com.rustltd.h3vr2 /sdcard/Android/obb/",
            "push ModData /sdcard/",
            "shell appops set --uid com.rustltd.h3vr2 MANAGE_EXTERNAL_STORAGE allow",
            "push ModData/com.rustltd.h3vr2/Modloader /sdcard/ModData/com.rustltd.h3vr2/",
            ]
        );
    }
    // And what they name is there.
    for name in ["com.rustltd.h3vr2-coop.apk", PACKAGE, "ModData", "ModData/com.rustltd.h3vr2/Modloader"] {
        assert!(target(&w).join(name).exists(), "{name}");
    }
}

#[test]
fn a_folder_that_does_not_fit() {
    let w = World::new();
    let game = w.folder.0.join("game");
    let says = |folder: &Path| {
        let told = w.job(files(&w, Some(folder)), no);
        assert!(!target(&w).join("README.txt").exists());
        told.sentence().to_string()
    };
    fs::create_dir_all(&game).unwrap();
    assert!(says(&game).contains("The game's APK isn't in this folder"));
    fs::write(game.join("a.apk"), apk::other_app()).unwrap();
    assert_eq!(says(&game), "The APK in this folder isn't H3VR2. It is another app.");
    let whole = apk::store(BUILD);
    for broken in [&whole[..whole.len() / 2], b"no APK at all"] {
        fs::write(game.join("a.apk"), broken).unwrap();
        assert_eq!(says(&game), "The APK in this folder can't be read: it is damaged, or only a part of it is there.");
    }
    fs::write(game.join("a.apk"), apk::store(200733)).unwrap();
    assert_eq!(says(&game), "The game in this folder is version 20270733A. The mod is made for version 20261115D.");
    fs::write(game.join("a.apk"), modded()).unwrap();
    assert!(says(&game).contains("modded already"));
    fs::write(game.join("a.apk"), apk::foreign()).unwrap();
    assert!(says(&game).contains("somebody else has signed it"));
    fs::write(game.join("a.apk"), apk::store(BUILD)).unwrap();
    assert!(says(&game).contains("but not its data"));
    fs::write(game.join(DATA_FILE), "data").unwrap();
    fs::write(game.join("b.apk"), apk::store(200733)).unwrap();
    fs::write(game.join("c.apk"), apk::store(200609)).unwrap();
    assert_eq!(says(&game), "There are different APKs of the game in this folder: a.apk and b.apk. Choose a folder with only one of them.");
    fs::remove_file(game.join("c.apk")).unwrap();
    fs::remove_file(game.join("b.apk")).unwrap();
    fs::create_dir_all(game.join("old")).unwrap();
    fs::write(game.join("old").join(DATA_FILE), "older data").unwrap();
    assert_eq!(says(&game), "There are different files footlong.base.hdog in this folder: footlong.base.hdog and old\\footlong.base.hdog. Choose a folder with only one of them.");
    fs::remove_dir_all(game.join("old")).unwrap();
    // One byte of the store's APK is another one: that is not the makers' any more.
    let mut damaged = apk::store(BUILD);
    let at = damaged.windows(11).position(|x| x == b"classes.dex").unwrap() + 60;
    damaged[at] ^= 4;
    fs::write(game.join("a.apk"), damaged).unwrap();
    assert_eq!(says(&game), "The APK in this folder is damaged, or somebody has changed it, so it can't be used.");
    fs::write(game.join("a.apk"), apk::store(BUILD)).unwrap();
    w.job(files(&w, Some(&game)), no).is_done();
    assert_eq!(name_in(&fs::read(target(&w).join("ModData").join(PACKAGE).join("coop.cfg")).unwrap()), "");
}

#[test]
fn files_that_are_write_protected() {
    let w = World::new();
    w.job(files(&w, None), no).is_done();
    for f in below(&target(&w)).unwrap() {
        let mut rights = fs::metadata(target(&w).join(&f)).unwrap().permissions();
        rights.set_readonly(true);
        fs::set_permissions(target(&w).join(&f), rights).unwrap();
    }
    w.job(Job { name: "Ada".into(), typed: true, ..files(&w, None) }, no).is_done();
    is_whole(&w, &modded(), "name=Ada\n");
}
