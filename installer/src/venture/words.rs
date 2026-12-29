//! What the tool says, and what that means for the player.
//!
//! Venture writes "sign in again" behind nearly every refusal. Here nobody is told that after a sign-in that Meta has just taken: then nothing is wrong
//! with it, and the refusal is about something else.

use crate::files::size_text;
use crate::game::{APP, APP_BUILD, BUILD, VERSION};
use crate::hide::{Hider, Text};
use crate::report::Stop;
use std::path::Path;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Means {
    /// A clear no: nothing more is asked, and nobody is told to try once more.
    Refused,
    /// The same, and it is the account that Meta has blocked for a while.
    Blocked,
    /// Too many requests. The account is good, and later the same is allowed.
    Pause,
    Connection,
    /// The clock of the PC is wrong, or something stands between it and Meta.
    NotSafe,
    /// The page was open for too long.
    TooOld,
    /// An answer that belongs to another page. It goes on waiting.
    NotOurs,
    /// Meta does not give this build to this account.
    NotHandedOut,
    /// The sign-in itself was refused.
    NotAccepted,
    NotOwned,
    Disk,
    /// It has not said a word: it could not run, or somebody has ended it.
    Nothing,
    Unknown,
}

use Means::*;

/// In this order: the first one that stands there counts. Whoever is offline must not read that he does not own the game.
const WORDS: [(Means, &[&str]); 11] = [
    (Pause, &["Meta is limiting requests", "(HTTP 429)"]),
    (Connection, &["Network transfer failed (", "Connection timed out.", "File is incomplete.", "(HTTP 5"]),
    (NotSafe, &["The secure connection could not be verified"]),
    (TooOld, &["Sign-in expired"]),
    (NotOurs, &NOT_OURS),
    // A 404 from the file server is a no. Anywhere else it is only something that nobody knows.
    (NotHandedOut, &["to this account (HTTP 404)", "has no version"]),
    (NotAccepted, &["File server refused the transfer", "(HTTP 401)", "(HTTP 403)", "returned an error page", "Try signing in again."]),
    // Why stands in the brackets behind it, and when it was the connection that has been found by now. What comes after them says nothing about owning.
    (Unknown, &["could not refresh the Meta library"]),
    (NotOwned, &["No game matches", "No signed-in account owns", "did not confirm ownership", "does not own this game"]),
    (Connection, &["stops sending this version at"]),
    (
        Disk,
        &[
            "Not enough free space",
            "Could not access the download folder",
            "Could not write download",
            "Could not write to the games folder",
            "Could not save local file",
            "Could not replace local file",
            "Could not access local files",
            "Could not save download queue",
            "Could not lock Venture account data",
        ],
    ),
];

/// The two sentences after which it goes on waiting for the right answer.
pub const NOT_OURS: [&str; 2] = ["That address is from an earlier sign-in", "That has no oculus:// address"];

/// Its answer when nobody is signed in any more.
pub const NOBODY: &str = "No account matches";

/// The connection has not even begun, so nobody was asked for anything.
const NOT_BEGUN: [&str; 3] = ["Could not resolve hostname", "Could not connect to server", "SSL connect error"];
/// Nobody has answered. That can be Meta itself, so it says something only when Windows has no internet, either.
const NO_ANSWER: &str = "Connection timed out.";
/// And this says nobody but this program: the tool hangs.
pub const HANGS: &str = "nothing has come for ten minutes";
/// For these the tool does not wait: somebody has answered, only not as he should.
const ENDS_AT_ONCE: [&str; 3] = ["Transferred a partial file", "(HTTP 5", "The secure connection could not be verified"];

/// `is_there`: Windows says that there is internet.
pub fn has_reached_nobody(text: &str, is_there: bool) -> bool {
    NOT_BEGUN.iter().any(|w| text.contains(w)) || !is_there && [NO_ANSWER, HANGS].iter().any(|w| text.contains(w))
}

pub fn has_ended_at_once(text: &str) -> bool {
    ENDS_AT_ONCE.iter().any(|w| text.contains(w))
}

/// It says this only into its log, and goes on.
pub const GIVES_UP: [&str; 2] = ["Meta's file server stops ", " every time: "];

#[cfg(test)]
pub fn all() -> impl Iterator<Item = &'static str> {
    WORDS.iter().flat_map(|(_, words)| words.iter().copied()).chain([NOBODY, NO_ANSWER]).chain(NOT_BEGUN).chain(ENDS_AT_ONCE).chain(GIVES_UP)
}

/// The number that Meta itself gives to a refusal, behind that of HTTP: "(HTTP 403, code 368 subcode 1357031)". It says more than the other one.
fn numbers_of_meta(text: &str) -> impl Iterator<Item = u32> {
    text.split("(HTTP ").skip(1).filter(|t| t.starts_with(|c: char| c.is_ascii_digit())).filter_map(|t| {
        let inside = &t[..t.find(['(', ')']).unwrap_or(t.len())];
        let number = inside.split_once(" code ")?.1;
        number[..number.find(|c: char| !c.is_ascii_digit()).unwrap_or(number.len())].parse().ok()
    })
}

/// What Meta itself says with such a number, if it is one of those that count for everything that is asked. From Meta's public Graph API: 368 is a block for
/// a while, the others are "too many requests".
pub fn meta_says(text: &str) -> Option<Means> {
    let any = |of: &[u32]| numbers_of_meta(text).any(|n| of.contains(&n));
    if any(&[368]) { Some(Blocked) } else { any(&[4, 17, 32, 341, 613]).then_some(Pause) }
}

/// `signed_in`: Meta has taken the sign-in of this very work.
pub fn meaning(text: &str, signed_in: bool) -> Means {
    if let Some(means) = meta_says(text) {
        return means;
    }
    match WORDS.iter().find(|(_, words)| words.iter().any(|w| text.contains(w))) {
        Some((NotAccepted, _)) if signed_in => Refused,
        Some((means, _)) => *means,
        // When it fails by itself it says so.
        None if ["error: ", "\"failed\"", "every time: "].iter().any(|w| text.contains(w)) => Unknown,
        None => Nothing,
    }
}

/// The sentences for him. `here`: so many bytes are on this PC, and `all` there are. `folder`: where all of it lies.
pub fn sentence(means: Means, here: u64, all: u64, folder: &Path) -> Stop {
    Stop::Say(match means {
        Connection if here > 0 => format!("The connection to Meta didn't come back. {} stay on this PC for {DAYS} days. Try again when you are online: you sign in once more, and only the rest is downloaded.", so_much(here, all)),
        Connection => "This PC can't reach Meta. Look at your internet connection and try again.".into(),
        NotSafe => "This PC can't make a safe connection to Meta. Look whether its date and time are right, and try again.".into(),
        NotOwned => "Meta doesn't list this game for the account that you have used, so nothing was downloaded. Your browser can still be signed in with it: sign out at meta.com first. Then try again, and sign in with the account that bought the game. If somebody shares the game with you, that is the other person's account: they have to sign in themselves, and sign out in the browser afterwards.".into(),
        TooOld | NotOurs => NOTHING_CAME.into(),
        Disk => format!("Something keeps this program from writing into its folder on this PC, so nothing was installed: {}. An antivirus may protect it, or the disk may be full. Change that and try again.", folder.display()),
        Unknown => format!("Meta has answered something that this program doesn't know, so nothing was installed. Try again later. If it stays like that, look for a newer installer, or choose {FOLDER}."),
        Nothing => "The program that fetches the game has ended without a word. An antivirus may be in the way. Try again.".into(),
        // From here on the same button does not help, or not today: whoever pressed it would ask Meta once more, just when it has had enough.
        Pause if here > 0 => return Stop::Final(format!("Meta still wants us to wait, so leave it alone until tomorrow. {} stay on this PC for {DAYS} days. You sign in once more then, and only the rest is downloaded.", so_much(here, all))),
        Pause => return Stop::Final("Meta still wants us to wait, so leave it alone until tomorrow.".into()),
        Blocked => return Stop::Final(format!("Meta says that this account is blocked for a while, so nothing was installed. Don't sign in here again for now, and look at your Meta account. If you have version {VERSION} in a folder on this PC, choose {FOLDER}.")),
        NotHandedOut => return Stop::Final(format!("Meta doesn't hand out version {VERSION} to this account any more. If you have it in a folder on this PC, choose {FOLDER}.")),
        Refused => return Stop::Final(format!("Meta has refused this, so nothing was installed. Signing in once more doesn't change that. What Meta said is under Details. If you have version {VERSION} in a folder on this PC, choose {FOLDER}.")),
        NotAccepted => return Stop::Final(format!("Meta didn't accept the sign-in, so nothing was downloaded. What it said is under Details. Leave it alone until tomorrow. If you have version {VERSION} in a folder on this PC, choose {FOLDER}.")),
    })
}

/// So long what has been fetched stays, when it is not whole or nobody has used it.
pub const DAYS: u64 = 14;
const FOLDER: &str = "\"a folder on this PC\"";
pub const NOTHING_CAME: &str = "Nothing has come back from Meta's page, so nothing was downloaded. Try again, and allow the browser to open H3VR2 Co-op Installer. If it doesn't ask, take another browser.";
pub const ANOTHER_PROGRAM: &str = "Windows opens Meta's answer with another program on this PC, so this can't work here. If you have the game in a folder on this PC, choose \"a folder on this PC\".";
pub const TAKEN_AWAY: &str = "Another program on this PC takes Meta's answer for itself each time. Close Meta's app for the PC, and try again.";
pub const PERCENT: &str = "This program lies in a folder with a % in its name, and from there Windows can't open it for Meta's answer. Move it to another folder, open it there and try again.";
pub const NOT_ALLOWED: &str = "Windows doesn't let this program receive Meta's answer, so Meta's page wasn't opened. An antivirus may be in the way. Allow it and try again.";
/// Behind "Stopped.", and wherever else he reads how it has ended.
pub const IS_DELETED: &str = "The key that Meta gave back is deleted.";
pub const IS_DELETED_AND_SO: &str = "The key that Meta gave back is deleted, so you sign in once more the next time.";
pub const STILL_THERE: &str = "What this program has kept of your Meta account can't be deleted yet, because another program holds it. It goes when you close this program, or the next time you open it.";
pub const NOT_THEIRS: &str = "What has come from Meta isn't version 20261115D as the game's makers have signed it, so it was deleted and nothing was installed. Try again later.";

/// "1.4 of 2.5 GB"
pub fn so_much(here: u64, all: u64) -> String {
    let (one, digits) = if all >= 1 << 30 { (1u64 << 30, 1) } else { (1 << 20, 0) };
    format!("{:.digits$} of {}", here as f64 / one as f64, size_text(all))
}

// ---------------------------------------------------------------- what may be shown of it

const HIDDEN: &str = "***";

/// Each reason in a line of its own. At the end of a download they stand in a piece of JSON, and nobody has to read the rest of that. Not the address of
/// Meta's page, which is no reason.
pub fn reasons(said: &str) -> Vec<String> {
    let json = said.find('{').zip(said.rfind('}')).filter(|(from, to)| from < to).and_then(|(from, to)| Some((from, to, serde_json::from_str::<serde_json::Value>(&said[from..=to]).ok()?)));
    let (inside, around) = match &json {
        Some((from, to, all)) => (all["failed"].as_array().into_iter().flatten().filter_map(|f| f.as_str()).collect(), format!("{}\n{}", &said[..*from], &said[to + 1..])),
        None => (vec![], said.to_string()),
    };
    inside.into_iter().chain(around.lines().map(str::trim).filter(|l| !l.is_empty() && !l.starts_with("https://"))).map(String::from).collect()
}

/// Of what it has said while somebody signed in only this is a reason. All the rest is how to do it by hand, in a window that nobody has here: whoever followed
/// that would have the address of his sign-in in a chat in the end.
pub fn of_the_sign_in(said: &str) -> String {
    said.lines().filter(|l| ["error: ", "warning: "].iter().any(|begins| l.trim_start().starts_with(begins))).map(|l| format!("{l}\n")).collect()
}

/// What it has said, for the details. `names`: what the account is called and its number. Neither they nor an address with its values, a long number or a
/// key ever gets there.
pub fn shown(text: &str, names: &[String]) -> String {
    // Name and text in the same way: whatever stands between two words is one blank here.
    let in_words = |text: &str| text.split_whitespace().map(without_values).collect::<Vec<_>>().join(" ");
    let mut text = in_words(text);
    for name in names.iter().map(|n| in_words(n)).filter(|n| !n.is_empty()) {
        let is_short = name.chars().count() == 1;
        let (small, name) = (text.to_ascii_lowercase(), name.to_ascii_lowercase());
        let (mut new, mut from) = (String::new(), 0);
        for (at, _) in small.match_indices(&name) {
            // One of a single letter is one only where it stands alone.
            if is_short && (small[..at].ends_with(char::is_alphanumeric) || small[at + name.len()..].starts_with(char::is_alphanumeric)) {
                continue;
            }
            new = new + &text[from..at] + HIDDEN;
            from = at + name.len();
        }
        text = new + &text[from..];
    }
    // The numbers of the game are as long as those of accounts, and have nothing to hide.
    let text = without_keys(&text).replace(APP, "(the game)").replace(APP_BUILD, "(this build)");
    let text = Hider::for_all(&[Text(&text, |_| false)], &[], &Default::default()).hide(&Text(&text, |_| false));
    without_numbers(&text)
}

/// Of an address: where it goes, and nothing of what it carries.
fn without_values(word: &str) -> String {
    match word.find("://").and_then(|at| Some(at + word[at..].find(['?', '#'])?)) {
        Some(end) => format!("{}?{HIDDEN}", &word[..end]),
        None => word.into(),
    }
}

fn pieces(text: &str, belongs: impl Fn(char) -> bool, mut each: impl FnMut(&str, &str, &str) -> bool) -> String {
    let (mut new, mut rest) = (String::new(), text);
    while let Some(at) = rest.find(&belongs) {
        let end = rest[at..].find(|c| !belongs(c)).map_or(rest.len(), |n| at + n);
        new += &rest[..at];
        let hide = each(&new, &rest[at..end], &rest[end..]);
        new += if hide { HIDDEN } else { &rest[at..end] };
        rest = &rest[end..];
    }
    new + rest
}

/// A version may be read, and so may the number behind "code": it says what Meta did not like.
fn without_numbers(text: &str) -> String {
    let build = BUILD.to_string();
    pieces(text, |c| c.is_ascii_digit(), |before, number, after| {
        let is_a_version = after.starts_with(|c: char| c.is_ascii_uppercase()) && !after[1..].starts_with(|c: char| c.is_alphanumeric());
        number.len() >= 6 && number != build && !is_a_version && !(before.ends_with("code ") && number.len() <= 10)
    })
}

fn without_keys(text: &str) -> String {
    pieces(text, |c| c.is_ascii_alphanumeric() || "_-|%+=".contains(c), |_, word, _| word.len() >= 32)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// What it says, as it says it, for each of the words in the list. The second meaning is that after a good sign-in.
    #[test]
    fn every_word_of_it() {
        let examples = [
            ("error: Meta is limiting requests right now. Try again later.", Pause, Pause),
            ("{\"failed\": [\"x: The file server is limiting requests (HTTP 429). Wait a while, then resume.\"]}", Pause, Pause),
            ("error: x failed (HTTP 429)", Pause, Pause),
            ("error: Request failed (HTTP 403, code 368 subcode 1357031). Try signing in again.", Blocked, Blocked),
            ("error: Request failed (HTTP 400, code 4). Try signing in again.", Pause, Pause),
            ("error: Request failed (HTTP 400 code 17)", Pause, Pause),
            ("error: x (HTTP 400, code 32)", Pause, Pause),
            ("error: x (HTTP 403, code 341)", Pause, Pause),
            ("error: x (HTTP 400, code 613 subcode 1)", Pause, Pause),
            // 40 is not 4, and 190 is that of a session that has run out.
            ("error: x (HTTP 400, code 40)", Unknown, Unknown),
            ("error: x (HTTP 401, code 190). Try signing in again.", NotAccepted, Refused),
            ("error: x failed (HTTP 401)", NotAccepted, Refused),
            ("error: x failed (HTTP 403)", NotAccepted, Refused),
            ("error: x (HTTP 400, code 100). Try signing in again.", NotAccepted, Refused),
            ("error: Network transfer failed (Could not connect to server)", Connection, Connection),
            ("error: Connection timed out. No signed-in account owns this game.", Connection, Connection),
            ("error: Connection timed out.", Connection, Connection),
            ("error: File is incomplete.", Connection, Connection),
            ("error: x failed (HTTP 503)", Connection, Connection),
            ("error: The secure connection could not be verified.", NotSafe, NotSafe),
            ("error: Sign-in expired. Start again.", TooOld, TooOld),
            ("That address is from an earlier sign-in. Use the newest page.", NotOurs, NotOurs),
            ("{\"queued\": 0, \"failed\": [\"x: Meta does not give this file to this account (HTTP 404)\"]}", NotHandedOut, NotHandedOut),
            ("error: x has no version 200522", NotHandedOut, NotHandedOut),
            ("error: x (HTTP 404)", Unknown, Unknown),
            ("{\"failed\": [\"x: File server refused the transfer (HTTP 410)\"]}", NotAccepted, Refused),
            ("{\"failed\": [\"x: the file server returned an error page\"]}", NotAccepted, Refused),
            ("warning: could not refresh the Meta library (Meta returned a partial headset library.); showing the saved library.", Unknown, Unknown),
            ("warning: could not refresh the Meta library (Network transfer failed (Recv failure)); showing the saved library.\nerror: No signed-in account owns it", Connection, Connection),
            ("warning: could not refresh the Meta library (Meta returned an invalid list. Previous library was kept.); showing the saved library.\nerror: No game matches 12", Unknown, Unknown),
            ("error: No game matches 12", NotOwned, NotOwned),
            ("error: No signed-in account owns this game.", NotOwned, NotOwned),
            ("error: Somebody does not own this game.", NotOwned, NotOwned),
            ("That has no oculus:// address. Copy the whole console message or the address itself.", NotOurs, NotOurs),
            ("error: Meta did not confirm ownership of it", NotOwned, NotOwned),
            ("error: Meta's file server stops sending this version at 3 MB; the rest of it is missing on Meta's side", Connection, Connection),
            ("Meta's file server stops x of 1 at byte 5 of 9 every time: File server refused the transfer (HTTP 403)", NotAccepted, Refused),
            ("error: Not enough free space. Free disk space or choose another games folder in Settings.", Disk, Disk),
            ("error: Could not access the download folder. Check free space and permissions, then resume.", Disk, Disk),
            ("{\"failed\": [\"x: Could not write download. Check free disk space and folder permissions.\"]}", Disk, Disk),
            ("{\"failed\": [\"x: Could not write to the games folder. Check free space and permissions, then retry.\"]}", Disk, Disk),
            ("error: Could not save local file. Check free space and folder permissions.", Disk, Disk),
            ("error: Could not replace local file. Check folder permissions.", Disk, Disk),
            ("error: Could not access local files. Check the selected folder and permissions.", Disk, Disk),
            ("error: Could not save download queue. Existing partial files are retained.", Disk, Disk),
            ("error: Could not lock Venture account data.", Disk, Disk),
            ("error: something new", Unknown, Unknown),
            ("", Nothing, Nothing),
            ("{\"queued\": 1}", Nothing, Nothing),
        ];
        // Each of them has an example that has no other one in it: one that is taken out, or gets another meaning, is missed here.
        let words: Vec<(Means, &str)> = WORDS.iter().flat_map(|(means, words)| words.iter().map(|w| (*means, *w))).collect();
        for (means, word) in &words {
            let alone = |says: &str| words.iter().filter(|(_, w)| says.contains(w)).count() == 1 && says.contains(word);
            assert!(examples.iter().any(|(says, before, _)| alone(says) && before == means), "{word}");
        }
        for (says, before, after) in examples {
            assert_eq!((meaning(says, false), meaning(says, true)), (before, after), "{says}");
        }
    }

    /// "Try again" stands only where the same button once more can help, and nobody reads that a sign-in has been deleted, or that he shall sign in again.
    #[test]
    fn the_sentences() {
        for means in [Refused, Blocked, Pause, Connection, NotSafe, TooOld, NotOurs, NotHandedOut, NotAccepted, NotOwned, Disk, Nothing, Unknown] {
            for here in [0, 1_500_000_000] {
                let (text, again) = match sentence(means, here, 2_675_038_910, Path::new(r"D:\x\fetch")) {
                    Stop::Say(text) => (text, true),
                    Stop::Final(text) => (text, false),
                    other => panic!("{other:?}"),
                };
                assert_eq!(text.to_lowercase().contains("try again"), again, "{text}");
                for never in ["please", "sign in again", "sign-in is deleted", "signed out", " he ", " him ", "  ", ".."] {
                    assert!(!text.to_lowercase().contains(never), "{never}: {text}");
                }
                assert!(text.ends_with('.'));
            }
        }
        assert_eq!(sentence(Connection, 1_500_000_000, 2_675_038_910, Path::new("")), Stop::Say("The connection to Meta didn't come back. 1.4 of 2.5 GB stay on this PC for 14 days. Try again when you are online: you sign in once more, and only the rest is downloaded.".into()));
    }

    #[test]
    fn the_reasons() {
        let said = "{\n  \"failed\": [\n    \"20261115D (200522): it broke off {x}\",\n    \"another \\\"one\\\"\"\n  ],\n  \"queued\": 2\n}\n\n  error: and this\nhttps://auth.meta.com/a?b=c\n";
        assert_eq!(reasons(said), ["20261115D (200522): it broke off {x}", "another \"one\"", "error: and this"]);
        assert_eq!(reasons("no {JSON} at all\n"), ["no {JSON} at all"]);
        assert_eq!(reasons("} {"), ["} {"]);
        assert_eq!(reasons(""), Vec::<String>::new());
    }

    #[test]
    fn nothing_of_the_account_is_shown() {
        let names = ["Quiet Otter".to_string(), "otter77".into(), "700000000000000007".into(), "x".into()];
        let text = format!("error: QUIET OTTER (otter77) does not own this game, 700000000000000007.\n  oculus://link/frl_login?token=0123&blob=Ab%2B and https://auth.meta.com/a/b?c=d#e, {APP} {APP_BUILD} 200522 20261115D, 700000000000000008 1234567 (HTTP 403, code 1357031) alias=somebody a@example.org EAAB0123456789abcdefghijklmnopqrstuvwx 95%");
        assert_eq!(
            shown(&text, &names),
            format!("error: *** (***) does not own this game, ***. oculus://link/frl_login?*** and https://auth.meta.com/a/b?*** (the game) (this build) 200522 20261115D, *** *** (HTTP 403, code 1357031) alias=*** *** *** 95%")
        );
        assert_eq!(shown("", &names), "");
        // With two blanks in it, or other ones, and one of a single letter. Such a letter in a word is none.
        for name in ["Quiet  Otter", "Quiet\u{a0}Otter", " Quiet\u{3000}Otter ", "\u{9f8d}", "\u{15e}", "\u{c7}a\u{11f}r\u{131}", "O\"Neil", "n"] {
            assert_eq!(shown(&format!("error: {name} does not own this game."), &[name.into()]), "error: *** does not own this game.", "{name:?}");
        }
        assert_eq!(shown("error: a b", &["  ".into(), String::new()]), "error: a b");
    }

    /// How to do it by hand is no reason. Whoever read that under Details would paste his address somewhere.
    #[test]
    fn nobody_is_told_to_paste_anything() {
        let said = "1. Open this link in any browser and sign in to Meta:\nhttps://auth.meta.com/x?y=z\n2. Paste the oculus:// address that Meta's Continue button tries to open\n   (in Firefox, press Ctrl+Shift+K before Continue and paste the message it shows):\nerror: Request failed (HTTP 403). Try signing in again.\n  warning: and this\n";
        assert_eq!(reasons(&of_the_sign_in(said)), ["error: Request failed (HTTP 403). Try signing in again.", "warning: and this"]);
    }
}
