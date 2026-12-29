//! What the tool writes only into its log, while it goes on as if nothing had been: that the rest of the APK does not come, and that Meta has blocked the
//! account, or wants a pause, when it was a request that it can do without. After either of them it would go on asking.

use super::words::{GIVES_UP, Means, meaning};
use std::fs;
use std::path::{Path, PathBuf};

/// From when this is made on: what stood there before belongs to an earlier start.
pub struct Log {
    folder: PathBuf,
    before: Vec<(PathBuf, String)>,
}

impl Log {
    pub fn from_now_on(account: &Path) -> Self {
        let folder = account.join("logs");
        Log { before: that_count(&folder), folder }
    }

    /// Each in a line of its own. Empty: nothing of that kind.
    pub fn says(&self) -> String {
        that_count(&self.folder).iter().filter(|line| !self.before.contains(line)).map(|(_, line)| format!("{line}\n")).collect()
    }
}

/// The lines that count, and in which of the logs they stand.
fn that_count(folder: &Path) -> Vec<(PathBuf, String)> {
    let logs = fs::read_dir(folder).into_iter().flatten().flatten().map(|e| e.path());
    logs.flat_map(|log| {
        let text = fs::read(&log).map(|b| String::from_utf8_lossy(&b).into_owned()).unwrap_or_default();
        // A line without an end is still being written.
        text.split_inclusive('\n').filter(|l| l.ends_with('\n')).filter_map(what_counts).map(|line| (log.clone(), line)).collect::<Vec<_>>()
    })
    .collect()
}

/// Behind the time, and what else stands before it.
fn what_counts(line: &str) -> Option<String> {
    let gives_up = line.find(GIVES_UP[0]).filter(|_| line.contains(GIVES_UP[1]));
    let from = gives_up.or_else(|| matches!(meaning(line, true), Means::Blocked | Means::Pause).then(|| line.find("] ").map_or(0, |at| at + 2)))?;
    Some(line[from..].trim().into())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_lines_that_count() {
        for (line, counts) in [
            ("  1.5 77 W [downloads] Meta's file server stops sending the APK at byte 5 of 9 every time: Network transfer failed (x)\r\n", Some("Meta's file server stops sending the APK at byte 5 of 9 every time: Network transfer failed (x)")),
            ("  1.5 77 W [downloads] Meta's file server stops for a moment\n", None),
            ("  1.5 77 W [meta] Trial grants are unavailable; the ones known before stay: x failed (HTTP 403 OAuthException code 368 subcode 1357031)\n", Some("Trial grants are unavailable; the ones known before stay: x failed (HTTP 403 OAuthException code 368 subcode 1357031)")),
            // With HTTP's own 429 the tool writes no number.
            ("  1.5 77 W [meta] Trial grants are unavailable; the ones known before stay: Meta is limiting requests. Wait a while, then try again.\n", Some("Trial grants are unavailable; the ones known before stay: Meta is limiting requests. Wait a while, then try again.")),
            ("x failed (HTTP 400 OAuthException code 17)\n", Some("x failed (HTTP 400 OAuthException code 17)")),
            ("  1.5 77 W [meta] x failed (HTTP 400 OAuthException code 100)\n", None),
            ("  1.5 77 I [meta] Listed 98 Quest titles from the headset library query; complete=true\n", None),
        ] {
            assert_eq!(what_counts(line).as_deref(), counts, "{line}");
        }
        let account = std::env::temp_dir().join(format!("h3vr2-coop-log-{}", std::process::id()));
        let write = |name: &str, text: &str| crate::files::write(&account.join("logs").join(name), text.as_bytes()).unwrap();
        write("a.log", "[x] of before (HTTP 403 code 368)\n");
        let log = Log::from_now_on(&account);
        assert_eq!(log.says(), "");
        write("b.log", "[x] of now (HTTP 403 code 368)\n[x] not whole yet (HTTP 403 code 4)");
        assert_eq!(log.says(), "of now (HTTP 403 code 368)\n");
        fs::remove_dir_all(account).unwrap();
    }
}
