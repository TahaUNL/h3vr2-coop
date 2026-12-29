//! Takes out of the logs what belongs to a person: of an account by the word that stands before it, by its look, and wherever the same comes once more; the names of players
//! and where somebody can be reached (`people.rs`).

use crate::people;
use std::cmp::Reverse;
use std::collections::HashSet;
use std::ops::Range;

/// What stands before it, without lines between the words and in small letters: "UserID=", "display_name: ", "e-mail=".
const WORDS: [&str; 10] = ["userid", "nonce", "profileid", "oculusid", "oculususerid", "displayname", "accesstoken", "alias", "username", "mail"];
/// The same for what belongs to a headset, a network at home, or a player elsewhere. Their values can be anything, so only a long one is looked for elsewhere as well.
const WORDS_OF_THINGS: [&str; 9] = ["ssid", "bssid", "serial", "serialno", "serialnumber", "androidid", "nickname", "playername", "personaname"];
const LONG: usize = 6;
pub const HIDDEN: &str = "***";

fn says_nothing(value: &str) -> bool {
    ["", "null", "(null", "none", "empty", "unknown", "<unknown", "true", "false", "0", "-1", HIDDEN].contains(&&value.to_lowercase()[..])
}

/// Where in this line a value stands behind one of these words.
fn values(line: &str) -> Vec<Range<usize>> {
    let mut all = [values_behind(&WORDS, line), values_behind(&WORDS_OF_THINGS, line)].concat();
    all.sort_by_key(|at| at.start);
    all
}

fn values_behind(words: &[&str], line: &str) -> Vec<Range<usize>> {
    let of_a_word = |c: char| c.is_ascii_alphanumeric() || c == '_';
    let mut all = Vec::new();
    for (at, _) in line.match_indices(['=', ':']) {
        let before = line[..at].trim_end_matches(['"', '\'', '\\', ' ', '\t']);
        let word = before[before.trim_end_matches(of_a_word).len()..].to_ascii_lowercase();
        let word = word.strip_prefix("m_").unwrap_or(&word).replace('_', "");
        if !words.contains(&&word[..]) && !(word == "email" && words.contains(&"mail")) {
            continue;
        }
        let rest = line[at + 1..].trim_start_matches([' ', '\t', '\\']);
        let (rest, quoted) = rest.strip_prefix('"').map_or((rest, false), |r| (r, true));
        let ends = |c: char| if quoted { "\"\r\n".contains(c) } else { c.is_whitespace() || ",;\")]}\\".contains(c) };
        let value = rest[..rest.find(ends).unwrap_or(rest.len())].trim_end_matches('\\');
        if !says_nothing(value) {
            let from = line.len() - rest.len();
            all.push(from..from + value.len());
        }
    }
    all
}

/// Where in this line a mail address stands.
fn addresses(line: &str) -> Vec<Range<usize>> {
    let mut all = Vec::new();
    for (at, _) in line.match_indices('@') {
        let from = line[..at].trim_end_matches(|c: char| c.is_ascii_alphanumeric() || "._%+-".contains(c)).len();
        let after = &line[at + 1..];
        let server = &after[..after.find(|c: char| !c.is_ascii_alphanumeric() && !".-".contains(c)).unwrap_or(after.len())];
        if from < at && server.split('.').skip(1).any(|part| part.len() >= 2 && part.bytes().all(|b| b.is_ascii_alphabetic())) {
            all.push(from..at + 1 + server.len());
        }
    }
    all
}

/// Where in this line a number stands that is as long as those of accounts at Meta: "User [12345678901234567] does not have access to". Some of the game's
/// lines have it without a word before it that says so.
fn numbers(line: &str) -> Vec<Range<usize>> {
    let (mut all, mut from) = (Vec::new(), 0);
    while let Some(at) = line[from..].find(|c: char| c.is_ascii_digit()).map(|n| from + n) {
        from = at + line[at..].find(|c: char| !c.is_ascii_digit()).unwrap_or(line.len() - at);
        // Not a piece of something else: of a sum, of a name, of a number with a point in it.
        let alone = !line[..at].ends_with(|c: char| c.is_alphanumeric() || "_.".contains(c)) && !line[from..].starts_with(|c: char| c.is_alphanumeric() || c == '_');
        // Nor an address of the memory: with those Android says where the game has crashed, and they have zeros in front.
        if alone && !line[at..].starts_with('0') && (15..=18).contains(&(from - at)) {
            all.push(at..from);
        }
    }
    all
}

/// A line for the page. No number of an account is known in what stands there; if one ever comes along it is not shown.
pub fn without_long_numbers(line: &str) -> String {
    without(line, numbers(line))
}

/// A text, and which of its lines the mod has written. Long numbers in those are its own, unless the same one stands somewhere else.
pub struct Text<'a>(pub &'a str, pub fn(&str) -> bool);

/// What belongs to him in all these texts.
pub struct Hider {
    /// In small letters, the longest first: one can be the beginning of another.
    values: Vec<String>,
    numbers: HashSet<String>,
    /// What players call themselves, the longest first, and where such a name is looked for outside of the sentences that say it.
    names: Vec<(String, Where)>,
}

#[derive(Clone, Copy, PartialEq)]
enum Where {
    Everywhere,
    /// It is so short that it is a piece of something else more often: only where it stands by itself, as in an exception ("The given key 'Al' was not present").
    InQuotes,
    /// The logs of everybody have this word, and without it nobody finds a fault in them.
    Nowhere,
}

fn where_to_look(name: &str, words: &HashSet<String>) -> Where {
    let has = |w: &str| words.contains(w);
    let small = name.bytes().all(|b| b.is_ascii_lowercase() || b == b' ');
    if has(name) || (small && name.split(' ').all(has)) {
        Where::Nowhere
    } else if name.chars().count() < if name.is_ascii() { 3 } else { 2 } {
        Where::InQuotes
    } else {
        Where::Everywhere
    }
}

/// Where in this text a name stands outside of a sentence that says it.
fn a_name(text: &str, (name, place): &(String, Where)) -> Vec<Range<usize>> {
    let quoted = |at: &Range<usize>| ['\'', '"'].iter().any(|q| text[..at.start].ends_with(*q) && text[at.end..].starts_with(*q));
    match place {
        Where::Everywhere => people::whole_words(text, name),
        Where::InQuotes => people::whole_words(text, name).into_iter().filter(quoted).collect(),
        Where::Nowhere => Vec::new(),
    }
}

/// What stands in a line by itself: names in what the mod has said, addresses, and who sits at a PC.
fn of_people(line: &str, of_the_mod: bool) -> Vec<Range<usize>> {
    let mut all = [if of_the_mod { people::names(line) } else { Vec::new() }, people::places(line), people::users(line)].concat();
    all.sort_by_key(|at| at.start);
    all
}

impl Hider {
    /// `known`: names that are known from elsewhere, those in his coop.cfg. `words`: what the logs of everybody have in them.
    pub fn for_all(texts: &[Text], known: &[String], words: &HashSet<String>) -> Self {
        let of = |line: &str| {
            let found = |words: &[&str], shortest: usize| values_behind(words, line).into_iter().map(|at| line[at].to_ascii_lowercase()).filter(|v| v.chars().count() >= shortest).collect::<Vec<_>>();
            [found(&WORDS, 3), found(&WORDS_OF_THINGS, LONG)].concat()
        };
        let mut values: Vec<String> = texts.iter().flat_map(|t| t.0.lines()).flat_map(of).collect();
        values.sort_by_key(|v| (Reverse(v.len()), v.clone()));
        values.dedup();
        let numbers = texts.iter().flat_map(|Text(text, of_the_mod)| text.lines().filter(|l| !of_the_mod(l))).flat_map(|l| numbers(l).into_iter().map(|at| l[at].to_string())).collect();
        let said = |Text(text, of_the_mod): &Text| {
            let of = |l: &str| if of_the_mod(l) { people::names(l).into_iter().map(|at| l[at].to_string()).collect() } else { Vec::new() };
            text.lines().flat_map(of).collect::<Vec<_>>()
        };
        let mut names: Vec<String> = texts.iter().flat_map(said).chain(known.iter().cloned()).collect();
        names.sort_by_key(|n| (Reverse(n.len()), n.clone()));
        names.dedup();
        let names = names.into_iter().filter(|n| !n.is_empty() && n != HIDDEN).map(|n| (n.clone(), where_to_look(&n, words))).collect();
        Hider { values, numbers, names }
    }

    /// How many names can still stand in these texts, which hide() has gone through: nobody can say there whether somebody is meant or only the word.
    pub fn left_alone(&self, texts: &[&str]) -> usize {
        self.names.iter().filter(|(name, place)| *place != Where::Everywhere && texts.iter().any(|t| !people::whole_words(t, name).is_empty())).count()
    }

    fn numbers_in(&self, line: &str, of_the_mod: bool) -> Vec<Range<usize>> {
        numbers(line).into_iter().filter(|at| !of_the_mod || self.numbers.contains(&line[at.clone()])).collect()
    }

    pub fn hide(&self, Text(text, of_the_mod): &Text) -> String {
        let one = |whole: &str| {
            let line = without(whole, values(whole));
            let places = addresses(&line);
            let line = without(&line, places);
            let places = self.numbers_in(&line, of_the_mod(whole));
            let line = without(&line, places);
            let places = of_people(&line, of_the_mod(whole));
            without(&line, places)
        };
        let hidden: String = text.split_inclusive('\n').map(one).collect();
        let hidden = self.values.iter().fold(hidden, |text, value| {
            let small = text.to_ascii_lowercase();
            without(&text, small.match_indices(&value[..]).map(|(at, _)| at..at + value.len()).collect())
        });
        self.names.iter().fold(hidden, |text, name| without(&text, a_name(&text, name)))
    }

    pub fn finds_something(&self, Text(text, of_the_mod): &Text) -> bool {
        let small = text.to_ascii_lowercase();
        text.lines().any(|line| !values(line).is_empty() || !addresses(line).is_empty() || !self.numbers_in(line, of_the_mod(line)).is_empty() || !of_people(line, of_the_mod(line)).is_empty())
            || self.values.iter().any(|v| small.contains(&v[..]))
            || self.names.iter().any(|n| !a_name(text, n).is_empty())
    }
}

/// The text with these places in it hidden. They stand in their order; one that lies in the one before it is hidden with that.
fn without(text: &str, places: Vec<Range<usize>>) -> String {
    let (mut new, mut from) = (String::with_capacity(text.len()), 0);
    for at in places {
        if at.start >= from {
            new += &text[from..at.start];
            new += HIDDEN;
            from = at.end;
        }
    }
    new + &text[from..]
}

#[cfg(test)]
mod tests {
    use super::*;

    const TEXT: &str = "\
[Platform] UserID=1234567890 Nonce=abcdefgh, DisplayName: \"Quiet Otter\" x.oculus_user_id : 77788899;
hello quiet otter, {\"userId\":\"1234567890\"} m_AccessToken = tok-en/1) mail=me@example.com x@example.org. UserName=null
escaped {\\\"profileId\\\":\\\"4455667788\\\",\\\"n\\\":1} e-mail: someone, Alias=Çağrı_Ş, 4455667788
no address: a@b, @home, 12:34:56 count=3 ProfileId=";

    const GAMES: fn(&str) -> bool = |_| false;
    const MODS: fn(&str) -> bool = |_| true;

    #[test]
    fn nothing_of_his_account() {
        let hider = Hider::for_all(&[Text(TEXT, GAMES), Text("told: Ada has joined.\nQUIET OTTER", MODS)], &[], &HashSet::new());
        let hidden = hider.hide(&Text(TEXT, GAMES));
        for his in ["1234567890", "abcdefgh", "uiet", "tter", "77788899", "tok-en", "example", "4455667788", "someone", "Çağrı_Ş"] {
            assert!(!hidden.contains(his), "{his}\n{hidden}");
        }
        assert!(hider.finds_something(&Text(TEXT, GAMES)) && !hider.finds_something(&Text(&hidden, GAMES)));
        for there in ["UserID=*** Nonce=***, DisplayName: \"***\"", "hello ***, {\"userId\":\"***\"}", "UserName=null", "no address: a@b, @home, 12:34:56 count=3 ProfileId="] {
            assert!(hidden.contains(there), "{there}\n{hidden}");
        }
        assert_eq!(hider.hide(&Text("told: Ada has joined.\nQUIET OTTER", MODS)), "told: *** has joined.\n***");
        assert_eq!(hider.hide(&Text(&hidden, GAMES)), hidden);
    }

    /// The number of his account where no word says that it is one, as Meta's own library writes it at the start of the game. Made up here.
    #[test]
    fn a_number_without_a_word() {
        let of_the_game = "MakeEvoRequest: User [12345678901234567] does not have access to x (GK: 'y'), 123456789012345, 0.123456789012345 0x1234567890123456 v123456789012345 12345678901234 1234567890123456789\n";
        let of_the_mod = "host 12345678901234567, own id 98765432109876543\n";
        let hider = Hider::for_all(&[Text(of_the_game, GAMES), Text(of_the_mod, MODS)], &[], &HashSet::new());
        assert!(hider.finds_something(&Text(of_the_game, GAMES)) && hider.finds_something(&Text(of_the_mod, MODS)));
        let (game, own) = (hider.hide(&Text(of_the_game, GAMES)), hider.hide(&Text(of_the_mod, MODS)));
        assert_eq!(game, "MakeEvoRequest: User [***] does not have access to x (GK: 'y'), ***, 0.123456789012345 0x1234567890123456 v123456789012345 12345678901234 1234567890123456789\n");
        assert_eq!(own, "host ***, own id 98765432109876543\n");
        assert!(!hider.finds_something(&Text(&game, GAMES)) && !hider.finds_something(&Text(&own, MODS)));
    }

    #[test]
    fn where_it_has_crashed_stays() {
        let line = "12-24 01:00:05.200 F/DEBUG   ( 5001):       #01 pc 0000000001234568  /data/data/com.rustltd.h3vr2/files/mods/libh3vr2-coop.so\n    x0  0000000000000001  lr  0000007012345678\n";
        let hider = Hider::for_all(&[Text(line, GAMES)], &[], &HashSet::new());
        assert_eq!(hider.hide(&Text(line, GAMES)), line);
    }

    /// Whatever somebody calls himself: what is hidden is not found again in what is put in its place.
    #[test]
    fn short_names() {
        for name in ["hid", "den", "set", "Ayşe", "a.b", "***"] {
            let text = format!("DisplayName={name}\nheadset hidden {name}\n");
            let hider = Hider::for_all(&[Text(&text, GAMES)], &[], &HashSet::new());
            assert!(!hider.finds_something(&Text(&hider.hide(&Text(&text, GAMES)), GAMES)), "{name}: {}", hider.hide(&Text(&text, GAMES)));
        }
    }

    /// The logs of an older mod with everything that they can have of people, beside lines that whoever looks for a fault needs as they are.
    #[test]
    fn players_and_where_they_are() {
        let of_the_mod = "\
    0.016 I co-op mod 0.2.1 (da87fd781bbee932), game build ed5042d0066ccb38
    0.017 I settings: log debug, name, port 47777; not known here: bob's quest
    9.100 I session: asking 203.0.x.x
   12.000 I told: You are in the game of Zephyrine Okonkwo.
   13.000 I told: Gülümser Iğdır has joined.
   14.000 I told: scene has joined.
   15.500 I scene: he goes to extref://footlong.base/SceneDef_Hub (things 0, health 0) at 1.5 -2.25 10.0
   16.000 I told: Quillon Vex
   17.000 I told: The host is lost. Trying to get back in.
   18.000 I registry: 315 entities, 0 requests wait, 12:34:56
";
        let of_the_game = "\
12-24 01:00:01.000 D/Unity   ( 4711): Quillon Vex sees Zephyrine Okonkwo, and Bertha at 192.168.1.23:47777 or fe80::1ff:fe23:4567:890a
12-24 01:00:02.000 D/Unity   ( 4711): Berthas scene, OVRPlugin version 1.115.0.2, SSID: \"Home sweet\", serial=1WMHH815C1, /Users/bertha/x
12-24 01:00:03.000 I/h3vr2-coop( 4711): told: Bertha is back.
";
        let known = ["Bertha".to_string(), "scene".to_string(), "Unity".to_string()];
        let words = ["scene", "Unity", "host"].map(String::from).into();
        let texts = [Text(of_the_mod, MODS), Text(of_the_game, |l| l.contains("/h3vr2-coop(")), Text("D/Unity ( 1): x\n", GAMES)];
        let hider = Hider::for_all(&texts, &known, &words);
        assert!(texts[..2].iter().all(|t| hider.finds_something(t)) && !hider.finds_something(&texts[2]));
        assert_eq!(hider.hide(&texts[0]), "\
    0.016 I co-op mod 0.2.1 (da87fd781bbee932), game build ed5042d0066ccb38
    0.017 I settings: log debug, name, port 47777; not known here: ***
    9.100 I session: asking ***
   12.000 I told: You are in the game of ***.
   13.000 I told: *** has joined.
   14.000 I told: *** has joined.
   15.500 I scene: he goes to extref://footlong.base/SceneDef_Hub (things 0, health 0) at 1.5 -2.25 10.0
   16.000 I told: ***
   17.000 I told: The host is lost. Trying to get back in.
   18.000 I registry: 315 entities, 0 requests wait, 12:34:56
");
        assert_eq!(hider.hide(&texts[1]), "\
12-24 01:00:01.000 D/Unity   ( 4711): *** sees ***, and *** at *** or ***
12-24 01:00:02.000 D/Unity   ( 4711): Berthas scene, OVRPlugin version 1.115.0.2, SSID: \"***\", serial=***, /Users/***/x
12-24 01:00:03.000 I/h3vr2-coop( 4711): told: *** is back.
");
        for t in &texts {
            assert!(!hider.finds_something(&Text(&hider.hide(t), t.1)), "{}", hider.hide(t));
        }
        let hidden: Vec<String> = texts.iter().map(|t| hider.hide(t)).collect();
        assert_eq!(hider.left_alone(&hidden.iter().map(|t| &t[..]).collect::<Vec<_>>()), 2);  // "scene" and "Unity"
    }

    /// Small letters, two letters, and a line that comes again and again: none of these makes a name less than one. Only what the logs of everybody have in them stays, and that is said.
    #[test]
    fn names_that_look_like_words() {
        let of_the_mod = " 1.0 I told: benedikt has joined.\n 2.0 I told: Al is back.\n 3.0 I told: is back has left.\n 4.0 E items: 'benedikt', 'Al' and \"Al\": Al is no key, Alan too; he is back\n";
        let of_the_game = "D/Unity ( 1): Hanna M benedikt\n".repeat(300);
        let words = ["is", "back", "no", "key"].map(String::from).into();
        let texts = [Text(of_the_mod, MODS), Text(&of_the_game, GAMES)];
        let hider = Hider::for_all(&texts, &["Hanna M".to_string()], &words);
        let hidden = [hider.hide(&texts[0]), hider.hide(&texts[1])];
        assert_eq!(hidden[0], " 1.0 I told: *** has joined.\n 2.0 I told: *** is back.\n 3.0 I told: *** has left.\n 4.0 E items: '***', '***' and \"***\": Al is no key, Alan too; he is back\n");
        assert_eq!(hidden[1], "D/Unity ( 1): *** ***\n".repeat(300));
        assert!(!hider.finds_something(&Text(&hidden[0], MODS)) && !hider.finds_something(&Text(&hidden[1], GAMES)));
        assert_eq!(hider.left_alone(&[&hidden[0], &hidden[1]]), 2);  // "Al" and "is back"
        assert_eq!(hider.left_alone(&[&hidden[1]]), 0);
    }
}
