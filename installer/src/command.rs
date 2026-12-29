//! What adb is given, as it stands under Details: as it is run, and said before it is run. Which headset it is does not stand in it, and of the folders of
//! this PC only the name of the file.

use crate::headset::{end_mark, next_mark};
use crate::hide::without_long_numbers;
use std::ffi::OsStr;

/// A question about more files than this names the first ones and says how many there are. What changes something is always shown as a whole.
const MOST: usize = 3;
const FIRST: usize = 2;
const QUESTIONS: [&str; 4] = ["sha256sum", "stat", "ls", "find"];

/// A line for each. Several questions that go in one call are several here as well.
pub fn shown(arguments: &[&OsStr]) -> Vec<String> {
    let words: Vec<_> = arguments.iter().map(|a| a.to_string_lossy()).collect();
    let words: Vec<&str> = words.iter().map(|w| &w[..]).collect();
    let (device, rest) = match &words[..] {
        ["-s", device, rest @ ..] => (Some(*device), rest),
        all => (None, all),
    };
    let lines = match *rest {
        ["shell", line] => line.trim_end_matches(&end_mark()).split(&next_mark()).map(|one| format!("shell {}", of_the_shell(one))).collect(),
        ["pull", from, to] => vec![format!("pull {} {}", argument(from), argument(name_of(to)))],
        ["push", from, to] => vec![format!("push {} {}", argument(name_of(from)), argument(to))],
        _ => vec![rest.join(" ")],
    };
    let without_its_name = |line: String| device.map_or(line.clone(), |d| line.replace(d, "<headset>"));
    lines.into_iter().map(|line| without_long_numbers(&format!("adb {}", without_its_name(line)))).collect()
}

fn name_of(here: &str) -> &str {
    here.trim_end_matches(['\\', '/']).rsplit(['\\', '/']).next().unwrap_or(here)
}

fn argument(name: &str) -> String {
    if name.chars().all(says_itself) { name.into() } else { format!("\"{name}\"") }
}

/// Neither a shell nor somebody who reads it takes this for anything else.
fn says_itself(c: char) -> bool {
    c.is_ascii_alphanumeric() || "/._-~=+:".contains(c)
}

fn of_the_shell(line: &str) -> String {
    let words = split(line);
    words.split_inclusive(|w| w.ends_with(';') || *w == "&&").map(one_command).collect::<Vec<_>>().join(" ")
}

fn one_command(words: &[&str]) -> String {
    let is_name = |w: &str| w.trim_start_matches('\'').starts_with('/');
    let names = words.iter().filter(|w| is_name(w)).count();
    let is_long = QUESTIONS.contains(&words[0]) && names > MOST;
    let (mut all, mut seen) = (Vec::new(), 0);
    for word in words {
        seen += usize::from(is_name(word));
        if !is_long || !is_name(word) || seen <= FIRST {
            all.push(without_quotes(word));
        } else if seen == names {
            all.push(format!("\u{2026} and {} more{}", names - FIRST, if word.ends_with(';') { ";" } else { "" }));
        }
    }
    all.join(" ")
}

/// Every name goes to the headset in quotes. Here only those have them that need them.
fn without_quotes(word: &str) -> String {
    let (name, end) = word.strip_suffix(';').map_or((word, ""), |w| (w, ";"));
    match name.strip_prefix('\'').and_then(|n| n.strip_suffix('\'')) {
        Some(inside) if !inside.is_empty() && inside.chars().all(says_itself) => format!("{inside}{end}"),
        _ => word.into(),
    }
}

/// The words of a line, each as it stands there. A name in quotes is one, whatever is in it.
fn split(line: &str) -> Vec<&str> {
    let (mut words, mut from, mut in_quotes, mut is_escaped) = (Vec::new(), 0, false, false);
    for (at, c) in line.char_indices() {
        match c {
            _ if is_escaped => is_escaped = false,
            '\\' if !in_quotes => is_escaped = true,
            '\'' => in_quotes = !in_quotes,
            ' ' if !in_quotes => {
                words.push(&line[from..at]);
                from = at + 1;
            }
            _ => {}
        }
    }
    words.push(&line[from..]);
    words
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::headset::quoted;

    fn of(arguments: &[&str]) -> Vec<String> {
        shown(&arguments.iter().map(OsStr::new).collect::<Vec<_>>())
    }

    fn of_shell(line: &str) -> Vec<String> {
        of(&["-s", "192.168.0.9:5555", "shell", &format!("{line}{}", end_mark())])
    }

    #[test]
    fn as_it_is_run() {
        assert_eq!(of(&["devices"]), ["adb devices"]);
        assert_eq!(of(&["-s", "PRETEND0HEADSET", "logcat", "-d", "-v", "time"]), ["adb logcat -d -v time"]);
        assert_eq!(of_shell("pm install '/data/local/tmp/h3vr2-coop/modded.apk'"), ["adb shell pm install /data/local/tmp/h3vr2-coop/modded.apk"]);
        let line = format!("mkdir -p {} && cp {} {}", quoted("/data/a"), quoted("/sdcard/Ke\u{15f}'s one"), quoted("/data/a/b"));
        assert_eq!(of_shell(&line), [r"adb shell mkdir -p /data/a && cp '/sdcard/Keş'\''s one' /data/a/b"]);
        assert_eq!(of_shell("rm -rf '/a/off'; ls '/a/mods'"), ["adb shell rm -rf /a/off; ls /a/mods"]);
        assert_eq!(of_shell(&["pm path x", "cat /a; echo; find /b /c -type f"].join(&next_mark())), ["adb shell pm path x", "adb shell cat /a; echo; find /b /c -type f"]);
    }

    #[test]
    fn many_files() {
        let names: Vec<String> = (1..=5).map(|n| quoted(&format!("/a/{n} b"))).collect();
        assert_eq!(of_shell(&format!("stat -c '%s %n' {}", names.join(" "))), ["adb shell stat -c '%s %n' '/a/1 b' '/a/2 b' \u{2026} and 3 more"]);
        assert_eq!(of_shell(&format!("sha256sum {}; sync", names.join(" "))), ["adb shell sha256sum '/a/1 b' '/a/2 b' \u{2026} and 3 more; sync"]);
        assert_eq!(of_shell(&format!("find {} -type f", names.join(" "))), ["adb shell find '/a/1 b' '/a/2 b' \u{2026} and 3 more -type f"]);
        assert_eq!(of_shell(&format!("ls -d {}", names[..3].join(" "))), ["adb shell ls -d '/a/1 b' '/a/2 b' '/a/3 b'"]);
        // What goes is always named.
        assert_eq!(of_shell(&format!("rm -rf {}", names.join(" "))), [format!("adb shell rm -rf {}", names.join(" "))]);
    }

    #[test]
    fn nothing_about_him() {
        assert_eq!(of(&["-s", "PRETEND0HEADSET", "pull", "/sdcard/a/SaveData", r"C:\Users\Ada Lovelace\Documents\H3VR2 Co-op\Saves\2026-12-25 14.30.05.part"]), ["adb pull /sdcard/a/SaveData \"2026-12-25 14.30.05.part\""]);
        assert_eq!(of(&["-s", "PRETEND0HEADSET", "push", r"D:\Ada\x\modded.apk.new", "/data/x/PRETEND0HEADSET/modded.apk.new"]), ["adb push modded.apk.new /data/x/<headset>/modded.apk.new"]);
        assert_eq!(of_shell("ls '/sdcard/12345678901234567'"), ["adb shell ls /sdcard/***"]);
    }
}
