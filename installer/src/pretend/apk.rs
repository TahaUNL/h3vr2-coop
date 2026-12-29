//! Small APKs that are built like the real ones, and the keys that sign them: the makers', and that of somebody else.

use crate::apk::signature::Hash;
use crate::apk::{archive, signature};
use crate::files::sha256_of;
use crate::game::{BUILD, PACKAGE, VERSION};
use crate::key::Key;
use crate::tailscale;
use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::{Mutex, OnceLock};

/// Where everything that is only pretended lies on this PC.
pub fn folder() -> PathBuf {
    std::env::temp_dir().join("h3vr2-coop-pretend")
}

/// Making a key takes its time, so each is made once and kept.
fn key_of(who: &str) -> Key {
    static ONE_AT_A_TIME: Mutex<()> = Mutex::new(());
    let _turn = ONE_AT_A_TIME.lock().unwrap_or_else(|e| e.into_inner());
    Key::of(&folder().join("keys").join(who)).expect("a key").0
}

/// Whoever makes the pretend game.
pub fn maker() -> Key {
    key_of("maker")
}

pub fn stranger() -> Key {
    key_of("stranger")
}

/// The key of a PC that has used the program before.
pub fn key() -> Key {
    key_of("pc")
}

#[cfg(test)]
pub fn other_pcs_key() -> Key {
    key_of("other pc")
}

/// The certificate of the makers, by its SHA-256.
pub fn certificate() -> String {
    static IT: OnceLock<String> = OnceLock::new();
    IT.get_or_init(|| sha256_of(maker().certificate())).clone()
}

/// A binary manifest with one permission in it, as Android's own tools write it.
pub fn manifest(package: &str, build: u32, version: &str, utf8: bool) -> Vec<u8> {
    let texts = ["versionCode", "name", "versionName", "package", "manifest", "uses-permission", package, "android.permission.INTERNET", "http://schemas.android.com/apk/res/android", version];
    let words = |all: &[u32]| all.iter().flat_map(|x| x.to_le_bytes()).collect::<Vec<u8>>();
    let chunk = |kind: u16, header: &[u8], inside: &[u8]| [&kind.to_le_bytes()[..], &(header.len() as u16 + 8).to_le_bytes(), &((8 + header.len() + inside.len()) as u32).to_le_bytes(), header, inside].concat();
    let (mut places, mut data) = (Vec::new(), Vec::new());
    for t in texts {
        places.push(data.len() as u32);
        let n = t.len() as u8;
        if utf8 {
            data.extend([&[n, n], t.as_bytes(), &[0]].concat());
        } else {
            data.extend([n, 0].into_iter().chain(t.bytes().flat_map(|b| [b, 0])).chain([0, 0]));
        }
    }
    data.resize(data.len().next_multiple_of(4), 0);
    let count = texts.len() as u32;
    let pool = chunk(1, &words(&[count, 0, if utf8 { 0x100 } else { 0 }, 28 + 4 * count, 0]), &[words(&places), data].concat());
    let map = chunk(0x180, &[], &words(&[0x0101_021b, 0x0101_0003, 0x0101_021c]));
    let attribute = |space: u32, name: u32, raw: u32, kind: u8, value: u32| [words(&[space, name, raw]), vec![8, 0, 0, kind], words(&[value])].concat();
    let line = words(&[1, !0]);
    let begin = |name: u32, attributes: &[Vec<u8>]| chunk(0x102, &line, &[words(&[!0, name]), vec![20, 0, 20, 0, attributes.len() as u8, 0, 0, 0, 0, 0, 0, 0], attributes.concat()].concat());
    let end = |name: u32| chunk(0x103, &line, &words(&[!0, name]));
    let elements = [begin(4, &[attribute(8, 0, !0, 0x10, build), attribute(8, 2, 9, 3, 9), attribute(!0, 3, 6, 3, 6)]), begin(5, &[attribute(8, 1, 7, 3, 7)]), end(5), end(4)].concat();
    chunk(3, &[], &[pool, map, elements].concat())
}

fn app(package: &str, build: u32, version: &str) -> Vec<u8> {
    let noise = |seed: u32, n: u32| (0..n).map(|i| (seed.wrapping_add(i).wrapping_mul(2654435761) >> 13) as u8).collect::<Vec<u8>>();
    let (dex, library, unity, picture) = (noise(build, 9000), noise(1, 6696), noise(2, 20000), noise(3, 3000));
    archive::pack(
        &[
            ("AndroidManifest.xml", &manifest(package, build, version, false)),
            ("classes.dex", &dex),
            ("lib/arm64-v8a/libmain.so", &library),
            ("lib/arm64-v8a/libunity.so", &unity),
            ("res/a.bin", &picture),
            ("assets/bin/Data/boot.config", b"wait-for-native-debugger=0\n"),
        ],
        &["lib/arm64-v8a/libunity.so", "res/a.bin"],
    )
}

/// The newest build that the store has, and one from before the one that the mod needs.
pub const LATER: u32 = 200609;
#[cfg(test)]
pub const EARLIER: u32 = 200401;

/// What the makers call this build.
pub fn version_of(build: u32) -> String {
    match build {
        BUILD => VERSION.into(),
        LATER => "20261221A".into(),
        other => format!("2027{:04}A", other % 10_000),
    }
}

pub fn unsigned(build: u32) -> Vec<u8> {
    app(PACKAGE, build, &version_of(build))
}

fn signed(what: &str, build: u32, make: impl Fn() -> Vec<u8>) -> Vec<u8> {
    static MADE: Mutex<Option<HashMap<(String, u32), Vec<u8>>>> = Mutex::new(None);
    MADE.lock().unwrap_or_else(|e| e.into_inner()).get_or_insert_default().entry((what.into(), build)).or_insert_with(make).clone()
}

/// The game as the store has it.
pub fn store(build: u32) -> Vec<u8> {
    signed("store", build, || signature::sign(&unsigned(build), &maker()).unwrap())
}

/// The same, but nobody can read which one it is.
#[cfg(test)]
pub fn without_a_number() -> Vec<u8> {
    signed("no number", 0, || {
        let whole = unsigned(LATER);
        let a = archive::Archive::new(&whole).unwrap();
        // The names of the two are others, so they are not found.
        let manifest = a.unpacked("AndroidManifest.xml").unwrap();
        let (code, name) = (0x0101_021bu32.to_le_bytes(), 0x0101_021cu32.to_le_bytes());
        let other: Vec<u8> = { let mut m = manifest.clone(); for id in [code, name] { let at = m.windows(4).position(|w| w == id).unwrap(); m[at] ^= 0x40; } m };
        signature::sign(&archive::replace(&a, &[("AndroidManifest.xml", &other[..])]).unwrap(), &maker()).unwrap()
    })
}

/// The game, but somebody else has signed it.
pub fn foreign() -> Vec<u8> {
    signed("foreign", 0, || signature::sign(&unsigned(crate::game::BUILD), &stranger()).unwrap())
}

pub fn other_app() -> Vec<u8> {
    signed("other", 0, || signature::sign(&app("com.example.other", 1, "1.0"), &stranger()).unwrap())
}

/// Signed with the kind of hash that Tailscale takes. With the numbers of the version in that of the build, so that a later one is a higher one.
fn tailscales(package: &str, version: &str, key: Key) -> Vec<u8> {
    let build = version.split('.').fold(0, |all, n| all * 1000 + n.parse::<u32>().unwrap());
    signature::sign_with(&app(package, build, &format!("{version}-t0123abcd")), &key, Hash::Sha512).unwrap()
}

/// Tailscale's app in this version, as they sign it.
pub fn tailscale(version: &str) -> Vec<u8> {
    signed(&format!("tailscale {version}"), 0, || tailscales(tailscale::PACKAGE, version, key_of("tailscale")))
}

pub fn tailscales_certificate() -> String {
    static IT: OnceLock<String> = OnceLock::new();
    IT.get_or_init(|| sha256_of(key_of("tailscale").certificate())).clone()
}

pub fn tailscale_of_somebody_else(version: &str) -> Vec<u8> {
    signed(&format!("no tailscale {version}"), 0, || tailscales(tailscale::PACKAGE, version, stranger()))
}

#[cfg(test)]
pub fn another_app_of_theirs(version: &str) -> Vec<u8> {
    signed(&format!("another {version}"), 0, || tailscales("com.example.other", version, key_of("tailscale")))
}
