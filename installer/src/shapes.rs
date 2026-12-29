//! Whose shapes the Chinese signs in a name have. China, Japan and Korea share most of them and draw some in different ways, and the signs do not say from where a
//! name is: 田中直樹 is written alike everywhere. The PC on which somebody types his name does say it, by the languages that he has there. So this program asks
//! Windows for them, and tells the mod in coop.cfg, beside the name (`name_shapes`; the manual of the mod says how it is meant).
//!
//! All of it is decided here: what is set by itself, what somebody has chosen by hand, what of that is kept, and what the field for the name shows.

use crate::names::{clean_name, name_fits};
use crate::system;
use serde::{Deserialize, Serialize};

/// In coop.cfg and in the page they are called as here, in small letters.
#[derive(Serialize, Deserialize, Clone, Copy, PartialEq, Debug)]
#[serde(rename_all = "lowercase")]
pub enum Shapes {
    Japan,
    Korea,
    China,
    Taiwan,
    HongKong,
}
use Shapes::{China, HongKong, Japan, Korea, Taiwan};

impl Shapes {
    pub const ALL: [Shapes; 5] = [Japan, Korea, China, Taiwan, HongKong];

    /// The word for it in coop.cfg.
    pub fn word(self) -> &'static str {
        match self {
            Japan => "japan",
            Korea => "korea",
            China => "china",
            Taiwan => "taiwan",
            HongKong => "hongkong",
        }
    }

    /// None: the mod knows no such word, and takes it as if nobody had said anything.
    pub fn of_word(word: &str) -> Option<Shapes> {
        Shapes::ALL.into_iter().find(|s| s.word().eq_ignore_ascii_case(word))
    }

    /// The language by which a page draws them like that.
    fn language(self) -> &'static str {
        match self {
            Japan => "ja",
            Korea => "ko",
            China => "zh-CN",
            Taiwan => "zh-TW",
            HongKong => "zh-HK",
        }
    }

    /// Of a language in the list of Windows: "ja", "zh-TW", "zh-Hant-HK". Whoever writes the short signs has those of the mainland, wherever he is.
    fn of_language(tag: &str) -> Option<Shapes> {
        let tag = tag.to_ascii_lowercase();
        let mut parts = tag.split('-');
        let language = parts.next()?;
        // Behind a single letter stands something else, a calendar for example.
        let more: Vec<&str> = parts.take_while(|p| p.len() > 1).collect();
        let has = |part| more.contains(&part);
        match language {
            "ja" => Some(Japan),
            "ko" => Some(Korea),
            "zh" | "yue" if has("hans") => Some(China),
            "zh" | "yue" if has("hk") || has("mo") => Some(HongKong),
            "zh" | "yue" if has("tw") || has("hant") => Some(Taiwan),
            "zh" => Some(China),
            _ => None,
        }
    }

    /// The code page of Windows with the signs that are in use there. It has none for Hong Kong: a sign that only they have there counts as one that they don't write.
    fn code_page(self) -> u32 {
        match self {
            Japan => 932,
            Korea => 949,
            China => 20936, // not 936: that one has the signs of all of them
            Taiwan | HongKong => 950,
        }
    }

    fn is_chinese(self) -> bool {
        matches!(self, China | Taiwan | HongKong)
    }
}

/// Those of Chinese, Japanese and Korean that stand in the list of Windows, in its order.
pub fn of_languages(list: &[String]) -> Vec<Shapes> {
    list.iter().filter_map(|tag| Shapes::of_language(tag)).collect()
}

/// One of the signs that they share and draw in different ways: the same ones as in the mod (is_of_china in its src/base/letters.cpp).
fn is_shared(c: char) -> bool {
    matches!(c, '\u{2E80}'..='\u{2FDF}' | '\u{3400}'..='\u{9FFF}' | '\u{F900}'..='\u{FAFF}' | '\u{20000}'..='\u{3FFFF}')
}

/// Only for such a name it has a meaning at all.
fn has_shared_signs(name: &str) -> bool {
    name.chars().any(is_shared)
}

/// What the first letter says that only one of them has: kana, hangul, bopomofo. As in the mod it is every kind of them: ﾀ of half the width, ㅋ that is no whole syllable, and later ones.
fn says_itself(name: &str) -> Option<Shapes> {
    name.chars().find_map(|c| match c {
        '\u{3040}'..='\u{30FF}' | '\u{31F0}'..='\u{31FF}' | '\u{FF66}'..='\u{FF9F}' => Some(Japan),
        '\u{AC00}'..='\u{D7A3}' | '\u{1100}'..='\u{11FF}' | '\u{3131}'..='\u{318E}' | '\u{A960}'..='\u{A97F}' | '\u{D7B0}'..='\u{D7FF}' | '\u{FFA0}'..='\u{FFDC}' => Some(Korea),
        '\u{3100}'..='\u{312F}' | '\u{31A0}'..='\u{31BF}' => Some(Taiwan),
        _ => None,
    })
}

/// What the mod takes when nobody has said anything (which_of_china in its src/game/letters/font_files.cpp).
fn by_the_mod(name: &str) -> Shapes {
    says_itself(name).unwrap_or(China)
}

/// Whether everybody there could write this name. 々, which repeats a sign, is one more that not all of them have.
fn is_written(name: &str, there: Shapes) -> bool {
    name.chars().filter(|c| is_shared(*c) || *c == '\u{3005}').all(|c| system::is_in_code_page(c, there.code_page()))
}

/// The languages of a PC choose, and what stands in the name only among them: a Chinese who writes の has a Chinese name. The first language counts, unless the name has a sign
/// that is not written there, and all of them are written where another one of the list is. None: the list has none of these languages.
fn by_the_languages(name: &str, languages: &[Shapes]) -> Option<Shapes> {
    let listed = |s: Shapes| languages.contains(&s).then_some(s);
    let itself = says_itself(name).and_then(|s| listed(s).or(if s == Taiwan { listed(HongKong) } else { None }));
    itself.into_iter().chain(languages.iter().copied()).find(|s| is_written(name, *s)).or(languages.first().copied())
}

/// A name, and whose shapes somebody has said that it has.
#[derive(Default, Clone, PartialEq, Debug)]
pub struct Called {
    pub name: String,
    pub shapes: Option<Shapes>,
}

/// What stands in the field for the name, whether it has been typed there, and what has been chosen for it by hand.
pub struct InTheField<'a> {
    pub name: &'a str,
    pub typed: bool,
    pub chosen: Option<Shapes>,
}

/// What of it is written into coop.cfg. None: what stands there stays.
#[derive(PartialEq, Debug)]
pub struct Anew {
    /// Without a name the mod calls him "Player" and a number.
    pub name: Option<String>,
    /// With a new name None means that nobody knows it, and what stood there goes: it was about the old one.
    pub shapes: Option<Shapes>,
}

/// What the page is told about the name in the field. The last six say something only when there is a sign in it for which it matters.
#[derive(Serialize, Default, PartialEq, Debug)]
pub struct Judged {
    /// "none", "fits" or "long"
    pub is: &'static str,
    /// So the others will see it, and so does he: `lang` draws it like that.
    pub shapes: Option<Shapes>,
    pub lang: Option<&'static str>,
    /// What he has chosen by hand, as long as that holds.
    pub chosen: Option<Shapes>,
    /// What is shown is what he has chosen for this name when the program was open an earlier time. It holds on when he types on now, like any other choice.
    pub chosen_before: Option<Shapes>,
    /// What he can choose between on this PC, that which is shown now among them, and what comes after that.
    pub sides: Vec<Shapes>,
    pub next: Option<Shapes>,
}

/// Everything by which it is decided.
pub struct Known {
    /// On the headset.
    pub there: Called,
    /// The last name that somebody has typed on this PC.
    pub typed_before: String,
    /// The last one for which somebody has chosen by hand here, also when it only came from a headset. What comes by itself is not kept: it comes again.
    pub chosen_before: Called,
    /// Of this PC, as `of_languages` has them.
    pub languages: Vec<Shapes>,
}

impl Known {
    /// None: nobody has said it, and this PC does not know it.
    fn shapes_of(&self, name: &str, typed: bool, chosen: Option<Shapes>) -> Option<Shapes> {
        if !has_shared_signs(name) {
            return None;
        }
        let said = || [&self.there, &self.chosen_before].into_iter().filter(|c| c.name == name).find_map(|c| c.shapes);
        // Somebody who has typed another name here has this PC, and only helps whoever has the headset: then his languages say nothing about that name. Two who share a PC look the
        // same from here. But a wrong word would stay, also at his own PC, and without one he only has to type his name once more.
        let is_a_friends_pc = !typed && !self.typed_before.is_empty() && self.typed_before != name;
        chosen.or_else(said).or_else(|| by_the_languages(name, &self.languages).filter(|_| !is_a_friends_pc))
    }

    /// For coop.cfg. A name that has been typed counts, and an empty field means that he wants none. If not, the one on the headset stays, and only if there is none the
    /// one that he has typed an earlier time comes. What stands in the field without having been typed can be from another headset: then what has been chosen for it doesn't count.
    pub fn anew(&self, field: &InTheField) -> Anew {
        let shown = clean_name(field.name);
        let (name, is_new) = match (field.typed, &self.there.name) {
            (true, _) => (shown.clone(), true),
            (false, there) if there.is_empty() => (self.typed_before.clone(), true),
            (false, there) => (there.clone(), false),
        };
        let shapes = self.shapes_of(&name, field.typed, field.chosen.filter(|_| shown == name));
        // What is there already stays as he has it there.
        Anew { shapes: shapes.filter(|s| is_new || self.there.shapes != Some(*s)), name: is_new.then_some(name) }
    }

    /// For a coop.cfg that is made without his having been read: everything as the field shows it, also when the name in it is that of the headset on the cable and nobody has typed it.
    pub fn as_shown(&self, field: &InTheField) -> Anew {
        let name = clean_name(field.name);
        Anew { shapes: self.shapes_of(&name, field.typed, field.chosen), name: Some(name) }
    }

    /// For the page. What has been chosen by hand holds until there is no such sign in the name any more.
    pub fn judged(&self, field: &InTheField) -> Judged {
        let clean = clean_name(field.name);
        let (is, name) = if clean.is_empty() { ("none", &clean[..]) } else if name_fits(field.name) { ("fits", &clean[..]) } else { ("long", field.name) };
        if !has_shared_signs(name) {
            return Judged { is, ..Judged::default() };
        }
        let without_him = self.shapes_of(name, field.typed, None).unwrap_or(by_the_mod(name));
        let shapes = field.chosen.unwrap_or(without_him);
        // In the panel of the mod he can have written something behind it since, or taken a sign away: there what is said holds as well, for as long as one of these signs is left.
        let signs = |name: &str| name.chars().filter(|c| is_shared(*c)).collect::<String>();
        let chosen_before = self.chosen_before.shapes.filter(|s| *s == without_him && signs(&self.chosen_before.name).starts_with(&signs(name)));
        let sides = self.sides(without_him, shapes);
        let next = sides.iter().cycle().skip_while(|s| **s != shapes).nth(1).copied();
        Judged { is, shapes: Some(shapes), lang: Some(shapes.language()), chosen: field.chosen, chosen_before, sides, next }
    }

    /// The Japanese side, the Chinese one of his list, or else the mainland, and a Korean one where his list has Korean. What the name has without him, and what is shown, are always among
    /// them, also a Chinese one that is not of his list: whoever has pressed can press on until it is again as it was.
    fn sides(&self, without_him: Shapes, shown: Shapes) -> Vec<Shapes> {
        let mut sides = vec![Japan];
        for s in self.languages.iter().copied().find(|s| s.is_chinese()).into_iter().chain([without_him, shown]) {
            if s.is_chinese() && !sides.contains(&s) {
                sides.push(s);
            }
        }
        if sides.len() == 1 {
            sides.push(China);
        }
        if self.languages.contains(&Korea) || [without_him, shown].contains(&Korea) {
            sides.push(Korea);
        }
        sides
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::names::tests::{ask, dice};
    use crate::settings::{called_in, joined};

    fn list(tags: &str) -> Vec<Shapes> {
        of_languages(&tags.split_whitespace().map(String::from).collect::<Vec<_>>())
    }

    fn called(name: &str, shapes: Option<Shapes>) -> Called {
        Called { name: name.into(), shapes }
    }

    fn typed(name: &str) -> InTheField<'_> {
        InTheField { name, typed: true, chosen: None }
    }

    fn untouched(name: &str) -> InTheField<'_> {
        InTheField { typed: false, ..typed(name) }
    }

    /// `before`: what he has typed here the last time, and what he has chosen for it by hand.
    fn knows(there: Called, before: Called, tags: &str) -> Known {
        Known { there, typed_before: before.name.clone(), chosen_before: before, languages: list(tags) }
    }

    fn anew(name: Option<&str>, shapes: Option<Shapes>) -> Anew {
        Anew { name: name.map(String::from), shapes }
    }

    #[test]
    fn words_as_the_mod_and_the_page_have_them() {
        for (shapes, word) in Shapes::ALL.into_iter().zip(["japan", "korea", "china", "taiwan", "hongkong"]) {
            assert_eq!((shapes.word(), Shapes::of_word(word), serde_json::to_value(shapes).unwrap()), (word, Some(shapes), word.into()));
            assert_eq!(list(shapes.language()), [shapes]);
        }
        assert_eq!((Shapes::of_word("HongKong"), Shapes::of_word(""), Shapes::of_word("macao")), (Some(HongKong), None, None));
    }

    #[test]
    fn languages_as_windows_names_them() {
        let all = [
            (Some(Japan), "ja ja-JP ja-jp-u-ca-japanese"),
            (Some(Korea), "ko ko-KR ko-KP"),
            (Some(China), "zh zh-CN zh-SG zh-MY zh-Hans zh-Hans-CN zh-hans-sg zh-Hans-HK zh-Hans-TW zh-CN-u-co-stroke yue-Hans-CN"),
            (Some(Taiwan), "zh-TW zh-Hant zh-Hant-TW"),
            (Some(HongKong), "zh-HK zh-MO zh-Hant-HK zh-Hant-MO yue-Hant-HK"),
            (None, "en-US tr vi mn-Mong-CN kok-IN jam ii-CN bo-CN x-ja en-HK en-JP qps-ploc"),
        ];
        for (shapes, tags) in all {
            for tag in tags.split(' ') {
                assert_eq!(Shapes::of_language(tag), shapes, "{tag}");
            }
        }
        assert_eq!(Shapes::of_language(""), None);
        assert_eq!(list("en-US zh-HK tr ja zh-CN"), [HongKong, Japan, China]);
    }

    /// Windows answers on every thread, each time. What it says is nobody's business here.
    #[test]
    fn windows_says_which_languages() {
        let are_tags = || {
            let all = system::languages();
            !all.is_empty() && all.iter().all(|tag| !tag.is_empty() && tag.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-'))
        };
        assert!(are_tags() && are_tags() && (0..4).map(|_| std::thread::spawn(are_tags)).all(|t| t.join().unwrap()));
    }

    /// What Windows says about them. 直 is drawn in three ways, and everybody writes it.
    #[test]
    fn the_signs_of_each_country() {
        for (signs, there) in [("田中直王李金", "jkcth"), ("樹張陳無龍", "jkth"), ("张伟龙风", "c"), ("沢桜髙", "j"), ("乭", "k"), ("畑", "jk"), ("妳", "th"), ("々", "jc"), ("\u{20bb7}", "")] {
            for c in signs.chars() {
                let written: String = Shapes::ALL.into_iter().zip("jkcth".chars()).filter(|(s, _)| is_written(&c.to_string(), *s)).map(|(_, l)| l).collect();
                assert_eq!(written, there, "{c}");
            }
        }
        // Whatever else stands in a name says nothing about it.
        assert!(Shapes::ALL.into_iter().all(|s| is_written("Ada の 김 ㄅ \u{1f980} ş #1", s)));
        assert_eq!("\u{2E7F}\u{2E80}\u{2FDF}\u{2FE0}\u{33FF}\u{3400}\u{9FFF}\u{A000}\u{F8FF}\u{F900}\u{FAFF}\u{FB00}\u{1FFFF}\u{20000}\u{3FFFF}々〇のー".chars().filter(|c| is_shared(*c)).count(), 8);
    }

    /// Every name is made up; most are what stands in forms over there. The columns: the languages of the PC, the name, and what comes of it.
    #[test]
    fn the_languages_choose_and_the_signs_only_among_them() {
        let cases = [
            // One of them alone: it counts, whatever the name looks like.
            ("ja", "田中直樹 山田太郎 田中たろう 清风の明月 王小明 张三 김民 ㄅ王", Some(Japan)),
            ("ja-JP en-US", "田中直樹", Some(Japan)),
            ("en-US ja", "田中直樹", Some(Japan)),
            ("en-US ko tr", "洪吉童 田中直樹 山田たろう", Some(Korea)),
            ("zh-CN", "田中直樹 清风の明月 风の子 张三 王小明", Some(China)),
            ("zh-Hans-HK", "陳大文", Some(China)),
            ("zh-TW", "田中直樹 王小明 张三 風の子", Some(Taiwan)),
            ("zh-HK", "陳大文 ㄅ王", Some(HongKong)),
            // None of them: nobody knows it.
            ("en-US tr", "田中直樹 山田たろう 洪吉童 김民", None),
            ("", "田中直樹", None),
            // Two, and the name has a sign that is not written where the first one is.
            ("zh-CN ja", "田中直樹 無名 渡辺 田中たろう 風の子", Some(Japan)),
            ("zh-CN ja", "佐藤一郎 王小明 张三 清风の明月 天下第一", Some(China)),
            ("ja zh-CN", "张三 清风の明月 将军", Some(China)),
            ("ja zh-CN", "田中直樹 佐藤一郎 王小明 天下第一", Some(Japan)),
            ("zh-CN zh-TW", "陳大文", Some(Taiwan)),
            ("zh-TW zh-CN", "张三", Some(China)),
            ("zh-CN zh-HK zh-TW", "陳大文", Some(HongKong)),
            ("zh-TW zh-HK", "陳大文", Some(Taiwan)),
            ("en-US zh-TW tr ja", "渡辺 佐々木", Some(Japan)),
            ("zh-TW ja", "張三", Some(Taiwan)),
            // Nor there: then the first one stays.
            ("ja ko", "张三", Some(Japan)),
            ("zh-CN ja", "張伟", Some(China)),
            ("ko zh-CN", "\u{20bb7}野家", Some(Korea)),
            // What only one of them writes comes first, when he has that language and could write the signs beside it.
            ("ko ja", "田中たろう", Some(Japan)),
            ("ja ko", "김民", Some(Korea)),
            ("zh-CN zh-TW", "ㄅ王", Some(Taiwan)),
            ("zh-CN zh-HK", "ㄅ王", Some(HongKong)),
            ("ja zh-HK zh-TW", "ㄅ王", Some(Taiwan)),
            ("ko zh-CN", "山たろう", Some(Korea)),
            ("zh-CN ko ja", "ㅋㅋ王 王ㅠㅠ", Some(Korea)),
            ("zh-CN ko ja", "ﾀﾅｶ直 直ㇰ", Some(Japan)),
            ("zh-CN ja zh-TW", "田ㆠ", Some(Taiwan)),
            ("zh-CN en-US", "ㅋㅋ王 ﾀﾅｶ直 田ㆠ", Some(China)),
            // And whatever else stands in it changes nothing.
            ("zh-CN ja", "★ Ada 田中直樹 \u{1f980} #1", Some(Japan)),
            ("zh-CN ja", "★ Ada 王小明 \u{1f980} #1", Some(China)),
        ];
        for (tags, names, shapes) in cases {
            for name in names.split(' ').filter(|_| !names.contains('★')).chain(names.contains('★').then_some(names)) {
                let pc = knows(Called::default(), Called::default(), tags);
                assert_eq!(pc.anew(&typed(name)), anew(Some(name), shapes), "{tags}: {name}");
            }
        }
    }

    #[test]
    fn without_such_a_sign_nothing_is_said() {
        let pc = knows(called("田中直樹", Some(China)), called("Ada", Some(China)), "ja ko zh-TW");
        for name in ["", "Ada", "さくら", "サクラ", "홍길동", "ㄅㄆㄇ", "\u{1f980}", "々〇"] {
            assert_eq!(pc.anew(&InTheField { chosen: Some(Korea), ..typed(name) }), anew(Some(name), None), "{name}");
            let judged = pc.judged(&InTheField { chosen: Some(Korea), ..typed(name) });
            assert_eq!(judged, Judged { is: if name.is_empty() { "none" } else { "fits" }, ..Judged::default() }, "{name}");
        }
    }

    /// Whoever brings the mod up to date with another PC decides nothing, and neither does he himself: only a new name does, or one about which nobody has said anything.
    #[test]
    fn what_is_said_already_stays_with_its_name() {
        let (pc, nobody) = (knows, Called::default);
        let his = || called("田中直樹", Some(Japan));
        // Nobody has typed: both lines stay, whatever this PC would say.
        for tags in ["zh-CN", "ko", "ja", "en-US", ""] {
            assert_eq!(pc(his(), nobody(), tags).anew(&untouched("田中直樹")), anew(None, None), "{tags}");
            assert_eq!(pc(his(), called("Ben", None), tags).anew(&untouched("田中直樹")), anew(None, None), "{tags}");
            // Typed, and it is the same one: also when he only puts a blank behind it.
            assert_eq!(pc(his(), nobody(), tags).anew(&typed("田中直樹 ")), anew(Some("田中直樹"), Some(Japan)), "{tags}");
        }
        // Another name: what stands there was about the old one.
        assert_eq!(pc(his(), nobody(), "zh-CN").anew(&typed("王小明")), anew(Some("王小明"), Some(China)));
        assert_eq!(pc(his(), nobody(), "en-US").anew(&typed("王小明")), anew(Some("王小明"), None));
        assert_eq!(pc(his(), nobody(), "zh-CN").anew(&typed("Ada")), anew(Some("Ada"), None));
        assert_eq!(pc(his(), nobody(), "zh-CN").anew(&typed("")), anew(Some(""), None));

        // Nobody has said anything about it yet. This PC does, when it knows it.
        let unsaid = || called("田中直樹", None);
        assert_eq!(pc(unsaid(), nobody(), "en-US ja").anew(&untouched("田中直樹")), anew(None, Some(Japan)));
        assert_eq!(pc(unsaid(), called("田中直樹", None), "ja").anew(&untouched("田中直樹")), anew(None, Some(Japan)));
        assert_eq!(pc(unsaid(), nobody(), "en-US tr").anew(&untouched("田中直樹")), anew(None, None));
        assert_eq!(pc(called("Ada", None), nobody(), "ja").anew(&untouched("Ada")), anew(None, None));
        // But not that of a friend, who has typed his own name here.
        assert_eq!(pc(unsaid(), called("Ben", None), "zh-CN").anew(&untouched("田中直樹")), anew(None, None));
        assert_eq!(pc(unsaid(), called("Ben", None), "zh-CN").anew(&typed("田中直樹")), anew(Some("田中直樹"), Some(China)));

        // Without a name on the headset the one of the last time comes, and this is the PC on which it has been typed.
        assert_eq!(pc(nobody(), called("田中直樹", None), "ja").anew(&untouched("田中直樹")), anew(Some("田中直樹"), Some(Japan)));
        assert_eq!(pc(nobody(), nobody(), "ja").anew(&untouched("")), anew(Some(""), None));
        // Also when a word is left there without any name: it was about another one.
        assert_eq!(pc(called("", Some(Japan)), called("王小明", None), "zh-CN").anew(&untouched("王小明")), anew(Some("王小明"), Some(China)));
    }

    #[test]
    fn what_he_chooses_by_hand() {
        let pc = |there: Called, before: Called| knows(there, before, "ja");
        let chooses = |shapes, field| InTheField { chosen: Some(shapes), ..field };
        let nobody = Called::default;
        // It goes before the PC, before what is said there, and before what he has chosen an earlier time.
        assert_eq!(pc(nobody(), nobody()).anew(&chooses(China, typed("田中直樹"))), anew(Some("田中直樹"), Some(China)));
        assert_eq!(pc(called("田中直樹", Some(Japan)), called("田中直樹", Some(Korea))).anew(&chooses(China, typed("田中直樹"))), anew(Some("田中直樹"), Some(China)));
        // Nothing but that has been pressed: the name stays as it stands there.
        assert_eq!(pc(called("田中直樹", Some(Japan)), nobody()).anew(&chooses(China, untouched("田中直樹"))), anew(None, Some(China)));
        assert_eq!(pc(called("田中直樹", None), called("Ben", None)).anew(&chooses(Taiwan, untouched("田中直樹"))), anew(None, Some(Taiwan)));
        // The headset of somebody else has come onto the cable since: that was not about his name.
        assert_eq!(pc(called("王小明", Some(Taiwan)), nobody()).anew(&chooses(China, untouched("田中直樹"))), anew(None, None));
        // The next time, with an empty headset.
        assert_eq!(pc(nobody(), called("田中直樹", Some(China))).anew(&untouched("田中直樹")), anew(Some("田中直樹"), Some(China)));
        assert_eq!(pc(nobody(), called("田中直樹", Some(China))).anew(&typed("田中直樹")), anew(Some("田中直樹"), Some(China)));
        assert_eq!(pc(nobody(), called("田中直樹", Some(China))).anew(&typed("王小明")), anew(Some("王小明"), Some(Japan)));

        // In the field it holds while he types on, also over what he types, until there is no such sign any more.
        let mut chosen = Some(China);
        for (name, holds) in [("田中直樹", true), ("田中直", true), ("A田たろう", true), (&"田".repeat(40), true), (&("a".repeat(40) + "田"), true), ("たろう", false), ("田中直樹", false)] {
            let judged = pc(nobody(), nobody()).judged(&InTheField { chosen, ..typed(name) });
            chosen = judged.chosen;
            assert_eq!(chosen, holds.then_some(China), "{name}");
            assert_eq!(judged.shapes, if holds { Some(China) } else { has_shared_signs(name).then_some(Japan) }, "{name}");
        }
    }

    /// He opens the program again, and the page is told that this has been chosen by hand: it holds on when he types on, as if the window had never been closed.
    #[test]
    fn what_he_has_chosen_an_earlier_time() {
        let before = |there: Called, chosen: Called, field: &InTheField| knows(there, chosen, "zh-CN").judged(field).chosen_before;
        let (nobody, his) = (Called::default, |shapes| called("田中直", shapes));
        for there in [nobody(), his(None), his(Some(Japan))] {
            assert_eq!(before(there.clone(), his(Some(Japan)), &untouched("田中直")), Some(Japan), "{there:?}");
            assert_eq!(before(there.clone(), his(Some(Japan)), &typed("田中直 ")), Some(Japan), "{there:?}");
            // It was about that name and about no other one, and nobody has chosen what comes by itself.
            assert_eq!(before(there.clone(), his(Some(Japan)), &typed("田中直1")), None, "{there:?}");
            assert_eq!(before(there, his(None), &untouched("田中直")), None);
        }
        // Somebody has said something else about it since: that stays, and is no choice of his.
        assert_eq!(before(his(Some(Korea)), his(Some(Japan)), &untouched("田中直")), None);
        assert_eq!(knows(his(Some(Korea)), his(Some(Japan)), "zh-CN").anew(&untouched("田中直")), anew(None, None));
        // He has written on in the panel of the mod, or taken signs away, and the mod has kept it.
        for (now, still) in [("田中直 2", true), ("田中", true), ("田 X", true), ("直", false), ("田中直樹", false)] {
            assert_eq!(before(called(now, Some(Japan)), his(Some(Japan)), &untouched(now)), still.then_some(Japan), "{now}");
            assert_eq!(before(called(now, Some(Taiwan)), his(Some(Japan)), &untouched(now)), None, "{now}");
        }
        // For the name of a headset, on a PC on which another one has been typed.
        let pc = Known { typed_before: "Ben".into(), ..knows(his(Some(Japan)), his(Some(Japan)), "zh-CN") };
        assert_eq!(pc.judged(&untouched("田中直")).chosen_before, Some(Japan));
        assert_eq!(pc.anew(&InTheField { chosen: Some(Japan), ..typed("田中直1") }), anew(Some("田中直1"), Some(Japan)));
    }

    /// He sees what will stand in the file, and when nothing will, what the mod makes of it by itself.
    #[test]
    fn the_field_shows_what_the_others_will_see() {
        let told = [called("田中直樹", None), called("田中直樹", Some(Taiwan)), called("Ada", None), Called::default()];
        let names = ["田中直樹", "山田たろう", "김民", "ㄅ王", "张三", "Ada", ""];
        for (there, before) in told.iter().flat_map(|t| told.iter().map(move |b| (t, b))) {
            for (tags, name) in ["ja", "zh-HK ja", "ko zh-CN", "en-US"].into_iter().flat_map(|t| names.map(|n| (t, n))) {
                let pc = knows(there.clone(), before.clone(), tags);
                for chosen in [None, Some(Korea)] {
                    // Untouched it is the one from the headset, or that of the last time.
                    let fields = [Some(name), None].map(|typed| InTheField { name: typed.unwrap_or(if there.name.is_empty() { &before.name } else { &there.name }), typed: typed.is_some(), chosen });
                    for field in fields {
                        let (anew, judged) = (pc.anew(&field), pc.judged(&field));
                        let will_be = Called { name: anew.name.clone().unwrap_or(there.name.clone()), shapes: if anew.name.is_some() { anew.shapes } else { anew.shapes.or(there.shapes) } };
                        assert_eq!(will_be.name, field.name);
                        let seen = has_shared_signs(field.name).then(|| will_be.shapes.unwrap_or(by_the_mod(field.name)));
                        assert_eq!((judged.shapes, judged.lang), (seen, seen.map(Shapes::language)), "{there:?} {before:?} {tags} {field:?}", field = (field.name, field.typed, field.chosen));
                    }
                }
            }
        }
        // As the mod decides it: kana, hangul, bopomofo, whichever comes first, and else the mainland.
        let pc = knows(Called::default(), Called::default(), "");
        for (name, lang) in [("田中直樹", "zh-CN"), ("田中たろう", "ja"), ("田中タロウ", "ja"), ("金민수", "ko"), ("ㄅ王", "zh-TW"), ("王ㄅの민", "zh-TW"), ("王민のㄅ", "ko")] {
            assert_eq!(pc.judged(&typed(name)).lang, Some(lang), "{name}");
        }
    }

    /// The first and the last of each kind that says it, and what lies beside them and says nothing: as in the mod.
    #[test]
    fn every_kind_of_kana_hangul_and_bopomofo() {
        let kinds = [(Japan, "\u{3040}\u{30FF}\u{31F0}\u{31FF}\u{FF66}\u{FF9F}"), (Korea, "\u{1100}\u{11FF}\u{3131}\u{318E}\u{A960}\u{A97F}\u{AC00}\u{D7A3}\u{D7B0}\u{D7FF}\u{FFA0}\u{FFDC}"),
            (Taiwan, "\u{3100}\u{312F}\u{31A0}\u{31BF}"), (China, "\u{303F}\u{10FF}\u{1200}\u{3130}\u{318F}\u{319F}\u{31C0}\u{31EF}\u{3200}\u{A95F}\u{A980}\u{ABFF}\u{D7A4}\u{D7AF}\u{FF65}\u{FFDD}々〇，Ａ")];
        for (shapes, letters) in kinds {
            for c in letters.chars() {
                assert_eq!((by_the_mod(&format!("直{c}")), by_the_mod(&format!("{c}直"))), (shapes, shapes), "U+{:04X}", u32::from(c));
            }
        }
    }

    /// MOD_READS: the mod itself says for which names it matters whose shapes they have, and what it takes when nobody has said it. Every character is asked, and names of several. Then what
    /// this program writes goes through the mod's own reader, and the mod draws each name as the field has shown it before.
    #[test]
    #[ignore = "only with MOD_READS, the mod's own reader"]
    fn like_the_mod_itself() {
        let judge = std::env::var_os("MOD_READS").expect("MOD_READS: the mod's own reader");
        let mut random = dice(7);
        let signs: Vec<char> = "直田A #ナﾀㇰㅋ민ᄀ\u{A960}\u{D7B0}ﾡㄅㆠ々〇，・\u{2E80}\u{F900}\u{20BB7}\u{1f980}".chars().collect();
        let all = ('\u{1}'..=char::MAX).filter(|c| *c != '\n').flat_map(|c| [format!("{c}"), format!("直{c}")]);
        let names: Vec<String> = all.chain((0..20000).map(|n| (0..2 + n % 7).map(|_| signs[random(signs.len())]).collect())).collect();
        let answers = ask(&judge, &["drawn".as_ref()], names.iter().map(|n| n.clone().into_bytes()), "\n");
        assert_eq!(answers.len(), names.len());
        for (name, is) in names.iter().zip(&answers) {
            assert_eq!(is.trim_end(), if has_shared_signs(name) { by_the_mod(name).word() } else { "-" }, "{name:?}");
        }

        let some = "田中直樹 王小明 陳大文 张三 渡辺 山田たろう ﾀﾅｶ直 直ㇰ 洪吉童 金민수 ㅋㅋ王 王ㅠㅠ ㄅ王 田ㆠ 清风の明月 \u{20bb7}野家 佐々木 Ada さくら 김민";
        let (mut files, mut shown) = (Vec::new(), Vec::new());
        for n in 0..4000 {
            let mut one = || some.split(' ').nth(random(20)).unwrap();
            let (name, there, before) = (one(), one(), one());
            let there = if random(3) == 0 { name } else { there };
            let words = ["japan", "Korea ", "china", "taiwan # x", "hongkong", "", "kyoto"];
            let his = [String::new(), format!("name={there}\n"), format!("name_shapes={}\nname={there}\nport=48000\n", words[random(7)])][n % 3].clone();
            let chosen = |random: &mut dyn FnMut(usize) -> usize| Shapes::ALL.get(random(12)).copied();
            let mut pc = knows(called_in(his.as_bytes()), called(before, chosen(&mut random)), ["ja", "en-US zh-TW ja", "ko zh-CN", "zh-HK", "zh-CN ko ja", "zh-CN", "en-US tr", ""][random(8)]);
            pc.typed_before = [before, "", name][random(3)].into();
            let typed = random(3) > 0;
            // Untouched it is that of the headset, or that of the last time.
            let stands = if typed { name } else if pc.there.name.is_empty() { &pc.typed_before } else { &pc.there.name };
            let field = InTheField { name: stands, typed, chosen: chosen(&mut random) };
            let (anew, judged) = (pc.anew(&field), pc.judged(&field));
            files.push(joined(crate::parts::SETTINGS.text(), his.as_bytes(), anew.name.as_deref(), anew.shapes));
            shown.push([format!("name={stands}"), format!("drawn={}", judged.shapes.map_or("-", Shapes::word))]);
        }
        let file = std::env::temp_dir().join(format!("h3vr2-coop-shapes-{}.cfg", std::process::id()));
        let answers = ask(&judge, &["files".as_ref(), file.as_os_str()], files.iter().cloned(), "\n\n");
        let _ = std::fs::remove_file(&file);
        assert_eq!(answers.len(), files.len());
        for ((is, shown), file) in answers.iter().zip(&shown).zip(&files) {
            assert!(shown.iter().all(|line| is.lines().any(|l| l == line)), "{shown:?}: {is}\n{}", String::from_utf8_lossy(file));
        }
    }

    /// The switch in the field: from side to side, and back to where it was. What is shown is always one of the sides, because that one is ringed.
    #[test]
    fn from_one_side_to_the_other() {
        let round = |tags: &str, there: Option<Shapes>, name: &str| {
            let pc = knows(called("田中直樹", there), Called::default(), tags);
            let mut seen = Vec::new();
            let mut chosen = None;
            loop {
                let judged = pc.judged(&InTheField { chosen, ..typed(name) });
                assert_eq!((judged.chosen, judged.lang), (chosen, judged.shapes.map(Shapes::language)));
                assert_eq!(judged.sides.iter().filter(|s| Some(**s) == judged.shapes).count(), 1, "{:?} of {:?}", judged.shapes, judged.sides);
                if chosen.is_some() {
                    assert_eq!(pc.anew(&InTheField { chosen, ..typed(name) }), anew(Some(name), chosen));
                }
                let shown = judged.shapes.unwrap();
                if seen.contains(&shown) {
                    // All of them were there, and it is again as it was before he pressed.
                    assert_eq!((seen.len(), shown), (judged.sides.len(), seen[0]), "{seen:?}");
                    return seen;
                }
                seen.push(shown);
                chosen = judged.next;
            }
        };
        for (tags, there, name, seen) in [
            ("ja", None, "田中直樹", vec![Japan, China]),
            ("en-US tr", None, "田中直樹", vec![China, Japan]),
            ("zh-CN", None, "田中直樹", vec![China, Japan]),
            ("ja zh-TW", None, "田中直樹", vec![Japan, Taiwan]),
            ("zh-HK zh-CN", None, "田中直樹", vec![HongKong, Japan]),
            // Korean stays Korean where the list says so.
            ("ko", None, "田中直樹", vec![Korea, Japan, China]),
            ("zh-TW ja ko", None, "王小明", vec![Taiwan, Korea, Japan]),
            ("en-US", None, "김民", vec![Korea, Japan, China]),
            // A name from the headset of a friend: his own shapes are among them, however few languages this PC has.
            ("en-US", Some(Taiwan), "田中直樹", vec![Taiwan, Japan]),
            ("ja", Some(Korea), "田中直樹", vec![Korea, Japan, China]),
            // When somebody has said another Chinese one than that of his list, both are there.
            ("zh-TW", Some(China), "田中直樹", vec![China, Japan, Taiwan]),
            ("zh-CN ko", Some(HongKong), "田中直樹", vec![HongKong, Korea, Japan, China]),
            // So it is when he has two in his list, and the name a sign that only the second one has.
            ("zh-HK zh-CN", None, "张三", vec![China, Japan, HongKong]),
        ] {
            assert_eq!(round(tags, there, name), seen, "{tags}: {name}");
        }
        // He has chosen it by hand, and only then his list became another one.
        let pc = knows(Called::default(), Called::default(), "en-US");
        for (chosen, sides, next) in [(Korea, vec![Japan, China, Korea], Japan), (HongKong, vec![Japan, China, HongKong], Japan), (Japan, vec![Japan, China], China)] {
            let judged = pc.judged(&InTheField { chosen: Some(chosen), ..typed("田中直樹") });
            assert_eq!((judged.shapes, judged.sides, judged.next), (Some(chosen), sides, Some(next)));
        }
    }
}
