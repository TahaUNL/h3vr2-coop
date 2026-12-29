//! coop.cfg as the mod reads it. The mod's own rules are in its src/mod/settings.cpp.
//!
//! What a player has set in the game goes on when he gets another version of the mod: the coop.cfg for his headset is that of this program, and behind it
//! every line that counts in his own, as it stands there. There is no list of the keys to keep: it would have to grow with the mod, and when it does not
//! every player loses the new setting without a word. This way the worst is a line that the mod does not know, and that it leaves alone. What our file sets
//! as well his line decides, and ours is left out: "log=debug" of somebody who wants the long log stays. The price: a value that this program has set once and sets
//! otherwise in a later version is taken for the player's own. So nothing but "log" should count in assets/coop.cfg.

use crate::names::{LONGEST, clean_name, name_in_bytes};
use crate::shapes::{Called, Shapes};

/// The mod reads a coop.cfg of up to this size, and nothing at all of a larger one.
const MOST: usize = 65536;

struct Line {
    key: String,
    value: Vec<u8>,
    /// As it stands in the file, without its end.
    text: Vec<u8>,
}

fn trimmed(s: &[u8]) -> &[u8] {
    let blank = |b: &u8| b" \t\r\x0b\x0c".contains(b);
    let first = s.iter().position(|b| !blank(b)).unwrap_or(s.len());
    &s[first..s.iter().rposition(|b| !blank(b)).map_or(first, |n| n + 1)]
}

/// The lines of a coop.cfg that count, each key once: the last one with it.
fn lines(file: &[u8]) -> Vec<Line> {
    let mut all: Vec<Line> = Vec::new();
    for text in file.split(|b| *b == b'\n') {
        let text = text.strip_prefix(b"\xEF\xBB\xBF").unwrap_or(text);
        let text = text.strip_suffix(b"\r").unwrap_or(text);
        let line = trimmed(text);
        let Some(at) = line.iter().position(|b| *b == b'=').filter(|at| *at > 0 && !b"#;".contains(&line[0])) else { continue };
        let key = String::from_utf8_lossy(trimmed(&line[..at])).to_ascii_lowercase();
        let mut value: Vec<u8> = line[at + 1..].iter().map(|b| if *b < 0x20 { b' ' } else { *b }).collect();
        // A blank and "#" begin a remark.
        if let Some(n) = value.windows(2).position(|w| w == b" #") {
            value.truncate(n);
        }
        all.retain(|l| l.key != key);
        all.push(Line { key, value: trimmed(&value).to_vec(), text: text.to_vec() });
    }
    all
}

/// The name that a player has with this coop.cfg. Empty: none, and the mod calls him "Player" and a number.
pub fn name_in(file: &[u8]) -> String {
    lines(file).iter().find(|l| l.key == "name").map(|l| name_in_bytes(&l.value)).unwrap_or_default()
}

/// The same, and whose shapes the mod gives it: `name_shapes`.
pub fn called_in(file: &[u8]) -> Called {
    let shapes = lines(file).iter().find(|l| l.key == "name_shapes").and_then(|l| Shapes::of_word(str::from_utf8(&l.value).ok()?));
    Called { name: name_in(file), shapes }
}

/// What of it is the player's own, by key, and how many lines there is no room for: with our file and a name it has to stay one that the mod reads. The
/// longest ones go; none that the mod writes is long.
fn his_own(his: &[u8], ours: &str) -> (Vec<Line>, usize) {
    let ours_sets = lines(ours.as_bytes());
    let mut own: Vec<Line> = lines(his).into_iter().filter(|l| !ours_sets.iter().any(|o| o.key == l.key && o.value.eq_ignore_ascii_case(&l.value))).collect();
    let all = own.len();
    let mut size = ours.len() + "\nname=\nname_shapes=hongkong\n".len() + 4 * LONGEST + own.iter().map(|l| l.text.len() + 1).sum::<usize>();
    while size > MOST
        && let Some(longest) = (0..own.len()).max_by_key(|n| own[*n].text.len())
    {
        size -= own.remove(longest).text.len() + 1;
    }
    let left = all - own.len();
    (own, left)
}

/// The coop.cfg for a headset: ours, and behind it everything that the player has set, line by line as it stands in his own file, also what this program
/// knows nothing of. `name`: the one that he gives himself now, in the place of his old one, or an empty one when he wants none any more. None: his old one stays.
/// `shapes`: whose shapes the signs in his name have from now on. None: as before, but not behind a new name, because what stood there was about the old one.
pub fn joined(ours: &str, his: &[u8], name: Option<&str>, shapes: Option<Shapes>) -> Vec<u8> {
    let own = his_own(his, ours).0;
    let is_his = |line: &str| lines(line.as_bytes()).iter().any(|l| own.iter().any(|o| o.key == l.key));
    let mut file = ours.trim_end().split('\n').filter(|l| !is_his(l)).collect::<Vec<_>>().join("\n").into_bytes();
    let stays = |l: &&Line| match &l.key[..] {
        "name" => name.is_none(),
        "name_shapes" => name.is_none() && shapes.is_none(),
        _ => true,
    };
    for l in own.iter().filter(stays) {
        file.push(b'\n');
        file.extend(&l.text);
    }
    if let Some(name) = name.filter(|n| !n.is_empty()) {
        // A blank and "#" would begin a remark. This other blank does not, and the mod makes a common one of it when it reads the name.
        file.extend(format!("\nname={}", clean_name(name).replace(" #", "\u{a0}#")).bytes());
    }
    if let Some(shapes) = shapes {
        file.extend(format!("\nname_shapes={}", shapes.word()).bytes());
    }
    file.push(b'\n');
    file
}

/// The keys of what goes on, for people, and how many lines are left out because they are too long. Not the values: other players and their addresses
/// are among them. They can also stand in a line that he has written himself and that is no setting.
pub fn kept(ours: &str, his: &[u8]) -> (Vec<String>, usize) {
    let is_key = |key: &str| key.bytes().all(|b| matches!(b, b'a'..=b'z' | b'0'..=b'9' | b'_'));
    let (own, left) = his_own(his, ours);
    (own.into_iter().map(|l| if is_key(&l.key) { l.key } else { "(a line that is no setting)".into() }).collect(), left)
}

/// Everybody whose name stands in it: he himself, and in whose games he has been. The mod's own rules for that line are in its src/mod/recent.cpp:
/// "100.64.1.2 Can%2C Ü#japan, 192.168.1.20:48000 Bob".
pub fn people(his: &[u8]) -> Vec<String> {
    let host = |entry: &str| {
        let (_, name) = entry.trim().split_once([' ', '\t'])?;
        let name = name.trim().rsplit_once('#').map_or(name, |(name, _)| name);
        Some(clean_name(&name.replace("%2C", ",").replace("%23", "#").replace("%25", "%")))
    };
    let all = lines(his);
    let recent = all.iter().find(|l| l.key == "recent").map(|l| String::from_utf8_lossy(&l.value).into_owned()).unwrap_or_default();
    recent.split(',').filter_map(host).chain([name_in(his)]).filter(|n| !n.is_empty()).collect()
}

/// What of it can be shown to anybody: a value only where it cannot be somebody's name or address. Of everything else, also of what a later mod may write
/// there, only that it is there.
pub fn without_names(his: &[u8]) -> Vec<String> {
    let nobodys = |l: &Line| ["log", "own_body", "friendly_fire", "respawns", "alone", "score_note", "streamer", "port", "off"].contains(&&l.key[..]) && l.value.iter().all(|b| b.is_ascii_alphanumeric() || b"_, ".contains(b));
    let line = |l: Line| match &l.key[..] {
        key if !key.bytes().all(|b| matches!(b, b'a'..=b'z' | b'0'..=b'9' | b'_')) => "(a line that is no setting)".into(),
        key if l.value.is_empty() => format!("{key}: empty"),
        key if nobodys(&l) => format!("{key}={}", String::from_utf8_lossy(&l.value)),
        "recent" => format!("recent: there, {}", l.value.split(|b| *b == b',').filter(|v| !trimmed(v).is_empty()).count()),
        key => format!("{key}: there"),
    };
    lines(his).into_iter().map(line).collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::names::name_fits;
    use crate::names::tests::{ask, dice, some_names};

    const OURS: &str = "# about name=Ada\n#\nlog=info\n";

    fn text(file: Vec<u8>) -> String {
        String::from_utf8(file).unwrap()
    }

    /// The coop.cfg of this program when somebody has taken the "#" away from every setting that it tells about, and left everything else as it stands there. In the
    /// file itself only "log" counts.
    fn told_in_ours() -> String {
        let ours = crate::parts::SETTINGS.text();
        assert_eq!(kept("", ours.as_bytes()).0, ["log"]);
        assert_eq!(lines(ours.as_bytes()).iter().map(|l| &l.key[..]).collect::<Vec<_>>(), ["log"]);
        let is_setting = |l: &&str| l.split_once('=').is_some_and(|(key, _)| key.bytes().all(|b| b.is_ascii_lowercase() || b == b'_'));
        ours.lines().map(|l| l.strip_prefix("# ").filter(is_setting).unwrap_or(l).to_string() + "\n").collect()
    }

    #[test]
    fn ours_sets_nothing_of_his() {
        let told = told_in_ours();
        let all: Vec<String> = lines(told.as_bytes()).iter().map(|l| format!("{}={}", l.key, str::from_utf8(&l.value).unwrap())).collect();
        assert_eq!(all, ["name=Ada", "name_shapes=japan", "last_host=100.x.y.z", "own_body=off", "friendly_fire=off", "respawns=strict", "alone=off", "score_note=off", "streamer=on", "port=47777", "off=sound,enemies", "log=info"]);
    }

    #[test]
    fn everything_of_his_goes_on() {
        let his = "\u{feff}Name = Işıl Ç \r\nlog=INFO\r\n# a remark\r\nport=48000   # the other one is taken\r\nlast_host=100.64.1.2\r\nfriendly_fire=off\r\nown_body=on\r\nof_a_later_mod=yes\r\nown_body=off\r\n";
        let rest = "port=48000   # the other one is taken\nlast_host=100.64.1.2\nfriendly_fire=off\nof_a_later_mod=yes\nown_body=off\n";
        assert_eq!(text(joined(OURS, his.as_bytes(), None, None)), format!("{OURS}Name = Işıl Ç \n{rest}"));
        assert_eq!(text(joined(OURS, his.as_bytes(), Some("Can"), None)), format!("{OURS}{rest}name=Can\n"));
        assert_eq!(text(joined(OURS, his.as_bytes(), Some(""), None)), format!("{OURS}{rest}"));
        assert_eq!(kept(OURS, his.as_bytes()), (["name", "port", "last_host", "friendly_fire", "of_a_later_mod", "own_body"].map(String::from).to_vec(), 0));
        assert_eq!(kept(OURS, "off=sound\nŞ 100.64.1.2 = Can\n\0p\0=1".as_bytes()).0, ["off", "(a line that is no setting)", "(a line that is no setting)"]);
        assert_eq!(text(joined(OURS, b"", None, None)), OURS);
        assert_eq!(text(joined("own_body=on\n", b"own_body=off\nlog=debug\nport=48000", None, None)), "\nown_body=off\nlog=debug\nport=48000\n");
        assert_eq!(joined("", b"name=I\xfe\xfdl", None, None), b"\nname=I\xfe\xfdl\n");
    }

    /// Whoever wants the long log keeps it, also over the next update, and stands there once. Everybody else gets the short one.
    #[test]
    fn the_long_log_stays_with_whoever_has_it() {
        let ours = crate::parts::SETTINGS.text();
        let logs = |file: &[u8]| str::from_utf8(file).unwrap().lines().filter(|l| l.starts_with("log")).map(String::from).collect::<Vec<_>>();
        for his in ["", "name=Ada\n", "log=info\n", "#log=debug\n", "log=debug\nlog=info\n"] {
            assert_eq!(logs(&joined(ours, his.as_bytes(), None, None)), ["log=info"], "{his}");
        }
        let mut file = b"# the package of 0.2\nlog=debug\nname=Ada\n".to_vec();
        for _ in 0..3 {
            file = joined(ours, &file, None, None);
            assert_eq!((logs(&file), name_in(&file)), (vec!["log=debug".to_string()], "Ada".into()));
            assert_eq!(kept(ours, &file).0, ["log", "name"]);
        }
        assert_eq!(logs(&joined(ours, b"log=debug, logcat", None, None)), ["log=debug, logcat"]);
    }

    #[test]
    fn who_stands_in_it() {
        let his = "name=Işıl Ç\nlast_host=100.64.1.2\nrecent=100.64.1.2 Can%2C Ü%23 100%25, 192.168.1.20:48000 直樹#japan, 10.0.0.3, , x\n";
        assert_eq!(people(his.as_bytes()), ["Can, Ü# 100%", "直樹", "Işıl Ç"]);
        assert_eq!(people(b""), Vec::<String>::new());
    }

    /// It is about the name beside it: it stays with that, goes with it, and changes alone.
    #[test]
    fn whose_shapes_his_name_has() {
        let his = "NAME_Shapes = Korea   # said by hand\nport=48000\nname = 田中直樹\n";
        let to = |name, shapes| text(joined(OURS, his.as_bytes(), name, shapes));
        assert_eq!(to(None, None), format!("{OURS}{his}"));
        assert_eq!(to(None, Some(Shapes::Japan)), format!("{OURS}port=48000\nname = 田中直樹\nname_shapes=japan\n"));
        assert_eq!(to(Some("王小明"), Some(Shapes::Taiwan)), format!("{OURS}port=48000\nname=王小明\nname_shapes=taiwan\n"));
        for name in ["王小明", "Can"] {
            assert_eq!(to(Some(name), None), format!("{OURS}port=48000\nname={name}\n"));
        }
        assert_eq!(to(Some(""), None), format!("{OURS}port=48000\n"));

        let said = |line: &str| called_in(format!("name=田中直樹\n{line}").as_bytes());
        for (line, shapes) in [("name_shapes=japan", Some(Shapes::Japan)), (" Name_Shapes = HONGKONG \r\n", Some(Shapes::HongKong)), ("name_shapes=china # x", Some(Shapes::China)), ("name_shapes=korea\nname_shapes=taiwan", Some(Shapes::Taiwan)),
            // The mod leaves it empty when he has given himself another name there.
            ("name_shapes=japan\nname_shapes=", None), ("name_shapes=", None), ("name_shapes=japanese", None), ("name_shapes=japan,china", None), ("name_shapes", None), ("#name_shapes=japan", None), ("", None)] {
            assert_eq!(said(line), Called { name: "田中直樹".into(), shapes }, "{line}");
        }
        for shapes in Shapes::ALL {
            assert_eq!(called_in(&joined(OURS, his.as_bytes(), Some("田中"), Some(shapes))), Called { name: "田中".into(), shapes: Some(shapes) });
        }
    }

    #[test]
    fn nobodys_name_and_nobodys_address() {
        let his = "# Can: 100.64.1.2\nlog=debug\nname=Işıl Ç\nname_shapes=japan\nlast_host=100.64.1.2\nrecent=100.64.1.2 Can%2C Ü, 192.168.1.20:48000 Bob\nown_body=off\nrespawns=Strict\nalone=off\nscore_note=off\nstreamer=on\nport=48000   # the other one\nof_a_later_mod=ş\nBob's address = 192.168.1.20\nempty=\noff=sound, Bob#\n";
        let shown = ["log=debug", "name: there", "name_shapes: there", "last_host: there", "recent: there, 2", "own_body=off", "respawns=Strict", "alone=off", "score_note=off", "streamer=on", "port=48000", "of_a_later_mod: there", "(a line that is no setting)", "empty: empty", "off: there"];
        assert_eq!(without_names(his.as_bytes()), shown);
    }

    #[test]
    fn a_name_with_a_number_sign_is_no_remark() {
        for name in ["Ada #1", "#1", "a # b #c", "a#b"] {
            assert_eq!(name_in(&joined(OURS, b"name=Can", Some(name), None)), name);
        }
        assert_eq!(name_in(b"name=Ada #1"), "Ada");
        assert_eq!(name_in(b"name=Ada\nname=\n"), "");
    }

    #[test]
    fn never_more_than_the_mod_reads() {
        let long = |key: &str, size: usize| format!("{key}={}\n", "x".repeat(size));
        let his = "name=Ada\nrecent=100.64.1.2 Can\n";
        for (file, left) in [(long("a", 70000), 1), (long("a", 66000) + &long("b", 40000) + &long("c", 30000), 2), (long("a", MOST - his.len() - 3), 1), ("k=\n".repeat(30000), 0)] {
            for file in [file.clone() + his, his.to_string() + &file] {
                let new = joined(OURS, file.as_bytes(), Some(&"\u{1f980}".repeat(LONGEST)), Some(Shapes::HongKong));
                assert!(new.len() <= MOST, "{}", new.len());
                assert!(text(new).contains("\nrecent=100.64.1.2 Can\n"));
                assert_eq!((name_in(&joined(OURS, file.as_bytes(), None, None)), kept(OURS, file.as_bytes()).1), ("Ada".into(), left));
            }
        }
        let many: String = (0..5000).map(|n| format!("key{n:05}=some value\n")).collect();
        assert!((MOST - 200..=MOST).contains(&(joined(OURS, many.as_bytes(), None, None).len() + 4 * LONGEST)));
        assert_eq!(kept(OURS, long("name", 70000).as_bytes()), (Vec::new(), 1));
    }

    /// MOD_READS: the mod's own reader, compiled for the PC. It has to say the same.
    #[test]
    #[ignore = "only with MOD_READS, the mod's own reader"]
    fn like_the_mod_itself() {
        let judge = std::env::var_os("MOD_READS").expect("MOD_READS: the mod's own reader");
        let mut random = dice(7);
        let keys = ["name", "Name ", "\tname", "name_shapes", "NAME_Shapes", "name_shapes", "last_host", "recent", "own_body", "FRIENDLY_FIRE", "respawns", "alone", "score_note", "streamer", "port", "log", "off", "#name", ";port", "new_one", "", "\u{feff}name"];
        let values = ["Işıl Ç", " Ada  ", "Ada #1", "#1", " #1", "off", "on ", "OFF\t# why", "Strict", "48000", "80", "sound, enemies", "100.64.1.2", "100.64.1.2 I%23l, 192.168.1.20:48000 Bob", "", "a=b", "\u{1}x\u{b}", "\u{a0}y #z", "japan", " Korea ", "CHINA # x", "taiwan#", "taiwan", "hongkong", "macao", "田中直樹"];
        let mut line = || format!("{}{}{}{}", keys[random(keys.len())], ["=", " = ", ""][random(3)], values[random(values.len())], ["\n", "\r\n", "\n\n"][random(3)]);
        let files: Vec<String> = (0..1000).map(|n| (0..n % 9).map(|_| line()).collect()).collect();
        // And each once more, damaged: three bytes are other ones, and the end is missing.
        let damaged = files.iter().filter(|f| !f.is_empty()).map(|f| {
            let mut f = f.clone().into_bytes();
            for at in [random(f.len()), random(f.len()), random(f.len())] {
                f[at] = random(256) as u8;
            }
            f.truncate(f.len() - random(4).min(f.len()));
            f
        });
        let files: Vec<Vec<u8>> = files.iter().map(|f| f.clone().into_bytes()).chain(damaged.collect::<Vec<_>>()).collect();
        let file = std::env::temp_dir().join(format!("h3vr2-coop-test-{}.cfg", std::process::id()));
        let reads = |all: &mut dyn Iterator<Item = Vec<u8>>| {
            // Not "log", which the package decides, and not its line for the log, which says so too. How the name is drawn is asked in src/shapes.rs.
            let facts = |said: String| said.lines().filter(|l| !["log=", "says=", "drawn="].iter().any(|k| l.starts_with(k))).map(String::from).collect::<Vec<_>>();
            ask(&judge, &["files".as_ref(), file.as_os_str()], all, "\n\n").into_iter().map(facts).collect::<Vec<_>>()
        };
        // The mod knows everything that ours tells people about, and takes it as it stands there.
        let told = ask(&judge, &["files".as_ref(), file.as_os_str()], [told_in_ours().into_bytes()].into_iter(), "\n\n").remove(0);
        assert!(told.starts_with("name=Ada\n") && told.contains("\nname_shapes=japan\n") && told.contains("\nsays=") && !told.contains("not known"), "{told}");
        for set in ["last_host=100.x.y.z", "port=47777", "own_body=off", "friendly_fire=off", "respawns=strict", "alone=off", "score_note=off", "streamer=on", "log=info", "off=sound", "off=enemies"] {
            assert!(told.lines().any(|l| l == set), "{set}: {told}");
        }
        let of_size = |size: usize| format!("a={}\nname=Ada\n", "x".repeat(size - "a=\nname=Ada\n".len())).into_bytes();
        let largest = reads(&mut [MOST, MOST + 1].map(of_size).into_iter());
        assert_eq!((&largest[0][0][..], &largest[1][0][..]), ("name=Ada", "name="));
        let before = reads(&mut files.iter().cloned());
        let after = reads(&mut files.iter().map(|f| joined(OURS, f, None, None)));
        let names: Vec<String> = some_names(files.len(), 7).map(|name| if name_fits(&name) { name } else { "Can".into() }).collect();
        let shapes: Vec<Option<Shapes>> = (0..files.len()).map(|_| Shapes::ALL.get(random(6)).copied()).collect();
        let named: Vec<Vec<u8>> = files.iter().zip(&names).zip(&shapes).map(|((f, name), shapes)| joined(OURS, f, Some(name), *shapes)).collect();
        let renamed = reads(&mut named.iter().cloned());
        // And only the shapes, as when he has pressed nothing but the switch.
        let turned = reads(&mut files.iter().zip(&shapes).map(|(f, shapes)| joined(OURS, f, None, *shapes)));
        let _ = std::fs::remove_file(&file);
        assert_eq!([before.len(), after.len(), renamed.len(), turned.len()], [files.len(); 4]);
        for (n, his) in files.iter().enumerate() {
            let text = String::from_utf8_lossy(his);
            let word = |shapes: Option<Shapes>| format!("name_shapes={}", shapes.map_or("", Shapes::word));
            let is = called_in(his);
            assert_eq!((&before[n][0], &before[n][2]), (&format!("name={}", is.name), &word(is.shapes)), "{text:?}");
            assert_eq!(after[n], before[n], "{text:?}");
            // The mod cleans it once more when it reads it.
            assert_eq!(renamed[n][0], format!("name={}", clean_name(&clean_name(&names[n]))), "{text:?}");
            assert_eq!(renamed[n][0], format!("name={}", name_in(&named[n])), "{text:?}");
            assert_eq!(renamed[n][2], word(shapes[n]), "{text:?}");
            assert_eq!(renamed[n][3..], before[n][3..], "{text:?}");
            assert_eq!((&turned[n][..2], &turned[n][2], &turned[n][3..]), (&before[n][..2], &word(shapes[n].or(is.shapes)), &before[n][3..]), "{text:?}");
        }
    }
}
