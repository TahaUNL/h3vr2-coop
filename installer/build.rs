//! Packs everything that the program carries, and lets nothing in that is not what it should be.

#[path = "build/licences.rs"]
mod licences;
#[path = "src/version.rs"]
mod version;

use sha2::{Digest, Sha256};
use std::fmt::Write as _;
use std::io::Write as _;
use std::path::{Path, PathBuf};
use std::{env, fs};

const PLATFORM_TOOLS: &str = "Google's Android SDK Platform-Tools 37.0.3 for Windows";

/// What others have made: the name in the program, the file in `assets`, the SHA-256 that it has to have, and where it comes from.
const OTHERS: [(&str, &str, &str, &str); 6] = [
    ("ADB", "adb.exe", "28d23e79d4371ea5a6a11d3518469087eb453d1872433c5d10e65ee5310d8f1b", PLATFORM_TOOLS),
    ("ADB_WIN_API", "AdbWinApi.dll", "5b10914959a3daabacb730a321e13c9deb06f3ef44d1d48b999d537fbf9e8d24", PLATFORM_TOOLS),
    ("ADB_WIN_USB_API", "AdbWinUsbApi.dll", "37441be63880f1ce3741ab890c9af9d77492ec690c989c72f430a2e4905ebf5d", PLATFORM_TOOLS),
    ("ADB_NOTICE", "NOTICE.txt", "50ba5419a9e1f9e1236dec2aabb18c0a179d225e29155567c9b0baf2fc94a302", PLATFORM_TOOLS),
    (
        "MAIN",
        "libmain.so",
        "5e3ef9701b89ae911113b0adad8f5d5b58f644867cdcd18f8a51ac807df60119",
        "https://github.com/sc2ad/LibMainLoader/releases/download/v0.2.0/libmain.so",
    ),
    (
        "LOADER",
        "libsl2.so",
        "3c34627ede42c9281a0d28147bc222424c5dc451263a14c7a9ab6a88331890fe",
        "https://github.com/sc2ad/scotland2/releases/download/v0.1.7/libsl2.so",
    ),
];

/// Venture's command line tool, a program of its own under the GPL. Only with the feature "venture".
const VENTURE: (&str, &str, &str, &str) = (
    "VENTURE",
    "venture-cli.exe",
    "c5d1ba3ed6f84016c80cbc93943ce3e476ed7c9a9e097745b0a00d308eb98f0d",
    "Venture (https://github.com/Villagers654/Venture), its main at commit ed341cc1, after 0.3.3, unchanged. venture/build.ps1 makes it, the same each time",
);
/// Whoever gets this program has to be able to get the source of exactly that tool. So THIRD-PARTY.txt names the commit, and where the package with the source is:
/// venture/package.ps1 calls it so.
const ITS_SOURCE: [&str; 2] = ["ed341cc1ab811fcfbba11ebb6540e8079141d2e4", "venture-cli-0.3.3-ed341cc1"];

fn read(path: &Path, otherwise: &str) -> Vec<u8> {
    println!("cargo:rerun-if-changed={}", path.display());
    fs::read(path).unwrap_or_else(|e| panic!("\n\n{}: {e}\n{otherwise}\n\n", path.display()))
}

fn sha256(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|b| format!("{b:02x}")).collect()
}

fn main() {
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    // The repository of the mod: this program is a folder in it. While both are being worked on it can lie elsewhere, and in several trees: the first one that has
    // a file counts.
    let around: Vec<PathBuf> = env::var_os("H3VR2_COOP").map_or_else(|| vec!["..".into()], |all| env::split_paths(&all).collect());
    let in_the_mod = |file: &str| around.iter().map(|p| p.join(file)).find(|p| p.is_file()).unwrap_or_else(|| around[0].join(file));
    // The best packing takes half a minute, and is only worth it for what goes out.
    let quality = if env::var("PROFILE").unwrap() == "release" { 11 } else { 5 };

    let mut list = String::new();
    let mut pack = |constant: &str, name: &str, bytes: &[u8]| {
        let mut packed = Vec::new();
        brotli::CompressorWriter::new(&mut packed, 1 << 16, quality, 24).write_all(bytes).unwrap();
        fs::write(out.join(format!("{constant}.br")), packed).unwrap();
        writeln!(list, "pub static {constant}: Part = Part::new({name:?}, {:?}, include_bytes!(\"{constant}.br\"));", sha256(bytes)).unwrap();
    };

    let with_venture = env::var_os("CARGO_FEATURE_VENTURE").is_some();
    for (constant, file, sha, from) in OTHERS.into_iter().chain(with_venture.then_some(VENTURE)) {
        let bytes = read(&Path::new("assets").join(file), &format!("It is part of {from}"));
        assert_eq!(sha256(&bytes), sha, "\n\nassets/{file} is not the file that it should be. The right one is part of {from}\n\n");
        pack(constant, file, &bytes);
    }

    // As it has been built, or as a finished program has it: --unpack writes it there.
    let unpacked = Path::new("assets/libh3vr2-coop.so");
    println!("cargo:rerun-if-changed={}", unpacked.display());
    let built = in_the_mod("build/android/libh3vr2-coop.so");
    let library = read(if unpacked.is_file() { unpacked } else { &built }, "The mod has to be built first: build.ps1 in its repository. Whoever can't do that takes the one out of a released program: README.md, \"Building\".");
    let version = version::version_of(&library).expect("the library of the mod does not say its version");
    if version != env::var("CARGO_PKG_VERSION").unwrap() {
        println!("cargo:warning=the mod is of version {version}, this program is not. --check will refuse it");
    }
    println!("cargo:rustc-env=MOD_VERSION={version}");
    pack("MOD", "libh3vr2-coop.so", &library);
    pack("SETTINGS", "coop.cfg", &read(Path::new("assets/coop.cfg"), ""));

    let otherwise = "The repository of the mod is not around this folder. H3VR2_COOP can say where it is.";
    let text = |file: &str| String::from_utf8(read(&in_the_mod(file), otherwise)).unwrap();
    let own = text("LICENSE");
    assert!(own.contains("PolyForm Noncommercial License 1.0.0"), "\n\nThe LICENSE of the mod is not the one that Cargo.toml names.\n\n");
    let of_others = text("THIRD-PARTY.txt");
    pack("LICENCES", "LICENSES.txt", licences::collect(&own, &of_others).as_bytes());

    if with_venture {
        // Where it comes from, and what everything in it is under. If its folder is not in this one, it is looked for as the repository of the mod is.
        let about = [PathBuf::from("venture/README.md"), in_the_mod("venture/README.md")].into_iter().find(|f| f.is_file()).unwrap_or("venture/README.md".into());
        let folder = about.parent().unwrap();
        let text = |file: &str| String::from_utf8(read(&folder.join(file), "It belongs to venture-cli.exe, and has to be handed on with it.")).unwrap().replace('\r', "");
        let (about, notices, licence) = (text("README.md"), text("NOTICES.txt"), text("LICENSE"));
        // They say where the source of exactly this one is.
        assert!(licence.contains("GNU GENERAL PUBLIC LICENSE") && about.contains(VENTURE.2), "\n\nThe texts in {} are not those of this {}\n\n", folder.display(), VENTURE.1);
        if let Some(word) = ITS_SOURCE.into_iter().find(|w| !of_others.contains(w)) {
            let why = format!("THIRD-PARTY.txt says where the source of another {} is: {word} doesn't stand in it", VENTURE.1);
            assert!(env::var("PROFILE").unwrap() != "release", "\n\n{why}\n\n");
            println!("cargo:warning={why}. Nothing that goes out can be built like that");
        }
        let line = "=".repeat(100);
        pack("VENTURE_TEXT", "VENTURE.txt", [about, notices, licence].join(&format!("\n\n{line}\n\n")).replace('\n', "\r\n").as_bytes());
    }

    fs::write(out.join("parts.rs"), list).unwrap();
    for file in ["build.rs", "build/licences.rs", "src/version.rs", "Cargo.lock"] {
        println!("cargo:rerun-if-changed={file}");
    }
    println!("cargo:rerun-if-env-changed=H3VR2_COOP");
    // The libraries of Windows without which it cannot begin come out of the folder of Windows (LOAD_LIBRARY_SEARCH_SYSTEM32), and not out of its own: see
    // `libraries_only_from_windows` in src/system.rs.
    println!("cargo:rustc-link-arg-bins=/DEPENDENTLOADFLAG:0x800");
    // This one asks for another one, and that is not told of it. So it is only loaded when it is needed.
    println!("cargo:rustc-link-arg-bins=/DELAYLOAD:ncrypt.dll");
    println!("cargo:rustc-link-arg-bins=delayimp.lib");
    tauri_build::build();
}
