//! Names as the mod takes them, sign for sign. Its own rules are in its src/net/names.cpp (clean_name) and src/base/letters.cpp, and stand here in the same order. What
//! the mod itself has said to a great many names lies in src/tests/names.txt, and MOD_READS asks it once more: see the tests at the end.
//!
//! A sign is what the eye takes for one: a letter with the marks above and below it, a flag, a picture of several. A name is counted in characters, and most signs
//! are one; but the mod cuts between two signs and never through one.

/// So many characters of a name are shown in the game.
pub const LONGEST: usize = 32;

/// More marks than any language needs on one letter. Somebody could build a tower of them, over what stands above his name.
const MOST_MARKS: usize = 4;

const APART: char = '\u{200C}';
const TOGETHER: char = '\u{200D}';
/// Of Mongolian: behind it stands the last vowel of a word, apart from the others.
const LAST_APART: char = '\u{180E}';
/// "In colour".
const COLOURED: char = '\u{FE0F}';
const BLACK_FLAG: char = '\u{1F3F4}';

/// The marks of Unicode 16 in the scripts that are in use today (general category M), out of the data of Unicode: THIRD-PARTY.txt of the mod says under which licence.
const MARKS: [(u32, u32); 190] = [
    (0x300, 0x36F), (0x483, 0x489), (0x591, 0x5BD), (0x5BF, 0x5BF), (0x5C1, 0x5C2), (0x5C4, 0x5C5), (0x5C7, 0x5C7), (0x610, 0x61A), (0x64B, 0x65F),
    (0x670, 0x670), (0x6D6, 0x6DC), (0x6DF, 0x6E4), (0x6E7, 0x6E8), (0x6EA, 0x6ED), (0x711, 0x711), (0x730, 0x74A), (0x7A6, 0x7B0), (0x7EB, 0x7F3),
    (0x7FD, 0x7FD), (0x816, 0x819), (0x81B, 0x823), (0x825, 0x827), (0x829, 0x82D), (0x859, 0x85B), (0x897, 0x89F), (0x8CA, 0x8E1), (0x8E3, 0x903),
    (0x93A, 0x93C), (0x93E, 0x94F), (0x951, 0x957), (0x962, 0x963), (0x981, 0x983), (0x9BC, 0x9BC), (0x9BE, 0x9C4), (0x9C7, 0x9C8), (0x9CB, 0x9CD),
    (0x9D7, 0x9D7), (0x9E2, 0x9E3), (0x9FE, 0x9FE), (0xA01, 0xA03), (0xA3C, 0xA3C), (0xA3E, 0xA42), (0xA47, 0xA48), (0xA4B, 0xA4D), (0xA51, 0xA51),
    (0xA70, 0xA71), (0xA75, 0xA75), (0xA81, 0xA83), (0xABC, 0xABC), (0xABE, 0xAC5), (0xAC7, 0xAC9), (0xACB, 0xACD), (0xAE2, 0xAE3), (0xAFA, 0xAFF),
    (0xB01, 0xB03), (0xB3C, 0xB3C), (0xB3E, 0xB44), (0xB47, 0xB48), (0xB4B, 0xB4D), (0xB55, 0xB57), (0xB62, 0xB63), (0xB82, 0xB82), (0xBBE, 0xBC2),
    (0xBC6, 0xBC8), (0xBCA, 0xBCD), (0xBD7, 0xBD7), (0xC00, 0xC04), (0xC3C, 0xC3C), (0xC3E, 0xC44), (0xC46, 0xC48), (0xC4A, 0xC4D), (0xC55, 0xC56),
    (0xC62, 0xC63), (0xC81, 0xC83), (0xCBC, 0xCBC), (0xCBE, 0xCC4), (0xCC6, 0xCC8), (0xCCA, 0xCCD), (0xCD5, 0xCD6), (0xCE2, 0xCE3), (0xCF3, 0xCF3),
    (0xD00, 0xD03), (0xD3B, 0xD3C), (0xD3E, 0xD44), (0xD46, 0xD48), (0xD4A, 0xD4D), (0xD57, 0xD57), (0xD62, 0xD63), (0xD81, 0xD83), (0xDCA, 0xDCA),
    (0xDCF, 0xDD4), (0xDD6, 0xDD6), (0xDD8, 0xDDF), (0xDF2, 0xDF3), (0xE31, 0xE31), (0xE34, 0xE3A), (0xE47, 0xE4E), (0xEB1, 0xEB1), (0xEB4, 0xEBC),
    (0xEC8, 0xECE), (0xF18, 0xF19), (0xF35, 0xF35), (0xF37, 0xF37), (0xF39, 0xF39), (0xF3E, 0xF3F), (0xF71, 0xF84), (0xF86, 0xF87), (0xF8D, 0xF97),
    (0xF99, 0xFBC), (0xFC6, 0xFC6), (0x102B, 0x103E), (0x1056, 0x1059), (0x105E, 0x1060), (0x1062, 0x1064), (0x1067, 0x106D), (0x1071, 0x1074),
    (0x1082, 0x108D), (0x108F, 0x108F), (0x109A, 0x109D), (0x135D, 0x135F), (0x1712, 0x1715), (0x1732, 0x1734), (0x1752, 0x1753), (0x1772, 0x1773),
    (0x17B4, 0x17D3), (0x17DD, 0x17DD), (0x180B, 0x180D), (0x180F, 0x180F), (0x1885, 0x1886), (0x18A9, 0x18A9), (0x1920, 0x192B), (0x1930, 0x193B),
    (0x1A17, 0x1A1B), (0x1A55, 0x1A5E), (0x1A60, 0x1A7C), (0x1A7F, 0x1A7F), (0x1AB0, 0x1ACE), (0x1B00, 0x1B04), (0x1B34, 0x1B44), (0x1B6B, 0x1B73),
    (0x1B80, 0x1B82), (0x1BA1, 0x1BAD), (0x1BE6, 0x1BF3), (0x1C24, 0x1C37), (0x1CD0, 0x1CD2), (0x1CD4, 0x1CE8), (0x1CED, 0x1CED), (0x1CF4, 0x1CF4),
    (0x1CF7, 0x1CF9), (0x1DC0, 0x1DFF), (0x20D0, 0x20F0), (0x2CEF, 0x2CF1), (0x2D7F, 0x2D7F), (0x2DE0, 0x2DFF), (0x302A, 0x302F), (0x3099, 0x309A),
    (0xA66F, 0xA672), (0xA674, 0xA67D), (0xA69E, 0xA69F), (0xA6F0, 0xA6F1), (0xA802, 0xA802), (0xA806, 0xA806), (0xA80B, 0xA80B), (0xA823, 0xA827),
    (0xA82C, 0xA82C), (0xA880, 0xA881), (0xA8B4, 0xA8C5), (0xA8E0, 0xA8F1), (0xA8FF, 0xA8FF), (0xA926, 0xA92D), (0xA947, 0xA953), (0xA980, 0xA983),
    (0xA9B3, 0xA9C0), (0xA9E5, 0xA9E5), (0xAA29, 0xAA36), (0xAA43, 0xAA43), (0xAA4C, 0xAA4D), (0xAA7B, 0xAA7D), (0xAAB0, 0xAAB0), (0xAAB2, 0xAAB4),
    (0xAAB7, 0xAAB8), (0xAABE, 0xAABF), (0xAAC1, 0xAAC1), (0xAAEB, 0xAAEF), (0xAAF5, 0xAAF6), (0xABE3, 0xABEA), (0xABEC, 0xABED), (0xFB1E, 0xFB1E),
    (0xFE00, 0xFE0F), (0xFE20, 0xFE2F),
];

/// A name as the mod takes it: without what nobody can see, but for joiners between letters that look different with them and for what makes a black flag that of
/// England; its blanks one by one and none at the ends; a slash for a backslash, which is a command to the game's texts; at most four marks on one letter; and so
/// many whole signs of it as are no more than 32 characters. Empty: nothing is left of it.
pub fn clean_name(name: &str) -> String {
    cut(all_of(&name.chars().collect::<Vec<_>>()))
}

/// The same for what stands in a file. It need not be UTF-8: what is none becomes a question mark in a box, as often as in the mod.
pub fn name_in_bytes(name: &[u8]) -> String {
    cut(all_of(&characters(name)))
}

/// Does all of this name fit into the game? The mod cuts a longer one.
pub fn name_fits(name: &str) -> bool {
    (1..=LONGEST).contains(&all_of(&name.chars().collect::<Vec<_>>()).len())
}

fn characters(mut bytes: &[u8]) -> Vec<char> {
    let mut all = Vec::new();
    while let Some((&first, rest)) = bytes.split_first() {
        bytes = rest;
        let more = match first {
            0..0x80 => 0,
            0xC2..0xE0 => 1,
            0xE0..0xF0 => 2,
            0xF0..=0xF4 => 3,
            _ => {
                all.push(char::REPLACEMENT_CHARACTER);
                continue;
            }
        };
        let mut c = u32::from(first) & if more == 0 { 0x7F } else { 0x3F >> more };
        let (mut left, lowest) = (more, [0, 0x80, 0x800, 0x10000][more]);
        while left > 0
            && let Some((next, rest)) = bytes.split_first().filter(|(next, _)| *next & 0xC0 == 0x80)
        {
            (c, bytes, left) = (c << 6 | u32::from(next & 0x3F), rest, left - 1);
        }
        all.push(char::from_u32(c).filter(|_| left == 0 && c >= lowest).unwrap_or(char::REPLACEMENT_CHARACTER));
    }
    all
}

/// Everything of it that the mod shows, at whatever length.
fn all_of(name: &[char]) -> Vec<char> {
    let mut out = Vec::new();
    let (mut last, mut blank, mut marks) = ('\0', false, 0);
    let mut at = 0;
    while let Some(&c) = name.get(at) {
        at += 1;
        if is_blank(c) {
            blank = !out.is_empty();
            continue;
        }
        if is_invisible(c) {
            // Some of them say how the letters beside them look. But when the mark behind one goes, it would be left behind.
            let after = name.get(at).copied().unwrap_or('\0');
            if blank || last == '\0' || !has_a_meaning(last, c, after) || marks >= MOST_MARKS && piles_up(after) {
                continue;
            }
        }
        // A joiner between two marks begins no new letter.
        if !is_joiner(c) {
            marks = if piles_up(c) { marks + 1 } else { 0 };
        }
        if marks > MOST_MARKS {
            continue;
        }
        if blank {
            out.push(' ');
        }
        blank = false;
        last = if c == '\\' { '/' } else { c };
        out.push(last);
        if last == BLACK_FLAG {
            let part = which_part(&name[at..]);
            out.extend(&name[at..at + part]);
            at += part;
        }
    }
    out
}

/// Whole signs only, unless one alone is longer than a name can be.
fn cut(mut name: Vec<char>) -> String {
    let mut end = 0;
    while end < LONGEST && end < name.len() {
        let sign = first_sign(&name[end..]);
        if end > 0 && end + sign > LONGEST {
            break;
        }
        end += sign;
    }
    name.truncate(end.min(LONGEST));
    // What a joiner stood before can be gone, and then it means nothing any more.
    while let [before @ .., last] = &name[..]
        && is_joiner(*last)
        && !has_a_meaning(before.last().copied().unwrap_or('\0'), *last, '\0')
    {
        name.pop();
    }
    while name.last() == Some(&' ') {
        name.pop();
    }
    name.into_iter().collect()
}

fn is_blank(c: char) -> bool {
    matches!(c, ' ' | '\t' | '\n' | '\r' | '\u{A0}' | '\u{1680}' | '\u{2000}'..='\u{200A}' | '\u{2028}' | '\u{2029}' | '\u{202F}' | '\u{205F}' | '\u{3000}')
}

/// What nobody can see: control characters, marks that turn the direction of writing, letters without a shape. And the last two of every 65536, which are none.
fn is_invisible(c: char) -> bool {
    matches!(c, '\0'..='\u{1F}' | '\u{7F}'..='\u{9F}' | '\u{AD}' | '\u{61C}' | '\u{115F}' | '\u{1160}' | '\u{180E}' | '\u{200B}'..='\u{200F}' | '\u{202A}'..='\u{202E}'
        | '\u{2060}'..='\u{206F}' | '\u{3164}' | '\u{FE00}'..='\u{FE0F}' | '\u{FEFF}' | '\u{FFA0}' | '\u{FFF0}'..='\u{FFFB}' | '\u{E0000}'..='\u{E0FFF}')
        || u32::from(c) & 0xFFFE == 0xFFFE
}

fn is_joiner(c: char) -> bool {
    [APART, TOGETHER, LAST_APART].contains(&c)
}

/// Whether one of them, or the sign for "in colour", means something between these two.
fn has_a_meaning(before: char, joiner: char, after: char) -> bool {
    let both = |are: fn(char) -> bool| are(before) && are(after);
    match joiner {
        LAST_APART => matches!(before, '\u{180B}'..='\u{18AA}') && matches!(after, '\u{1820}'..='\u{18AA}'),
        APART => both(is_arabic) || both(is_of_india),
        TOGETHER => (is_picture(before) || matches!(before, '\u{FE0E}' | COLOURED | '\u{1F3FB}'..='\u{1F3FF}')) && is_picture(after) || both(is_arabic) || is_of_india(before),
        COLOURED => is_picture(before) || after == '\u{20E3}' && matches!(before, '0'..='9' | '#' | '*'),
        _ => false,
    }
}

/// Behind a black flag: which part of a country it is for, England, Scotland or Wales, in letters that nobody sees. How many; 0: nothing of that kind.
fn which_part(behind_the_flag: &[char]) -> usize {
    let letters = behind_the_flag.iter().take(6).take_while(|c| matches!(c, '\u{E0030}'..='\u{E0039}' | '\u{E0061}'..='\u{E007A}')).count();
    if letters > 0 && behind_the_flag.get(letters) == Some(&'\u{E007F}') { letters + 1 } else { 0 }
}

// ---- what the eye takes for one sign

/// How many characters the first one has.
fn first_sign(name: &[char]) -> usize {
    let mut n = 1.min(name.len());
    while n < name.len() && goes_with(name[n - 1], name[n], n == 1 && half_a_flag(name[0])) {
        n += 1;
    }
    n
}

/// Whether a character belongs to the sign that ends with `last` so far. `half`: that is the first half of a flag and nothing more.
fn goes_with(last: char, c: char, half: bool) -> bool {
    let is_am = matches!(c, '\u{E33}' | '\u{EB3}'); // of Thai and Lao: half of it stands above the letter before it
    // The parts of a Korean syllable, for names that come in pieces.
    let (lead, vowel) = (matches!(last, '\u{1100}'..='\u{1112}'), |c| matches!(c, '\u{1161}'..='\u{1175}'));
    half && half_a_flag(c)
        || is_mark(c)
        || is_am
        || is_joiner(c)
        || last == TOGETHER && (is_picture(c) || is_of_india(c))
        || binds(last) && is_of_india(c)
        || lead && vowel(c)
        || vowel(last) && matches!(c, '\u{11A8}'..='\u{11C2}')
}

fn half_a_flag(c: char) -> bool {
    matches!(c, '\u{1F1E6}'..='\u{1F1FF}')
}

/// Written above, below or behind the letter before it, and no sign of its own.
fn is_mark(c: char) -> bool {
    let after = MARKS.partition_point(|(_, last)| *last < u32::from(c));
    MARKS.get(after).is_some_and(|(first, _)| *first <= u32::from(c)) || matches!(c, '\u{1F3FB}'..='\u{1F3FF}' | '\u{E0020}'..='\u{E007F}')
}

/// One of those marks that stand above or below each other, as many as there are: not what says something about a picture.
fn piles_up(c: char) -> bool {
    is_mark(c) && (c < '\u{FE00}' || matches!(c, '\u{FE20}'..='\u{FE2F}'))
}

fn is_picture(c: char) -> bool {
    matches!(c, '\u{1F000}'..='\u{1FAFF}' | '\u{2600}'..='\u{27BF}' | '\u{2300}'..='\u{23FF}' | '\u{2B00}'..='\u{2BFF}' | '\u{2190}'..='\u{21FF}' | '\u{25A0}'..='\u{25FF}'
        | '\u{A9}' | '\u{AE}' | '\u{203C}' | '\u{2049}' | '\u{2122}' | '\u{2139}' | '\u{3030}' | '\u{303D}' | '\u{3297}' | '\u{3299}')
}

/// The scripts whose letters join: Arabic, Syriac, N'Ko, Mandaic, Mongolian. One sign of the Arabic ones only turns the direction of writing, and nobody sees it.
fn is_arabic(c: char) -> bool {
    matches!(c, '\u{600}'..='\u{77F}' | '\u{7C0}'..='\u{7FF}' | '\u{840}'..='\u{8FF}' | '\u{1800}'..='\u{18AF}') && c != LAST_APART && c != '\u{61C}'
}

/// The scripts of India and their neighbours, Burmese and Khmer.
fn is_of_india(c: char) -> bool {
    matches!(c, '\u{900}'..='\u{DFF}' | '\u{1000}'..='\u{109F}' | '\u{1780}'..='\u{17FF}')
}

/// The mark that binds the consonant before it to the one behind it. That of Sinhala does it only with a joiner behind it, and is not among these.
fn binds(c: char) -> bool {
    matches!(c, '\u{94D}' | '\u{9CD}' | '\u{A4D}' | '\u{ACD}' | '\u{B4D}' | '\u{C4D}' | '\u{CCD}' | '\u{D4D}' | '\u{1039}' | '\u{17D2}')
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use crate::files::{hex, sha256_of};
    use std::ffi::OsStr;
    use std::io::Write;
    use std::path::Path;
    use std::process::{Command, Stdio};

    /// What the mod itself has said. Nobody writes an answer into it: see its head.
    const SAID: &str = include_str!("tests/names.txt");

    /// Of these each one is put between others: where one of the rules begins or ends is among them.
    fn every() -> impl Iterator<Item = char> {
        (0..0x20000).chain(0x2FFFE..0x30001).chain(0xDFFFE..0xE1002).chain(0xFFFFE..0x100001).chain(0x10FFFE..0x110000).filter_map(char::from_u32)
    }

    fn written(name: &str) -> String {
        name.chars().map(|c| if c == '\\' { "\\\\".into() } else if matches!(c, ' '..='~') { c.to_string() } else { c.escape_unicode().to_string() }).collect()
    }

    /// "\u{...}" is a character, "\x.." a byte of what is no UTF-8, and "\\" the backslash itself.
    fn read(written: &str) -> Vec<u8> {
        let (mut name, mut rest) = (Vec::new(), written);
        while let Some((before, behind)) = rest.split_once('\\') {
            name.extend(before.bytes());
            let number = |digits: &str| u32::from_str_radix(digits, 16).unwrap();
            rest = if let Some(behind) = behind.strip_prefix("u{") {
                let (digits, behind) = behind.split_once('}').unwrap();
                name.extend(char::from_u32(number(digits)).unwrap().to_string().bytes());
                behind
            } else if let Some(behind) = behind.strip_prefix('x') {
                name.push(number(&behind[..2]) as u8);
                &behind[2..]
            } else {
                name.push(b'\\');
                &behind[1..]
            };
        }
        name.extend(rest.bytes());
        name
    }

    /// The columns of each line. Two: a name, and as the mod takes it. Three: what stands before and behind each of `every`, and the sum of all that the mod says to them.
    fn said() -> impl Iterator<Item = Vec<&'static str>> {
        SAID.lines().filter(|l| !l.is_empty() && !l.starts_with("//")).map(|l| l.split('\t').collect())
    }

    fn between(before: &str, behind: &str) -> impl Iterator<Item = String> {
        let [before, behind] = [before, behind].map(|w| String::from_utf8(read(w)).unwrap());
        every().map(move |c| format!("{before}{c}{behind}"))
    }

    #[test]
    fn names_as_the_mod_has_taken_them() {
        let (mut names, mut sums) = (0, 0);
        for line in said() {
            match line[..] {
                [name, taken] => {
                    let bytes = read(name);
                    assert_eq!(written(&name_in_bytes(&bytes)), taken, "{name}");
                    if let Ok(typed) = std::str::from_utf8(&bytes) {
                        assert_eq!(written(&clean_name(typed)), taken, "{name}");
                    }
                    names += 1;
                }
                [before, behind, sum] => {
                    let all: String = between(before, behind).map(|name| clean_name(&name) + "\n").collect();
                    assert_eq!(sha256_of(all.as_bytes()), sum, "between \"{before}\" and \"{behind}\" the mod says something else to one of them. MOD_READS says to which");
                    sums += 1;
                }
                _ => panic!("{line:?}"),
            }
        }
        assert!(names > 300 && sums > 20, "{names}, {sums}");
    }

    #[test]
    fn thirty_two_characters_and_no_more() {
        let family = "\u{1f468}\u{200d}\u{1f469}\u{200d}\u{1f467}";
        let a = |n: usize| "a".repeat(n);
        for (name, fits) in [
            ("ş".repeat(32), true),
            ("ş".repeat(33), false),
            (format!(" {} \u{200b}", "\u{1f980}".repeat(32)), true),
            (" ".into(), false),
            (String::new(), false),
            // One picture is one sign, and five characters.
            (a(27) + family, true),
            (a(28) + family, false),
        ] {
            assert_eq!(name_fits(&name), fits, "{name}");
        }
        assert_eq!((clean_name(&(a(28) + family)), clean_name(&(a(40) + family))), (a(28), a(32)));
    }

    /// Nobody can type half a sign that fits: whatever fits is taken as a whole, and what is taken fits.
    #[test]
    fn what_fits_is_taken_as_a_whole() {
        for name in some_names(20_000, 11) {
            let (taken, whole) = (clean_name(&name), all_of(&name.chars().collect::<Vec<_>>()));
            assert!(taken.chars().count() <= LONGEST && (taken.is_empty() || name_fits(&taken)), "{}", written(&name));
            let whole = whole.iter().collect::<String>();
            // A joiner at the end can still go.
            assert!(!name_fits(&name) || whole.trim_end_matches(is_joiner) == taken.trim_end_matches(is_joiner), "{}", written(&name));
            // The mod takes it once more when it reads the file, and so does that of everybody else.
            assert_eq!(written(&clean_name(&taken)), written(&taken), "{}", written(&name));
        }
    }

    /// What the mod's own reader says to all of this, one answer for each.
    pub fn ask(judge: &OsStr, what: &[&OsStr], all: impl Iterator<Item = Vec<u8>>, ends: &str) -> Vec<String> {
        let mut child = Command::new(judge).args(what).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
        let lines: String = all.map(|bytes| hex(&bytes) + "\n").collect();
        let mut to = child.stdin.take().unwrap();
        let writer = std::thread::spawn(move || to.write_all(lines.as_bytes()).unwrap());
        let said = String::from_utf8_lossy(&child.wait_with_output().unwrap().stdout).into_owned();
        writer.join().unwrap();
        said.split_terminator(ends).map(String::from).collect()
    }

    /// A row of numbers that is the same each time.
    pub fn dice(mut seed: u64) -> impl FnMut(usize) -> usize {
        move |below| {
            seed = seed.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
            (seed >> 33) as usize % below
        }
    }

    /// Names out of what people write, of what looks different beside others, and of what nobody can see: whole signs, halves of them, and the last and the first of
    /// each kind. Many of them are about as long as a name can be.
    pub fn some_names(how_many: usize, seed: u64) -> impl Iterator<Item = String> {
        const WHOLE: &[&str] = &[
            "a", "Z", "9", "ı", "Ş", "İ", " ", "#", "\\", "/", "\u{645}\u{6cc}\u{200c}\u{62e}\u{648}\u{627}\u{647}\u{645}", "\u{628}\u{200d}", "\u{628}\u{651}\u{64e}", "\u{5e9}\u{5c1}\u{5b8}",
            "\u{915}\u{94d}\u{200d}\u{937}", "\u{915}\u{94d}\u{937}", "\u{dc1}\u{dca}\u{200d}\u{dbb}\u{dd3}", "\u{9b0}\u{200d}\u{9cd}\u{9af}", "\u{17a1}\u{17d2}\u{1780}", "\u{e19}\u{e49}\u{e33}",
            "\u{1112}\u{1161}\u{11ab}", "\u{d55c}", "\u{5f20}", "\u{182a}\u{180b}\u{1820}\u{180e}\u{1820}", "e\u{302}\u{301}", "\u{1f468}\u{200d}\u{1f469}\u{200d}\u{1f467}",
            "\u{1f469}\u{1f3fd}\u{200d}\u{1f680}", "\u{2764}\u{fe0f}\u{200d}\u{1f525}", "\u{1f1f9}\u{1f1f7}", "1\u{fe0f}\u{20e3}", "\u{1f3f4}\u{e0067}\u{e0062}\u{e0065}\u{e006e}\u{e0067}\u{e007f}",
            "\u{1f3f4}\u{200d}\u{2620}\u{fe0f}", "\u{a9}\u{fe0f}", "\u{2068}\u{627}\u{2069}", "\u{64e}\u{200c}\u{64e}\u{200c}", "\u{628}\u{200c}\u{61c}",
        ];
        /// The first and the last of each kind that a rule names.
        const EDGES: &[u32] = &[
            0x00, 0x09, 0x0A, 0x0D, 0x1F, 0x20, 0x23, 0x2A, 0x30, 0x39, 0x7F, 0x9F, 0xA0, 0xA9, 0xAD, 0xAE, 0x2FF, 0x300, 0x36F, 0x5BE, 0x600, 0x61C, 0x64B, 0x67F, 0x6FF, 0x74F, 0x780, 0x7A6, 0x7C0, 0x7FF,
            0x840, 0x8FF, 0x900, 0x94D, 0x9CD, 0xD4D, 0xDCA, 0xDFF, 0xE33, 0xE48, 0xEB3, 0xFFF, 0x1000, 0x1039, 0x109F, 0x1100, 0x1112, 0x115F, 0x1160, 0x1161, 0x1175, 0x11A8, 0x11C2, 0x1680, 0x1780, 0x17B4,
            0x17D2, 0x17FF, 0x1800, 0x180A, 0x180B, 0x180E, 0x180F, 0x1820, 0x18AA, 0x18AF, 0x2000, 0x200A, 0x200B, 0x200C, 0x200D, 0x200E, 0x200F, 0x2028, 0x202A, 0x202E, 0x202F, 0x203C, 0x205F, 0x2060,
            0x206F, 0x20D0, 0x20E3, 0x20F0, 0x2190, 0x23FF, 0x2600, 0x27BF, 0x3000, 0x302A, 0x3164, 0x3299, 0xD7FF, 0xE000, 0xF8FF, 0xFDFF, 0xFE00, 0xFE0E, 0xFE0F, 0xFE20, 0xFE2F, 0xFEFF, 0xFFA0, 0xFFF0,
            0xFFFB, 0xFFFD, 0xFFFE, 0xFFFF, 0x1F000, 0x1F1E6, 0x1F1FF, 0x1F3F4, 0x1F3FB, 0x1F3FF, 0x1FAFF, 0xE0000, 0xE0020, 0xE0030, 0xE0061, 0xE007A, 0xE007F, 0x10FFFF,
        ];
        let mut random = dice(seed);
        (0..how_many).map(move |n| {
            let mut name = "x".repeat([0, 0, 0, 0, 20, 26, 29, 30, 31, 32][random(10)]);
            for _ in 0..random(if n % 7 == 0 { 40 } else { 9 }) {
                match random(5) {
                    0 | 1 => name += WHOLE[random(WHOLE.len())],
                    2 => name.push(char::from_u32(EDGES[random(EDGES.len())]).unwrap()),
                    // A piece of a sign, and the same mark again and again.
                    3 => name.extend(WHOLE[random(WHOLE.len())].chars().take(1 + random(3))),
                    _ => name.extend(std::iter::repeat_n(['\u{301}', '\u{651}', '\u{94d}', '\u{200d}', ' '][random(5)], random(7))),
                }
            }
            name
        })
    }

    /// MOD_READS: the mod's own reader, compiled for the PC. It has to say the same, to more than a million names. With MOD_SPEAKS as well its answers are written into
    /// src/tests/names.txt anew: that is for a mod with other rules.
    #[test]
    #[ignore = "only with MOD_READS, the mod's own reader"]
    fn like_the_mod_itself() {
        let judge = std::env::var_os("MOD_READS").expect("MOD_READS: the mod's own reader");
        let asked = |names: &[Vec<u8>]| -> Vec<Vec<u8>> {
            let said = ask(&judge, &["names".as_ref()], names.iter().cloned(), "\n");
            assert_eq!(said.len(), names.len());
            let byte = |two: &[u8]| u8::from_str_radix(std::str::from_utf8(two).unwrap(), 16).unwrap();
            said.iter().map(|s| s.trim_start_matches('-').as_bytes().chunks(2).map(byte).collect()).collect()
        };
        let same = |names: &[Vec<u8>]| {
            for (name, said) in names.iter().zip(asked(names)) {
                assert_eq!(written(&name_in_bytes(name)), written(std::str::from_utf8(&said).unwrap()), "{}", written(&String::from_utf8_lossy(name)));
            }
        };

        let speaks = std::env::var_os("MOD_SPEAKS").is_some();
        let mut file: String = SAID.lines().take_while(|l| l.starts_with("//")).map(|l| format!("{l}\n")).collect();
        for line in said() {
            let answer = match line[..] {
                [before, behind, _] => {
                    let names: Vec<Vec<u8>> = between(before, behind).map(String::into_bytes).collect();
                    if !speaks {
                        same(&names);
                    }
                    sha256_of(&asked(&names).join(&b'\n').into_iter().chain([b'\n']).collect::<Vec<_>>())
                }
                [name, ..] => written(&String::from_utf8(asked(&[read(name)]).remove(0)).unwrap()),
                [] => unreachable!(),
            };
            let asks = &line[..if line.len() == 3 { 2 } else { 1 }];
            file += &format!("{}\t{answer}\n", asks.join("\t"));
        }
        if speaks {
            std::fs::write(Path::new(env!("CARGO_MANIFEST_DIR")).join("src/tests/names.txt"), file).unwrap();
            return;
        }
        assert!(file == SAID, "the mod says something else by now than in src/tests/names.txt");

        for seed in 0..5 {
            same(&some_names(200_000, seed).map(String::into_bytes).collect::<Vec<_>>());
        }
        // And what is no UTF-8: some bytes are other ones, or the end is missing.
        let mut random = dice(3);
        let damaged = some_names(200_000, 9).map(|name| {
            let mut name = name.into_bytes();
            for _ in 0..1 + random(3) {
                if !name.is_empty() {
                    let at = random(name.len());
                    name[at] = [random(256), 0xC0 + random(64), 0x80 + random(64)][random(3)] as u8;
                }
            }
            name.truncate(name.len() - random(4).min(name.len()));
            name
        });
        same(&damaged.collect::<Vec<_>>());
    }
}
