//! "Save logs": what this program has written down about itself at its last starts, the mod's own log files, and what the headset's log says about the game, in one ZIP file in his documents. It takes
//! what there is, with a headset or without one, and says in `about.txt` what is missing and why. What belongs to his account is taken out before, and so are the names of all players and where they can
//! be reached (`hide.rs`).

use crate::apk::archive::pack;
use crate::files;
use crate::game::PACKAGE;
use crate::headset::{Absent, Headset, STARTING};
use crate::hide::{Hider, Text};
use crate::job::Done;
use crate::look::{There, look};
use crate::own_log;
use crate::parts;
use crate::paths::LOGS;
use crate::people;
use crate::report::{Report, Step, Stop};
use crate::settings;
use crate::setup::Setup;
use crate::system;
use std::collections::BTreeSet;
use std::fs;
use std::path::PathBuf;

/// What he reads about the people in it. The second one when a name can still stand there, because nobody can say whether it is one or only the word.
const NOBODY_IS_IN_IT: &str = "No names and no addresses are in it, and nothing about your account.";
const A_NAME_CAN_BE_IN_IT: &str = "No addresses are in it, and nothing about your account. But a player's name can still be in it: it is very short, or a word that every log has.";

/// What the headset has. Where there is nothing it says why, in words that go on behind "aren't in it: ".
struct OfTheHeadset {
    model: String,
    there: Option<There>,
    of_the_mod: Result<Vec<(String, String)>, String>,
    of_the_game: Result<String, String>,
    /// What he does when he needs what is missing. Empty: that says the reason itself, or there is nothing to be done.
    advice: &'static str,
}

const CONNECT_IT: &str = " If they are needed too, connect the headset and save the logs once more.";
const WAIT_FOR_IT: &str = " If they are needed too, wait until it has started and save the logs once more.";

pub fn run(setup: &Setup, r: &Report) -> Result<Done, Stop> {
    r.plan(&[Step("read", "Collect the logs", 5.0), Step("hide", "Take out names, addresses and what belongs to your account", 2.0)]);
    r.step("read", "Collecting the logs")?;
    let own = own_log::of_the_last_starts(&setup.places.own_logs());
    let (headset, h) = match Headset::if_there(&setup.cable, r) {
        Ok(Ok(h)) => (of_the_headset(setup, &h, r)?, Some(h)),
        Ok(Err(absent)) => (OfTheHeadset::none(match absent {
            Absent::None => "no headset was connected",
            Absent::Asks => "the headset hasn't allowed this PC yet",
            Absent::Silent => "the headset didn't answer",
            Absent::Several => "more than one headset was connected",
        }), None),
        Err(Stop::Cancelled) => return Err(Stop::Cancelled),
        Err(e) => (OfTheHeadset::none(&why(e)?), None),
    };
    let (of_the_mod, of_the_game) = (headset.of_the_mod.as_deref().unwrap_or_default(), headset.of_the_game.as_deref().unwrap_or_default());
    if own.is_empty() && of_the_mod.is_empty() && of_the_game.is_empty() {
        return Err(Stop::last("There are no logs yet."));
    }
    let so_many = |n: usize, what: &str| format!("{n} {what}{}", if n == 1 { "" } else { "s" });
    r.end(format!("{} of this program, {} of the mod", so_many(own.len(), "log"), of_the_mod.len()));

    r.step("hide", "Taking out names, addresses and what belongs to your account")?;
    let missing = headset.missing();
    let there = headset.there.as_ref();
    let sum = |sha: Option<&String>| sha.cloned().unwrap_or_else(|| "none".into());
    let mut about = vec![format!("H3VR2 co-op, logs of {}", system::now()), format!("installer {}, mod in it {}", crate::release::mine(), parts::MOD_VERSION), format!("in it: {} of the installer, {} of the mod, {} of the headset's log about the game", so_many(own.len(), "start"), so_many(of_the_mod.len(), "file"), so_many(of_the_game.lines().count(), "line"))];
    about.extend(missing.iter().map(|m| format!("{m}.")));
    if let Some(there) = there {
        about.extend([
            format!("headset: {}", headset.model),
            format!("game: {}", there.game.as_ref().map_or("none".into(), |g| format!("{:?}, build {}, version {}", g.kind, g.edition.build.map_or("unknown".into(), |b| b.to_string()), g.edition.version.as_deref().unwrap_or("unknown")))),
            format!("mod on the headset: {}{}", sum(there.library.as_ref()), if there.off { ", switched off" } else { "" }),
            format!("loader on the headset: {}", sum(there.loader.as_ref())),
            format!("the game may read the mod's folder: {}", there.storage_is_allowed),
            "--- coop.cfg ---".into(),
        ]);
        let set = settings::without_names(there.settings.as_bytes());
        about.extend(if set.is_empty() { vec!["(nothing)".into()] } else { set });
    }
    let mut all = vec![("about.txt".to_string(), about.join("\n"))];
    all.extend(own.into_iter().map(|(name, text)| (format!("installer/{name}"), text)));
    if !of_the_game.is_empty() {
        all.push(("headset.log".into(), of_the_game.into()));
    }
    all.extend(of_the_mod.iter().cloned());
    // What the game has said stands in one of the files, between lines of the mod.
    let of_the_mod = |name: &str| -> fn(&str) -> bool {
        match name {
            "headset.log" => |line| parts(line).is_some_and(|(who, ..)| who == TAG),
            _ if name.starts_with("installer/") => |_| false,
            _ => |_| true,
        }
    };
    let known: Vec<String> = setup.log.names().into_iter().chain(there.map(|t| settings::people(t.settings.as_bytes())).unwrap_or_default()).collect();
    let words = people::words_of_the_mod().iter().cloned().chain(of_the_game.lines().filter_map(parts).map(|(who, ..)| who.to_string())).collect();
    let hider = Hider::for_all(&all.iter().map(|(name, text)| Text(text, of_the_mod(name))).collect::<Vec<_>>(), &known, &words);
    let without_its_number = |text: &str| h.as_ref().map_or_else(|| text.to_string(), |h| h.without_its_number(text));
    let mut all: Vec<(String, String)> = all.iter().map(|(name, text)| (name.clone(), hider.hide(&Text(&without_its_number(text), of_the_mod(name))))).collect();
    if all.iter().any(|(name, text)| hider.finds_something(&Text(text, of_the_mod(name)))) {
        return Err(Stop::last("A name, an address or something of your account is still in the logs, so no file was made."));
    }
    // Whoever is called like a word of the log: it stays where nobody can say which of the two is meant.
    let left = hider.left_alone(&all.iter().map(|(_, text)| &text[..]).collect::<Vec<_>>());
    if left > 0 {
        all[0].1 += &format!("\nnames that are short or words of the log as well, and are only taken out of the sentences that say them: {left}");
    }
    let zip = setup.places.logs().join(format!("H3VR2 co-op logs {}.zip", system::now()));
    let packed = pack(&all.iter().map(|(name, text)| (&name[..], text.as_bytes())).collect::<Vec<_>>(), &[]);
    files::write(&zip, &packed).map_err(|e| r.no(e, &zip))?;
    r.end(format!("Saved: {}", zip.display()));
    let mut next = vec!["Send this one file to whoever asked for it.".into(), if left == 0 { NOBODY_IS_IN_IT } else { A_NAME_CAN_BE_IN_IT }.into()];
    let last = missing.len();
    next.extend(missing.into_iter().zip(1..).map(|(m, n)| format!("{m}.{}", if n == last { headset.advice } else { "" })));
    Ok(Done { title: "The logs are in your documents".into(), next, open: Some("result"), result: Some(zip) })
}

impl OfTheHeadset {
    fn none(why: &str) -> Self {
        OfTheHeadset { model: String::new(), there: None, of_the_mod: Err(why.into()), of_the_game: Err(why.into()), advice: CONNECT_IT }
    }

    /// Each a sentence without its point.
    fn missing(&self) -> Vec<String> {
        match (&self.of_the_mod, &self.of_the_game) {
            (Err(one), Err(other)) if one == other => vec![format!("The logs of the mod and of the game aren't in it: {one}")],
            (one, other) => [one.as_ref().err().map(|why| format!("The logs of the mod aren't in it: {why}")), other.as_ref().err().map(|why| format!("The log of the game isn't in it: {why}"))].into_iter().flatten().collect(),
        }
    }
}

/// Something with the headset has failed. That is no reason to leave out everything else. Only when he has stopped it himself it is over.
fn why(e: Stop) -> Result<String, Stop> {
    match e {
        Stop::Cancelled => Err(Stop::Cancelled),
        Stop::Gone => Ok("the headset didn't answer any more".into()),
        Stop::Say(text) if text == STARTING => Ok("the headset was still starting".into()),
        Stop::Say(text) | Stop::Final(text) => Ok(format!("\"{}\"", text.trim_end_matches('.'))),
    }
}

fn of_the_headset(setup: &Setup, h: &Headset, r: &Report) -> Result<OfTheHeadset, Stop> {
    let (there, trouble, advice) = match look(h, setup) {
        Ok(there) => (Some(there), String::new(), ""),
        Err(e) => {
            let advice = match &e {
                Stop::Gone => CONNECT_IT,
                Stop::Say(text) if text == STARTING => WAIT_FOR_IT,
                _ => "",
            };
            (None, why(e)?, advice)
        }
    };
    if !trouble.is_empty() {
        r.careful(&trouble);
    }
    // Nobody could look: then nobody knows what the mod or the game has done, and only why.
    let none = |says: &str| if trouble.is_empty() { says.to_string() } else { trouble.clone() };
    let of_the_mod = match of_the_mod(setup, h, r) {
        Ok(all) if !all.is_empty() => Ok(all),
        Ok(_) if there.as_ref().is_some_and(|t| t.library.is_none()) => Err("the mod isn't on the headset".into()),
        Ok(_) => Err(none("the mod has written none yet")),
        Err(e) => Err(why(e)?),
    };
    let of_the_game = match h.log() {
        Ok(log) => Some(lines_of_the_game(&log).join("\n")).filter(|l| !l.is_empty()).ok_or_else(|| none("the headset has none. It forgets them soon, so save them right after the game was open")),
        Err(e) => Err(why(e)?),
    };
    Ok(OfTheHeadset { model: h.model.clone(), there, of_the_mod, of_the_game, advice })
}

/// So the mod calls itself in the headset's log.
const TAG: &str = "h3vr2-coop";

/// The files that the mod has written, each with its name.
fn of_the_mod(setup: &Setup, h: &Headset, r: &Report) -> Result<Vec<(String, String)>, Stop> {
    if h.files_below(LOGS)?.is_empty() {
        return Ok(Vec::new());
    }
    let here = setup.places.passing().join("coop-logs");
    let _ = fs::remove_dir_all(&here);
    let comes = || {
        fs::create_dir_all(&here).map_err(|e| r.no(e, &here))?;
        h.pull(LOGS, &here, &mut |_| ())?;
        let read = |f: PathBuf| match files::fresh(&here.join(&f)) {
            Ok(text) => Ok((format!("mod/{}", f.file_name().unwrap_or_default().to_string_lossy()), String::from_utf8_lossy(&text).into_owned())),
            Err(e) => Err(r.no(e, &here.join(&f))),
        };
        files::below(&here).map_err(|e| r.no(e, &here))?.into_iter().map(read).collect()
    };
    let all = comes();
    let _ = fs::remove_dir_all(&here);
    all
}

/// A line of the headset's log, such as "12-24 01:00:01.000 D/Unity   ( 4711): hello": who says it, the number of the process, and what is said.
fn parts(line: &str) -> Option<(&str, &str, &str)> {
    let said = line.splitn(3, ' ').nth(2)?.split_once('/')?.1;
    // There can be brackets in the name as well.
    said.match_indices('(').find_map(|(at, _)| {
        let (number, text) = said[at + 1..].split_once("):")?;
        let number = number.trim();
        (!number.is_empty() && number.bytes().all(|b| b.is_ascii_digit())).then(|| (said[..at].trim_end(), number, text))
    })
}

/// "Start proc 4711:com.rustltd.h3vr2/u0a200 for activity": the number of the process.
fn starts_the_game(text: &str) -> Option<&str> {
    let (number, what) = text.split_once("Start proc ")?.1.split_once(':')?;
    what.strip_prefix(PACKAGE)?.starts_with(['/', ':']).then_some(number)
}

/// Of the headset's log only what the game itself has said, and what Android says about it: that it starts, is ended, or has crashed.
fn lines_of_the_game(log: &str) -> Vec<&str> {
    // Only this game has these: they show a start whose own line has fallen out of the log already.
    let of_the_mod = |who: &str| who == TAG || who == "libmain - patched" || who.starts_with("scotland2|");
    let numbers: BTreeSet<&str> = log.lines().filter_map(parts).filter_map(|(who, number, text)| if of_the_mod(who) { Some(number) } else { starts_the_game(text) }).collect();
    let mut crash_is_ours = false;
    let is_ours = |line: &&str| match parts(line) {
        None => false,
        Some((_, number, _)) if numbers.contains(number) => true,
        Some(("ActivityManager" | "ActivityTaskManager" | "libprocessgroup" | "lowmemorykiller" | "Zygote", _, text)) => text.contains(PACKAGE),
        Some(("DEBUG" | "crash_dump64" | "tombstoned", _, text)) => {
            if text.contains(">>> ") {
                crash_is_ours = text.contains(PACKAGE);
            }
            crash_is_ours
        }
        Some(_) => false,
    };
    log.lines().filter(is_ours).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    const LOG: &str = "\
12-24 01:00:00.000 I/ActivityManager(  100): Start proc 4711:com.rustltd.h3vr2/u0a200 for activity
12-24 01:00:01.000 D/Unity   ( 4711): [Platform] UserID=1234567890 Nonce=abcdefgh, DisplayName: \"Quiet_Otter\"
12-24 01:00:02.000 I/h3vr2-coop( 4711): started
12-24 01:00:02.500 I/h3vr2-coop( 4600): an earlier start, whose first line is gone
12-24 01:00:03.000 I/Other   ( 9999): UserID=5555555
12-24 01:00:04.000 F/DEBUG   ( 5000): pid: 1, tid: 1, name: x  >>> com.other.app <<<
12-24 01:00:04.100 F/DEBUG   ( 5000): not ours
12-24 01:00:05.000 F/DEBUG   ( 5001): pid: 4711, tid: 1, name: x  >>> com.rustltd.h3vr2 <<<
12-24 01:00:05.100 F/DEBUG   ( 5001): signal 11
12-24 01:00:06.000 D/Unity   ( 4711): hello quiet_otter, {\"userId\":\"1234567890\"} mail=me@example.com x@example.org UserName=null";

    #[test]
    fn only_what_the_game_has_said() {
        let lines = lines_of_the_game(LOG);
        assert_eq!(lines.len(), 7, "{lines:#?}");
        assert!(!lines.iter().any(|l| l.contains("5555555") || l.contains("not ours") || l.contains("com.other.app")));
        assert!(lines_of_the_game("12-24 01:00:03.000 I/Other   ( 9999): UserID=5555555\n--------- beginning of crash\n\n").is_empty());
        assert_eq!(parts("12-24 01:00:02.000 I/a (b) c( 47): x (1): y"), Some(("a (b) c", "47", " x (1): y")));
        assert_eq!(starts_the_game(" Start proc 4711:com.rustltd.h3vr2.other/u0a200 for activity"), None);
    }
}
