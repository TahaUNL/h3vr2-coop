//! Tailscale's app for the headset, for friends who play from different homes. It is not in the headset's store, so it comes from Tailscale's own server,
//! and it is always the newest one: a VPN has to be up to date.
//!
//! The SHA-256 that lies beside it there only says that it has arrived whole. Whose it is says its signature: every version carries the same certificate,
//! and that one stands in this program. So it takes a version that nobody here has seen yet, and nothing that somebody else has made. What is on the
//! headset already is never uninstalled, and he stays signed in.

use crate::apk::archive::Archive;
use crate::apk::{manifest, signature};
use crate::curl::{Curl, NotCome, tell_how_far};
use crate::exchange::clear;
use crate::files::{self, sha256_of, size_text};
use crate::headset::Headset;
use crate::paths::TAILSCALE_APK;
use crate::report::{Report, Step, Stop};
use crate::setup::Setup;
use crate::version::Version;
use serde::Serialize;
use std::borrow::Cow;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::thread::{self, JoinHandle};

pub const PACKAGE: &str = "com.tailscale.ipn";
const SERVER: &str = "https://pkgs.tailscale.com/stable/";
/// The SHA-256 of the certificate with which Tailscale signs its app, valid until 2050.
const CERTIFICATE: &str = "5cdb295551bfe1a087fed6acda07141c6c929fa7c29bd273a7092813acc434bf";
/// This one is known to run on a Quest 3. Whoever wanted to hand us an old one with a known hole does not get further back than here.
const OLDEST: Version = Version([1, 104, 7]);
const MOST: u64 = 300 << 20;
/// Only from this server: when it sends us elsewhere, that is an error.
const CURL: Curl = Curl { protocol: "=https", patience: 30, goes_on: false };

// All of this is read at the end, when everything else is done. There nothing can be begun again: "Done" closes the program, and the next time it offers Tailscale anew.
const NOT_FETCHED: &str = "Tailscale couldn't be downloaded, so it wasn't installed. When this PC is online, open this program again and choose \"Install again\". Or get it yourself from https://pkgs.tailscale.com/stable/";
const NOT_AS_EXPECTED: &str = "Tailscale's server didn't answer as expected, so Tailscale wasn't installed. You can get it yourself from https://pkgs.tailscale.com/stable/";
const NOT_WHOLE: &str = "Tailscale arrived damaged on this PC, so it wasn't installed. To try once more, open this program again and choose \"Install again\".";
const NOT_THEIRS: &str = "The newest Tailscale doesn't carry the signature that Tailscale has always used. This program can't tell whether it is genuine, so it wasn't installed. If tailscale.com says that the signature has changed, you can get the app yourself from https://pkgs.tailscale.com/stable/";
const FROM_ELSEWHERE: &str = "The Tailscale on your headset comes from another source, and Android doesn't let this one take its place. It stays as it is. Update it where you got it.";
const REFUSED: &str = "The headset didn't install Tailscale. What it says is under Details. To try once more, open this program again and choose \"Install again\".";

/// As an app says it of itself; behind the numbers there can be more ("1.106.7-t0123abcd").
fn of_an_app(name: &str) -> Option<Version> {
    Version::read(name.split(|c: char| !c.is_ascii_digit() && c != '.').next()?)
}

fn file_of(version: Version) -> String {
    format!("tailscale-android-universal-{version}.apk")
}

/// Fetches what has this name on the server into this file. An error when more than this many bytes come. As soon as the server says how many there are,
/// that stands in the number.
pub type Get = dyn Fn(&str, &Path, u64, &AtomicU64, &Report) -> Result<(), NotCome> + Send + Sync;

/// Tailscale's server, and what it has said since the program was opened.
pub struct Tailscale {
    get: Box<Get>,
    certificate: String,
    /// For files on their way.
    folder: PathBuf,
    asked: AtomicBool,
    newest: Mutex<Option<Version>>,
}

/// The box below "Install on this headset". Its text has one line there: some 50 letters.
#[derive(Serialize, PartialEq, Debug, Clone)]
pub struct Offer {
    pub title: String,
    pub text: String,
    /// The version that would come, if it is known by now.
    pub version: Option<String>,
}

/// Why it was not installed: the sentence for him, and the reason for the details.
struct No(Cow<'static, str>, Stop);

/// What he reads, and why it is so.
fn no(says: &'static str, why: impl Into<Stop>) -> No {
    No(says.into(), why.into())
}

impl From<NotCome> for No {
    fn from(why: NotCome) -> Self {
        match why {
            NotCome::There(words) => no(NOT_FETCHED, words),
            NotCome::Here(why) => why.into(),
        }
    }
}

/// Something on this PC, in the words that everybody reads who can press a button again.
impl From<Stop> for No {
    fn from(why: Stop) -> Self {
        let Stop::Say(says) = &why else { return no(NOT_FETCHED, why) };
        let says = says.replace(" and try again.", ".").replace(" Try again.", "");
        No(format!("Tailscale wasn't installed. {says} Then open this program again and choose \"Install again\".").into(), why)
    }
}

impl Tailscale {
    pub fn real(folder: PathBuf) -> Self {
        Self::new(folder, CERTIFICATE.into(), Box::new(|name, to, most, size, r| CURL.get(&format!("{SERVER}{name}"), to, most, size, r)))
    }

    pub fn new(folder: PathBuf, certificate: String, get: Box<Get>) -> Self {
        Tailscale { get, certificate, folder, asked: AtomicBool::new(false), newest: Mutex::new(None) }
    }

    /// Asks for the newest version, beside everything else, and once as long as the program is open.
    pub fn ask_once(self: &Arc<Self>) {
        if !self.asked.swap(true, Ordering::Relaxed) {
            let it = self.clone();
            thread::spawn(move || it.ask());
        }
    }

    pub fn ask(&self) {
        if let Ok(version) = self.look_it_up(&self.folder.join("tailscale-newest"), &Report::quiet()) {
            *self.newest.lock().unwrap() = Some(version);
        }
    }

    /// What can be offered to whoever has this version on his headset (`None`: he has none), if there is anything.
    pub fn offer(&self, there: Option<&str>) -> Option<Offer> {
        if !self.is_wanted(there) {
            return None;
        }
        let newest = self.newest.lock().unwrap().map(|v| v.to_string());
        let (title, text) = match (there.and_then(of_an_app), &newest) {
            (Some(has), Some(new)) => (format!("Update Tailscale to {new}"), format!("Your headset has {has}. You stay signed in.")),
            (_, Some(new)) => ("Install Tailscale too".into(), format!("To play from two homes. {new} from tailscale.com.")),
            _ => ("Install Tailscale too".into(), "To play from two homes. From tailscale.com.".into()),
        };
        Some(Offer { title, text, version: newest })
    }

    /// He has none, or one that is known to be older than the newest.
    fn is_wanted(&self, there: Option<&str>) -> bool {
        let Some(there) = there else { return true };
        matches!((of_an_app(there), *self.newest.lock().unwrap()), (Some(has), Some(new)) if has < new)
    }

    /// A few lines that the server has under this name.
    fn text(&self, name: &str, by_way_of: &Path, most: u64, r: &Report) -> Result<String, No> {
        let here = |e| NotCome::from(r.no(e, by_way_of));
        let come = fs::create_dir_all(&self.folder).map_err(here).and_then(|_| (self.get)(name, by_way_of, most, &AtomicU64::new(0), r)).and_then(|_| files::fresh(by_way_of).map_err(here));
        let _ = fs::remove_file(by_way_of);
        Ok(String::from_utf8_lossy(&come?).into_owned())
    }

    /// The newest version, as the server's list has it.
    fn look_it_up(&self, by_way_of: &Path, r: &Report) -> Result<Version, No> {
        let list: serde_json::Value = serde_json::from_str(&self.text("?mode=json", by_way_of, 1 << 20, r)?).map_err(|_| no(NOT_AS_EXPECTED, "the list of versions can't be read"))?;
        let (version, file) = (list["APKsVersion"].as_str(), list["APKs"]["universal"].as_str());
        match version.and_then(Version::read) {
            Some(v) if file == Some(&file_of(v)) && v >= OLDEST => Ok(v),
            _ => Err(no(NOT_AS_EXPECTED, format!("the list names {file:?} of version {version:?}"))),
        }
    }

    /// The app, whole and genuine, and these bytes and no others go onto the headset. A file of it that an earlier work has fetched is taken again.
    fn fetch(&self, to: &Path, size: &AtomicU64, r: &Report) -> Result<(Version, Vec<u8>), No> {
        let known = *self.newest.lock().unwrap();
        let version = match known {
            Some(v) => v,
            None => self.look_it_up(&to.with_extension("list"), r)?,
        };
        let sum = self.text(&format!("{}.sha256", file_of(version)), &to.with_extension("sum"), 200, r)?.trim().to_ascii_lowercase();
        if sum.len() != 64 || !sum.bytes().all(|b| b.is_ascii_hexdigit()) {
            return Err(no(NOT_AS_EXPECTED, "what should be a SHA-256 is none"));
        }
        let mut apk = files::fresh(to).unwrap_or_default();
        if sha256_of(&apk) != sum {
            (self.get)(&file_of(version), to, MOST, size, r)?;
            apk = files::fresh(to).map_err(|e| r.no(e, to))?;
            if sha256_of(&apk) != sum {
                return Err(no(NOT_WHOLE, "it doesn't have the SHA-256 that the server says"));
            }
        }
        is_genuine(&apk, version, &self.certificate).map_err(|why| no(NOT_THEIRS, why))?;
        Ok((version, apk))
    }
}

/// Is this Tailscale's app of this version, and signed by them?
fn is_genuine(apk: &[u8], version: Version, certificate: &str) -> Result<(), String> {
    let signer = sha256_of(&signature::signer(apk)?);
    if signer != certificate {
        return Err(format!("it is signed with the certificate {signer}"));
    }
    let app = manifest::identity(&Archive::new(apk)?.unpacked("AndroidManifest.xml")?).ok_or("it doesn't say what it is")?;
    if app.package == PACKAGE && app.version.as_deref().and_then(of_an_app) == Some(version) { Ok(()) } else { Err(format!("it is {} {:?}", app.package, app.version)) }
}

/// It comes beside the rest of the work. Whoever ends the work ends this with it.
pub struct Fetching {
    thread: Option<JoinHandle<Result<(Version, Vec<u8>), No>>>,
    own: Report,
    file: PathBuf,
    size: Arc<AtomicU64>,
    is_update: bool,
}

impl Fetching {
    /// Nothing when he has the newest one already.
    pub fn begin(setup: &Setup, there: Option<&str>) -> Option<Self> {
        let it = setup.tailscale.clone();
        if !it.is_wanted(there) {
            return None;
        }
        let (own, file, size) = (Report::quiet(), it.folder.join("tailscale.apk"), Arc::<AtomicU64>::default());
        let (r, to, all) = (own.clone(), file.clone(), size.clone());
        let thread = thread::spawn(move || it.fetch(&to, &all, &r).inspect_err(|_| _ = fs::remove_file(&to)));
        Some(Fetching { thread: Some(thread), own, file, size, is_update: there.is_some() })
    }

    pub fn step(&self) -> Step {
        if self.is_update { Step("tailscale", "Update Tailscale", 15.0) } else { Step("tailscale", "Install Tailscale", 15.0) }
    }

    /// How things stand as long as this has not come to its end.
    pub fn standing(&self) -> &'static str {
        if self.is_update { "The mod is installed and you can play. Only Tailscale isn't updated yet." } else { "The mod is installed and you can play. Only Tailscale isn't on the headset yet." }
    }

    fn wait(&mut self, r: &Report) -> Result<(Version, Vec<u8>), No> {
        let thread = self.thread.take().expect("nobody has waited for it yet");
        tell_how_far(&self.file, &self.size, || thread.is_finished(), r)?;
        thread.join().unwrap_or_else(|_| Err(no(NOT_FETCHED, "the download has broken off")))
    }
}

impl Drop for Fetching {
    fn drop(&mut self) {
        self.own.stop();
    }
}

/// Puts it onto the headset at the end of the work. What goes wrong with it does not undo the rest. Returns what he does next.
pub fn install(h: &Headset, mut fetching: Fetching, r: &Report) -> Result<Vec<String>, Stop> {
    r.step("tailscale", if fetching.is_update { "Updating Tailscale" } else { "Installing Tailscale" })?;
    let come = fetching.wait(r);
    let put = |(version, apk): (Version, Vec<u8>)| {
        r.line(format!("{}, {} from pkgs.tailscale.com", file_of(version), size_text(apk.len() as u64)));
        let come = h.put(&[(&apk, TAILSCALE_APK)], &mut r.no_meter()).and_then(|_| h.install_or_update(TAILSCALE_APK));
        let _ = clear(h);
        match come.map_err(|why| no(REFUSED, why))? {
            Ok(()) => Ok(version),
            Err(words) if words.contains("UPDATE_INCOMPATIBLE") || words.contains("signatures do not match") => Err(no(FROM_ELSEWHERE, words)),
            Err(words) => Err(no(REFUSED, words)),
        }
    };
    let next = match come.and_then(put) {
        Err(No(_, Stop::Cancelled)) => return Err(Stop::Cancelled),
        Err(No(says, why)) => {
            if let Stop::Say(why) | Stop::Final(why) = why {
                r.line(format!("Tailscale: {why}"));
            }
            r.careful("Tailscale was left out");
            r.end(if fetching.is_update { "Tailscale is as it was" } else { "Tailscale wasn't installed" });
            says
        }
        Ok(version) => {
            r.end(format!("Tailscale {version} is installed"));
            match fetching.is_update {
                true => "Open Tailscale once, under Unknown Sources in your library, and see that it is connected: an update ends the connection.",
                false => "Open Tailscale once, under Unknown Sources in your library, and sign in. Whoever hosts shares their headset with the others on Tailscale's website, under Machines.",
            }
            .into()
        }
    };
    Ok(vec![next.into_owned()])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::pretend::apk;

    #[test]
    fn versions() {
        assert_eq!(Version::read("1.106.7"), Some(Version([1, 106, 7])));
        for no in ["", "1.106", "1.106.7.1", "1.106.+7", "1.106.7-1", "../1.2.3", "1..3", " 1.2.3", "1.2.99999999999"] {
            assert_eq!(Version::read(no), None, "{no}");
        }
        assert_eq!(of_an_app("1.104.7-t0123abc-g4567"), Some(Version([1, 104, 7])));
        assert_eq!(of_an_app("unknown"), None);
        assert!(Version([1, 104, 7]) < Version([1, 106, 0]) && Version([1, 99, 9]) < Version([1, 104, 0]) && Version([1, 104, 7]) >= OLDEST);
        assert_eq!(file_of(Version([1, 106, 7])), "tailscale-android-universal-1.106.7.apk");
    }

    #[test]
    fn whose_app_it_is() {
        let (v, theirs) = (Version([1, 106, 7]), apk::tailscales_certificate());
        let is = |apk: &[u8]| is_genuine(apk, v, &theirs);
        assert_eq!(is(&apk::tailscale("1.106.7")), Ok(()));
        assert!(is(&apk::tailscale("1.106.6")).unwrap_err().contains("1.106.6"));
        assert!(is(&apk::tailscale_of_somebody_else("1.106.7")).unwrap_err().contains("certificate"));
        assert!(is(&apk::another_app_of_theirs("1.106.7")).unwrap_err().contains("com.example.other"));
        assert!(is(b"<html>").is_err());
        let mut other = apk::tailscale("1.106.7");
        let at = other.windows(11).position(|w| w == b"classes.dex").unwrap() + 40;
        other[at] ^= 1;
        assert!(is(&other).is_err());
    }

    /// TAILSCALE_APK: a real one, whose version stands in the name of its folder or in TAILSCALE_VERSION. It is only read.
    #[test]
    #[ignore = "only with TAILSCALE_APK and TAILSCALE_VERSION, a real app of Tailscale"]
    fn a_real_one() {
        let get = |name: &str| std::env::var(name).unwrap_or_else(|_| panic!("{name} is not set"));
        let (apk, version) = (fs::read(get("TAILSCALE_APK")).unwrap(), Version::read(&get("TAILSCALE_VERSION")).unwrap());
        println!("{:?}", manifest::identity(&Archive::new(&apk).unwrap().unpacked("AndroidManifest.xml").unwrap()));
        assert_eq!(is_genuine(&apk, version, CERTIFICATE), Ok(()));
    }

    /// Asks Tailscale's own server which version is the newest, and for the SHA-256 of that. The app itself is not fetched.
    #[test]
    #[ignore = "only with a way to the internet"]
    fn the_real_server() {
        let it = Tailscale::real(apk::folder().join(format!("server-{}", std::process::id())));
        let r = Report::new(|_| ());
        let version = it.look_it_up(&it.folder.join("list"), &r).map_err(|No(says, why)| format!("{says} {why:?}")).unwrap();
        let sum = it.text(&format!("{}.sha256", file_of(version)), &it.folder.join("sum"), 200, &r).map_err(|No(says, why)| format!("{says} {why:?}")).unwrap();
        println!("{version} {sum}");
        assert!(version >= OLDEST && sum.trim().len() == 64);
        fs::remove_dir_all(&it.folder).unwrap();
    }
}
