//! What this program knows about the game.

use crate::apk::archive::Archive;
use crate::apk::{compare, manifest, signature};
use crate::files::sha256_of;
use crate::parts;

pub const PACKAGE: &str = "com.rustltd.h3vr2";
pub const NAME: &str = "Hot Dogs, Horseshoes & Hand Grenades 2";

/// The build of the game that the mod is made for, how the player knows it, the big file of its data, and the SHA-256 that this file has in the store.
pub const BUILD: u32 = 200522;
pub const VERSION: &str = "20261115D";
pub const DATA_FILE: &str = "footlong.base.hdog";
pub const DATA_SHA256: &str = "7276dad645087e3e2df266deb09ad7c0c860bdf8dc77d2d6d20126454578f18b";
pub const DATA_SIZE: u64 = 2_564_252_738;
/// The same of its APK in the store.
pub const APK_SHA256: &str = "4484e6d3be90beec0b9202eaf0a048a1e1b3d6a329b6ad2b827a05fff2c19265";
pub const APK_SIZE: u64 = 110_786_172;
/// Lies beside the data of whoever has ordered the game before it was out. The game can do without it.
pub const PRE_ORDER: &str = "footlong.preorder_meta.hdog";

/// The first later version whose saves can be told by what is in them: it writes things that the one that the mod needs never has.
pub const LATER_BUILD: u32 = 200609;
pub const LATER_VERSION: &str = "20261221A";

/// What Meta calls the game and this build of it. Nothing in the window or in a file can change these numbers: that is what keeps this program to one game and
/// one build of it.
#[cfg(feature = "venture")]
pub const APP: &str = "26291709480509388";
#[cfg(feature = "venture")]
pub const APP_BUILD: &str = "28960827050264271";

/// The SHA-256 of the certificate with which the makers of the game sign it.
pub const MAKER: &str = "b4e24397fbfe3bccd9a332f017ef1289e2f28c9940d7efc2744d25ab12c82315";

const MANIFEST: &str = "AndroidManifest.xml";
/// The library that the loader stands in for.
const MAIN_LIBRARY: &str = "lib/arm64-v8a/libmain.so";
/// Every version of that loader has this in it, and the game's own library does not.
const MARK_OF_THE_LOADER: &[u8] = b"modloader_load";
/// The loader and the mod lie in the storage of the headset, not in the game's own folder.
const PERMISSIONS: [&str; 3] = ["android.permission.READ_EXTERNAL_STORAGE", "android.permission.WRITE_EXTERNAL_STORAGE", "android.permission.MANAGE_EXTERNAL_STORAGE"];

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Kind {
    /// As the makers have signed it.
    Store,
    /// With the loader in it, whoever has put it there.
    Modded,
    /// Somebody else has signed it, and there is no loader in it.
    Foreign,
}

#[derive(Clone, PartialEq, Debug)]
pub struct Copy {
    pub kind: Kind,
    pub edition: Edition,
}

/// Which version of the game it is: the number of its build, and its name. Both stand in its APK. None: they can't be read there.
#[derive(Clone, Default, PartialEq, Debug)]
pub struct Edition {
    pub build: Option<u32>,
    pub version: Option<String>,
}

impl Edition {
    pub fn new(build: Option<u32>, version: Option<&str>) -> Self {
        let is_a_name = |v: &&str| !v.is_empty() && v.len() < 40 && v.bytes().all(|b| b.is_ascii_graphic());
        let own = if build == Some(BUILD) { Some(VERSION) } else { None };
        Edition { build, version: version.filter(is_a_name).or(own).map(String::from) }
    }

    /// The one that the mod needs.
    pub fn of_the_mod() -> Self {
        Self::new(Some(BUILD), None)
    }

    /// For people: "version 20261221A", or "build 200609" when it says no more.
    pub fn name(&self) -> Option<String> {
        self.version.as_ref().map(|v| format!("version {v}")).or(self.build.map(|b| format!("build {b}")))
    }

    pub fn is_later_than(&self, build: u32) -> bool {
        self.build.is_some_and(|b| b > build)
    }

    /// In one line: "200609 20261221A"
    pub fn line(&self) -> String {
        format!("{} {}", self.build.map_or("?".into(), |b| b.to_string()), self.version.as_deref().unwrap_or_default()).trim_end().into()
    }

    pub fn of_line(line: &str) -> Self {
        let mut words = line.split_whitespace();
        Self::new(words.next().and_then(|b| b.parse().ok()), words.next())
    }
}

/// What this APK is. Nothing when it is not this game at all. `maker`: the certificate that counts, by its SHA-256.
pub fn what_is(apk: &[u8], maker: &str) -> Option<Copy> {
    let a = Archive::new(apk).ok()?;
    let app = manifest::identity(&a.unpacked(MANIFEST).ok()?)?;
    if app.package != PACKAGE {
        return None;
    }
    let library = a.unpacked(MAIN_LIBRARY).ok()?;
    let kind = if library.windows(MARK_OF_THE_LOADER.len()).any(|w| w == MARK_OF_THE_LOADER) {
        Kind::Modded
    } else if signature::signer(apk).is_ok_and(|c| sha256_of(&c) == maker) {
        Kind::Store
    } else {
        Kind::Foreign
    };
    Some(Copy { kind, edition: Edition::new(app.build, app.version.as_deref()) })
}

pub struct Modded {
    pub apk: Vec<u8>,
    /// What is different from the store's, entry by entry; for the details.
    pub differences: Vec<String>,
}

/// The store's APK with the loader and three permissions, signed with the key of this PC. Everything else in it has to be the same down to the
/// compressed bytes. That is looked at here, before anybody gets it. The game's own check of the licence is in there as it was.
pub fn modded(store: &[u8], key: &crate::key::Key) -> Result<Modded, String> {
    let a = Archive::new(store)?;
    let (new_manifest, _) = manifest::add_permissions(&a.unpacked(MANIFEST)?, &PERMISSIONS)?;
    // The same again on its own output has to find all three already there.
    if manifest::add_permissions(&new_manifest, &PERMISSIONS)?.1 != 0 {
        return Err("the permissions are not in the new manifest".into());
    }
    let with = [(MANIFEST, &new_manifest[..]), (MAIN_LIBRARY, parts::MAIN.bytes())];
    let signed = signature::sign(&crate::apk::archive::replace(&a, &with)?, key)?;
    signature::verify(&signed, key)?;
    let d = compare::compare(store, &signed, &with)?;
    if d.as_meant { Ok(Modded { apk: signed, differences: d.lines }) } else { Err(format!("something else is different:\n{}", d.lines.join("\n"))) }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::files::hex;
    use crate::pretend::apk;

    #[test]
    fn whose_copy_it_is() {
        let maker = apk::certificate();
        let is = |apk: &[u8]| what_is(apk, &maker);
        assert_eq!(is(&apk::store(apk::LATER)), Some(Copy { kind: Kind::Store, edition: Edition::new(Some(apk::LATER), Some("20261221A")) }));
        assert_eq!(is(&modded(&apk::store(BUILD), &apk::key()).unwrap().apk), Some(Copy { kind: Kind::Modded, edition: Edition::of_the_mod() }));
        assert_eq!(is(&apk::foreign()).unwrap().kind, Kind::Foreign);
        assert_eq!(is(&apk::other_app()), None);
        assert_eq!(is(b"no APK"), None);
        // The makers' certificate alone is not enough: the file has to be as they have signed it.
        let mut other = apk::store(BUILD);
        let at = other.windows(11).position(|w| w == b"classes.dex").unwrap() + 40;
        other[at] ^= 1;
        assert_ne!(is(&other).map(|c| c.kind), Some(Kind::Store));
    }

    #[test]
    fn which_version_it_is() {
        let e = |line: &str| Edition::of_line(line);
        for (line, name) in [("200609 20261221A", Some("version 20261221A")), ("200609", Some("build 200609")), ("200522", Some("version 20261115D")), ("? 20261221A", Some("version 20261221A")), ("", None), ("x \u{1f32d}", None)] {
            assert_eq!(e(line).name().as_deref(), name, "{line}");
            assert_eq!(e(&e(line).line()), e(line), "{line}");
        }
        assert!(e("200609").is_later_than(BUILD) && !e("200522").is_later_than(BUILD) && !e("200401").is_later_than(BUILD) && !e("? 20261221A").is_later_than(BUILD));
    }

    #[test]
    fn only_two_files_are_other_ones() {
        let store = apk::store(BUILD);
        let m = modded(&store, &apk::key()).unwrap();
        let (a, b) = (Archive::new(&store).unwrap(), Archive::new(&m.apk).unwrap());
        for (n, e) in a.entries.iter().enumerate() {
            let same = a.packed(n) == b.packed(b.find(&e.name).unwrap());
            assert_eq!(same, ![MANIFEST, MAIN_LIBRARY].contains(&&e.name[..]), "{}", e.name);
        }
        assert_eq!(b.unpacked(MAIN_LIBRARY).unwrap(), parts::MAIN.bytes());
        assert_eq!(m.apk, modded(&store, &apk::key()).unwrap().apk, "the same key makes the same file");
    }

    #[test]
    fn a_damaged_apk_is_not_made_into_a_good_one() {
        let mut store = apk::store(BUILD);
        let at = store.windows(11).position(|w| w == b"classes.dex").unwrap() + 40;
        store[at] ^= 1;
        assert!(modded(&store, &apk::key()).err().unwrap().contains("classes.dex"));
    }

    /// STORE_APK: the game's own APK of build 200522, which is not in this repository. MODDED_APK: where the modded one goes, for whoever wants to look at it
    /// with other tools, such as Google's apksigner.
    #[test]
    #[ignore = "only with STORE_APK, the game's own APK"]
    fn the_real_one() {
        let store = std::fs::read(std::env::var_os("STORE_APK").expect("STORE_APK: the game's own APK")).unwrap();
        assert_eq!(hex(&<sha2::Sha256 as sha2::Digest>::digest(signature::signer(&store).unwrap())), MAKER);
        assert_eq!((sha256_of(&store), store.len() as u64), (APK_SHA256.into(), APK_SIZE));
        assert_eq!(what_is(&store, MAKER), Some(Copy { kind: Kind::Store, edition: Edition::of_the_mod() }));
        let m = modded(&store, &apk::key()).unwrap();
        assert_eq!(what_is(&m.apk, MAKER), Some(Copy { kind: Kind::Modded, edition: Edition::of_the_mod() }));
        assert!(m.differences.last().unwrap().ends_with("unchanged: 446"), "{:?}", m.differences.last());
        let manifest = Archive::new(&m.apk).unwrap().unpacked(MANIFEST).unwrap();
        if let Some(to) = std::env::var_os("MODDED_APK") {
            std::fs::write(to, &m.apk).unwrap();
        }
        assert_eq!(sha256_of(&manifest), "0becc6c3a13c7c864916c8c2141f51921abfdd9fa48de0f6f3bc808db4ad52be", "the manifest that has run on a headset");
    }
}
