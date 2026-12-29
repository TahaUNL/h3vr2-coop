//! A newer version of this program: which one it is, where it comes from, and whether it is ours.
//!
//! GitHub is asked one thing, once, when the window opens: where the newest release is. In the address that it answers with stands the version, and that is
//! only read. Nothing about the player goes along. No internet, no answer, no release, or something that nobody has expected: he hears nothing of that.
//!
//! A program that goes out carries its proof behind its own last byte. release.ps1 puts it there:
//!
//!   16 bytes   its version, filled up with zeros
//!   64 bytes   the signature over everything before them: ECDSA with the curve P-256 over the SHA-256, r and s one after the other
//!   16 bytes   MARK
//!
//! Every program that is out there finds and judges the later ones in this way. So it stays as it is: README.md, "What every later version has to keep to".

use crate::curl::{Curl, NotCome, tell_how_far};
use crate::files;
use crate::report::{Report, Stop};
use crate::version::Version;
use sha2::{Digest, Sha256};
use std::fs;
use std::path::PathBuf;
use std::ptr::{null, null_mut};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use windows_sys::Win32::Security::Cryptography::*;

/// Where this program lives. It stands in Cargo.toml, and nowhere else.
pub const REPOSITORY: &str = env!("CARGO_PKG_REPOSITORY");
/// The one file of a release.
pub const FILE: &str = "H3VR2-Coop-Installer.exe";
/// The public half of the key that signs them, a point of the curve P-256: X and Y.
const KEY: &str = "43f70cb559e87b948251d3178a73ae3e93179f8072cb4485b65f57347eaca6f8f4647cd36002872e9265e3c66123eded3eb83880dbd165e2c71dbde3980a3318";
const MARK: [u8; 16] = *b"H3VR2-CO-OP-SEAL";
const MOST: u64 = 100 << 20;

const NOT_THERE: &str = "GitHub doesn't have the new version right now. Try again later. This version stays as it is.";
const NOT_FETCHED: &str = "The new version couldn't be downloaded. Check this PC's internet connection and try again. This version stays as it is.";
const NOT_OURS: &str = "What came from GitHub isn't the new version of this program, or it arrived damaged, so it was thrown away. Try again later. This version stays as it is.";

/// The version of this program.
pub fn mine() -> Version {
    #[cfg(feature = "pretend")]
    if let Some(version) = crate::pretend::window::version() {
        return version;
    }
    Version::read(env!("CARGO_PKG_VERSION")).expect("three numbers with points between them")
}

/// GitHub, and what it has said since the program was opened.
pub struct GitHub {
    /// Empty: nobody is ever asked.
    repository: String,
    key: String,
    curl: Curl,
    /// For what is on its way.
    folder: PathBuf,
    asked: AtomicBool,
    /// Only one that is newer than this program.
    newest: Mutex<Option<Version>>,
    /// Why nobody knows. For the details.
    silence: Mutex<Option<String>>,
}

impl GitHub {
    pub fn real(folder: PathBuf) -> Self {
        Self::new(REPOSITORY, KEY, "=https", folder)
    }

    pub fn new(repository: &str, key: &str, protocol: &'static str, folder: PathBuf) -> Self {
        GitHub { repository: repository.into(), key: key.into(), curl: Curl { protocol, patience: 30, goes_on: true }, folder, asked: Default::default(), newest: Default::default(), silence: Default::default() }
    }

    /// For a program that is only tried.
    #[cfg(any(test, feature = "pretend"))]
    pub fn nobody() -> Self {
        Self::new("", "", "=https", PathBuf::new())
    }

    /// Asks for the newest version, beside everything else, and once as long as the program is open. `tell` only hears of a newer one.
    pub fn ask_once(self: &Arc<Self>, tell: impl FnOnce(Version) + Send + 'static) {
        if self.repository.is_empty() || self.asked.swap(true, Ordering::Relaxed) {
            return;
        }
        let it = self.clone();
        thread::spawn(move || it.ask().map(tell));
    }

    fn ask(&self) -> Option<Version> {
        match self.look_it_up() {
            Ok(version) => *self.newest.lock().unwrap() = Some(version).filter(|v| *v > mine()),
            Err(Stop::Say(why)) => *self.silence.lock().unwrap() = Some(why),
            Err(_) => {}
        }
        self.newest()
    }

    fn look_it_up(&self) -> Result<Version, Stop> {
        let r = Report::quiet();
        let mut repository = self.repository.clone();
        for _ in 0..3 {
            let to = self.curl.leads_to(&format!("{repository}/releases/latest"), &r)?;
            match to.strip_suffix("/releases/latest") {
                // It has another name now. GitHub remembers the old one.
                Some(renamed) => repository = renamed.into(),
                None => return to.rsplit_once("/releases/tag/v").and_then(|(_, version)| Version::read(version)).ok_or_else(|| format!("it leads to {to}").into()),
            }
        }
        Err("one address leads to the next".into())
    }

    /// One that is newer than this program, if there is any.
    pub fn newest(&self) -> Option<Version> {
        *self.newest.lock().unwrap()
    }

    pub fn silence(&self) -> Option<String> {
        self.silence.lock().unwrap().clone()
    }

    /// Where one can read what has changed: of the newest version, or of this one when there is no newer one.
    pub fn page(&self) -> String {
        format!("{}/releases/tag/v{}", self.repository, self.newest().unwrap_or_else(mine))
    }

    pub fn all_releases(&self) -> String {
        format!("{}/releases", self.repository)
    }

    /// The program of this version. What is not ours, or another version, is not given to anybody.
    pub fn fetch(&self, version: Version, r: &Report) -> Result<Vec<u8>, Stop> {
        let (file, size) = (self.folder.join("program"), AtomicU64::new(0));
        fs::create_dir_all(&self.folder).map_err(|e| r.no(e, &self.folder))?;
        let address = format!("{}/releases/download/v{version}/{FILE}", self.repository);
        let come = thread::scope(|s| {
            let on_its_way = s.spawn(|| self.curl.get(&address, &file, MOST, &size, r));
            let _ = tell_how_far(&file, &size, || on_its_way.is_finished(), r); // when he stops the work, the other one hears of it as well
            on_its_way.join().unwrap_or_else(|_| Err("the download has broken off".into()))
        });
        let come = come.map_err(|why| match why {
            NotCome::There(words) => {
                r.line(format!("{address}: {words}"));
                // 22: there was an answer, and it was no.
                Stop::from(if words.contains("(22)") { NOT_THERE } else { NOT_FETCHED })
            }
            NotCome::Here(why) => why,
        });
        let program = come.and_then(|_| files::fresh(&file).map_err(|e| r.no(e, &file)));
        let _ = fs::remove_file(&file);
        let program = program?;
        match self.judges(&program) {
            Ok(is) if is == version => Ok(program),
            other => {
                r.line(format!("{address}: {}", other.map_or_else(String::from, |is| format!("it is version {is}"))));
                Err(NOT_OURS.into())
            }
        }
    }

    /// Is this a program of ours? Then it says which version. The error is for the details.
    pub fn judges(&self, program: &[u8]) -> Result<Version, &'static str> {
        judged(program, &self.key)
    }
}

/// The same with the key that counts.
pub fn is_ours(program: &[u8]) -> Result<Version, &'static str> {
    judged(program, KEY)
}

/// It has a proof behind its last byte, whatever that is worth.
pub fn is_sealed(program: &[u8]) -> bool {
    program.ends_with(&MARK)
}

pub fn judged(program: &[u8], key: &str) -> Result<Version, &'static str> {
    let (rest, signature) = program.strip_suffix(&MARK).and_then(<[u8]>::split_last_chunk::<64>).ok_or("it has no seal at its end")?;
    if !has_signed(rest, signature, key) {
        return Err("its seal is not ours, or something of it has changed since");
    }
    let version = rest.split_last_chunk::<16>().and_then(|(_, v)| std::str::from_utf8(v).ok());
    version.and_then(|v| Version::read(v.trim_end_matches('\0'))).ok_or("its seal has no version")
}

/// Has this key signed these data?
fn has_signed(data: &[u8], signature: &[u8; 64], key: &str) -> bool {
    let point = (0..key.len() / 2).filter_map(|i| u8::from_str_radix(key.get(2 * i..2 * i + 2)?, 16).ok());
    let blob: Vec<u8> = BCRYPT_ECDSA_PUBLIC_P256_MAGIC.to_le_bytes().into_iter().chain(32u32.to_le_bytes()).chain(point).collect();
    let hash: [u8; 32] = Sha256::digest(data).into();
    let mut public: BCRYPT_KEY_HANDLE = null_mut();
    unsafe {
        if BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, null_mut(), BCRYPT_ECCPUBLIC_BLOB, &mut public, blob.as_ptr(), blob.len() as u32, 0) != 0 {
            return false;
        }
        let is_right = BCryptVerifySignature(public, null(), hash.as_ptr(), 32, signature.as_ptr(), 64, 0) == 0;
        BCryptDestroyKey(public);
        is_right
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::files::hex;

    /// A key that is made for this and forgotten: its public half, and what puts a seal behind a program with it.
    fn a_key() -> (String, impl Fn(&[u8], &[u8]) -> Vec<u8>) {
        unsafe {
            let mut key: BCRYPT_KEY_HANDLE = null_mut();
            assert_eq!(BCryptGenerateKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, &mut key, 256, 0) | BCryptFinalizeKeyPair(key, 0), 0);
            let (mut public, mut n) = ([0u8; 72], 0);
            assert_eq!(BCryptExportKey(key, null_mut(), BCRYPT_ECCPUBLIC_BLOB, public.as_mut_ptr(), 72, &mut n, 0), 0);
            let seals = move |program: &[u8], version: &[u8]| {
                let mut all = [program, version, &vec![0; 16 - version.len()]].concat();
                let (hash, mut signature): ([u8; 32], _) = (Sha256::digest(&all).into(), [0u8; 64]);
                assert_eq!(BCryptSignHash(key, null(), hash.as_ptr(), 32, signature.as_mut_ptr(), 64, &mut n.clone(), 0), 0);
                all.extend(signature.iter().chain(&MARK));
                all
            };
            (hex(&public[8..]), seals)
        }
    }

    #[test]
    fn only_a_whole_one_with_the_right_seal() {
        let ((key, seals), (another, _)) = (a_key(), a_key());
        let program = b"MZ, and what a program has".to_vec();
        let sealed = seals(&program, b"0.3.0");
        assert_eq!(judged(&sealed, &key), Ok(Version([0, 3, 0])));
        assert!(is_sealed(&sealed) && !is_sealed(&program));
        // Another key: also the one that counts.
        assert!(judged(&sealed, &another).is_err() && is_ours(&sealed).is_err());
        // One bit of it, wherever that is.
        for at in 0..sealed.len() {
            let mut other = sealed.clone();
            other[at] ^= 1;
            assert!(judged(&other, &key).is_err(), "{at}");
        }
        // Something is missing, something is there twice, or it is something else.
        for n in 0..sealed.len() {
            assert!(judged(&sealed[..n], &key).is_err() && judged(&sealed[sealed.len() - n..], &key).is_err(), "{n}");
        }
        for other in [&[&sealed[..], &sealed[sealed.len() - 96..]].concat()[..], &[&sealed[..], b"\0"].concat(), &[0; 96], &[&[0; 80][..], &MARK].concat(), b"<!doctype html>"] {
            assert!(judged(other, &key).is_err());
        }
        assert!(judged(&sealed, "").is_err() && judged(&sealed, &key[2..]).is_err());
        // Signed by us, but no version.
        for version in [&b""[..], b"0.3", b"v0.3.0", b"0.3.0 ", b"\00.3.0", b"0.3.0\n", "0.3.\u{663}".as_bytes()] {
            assert!(judged(&seals(&program, version), &key).is_err(), "{version:?}");
        }
        assert_eq!(judged(&seals(b"", b"65535.10.27"), &key), Ok(Version([65535, 10, 27])));
    }

    /// What everything else hangs on, and what nobody may change by chance.
    #[test]
    fn what_is_agreed_with_every_program_that_is_out_there() {
        assert_eq!((FILE, &MARK), ("H3VR2-Coop-Installer.exe", b"H3VR2-CO-OP-SEAL"));
        assert!(KEY.len() == 128 && KEY.bytes().all(|b| b.is_ascii_hexdigit()));
        assert!(REPOSITORY.starts_with("https://github.com/") && REPOSITORY.split('/').count() == 5 && !REPOSITORY.ends_with(".git"));
        assert_eq!(mine().to_string(), env!("CARGO_PKG_VERSION"));
    }
}
