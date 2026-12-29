//! What the program answers without a window: `--version`, `--check`, which looks at everything that it carries, and `--unpack`, which writes that into a
//! folder. None of them ever looks for a headset.

use crate::adb::{Adb, GoogleAdb};
use crate::files;
use crate::parts::{self, MOD_VERSION};
use crate::places::Places;
use crate::process;
use crate::release;
use crate::report::Stop;
use crate::system;
use std::path::Path;

pub fn version() {
    system::use_the_console();
    println!("H3VR2 co-op installer {}, with mod {MOD_VERSION}{}", release::mine(), if cfg!(feature = "pretend") { ", and with a headset that is only pretended" } else { "" });
}

/// Is this a program that can go out? Unpacks its parts, compares them, and asks the adb in it for its version.
pub fn check() -> i32 {
    version();
    let mut wrong = 0;
    let mut say = |ok: bool, what: String| {
        println!("{} {what}", if ok { "ok   " } else { "WRONG" });
        wrong += i32::from(!ok);
    };
    for part in parts::ALL {
        say(std::panic::catch_unwind(|| part.bytes().len()).is_ok(), format!("{:<20} {}", part.name, part.sha256));
    }
    let adb = GoogleAdb::new(Places::of_this_pc().adb()).exe().and_then(|exe| process::run(&exe, &["version".as_ref()], &mut || Ok(())));
    match adb {
        Ok(a) => say(a.ok && a.out.contains("37.0.3"), format!("adb: {}", a.words())),
        Err(Stop::Say(why)) => say(false, why),
        Err(_) => say(false, "adb does not answer".into()),
    }
    #[cfg(feature = "venture")]
    match crate::venture::what_the_tool_says() {
        Ok(version) => say(version == format!("Venture {}", crate::venture::TOOL), format!("venture-cli: {version}")),
        Err(Stop::Say(why)) => say(false, why),
        Err(_) => say(false, "venture-cli does not answer".into()),
    }
    say(MOD_VERSION == env!("CARGO_PKG_VERSION"), "the program has the version of the mod in it".into());
    say(parts::LICENCES.text().contains("PolyForm Noncommercial License 1.0.0"), "what is ours is under the PolyForm Noncommercial License 1.0.0".into());
    say(["LibMainLoader", "scotland2", "Capstone", "Flamingo", "{fmt}", "adb"].iter().all(|name| parts::LICENCES.text().contains(name)), "the text with the licences names everything of others that it carries".into());
    say(!cfg!(feature = "pretend"), "it looks for a real headset".into());
    match std::env::current_exe().and_then(std::fs::read) {
        Err(e) => say(false, format!("it can't read itself: {e}")),
        Ok(program) if !release::is_sealed(&program) => println!("--    it isn't sealed. release.ps1 does that with one that goes out, and without that it never reaches anybody as an update"),
        Ok(program) => match release::is_ours(&program) {
            Ok(version) => say(version.to_string() == env!("CARGO_PKG_VERSION"), format!("sealed as version {version}")),
            Err(why) => say(false, why.into()),
        },
    }
    i32::from(wrong > 0)
}

/// Writes everything that is in it into a folder: for whoever wants to look at it, and for whoever builds the program and cannot build the mod.
pub fn unpack(folder: &Path) -> i32 {
    system::use_the_console();
    for part in parts::ALL {
        let file = folder.join(part.name);
        if let Err(e) = files::write(&file, part.bytes()) {
            println!("{}: {e}", file.display());
            return 1;
        }
        println!("{:<20} {}", part.name, part.sha256);
    }
    0
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn everything_comes_out_as_it_went_in() {
        let folder = std::env::temp_dir().join(format!("h3vr2-coop-unpack-{}", std::process::id()));
        assert_eq!(unpack(&folder), 0);
        for part in parts::ALL {
            assert_eq!(files::sha256(&folder.join(part.name), &mut |_| Ok(())).unwrap(), part.sha256);
        }
        std::fs::remove_dir_all(&folder).unwrap();
    }
}
