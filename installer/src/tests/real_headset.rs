//! What no made-up headset can say: whether the program understands a real one. It only reads there.
//!
//!     cargo test real_headset -- --ignored --nocapture        with the cable in and USB debugging allowed

use super::Folder;
use crate::adb::GoogleAdb;
use crate::headset::{Cable, Headset};
use crate::look::look;
use crate::paths::{DATA, FILES};
use crate::pretend::{self, Pretend};
use crate::report::Report;
use crate::save;
use crate::setup::Setup;

#[test]
#[ignore = "needs a real headset"]
fn real_headset_is_understood() {
    // The PC is a made-up one in a folder of its own; only the headset and what leads to it are real.
    let folder = Folder(std::env::temp_dir().join(format!("h3vr2-coop-real-headset-{}", std::process::id())));
    let mut setup: Setup = pretend::pc(&Pretend::new(), &folder.0);
    setup.cable = Cable::new(Box::new(GoogleAdb::new(folder.0.join("adb"))), setup.places.passing());
    setup.maker = crate::game::MAKER.into();
    let r = Report::quiet();
    let h = match Headset::find(&setup.cable, &r).expect("adb") {
        Ok(h) => h,
        Err(absent) => panic!("{absent:?}: {}", absent.says()),
    };
    println!("model: {}", h.model);
    let there = look(&h, &setup).unwrap_or_else(|e| panic!("look: {e:?}"));
    println!("game: {:?}, build {:?}, library {:?}, loader {:?}", there.kind(), there.build(), there.library.as_ref().map(|s| &s[..12]), there.loader.as_ref().map(|s| &s[..12]));
    println!("mod is current: {}, off: {}, storage allowed: {}, tailscale: {:?}", there.mod_is_current(), there.off, there.storage_is_allowed, there.tailscale);
    println!("something of an exchange that was cut off: {:?}, save waits: {}, other accounts: {:?}", there.cut_off().is_some(), there.save_waits, h.other_accounts(true));
    println!("free: {:?} GB", h.free_space().map(|b| b / 1_000_000_000));
    println!("save: {:?} files, fits: {:?}", h.files_in(FILES, &["SaveData", "Vault"]).map(|f| f.len()), save::at_first_sight(&h, &setup.places, &r).map_err(|e| format!("{e:?}")));
    println!("data: {:?}", h.sizes(&[format!("{DATA}/footlong.base.hdog")]).map(|s| s.values().copied().collect::<Vec<_>>()));
    if let Some(sha) = &there.library {
        println!("version of the mod: {:?}", crate::look::version_of(&h, &setup, sha));
    }
    what_nobody_has_compared(&h);
}

/// The made-up headset answers all this out of what somebody has read or has been told, and not out of what a real one has said while this program was listening. The
/// answers are printed as they come: whoever has a real one on the cable lays them beside those of src/pretend. The program reads two folders here that adb's
/// shell may not open on any headset, to hear the words of a refusal.
fn what_nobody_has_compared(h: &Headset) {
    println!("\n--- what nobody has compared yet ---");
    let says = |what: &str, line: &str| match h.shell(line) {
        Ok(a) => println!("{what}: status {}\n{}{}", a.status, h.without_its_number(&a.out), h.without_its_number(&a.err)),
        Err(e) => println!("{what}: {e:?}"),
    };
    // Expected: drwxrws--- and ext_data_rw for all that the game has made. A folder without the s keeps what the game makes in it for the game alone.
    says("whose the folders of the save are", &format!("stat -c '%A %U:%G %n' {FILES} {FILES}/SaveData; find {FILES}/SaveData {FILES}/Vault -type d -exec stat -c '%A %U:%G %n' {{}} +"));
    says("the rights in the storage outside of Android/data", "stat -c '%A %U:%G %n' /sdcard/ModData /sdcard/Android/data /sdcard/Android/obb");
    // Expected: "User 10: ... installed=true ... notLaunched=true ..." in one line for each account.
    says("who has the game", "dumpsys package com.rustltd.h3vr2 | grep -E 'User [0-9]+:'");
    says("a folder that is closed", "find /data/data -type f | head -n 2");
    says("a file that is closed", "sha256sum /data/system/packages.xml");
    println!("so the program understands it: {:?}, {:?}", h.files_and_closed_folders("/data", &["data"]).map(|(files, closed)| (files.len(), closed)), h.hashes_and_closed(&["/data/system/packages.xml".into()]).map(|(all, closed)| (all.len(), closed)));
}

/// The same on the made-up one, so that nothing of it is wrong by itself.
#[test]
fn what_the_made_up_one_says_to_that() {
    let w = super::World::modded();
    let Ok(h) = Headset::connect(&w.pc.cable, &Report::quiet()) else { panic!() };
    w.headset.inside().storage.make_folder("/sdcard/Android/data/another/files", crate::pretend::Owner::Shell);
    w.headset.inside().storage.set_mode("/sdcard/Android/data/another/files", 0o000);
    let said = h.files_and_closed_folders("/sdcard/Android/data/another", &["files", "not there"]);
    assert_eq!(said, Ok((Vec::new(), vec!["files".to_string()])));
}
