//! The curl that Windows brings along. Everything that comes over the network comes through it.

use crate::files;
use crate::process::{self, Answer};
use crate::report::{Report, Stop};
use crate::system::windows;
use std::ffi::OsStr;
use std::fs;
use std::io::{Error, ErrorKind};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::thread;
use std::time::Duration;

pub struct Curl {
    /// "=https": that and nothing else.
    pub protocol: &'static str,
    /// So many seconds may pass in which nothing comes.
    pub patience: u32,
    /// The server may send us to another one. Otherwise that is an error.
    pub goes_on: bool,
}

/// Why something has not come.
#[derive(Debug)]
pub enum NotCome {
    /// The network, or whoever is at the other end. In curl's own words, for the details.
    There(String),
    /// This PC: it could not be kept here. Or he has stopped it. This he reads as it stands.
    Here(Stop),
}

impl<T: Into<String>> From<T> for NotCome {
    fn from(words: T) -> Self {
        NotCome::There(words.into())
    }
}

impl From<Stop> for NotCome {
    fn from(why: Stop) -> Self {
        NotCome::Here(why)
    }
}

impl Curl {
    /// What every call has. Behind an antivirus that reads along there is nobody who could say whether the certificate of the server has been revoked, so
    /// that is not asked. What counts is the signature of what comes.
    fn arguments(&self) -> Vec<&str> {
        // The first one: whatever he has set for his own curl does not count.
        vec!["--disable", "--silent", "--show-error", "--proto", self.protocol, "--ssl-no-revoke", "--connect-timeout", "20"]
    }

    /// Fetches what is at this address into this file. An error when more than this many bytes come. As soon as the server says how many there are, that stands
    /// in the number.
    pub fn get(&self, address: &str, to: &Path, most: u64, size: &AtomicU64, r: &Report) -> Result<(), NotCome> {
        let heads = to.with_extension("heads");
        // It runs in the folder and hears only the names of the files: it does not understand every letter that a folder on this PC can have.
        let file = |p: &Path| p.file_name().unwrap_or_default().to_string_lossy().into_owned();
        let (folder, heads_file, to_file) = (to.parent().unwrap_or(to), file(&heads), file(to));
        let (patience, limit) = (self.patience.to_string(), most.to_string());
        let mut arguments = self.arguments();
        if self.goes_on {
            arguments.extend(["--location", "--max-redirs", "5", "--proto-redir", self.protocol]);
        }
        arguments.extend(["--fail", "--retry", "1", "--speed-limit", "1000", "--speed-time", &patience, "--max-filesize", &limit]);
        arguments.extend(["--dump-header", &heads_file, "--output", &to_file, "--write-out", "%{http_code}", address]);
        let is_too_much = || fs::metadata(to).is_ok_and(|m| m.len() > most);
        let come = process::run_in(folder, &curl(), &arguments.iter().map(OsStr::new).collect::<Vec<_>>(), &mut || {
            if size.load(Ordering::Relaxed) == 0 {
                size.store(length_in(&fs::read_to_string(&heads).unwrap_or_default()), Ordering::Relaxed);
            }
            if is_too_much() { Err(Stop::Cancelled) } else { r.go_on() }
        });
        let _ = fs::remove_file(&heads);
        // An older curl hears of too many bytes only when the server has said it before.
        if is_too_much() {
            return Err("more has come than there can be".into());
        }
        let a = come?;
        if a.ok && a.out.trim() == "200" {
            return Ok(());
        }
        let words = complaint(&a);
        // 23: it has come, and could not be written.
        if !words.contains("(23)") {
            return Err(words.into());
        }
        let missing = size.load(Ordering::Relaxed).saturating_sub(fs::metadata(to).map_or(0, |m| m.len()));
        Err(r.no(not_written(files::disk(folder).free, missing), to).into())
    }

    /// To which address the server sends whoever asks for this one. Nobody goes there.
    pub fn leads_to(&self, address: &str, r: &Report) -> Result<String, Stop> {
        let mut arguments = self.arguments();
        arguments.extend(["--head", "--max-time", "30", "--output", "NUL", "--write-out", "%{http_code} %{redirect_url}", address]);
        let a = process::run(&curl(), &arguments.iter().map(OsStr::new).collect::<Vec<_>>(), &mut || r.go_on())?;
        match a.out.trim().split_once(' ') {
            Some((code, to)) if a.ok && code.starts_with('3') => Ok(to.into()),
            _ => Err(complaint(&a).into()),
        }
    }
}

/// What curl says of itself, "curl: (6) Could not resolve host"; or the number of the answer that has come.
fn complaint(a: &Answer) -> String {
    let says = a.err.trim();
    if says.is_empty() { format!("it answers {}", a.out.trim()) } else { says.into() }
}

/// Curl does not say why. If there is no room for what is missing, that is it: what has come so far still lies there. Else somebody does not let it.
fn not_written(free: Option<u64>, missing: u64) -> Error {
    if free.is_some_and(|free| free < missing.max(1 << 20)) { ErrorKind::StorageFull.into() } else { Error::from_raw_os_error(5) }
}

fn curl() -> PathBuf {
    windows().join(r"System32\curl.exe")
}

/// How many bytes the server says that there are; when there were several, the last one. 0: it has not said it, or not yet.
fn length_in(heads: &str) -> u64 {
    let is_it = |l: &str| l.split_once(':').filter(|(name, _)| name.eq_ignore_ascii_case("content-length")).and_then(|(_, n)| n.trim().parse().ok());
    heads.lines().rev().find_map(is_it).unwrap_or(0)
}

/// Tells how much of this file is here, until it has come. An error when the work is to stop.
pub fn tell_how_far(file: &Path, size: &AtomicU64, has_come: impl Fn() -> bool, r: &Report) -> Result<(), Stop> {
    let mut meter = None;
    while !has_come() {
        r.go_on()?;
        let all = size.load(Ordering::Relaxed);
        if all > 0 {
            let _ = meter.get_or_insert_with(|| r.meter(all)).set(fs::metadata(file).map_or(0, |m| m.len()));
        }
        thread::sleep(Duration::from_millis(50));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::files;
    use crate::pretend::apk;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    const HERE: Curl = Curl { protocol: "=http", patience: 1, goes_on: false };

    #[test]
    fn how_long_it_is() {
        assert_eq!(length_in("HTTP/1.1 200 OK\r\nContent-Length: 107919953\r\nX: 1\r\n\r\n"), 107_919_953);
        assert_eq!(length_in("HTTP/1.1 500 no\r\ncontent-length: 5\r\n\r\nHTTP/2 200\r\ncontent-length: 7\r\n\r\n"), 7);
        assert_eq!(length_in("HTTP/1.1 200 OK\r\n"), 0);
    }

    /// Somebody at the other end who says this, word for word, and then hangs up or says nothing more.
    fn server(says: impl Into<Vec<u8>>, then_goes: bool) -> String {
        let (listener, says) = (TcpListener::bind("127.0.0.1:0").unwrap(), says.into());
        let address = format!("http://{}/stable/x.apk", listener.local_addr().unwrap());
        thread::spawn(move || {
            let mut open = Vec::new();
            for mut s in listener.incoming().flatten() {
                let _ = s.read(&mut [0; 4096]);
                let _ = s.write_all(&says);
                if !then_goes {
                    open.push(s);
                }
            }
        });
        address
    }

    /// The real curl of Windows, in a folder whose name it cannot read.
    #[test]
    fn everything_that_a_server_can_do() {
        let folder = apk::folder().join(format!("curl-{} Çağrı ŞENGÜN ığ", std::process::id()));
        fs::create_dir_all(&folder).unwrap();
        let to = folder.join("file.apk");
        let gets = |curl: Curl, says: &[u8], then_goes: bool, most: u64| {
            let come = curl.get(&server(says, then_goes), &to, most, &AtomicU64::new(0), &Report::new(|_| ()));
            let bytes = fs::read(&to).unwrap_or_default();
            let _ = fs::remove_file(&to);
            assert_eq!(files::below(&folder).unwrap(), Vec::<PathBuf>::new(), "something is left behind");
            come.map(|_| bytes)
        };
        assert_eq!(gets(HERE, b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello", true, 100).unwrap(), b"hello");
        // More than it has said: what is too much does not count.
        assert_eq!(gets(HERE, b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello and more", true, 100).unwrap(), b"hello");
        for (says, then_goes, most) in [
            (&b"HTTP/1.1 404 Not Found\r\nContent-Length: 2\r\nConnection: close\r\n\r\nno"[..], true, 100),
            (b"HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:9/other\r\nContent-Length: 2\r\nConnection: close\r\n\r\nno", true, 100),
            // It stops in the middle: it hangs up, or it says nothing any more.
            (b"HTTP/1.1 200 OK\r\nContent-Length: 50\r\nConnection: close\r\n\r\nhalf", true, 100),
            (b"HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nhalf", false, 100),
            // More than there can be, whether it says so or not.
            (b"HTTP/1.1 200 OK\r\nContent-Length: 500\r\nConnection: close\r\n\r\nhello", true, 100),
            (b"HTTP/1.1 200 OK\r\nConnection: close\r\n\r\nhello, this has no end", true, 10),
            (b"no HTTP at all", true, 100),
        ] {
            assert!(gets(HERE, says, then_goes, most).is_err(), "{}", String::from_utf8_lossy(says));
        }
        // One that sends us on: only whoever may goes there, and only over the protocol that is meant.
        let there = server(*b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nthere", true);
        let sends = |to: &str| format!("HTTP/1.1 302 Found\r\nLocation: {to}\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").into_bytes();
        assert_eq!(gets(Curl { goes_on: true, ..HERE }, &sends(&there), true, 100).unwrap(), b"there");
        assert!(gets(HERE, &sends(&there), true, 100).is_err());
        assert!(gets(Curl { goes_on: true, ..HERE }, &sends(&there.replace("http:", "ftp:")), true, 100).is_err());
        // Nobody is there; and only the protocol that is meant.
        let (r, n) = (Report::new(|_| ()), AtomicU64::new(0));
        assert!(HERE.get("http://127.0.0.1:9/x", &to, 9, &n, &r).is_err());
        assert!(Curl { protocol: "=https", ..HERE }.get(&server(*b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", true), &to, 9, &n, &r).is_err());
        // He stops it.
        r.stop();
        let begun = std::time::Instant::now();
        assert!(matches!(Curl { patience: 30, ..HERE }.get(&server(*b"", false), &to, 9, &n, &r), Err(NotCome::Here(Stop::Cancelled))));
        assert!(begun.elapsed() < Duration::from_secs(5));
        fs::remove_dir_all(&folder).unwrap();
    }

    /// It comes, and Windows does not let it be written. Whose fault it is not: that of the network.
    #[test]
    fn it_can_not_be_kept() {
        let folder = apk::folder().join(format!("curl-kept-{}", std::process::id()));
        let to = folder.join("file.apk");
        fs::create_dir_all(&to).unwrap(); // a folder has its name
        let address = server(*b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello", true);
        let come = HERE.get(&address, &to, 100, &AtomicU64::new(0), &Report::quiet());
        let NotCome::Here(Stop::Say(says)) = come.unwrap_err() else { panic!("it is said to be the network") };
        assert!(says.starts_with("Windows doesn't let this program use ") && says.contains("file.apk"), "{says}");
        fs::remove_dir_all(&folder).unwrap();
        for (free, missing, is_full) in [(Some(0), 0, true), (Some(5 << 20), 14 << 20, true), (Some(20 << 20), 14 << 20, false), (Some(1 << 30), 0, false), (None, 14 << 20, false)] {
            assert_eq!(not_written(free, missing).kind() == ErrorKind::StorageFull, is_full, "{free:?} {missing}");
        }
    }

    #[test]
    fn where_an_address_leads_to() {
        let r = Report::new(|_| ());
        let asks = |says: &str| Curl { goes_on: true, ..HERE }.leads_to(&server(says, true), &r);
        // One that would answer, and nobody goes there.
        let next = server(*b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", true);
        assert_eq!(asks(&format!("HTTP/1.1 302 Found\r\nLocation: {next}\r\n\r\n")).unwrap(), next);
        for no in ["HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", "HTTP/1.1 500 no\r\n\r\n", "no HTTP at all"] {
            assert!(asks(no).is_err(), "{no}");
        }
        assert!(HERE.leads_to("http://127.0.0.1:9/x", &r).is_err());
    }
}
