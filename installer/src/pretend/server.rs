//! Tailscale's server, as it is, and with whatever a story wants to be wrong with it.

use super::apk;
use crate::files::sha256_of;
use crate::tailscale::Get;
use std::fs;
use std::sync::atomic::Ordering;

/// What it has as its newest version.
pub const NEWEST: &str = "1.106.7";

#[derive(Clone)]
pub struct Server {
    pub list: String,
    pub sum: String,
    pub apk: Vec<u8>,
}

impl Server {
    /// Everything as it should be, with this version as the newest one.
    pub fn of(version: &str) -> Self {
        Self::with(version, apk::tailscale(version))
    }

    pub fn with(version: &str, apk: Vec<u8>) -> Self {
        // The version at the top is not that of the app for Android.
        let list = format!(r#"{{"Version": "1.106.6", "APKs": {{"universal": "tailscale-android-universal-{version}.apk"}}, "APKsVersion": "{version}"}}"#);
        Server { list, sum: sha256_of(&apk), apk }
    }

    pub fn opens(self) -> Box<Get> {
        Box::new(move |name, to, most, size, _| {
            let is_apk = name.ends_with(".apk");
            let bytes = if name == "?mode=json" { self.list.as_bytes() } else if is_apk { &self.apk } else { self.sum.as_bytes() };
            size.store(bytes.len() as u64, Ordering::Relaxed);
            if bytes.len() as u64 > most { Err("more has come than there can be".into()) } else { fs::write(to, bytes).map_err(|e| e.to_string().into()) }
        })
    }
}
