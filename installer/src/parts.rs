//! What this program carries. build.rs has checked every file and packed it.
//!
//! ADB, ADB_WIN_API, ADB_WIN_USB_API, ADB_NOTICE   Google's adb, and the licences of what is in it
//! MAIN      LibMainLoader: takes the place of the game's own libmain.so, and starts the loader below
//! LOADER    scotland2: loads the mod
//! MOD       the mod
//! SETTINGS  its coop.cfg, for whoever has none
//! LICENCES  what others have made in all this, and under which licences
//! VENTURE, VENTURE_TEXT   Venture's command line tool, a program of its own, and with it its licence, its notices, and where its source is

use crate::files::sha256_of;
use std::io::Read;
use std::sync::OnceLock;

pub struct Part {
    pub name: &'static str,
    pub sha256: &'static str,
    packed: &'static [u8],
    unpacked: OnceLock<Vec<u8>>,
}

impl Part {
    const fn new(name: &'static str, sha256: &'static str, packed: &'static [u8]) -> Self {
        Part { name, sha256, packed, unpacked: OnceLock::new() }
    }

    /// The file as it was. A program that has been damaged on its way to this PC does not get further than here.
    pub fn bytes(&self) -> &[u8] {
        self.unpacked.get_or_init(|| {
            let mut all = Vec::new();
            let read = brotli::Decompressor::new(self.packed, 1 << 16).read_to_end(&mut all);
            assert!(read.is_ok() && sha256_of(&all) == self.sha256, "{} in this program is damaged", self.name);
            all
        })
    }

    pub fn text(&self) -> &str {
        std::str::from_utf8(self.bytes()).expect("a text")
    }
}

include!(concat!(env!("OUT_DIR"), "/parts.rs"));

pub static ALL: &[&Part] = &[
    &ADB,
    &ADB_WIN_API,
    &ADB_WIN_USB_API,
    &ADB_NOTICE,
    &MAIN,
    &LOADER,
    &MOD,
    &SETTINGS,
    &LICENCES,
    #[cfg(feature = "venture")]
    &VENTURE,
    #[cfg(feature = "venture")]
    &VENTURE_TEXT,
];

/// The version of the mod, as its library says it.
pub const MOD_VERSION: &str = env!("MOD_VERSION");

#[cfg(test)]
mod tests {
    use super::*;
    use crate::version::{is_newer, version_of};

    #[test]
    fn every_part_is_what_it_should_be() {
        for part in ALL {
            assert_eq!(sha256_of(part.bytes()), part.sha256, "{}", part.name);
        }
        #[cfg(feature = "venture")]
        for whose in ["Villagers654/Venture", "c5432a1fc509b2a7de7116a0cfd1b19a0159bf00", "GNU GENERAL PUBLIC LICENSE", "Version 3, 29 June 2007", "curl"] {
            assert!(VENTURE_TEXT.text().contains(whose), "{whose}");
        }
        for whose in ["PolyForm Noncommercial License 1.0.0", "And64InlineHook", "Copyright (c) 2013, COSEINC.", "scotland2 v0.1.7", "Flamingo 1.1.2", "{fmt} 11.0.2", "Copyright (c) 2021 Adam ?", "LibMainLoader v0.2.0", "The Android Open Source Project", "Permission is hereby granted"] {
            assert!(LICENCES.text().contains(whose), "{whose}");
        }
    }

    #[test]
    fn the_version_of_a_mod() {
        assert_eq!(version_of(MOD.bytes()).as_deref(), Some(MOD_VERSION));
        assert_eq!(version_of(b"x\x001.2\0a1.2.3\x000.10.27\0"), Some("0.10.27".into()));
        assert_eq!(version_of(LOADER.bytes()), None);
        for (one, other, newer) in [("0.10.0", "0.9.9", true), ("0.2.0", "0.2.0", false), ("0.1.9", "0.2.0", false), ("1.0.0", "0.2.0", true), ("?", "0.2.0", false)] {
            assert_eq!(is_newer(one, other), newer, "{one} {other}");
        }
    }
}
