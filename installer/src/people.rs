//! What the logs say about people: the names that players have given themselves, and where somebody can be reached. The mod writes neither since 0.3.0; the
//! headset keeps the logs of the last five starts, and those of an older version have the sentences in them that the player has read, with the names.

use crate::names::LONGEST;
use std::collections::HashSet;
use std::net::{Ipv4Addr, Ipv6Addr};
use std::ops::Range;
use std::sync::OnceLock;

/// The sentences with a name in them, of all versions of the mod: what stands before it, and what behind it. Nothing before it: the sentence begins with it, or the
/// one behind another one. The first that fits counts.
const SENTENCES: [(&str, &str); 22] = [
    ("The connection to ", " is lost."),
    ("You are in the game of ", "."),
    ("Not shared with ", ": "),
    ("You come along as soon as ", " goes on with your run"),
    ("Your run with ", " was cut off."),
    ("Your game is open. ", " can come back into your run"),
    ("into your tube. ", " is there."),
    ("Use your tube. ", " is there."),
    ("for your Vend-O. ", " has uploaded "),
    ("", " has joined."),
    ("", " is back."),
    ("", " has left."),
    ("", " was removed."),
    ("", " cannot join: "),
    ("", " goes on with your run"),
    ("", " is there, but not in "),
    ("", " is already at another exit."),
    ("", " has version "),
    ("", " has mod "),
    ("", " has another build of mod "),
    ("", " is there."),
    ("", " has uploaded "),
];
const RENAMED: &str = " is now called ";
/// All other sentences of all versions that are no longer than a name can be. An older mod has told who is out with nothing but the name, and a name can end like a sentence, too.
const SHORT: [&str; 40] = [
    "Called off.", "Connected again.", "Continue your game first.", "Failed.", "Friendly fire is off.", "Friendly fire is on.", "It ends when you join.", "It is still your run of today.", "It was not played alone.",
    "Nobody answers at that address.", "Nobody takes you along then.", "Nobody takes you along.", "Not sent to the leaderboard.", "Only the host can load a scene.", "Shoot along, every hit counts.", "That run is over.", "The co-op mod was on.",
    "The daily run is for one player.", "The game could not be opened.", "The game could not be started.", "The game is still loading.", "The host decides how it goes on.", "The host has ended the game.", "The host is back.", "The host leads the way.",
    "The host starts the challenges.", "The network is back.", "There is no network.", "There is no way back in.", "This is not an address.", "This way leads nowhere yet.", "Wait until the scene is loaded.", "You are up again.",
    "You cannot go on with it then.", "You cannot join at the moment.", "You have gone to the main menu.", "You have left the game.", "You wait no longer for the host.", "Your game was open to others.", "Your save is back.",
];

/// What can stand in the place of a name and is none.
fn is_nobody(name: &str) -> bool {
    let number = |rest: &str| !rest.is_empty() && rest.bytes().all(|b| b.is_ascii_digit());
    ["", "the host", "the network", "the others", "your save", "nobody", "somebody", "a player", "my player", crate::hide::HIDDEN].contains(&&name.to_lowercase()[..]) || name.strip_prefix("player ").is_some_and(number)
}

/// Where in this sentence of the mod a name stands.
fn names_in_a_sentence(said: &str) -> Vec<Range<usize>> {
    let somebody = |at: Range<usize>| if is_nobody(&said[at.clone()]) { Vec::new() } else { vec![at] };
    // Of a name that has these words in it as well the longest one is taken: rather a word too much than half a name.
    if let Some(at) = said.find(RENAMED) {
        let end = said.rfind('.').filter(|n| *n >= at + RENAMED.len()).unwrap_or(said.len());
        return [somebody(0..at), somebody(at + RENAMED.len()..end)].concat();
    }
    // "Not shared with Ada: guns. Turn on there: Options.": the colon behind the name is not the last one.
    let said = said.strip_suffix(" Options.").and_then(|s| s.rsplit_once(" Turn on ")).map_or(said, |(s, _)| s);
    for (before, after) in SENTENCES {
        let Some(from) = (if before.is_empty() { Some(0) } else { said.find(before).map(|n| n + before.len()) }) else { continue };
        if let Some(n) = said[from..].rfind(after) {
            return somebody(from..from + n);
        }
    }
    // Who is out: the name is all of it. What else the player reads is longer than a name, or known: "Gold: 84 points in 3.4 seconds."
    let whole = said.trim_end();
    let counts = whole.ends_with(" seconds.") && whole.bytes().any(|b| b.is_ascii_digit());
    let is_none = whole.chars().count() > LONGEST || counts || SHORT.contains(&whole) || whole.starts_with("player ") || whole.starts_with("a player");
    if is_none { Vec::new() } else { somebody(0..whole.len()) }
}

/// Where in this line of the mod a file stands that the player has given its name: "saves: NOT copied: cannot read Objects/Ben's AK.json (3 files, …)". Its folder is the game's.
fn a_file_of_his(line: &str) -> Option<Range<usize>> {
    line.find("saves: NOT copied: ").or_else(|| line.find("save could not be put back: "))?;
    let from = ["cannot read ", "cannot write ", "not the same: "].iter().find_map(|what| line.find(what).map(|at| at + what.len()))?;
    let end = line.trim_end();
    let end = if end.ends_with(')') { end.rfind(" (").filter(|at| *at > from).unwrap_or(end.len()) } else { end.len() };
    let file = &line[from..end];
    let from = from + file.find('/').map_or(0, |at| at + 1);
    // As the mod says it since 0.3.0: "a file in Objects".
    (file != "a file" && !file.starts_with("a file in ") && from < end && &line[from..end] != crate::hide::HIDDEN).then_some(from..end)
}

/// Where in a line of the mod names stand.
pub fn names(line: &str) -> Vec<Range<usize>> {
    let to_the_end = |from: usize| vec![from..line.trim_end().len()].into_iter().filter(|at| at.start < at.end && &line[at.clone()] != crate::hide::HIDDEN).collect();
    // What somebody has written into coop.cfg that is no setting.
    for quoted in ["not known here: ", "there is no feature \""] {
        if let Some(at) = line.find(quoted) {
            return to_the_end(at + quoted.len());
        }
    }
    if let Some(file) = a_file_of_his(line) {
        return vec![file];
    }
    let Some(at) = line.find("told: ").filter(|at| !line[..*at].ends_with("sound: ")) else { return Vec::new() };
    let from = at + "told: ".len();
    // "… 37 more like this: told: …" is cut after some letters.
    if line[..at].ends_with("more like this: ") {
        return to_the_end(from);
    }
    names_in_a_sentence(line[from..].trim_end()).into_iter().map(|r| from + r.start..from + r.end).collect()
}

/// Where in this line somebody can be reached: an address of the internet, of a network at home or of Tailscale, and the number of a piece of Wi-Fi.
pub fn places(line: &str) -> Vec<Range<usize>> {
    let of_it = |c: char| c.is_ascii_alphanumeric() || ".:-_%".contains(c);
    let (mut all, mut from) = (Vec::new(), 0);
    while let Some(at) = line[from..].find(of_it).map(|n| from + n) {
        from = at + line[at..].find(|c| !of_it(c)).unwrap_or(line.len() - at);
        let word = line[at..from].trim_end_matches(['.', ':', '-']);
        // "host:10.0.0.2", "ip=…": what stands before it goes along with it here.
        let begins = if word.parse::<Ipv6Addr>().is_ok() { 0 } else { word.find(|c: char| c.is_ascii_digit()).filter(|n| word[..*n].ends_with(':')).unwrap_or(0) };
        if is_a_place(&word[begins..], &line[..at]) {
            all.push(at + begins..at + word.len());
        }
    }
    all
}

fn is_a_place(word: &str, before: &str) -> bool {
    // Without the port behind it.
    let host = word.rsplit_once(':').filter(|(host, port)| !host.contains(':') && !port.is_empty() && port.bytes().all(|b| b.is_ascii_digit())).map_or(word, |(host, _)| host);
    // Some libraries have four numbers in their version as well.
    let of_a_version = || {
        let near = before.trim_end_matches([' ', ':', '=', '"', '(']).to_ascii_lowercase();
        ["version", "implementation", "sdk", "driver", "api", " v", "plugin", "installer", "mod"].iter().any(|w| near.ends_with(w))
    };
    if let Ok(address) = host.parse::<Ipv4Addr>() {
        return address.octets()[0] != 0 && !address.is_loopback() && !address.is_broadcast() && !of_a_version();
    }
    // As an older mod has written it: "203.0.x.x".
    if let Some(half) = host.strip_suffix(".x.x") {
        return half.split('.').count() == 2 && half.split('.').all(|n| n.parse::<u8>().is_ok());
    }
    if host.to_ascii_lowercase().ends_with(".ts.net") {
        return true;
    }
    let pairs: Vec<&str> = word.split(':').collect();
    if pairs.len() == 6 && pairs.iter().all(|p| p.len() == 2 && p.bytes().all(|b| b.is_ascii_hexdigit())) {
        return true;
    }
    word.split('%').next().and_then(|w| w.parse::<Ipv6Addr>().ok()).is_some_and(|a| !a.is_loopback() && !a.is_unspecified())
}

/// Where in this line somebody's name at a PC stands: "C:\Users\Ben\Desktop". And that of a company or a school, whose OneDrive has it in its folder: "OneDrive - Ben & Sons\Documents".
pub fn users(line: &str) -> Vec<Range<usize>> {
    let small = line.to_ascii_lowercase();
    let mut all = Vec::new();
    for folder in ["\\users\\", "/users/", "\\\\users\\\\", "onedrive - "] {
        for (at, _) in small.match_indices(folder) {
            let from = at + folder.len();
            // As far as a name of a folder can go. An apostrophe can be in it ("St. John's School\"), or be the end of a quote.
            let rest = &line[from..];
            let rest = &rest[..rest.find(['"', '<', '>', '|', ':', '\n']).unwrap_or(rest.len())];
            let end = from + rest.find(['\\', '/']).or_else(|| rest.find('\'')).unwrap_or(rest.len());
            let name = line[from..end].trim_end();
            // "GET /users/me": what a server is asked has blanks behind it.
            if !name.is_empty() && !name.starts_with('\\') && name != crate::hide::HIDDEN {
                all.push(from..from + name.len());
            }
        }
    }
    all.sort_by_key(|at| at.start);
    all
}

/// The words in the texts of a program, such as the library of the mod: what it says in its log, and what the game calls its own parts. Somebody can be called like one of them.
pub fn words_of(program: &[u8]) -> HashSet<String> {
    const SHORTEST: usize = 8; // of a text: what is shorter and looks like one can be a piece of the code
    let texts = program.split(|b| !(b' '..=b'~').contains(b)).filter(|t| t.len() >= SHORTEST).filter_map(|t| str::from_utf8(t).ok());
    texts.flat_map(|t| t.split(|c: char| !c.is_ascii_alphanumeric())).filter(|w| w.len() > 1).map(String::from).collect()
}

/// Those of the mod that is in this program: every log has them.
pub fn words_of_the_mod() -> &'static HashSet<String> {
    static WORDS: OnceLock<HashSet<String>> = OnceLock::new();
    WORDS.get_or_init(|| words_of(crate::parts::MOD.bytes()))
}

/// Names that are known from elsewhere, wherever they stand in a text: whole words only.
pub fn whole_words(text: &str, word: &str) -> Vec<Range<usize>> {
    let of_a_word = |c: char| c.is_alphanumeric() || c == '_';
    let begins = word.starts_with(of_a_word);
    let ends = word.ends_with(of_a_word);
    text.match_indices(word)
        .map(|(at, _)| at..at + word.len())
        .filter(|r| !(begins && text[..r.start].ends_with(of_a_word)) && !(ends && text[r.end..].starts_with(of_a_word)))
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn taken(line: &str, places: Vec<Range<usize>>) -> Vec<&str> {
        places.into_iter().map(|at| &line[at]).collect()
    }

    /// Every sentence of every version. (The mod's own test `Mod_NobodysNameInTheLog` holds that the new ones have none.)
    #[test]
    fn names_in_what_he_has_read() {
        for name in ["Ada", "Işıl Ç", "Quillon Vex Jr.", "渡辺 さくら", "محمد 7", "is back.", "Zephyrine O…", "The end", "#1", "a: b"] {
            for (before, after) in [("", " has joined."), ("", " is back."), ("", " has left."), ("", " was removed."), ("The connection to ", " is lost."), ("You are in the game of ", "."),
                ("Not shared with ", ": guns and more. Turn on there: Options."), ("You come along as soon as ", " goes on with your run."), ("Your run with ", " was cut off. The co-op panel goes on with it."), ("Your game is open. ", " can come back into your run."),
                ("In 30 seconds it takes you along. Put your loot into your tube. ", " is there."), ("In 28 seconds it takes you, but not what you carry. Use your tube. ", " is there."),
                ("2 new things for your Vend-O. ", " has uploaded them."), ("", " cannot join: mod 0.2.0, you have 0.3.0. Use the same version."), ("", " cannot join: version 20261221 of the game, you have 20261115."),
                ("", " goes on with your run. You come along in 5 seconds."), ("", " goes on with your run, but there is no room."), ("", " is there, but not in your run."), ("", " is already at another exit."),
                ("", " has version 20261221 of the game, you have 20261115."), ("", " has mod 0.2.0, you have 0.3.0. Use the same version."), ("", " has another build of mod 0.3.0, or other game content.")] {
                for front in ["   12.345 I ", "12-24 21:00:02.000 I/h3vr2-coop( 4711): ", ""] {
                    let line = format!("{front}told: {before}{name}{after}");
                    let left: String = names(&line).into_iter().rev().fold(line.clone(), |l, at| l[..at.start].to_string() + "***" + &l[at.end..]);
                    assert!(!left.contains(name) || name == "is back." || (name == "a: b" && !left.contains("a: b")), "{line} -> {left}");
                    assert!(names(&left).is_empty(), "{left}");
                }
            }
        }
        let line = "told: Işıl Ç is now called Bob Jr.. ";
        assert_eq!(taken(line, names(line)), ["Işıl Ç", "Bob Jr."]);
        let line = " 1.0 I told: Quillon Vex";
        assert_eq!(taken(line, names(line)), ["Quillon Vex"]);
        for name in ["Quillon :)", "Vex!", "Who?", "Jr.", "The Boss!"] {
            let line = format!(" 1.0 I told: {name}");
            assert_eq!(taken(&line, names(&line)), [name]);
        }
        for (line, file) in [(" 9.0 I saves: NOT copied: cannot read Objects/Ben Smiths AK (2).json (3 files, 12 bytes, 4 ms)", "Ben Smiths AK (2).json"), (" 9.0 E the save could not be put back: not the same: Vault/x/Ben's gun.json", "x/Ben's gun.json"),
            (" 9.0 I told: Your save could not be put back: cannot write Ben.json", "Ben.json")] {
            assert_eq!(taken(line, names(line)), [file]);
            assert!(names(&line.replace(file, crate::hide::HIDDEN)).is_empty(), "{line}");
        }
        let line = " 1.0 I … 3 more like this: told: Quillon Vex has jo";
        assert_eq!(taken(line, names(line)), ["Quillon Vex has jo"]);
        let line = " 0.0 I settings: name, port 47777; not known here: bob's address, x";
        assert_eq!(taken(line, names(line)), ["bob's address, x"]);
    }

    #[test]
    fn sentences_without_a_name() {
        for said in ["told: The host is lost. Trying to get back in.", "told: The connection to the host is lost.", "told: The host is back.", "told: The network is back.", "told: Your save is back.", "told: You have no network. The others wait for you.", "told: The host has version 20261221 of the game, you have 20261115.", "told: The host has another build of mod 0.3.0, or other game content.", "told: Connected again.", "told: The level ends in 30 seconds.",
            "told: Not shared with the others: guns. Turn on here: Options.", "told: player 1 has joined.", "told: a player is now called player 2.", "told: player 1 (Out 20 seconds)", "told: You are in the game of player 0.",
            "told: Nobody waits at the exit any more. (The level goes on)", "told: Your game is open. The others can come back into your run.", "told: Your game is open. player 1 can come back into your run.", "told: Your save is back.",
            "told: Called off.", "told: Gold: 84 points in 3.4 seconds.", "told: Bronze: 1 point in 23.4 seconds, hit factor 0.04.", "told: led is switched off after errors.", "saves: copied: 0001_2026-12-29_09-10 (3 files, 12 bytes, 4 ms)",
            "saves: NOT copied: cannot read a file in Objects (3 files, 12 bytes, 4 ms)", "told: Your save could not be put back: cannot write a file", "saves: NOT copied: the folder is larger than saves can be (0 files, 0 bytes, 4 ms)", "D sound: told: event:/grip (R), from my own body", "scene: he is back.", "told: The connection to a player is lost."] {
            assert_eq!(taken(said, names(said)), Vec::<&str>::new(), "{said}");
        }
    }

    #[test]
    fn where_somebody_can_be_reached() {
        for (line, there) in [("session: asking 203.0.x.x", vec!["203.0.x.x"]), ("connect to 192.168.1.23:47777, or [100.101.102.103].", vec!["192.168.1.23:47777", "100.101.102.103"]), ("ip=8.8.4.4;", vec!["8.8.4.4"]),
            ("host:10.0.0.2 up", vec!["10.0.0.2"]), ("via fe80::1ff:fe23:4567:890a%wlan0 and [2001:db8::7]:443", vec!["fe80::1ff:fe23:4567:890a%wlan0", "2001:db8::7"]), ("bens-quest.tail1234.ts.net answers", vec!["bens-quest.tail1234.ts.net"]),
            ("BSSID: 02:1a:2B:00:11:22,", vec!["02:1a:2B:00:11:22"])] {
            assert_eq!(taken(line, places(line)), there, "{line}");
        }
        for line in ["co-op mod 0.3.0 (da87fd781bbee932), installer 0.3.0.1", "version 1.2.3.4, SDK 60.0.0.169, v5.6.7.8", "at 1.5 -2.25 10.0, 12:34:56.789 and 12:34:56", "12-24 21:00:00.000 I/x( 1): y", "127.0.0.1 0.0.0.0 ::1 ::", "Foo::Bar std::dec a::b::c",
            "300.1.1.1 1.2.3 1.2.3.4.5", "20261115D 6.0.3f1 0x12ab:34", "extref://footlong.base/ItemDef_A.b"] {
            assert_eq!(taken(line, places(line)), Vec::<&str>::new(), "{line}");
        }
    }

    #[test]
    fn who_sits_at_the_pc() {
        let line = r"from C:\Users\Ben Ali\AppData\x, c:/users/cem/y and D:\Users\\, C:\\Users\\Dan\\z";
        assert_eq!(taken(line, users(line)), ["Ben Ali", "cem", "Dan"]);
        // Of a company or a school OneDrive has the name in its folder.
        let line = r"%USERPROFILE%\OneDrive - Contoso Law Office\Documents\x, C:/Users/Ada/OneDrive - Ben & Cem/y and C:\\Users\\Dan\\OneDrive - École du Pré\\z, D:\OneDrive\Saves";
        assert_eq!(taken(line, users(line)), ["Contoso Law Office", "Ada", "Ben & Cem", "Dan", "École du Pré"]);
        assert!(users(r"%USERPROFILE%\OneDrive - ***\Documents, a drive - x").is_empty());
        let line = r"can't use 'C:\Users\D'Arcy\OneDrive - St. John's School\Saves': no. Not 'D:\Users\Ben', D:\Users\Cem: gone";
        assert_eq!(taken(line, users(line)), ["D'Arcy", "St. John's School", "Ben", "Cem"]);
        assert_eq!(whole_words("Ben bench Ben, Benn _Ben (Ben)", "Ben").len(), 3);
        assert_eq!(whole_words("直樹さん 直樹", "直樹").len(), 1);
    }

    #[test]
    fn words_that_a_program_has() {
        let words = words_of(b"\x01\x7fELF\0Footlong.Player\0scene: the hub\0Ada\0\xc3\xa9ben x");
        assert!(["Footlong", "Player", "scene", "the", "hub"].iter().all(|w| words.contains(*w)) && !["ELF", "Ada", "ben", ""].iter().any(|w| words.contains(*w)), "{words:?}");
    }
}
