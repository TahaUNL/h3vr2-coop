//! The one question of an installation or of the way back: everything that will happen, and everything that can be lost. After it nothing more is asked.
//! And the question which of two saves he wants, for whatever goes on after it was cut off.

use crate::copies;
use crate::game::{BUILD, VERSION};
use crate::places::Places;
use crate::report::{Offer, Question, Report, Stop, Text};
use crate::save::{Fits, Judged, Save, all_called, judge, so_many, when};
use std::fs;

#[derive(Default)]
pub struct About {
    pub title: &'static str,
    /// What is done when he goes on, in his words: it stands on the red label.
    pub yes: &'static str,
    /// What will happen, and whatever else he should know.
    pub text: Vec<String>,
    /// When his save is in the game again.
    pub save_comes_back: &'static str,
    /// The version comes that the mod needs. It is an older one than those that the store has by now, and can't open every save.
    pub the_mods_version_comes: bool,
    /// There is no game any more, so no save can go with it.
    pub without_a_game: bool,
    /// The save of this later version lies aside on the headset, and does not come back into the one that comes.
    pub lies_aside: Option<String>,
    /// The earlier save is a copy on this PC, out of the version that comes now, and the one in the game is from a later one. Nobody is waiting for it. It can be from before
    /// the store has brought the later version, or from the last time that he has gone down to this one: that nobody knows, so nobody says it.
    pub is_of_the_older_version: bool,
    /// The copy of the game that is there goes, and with it whatever nobody has copied.
    pub takes_the_game_away: bool,
    /// There are things from a pre-order, and the version that comes has none of them.
    pub loses_the_pre_order: bool,
    /// So many other accounts of the headset lose their saves.
    pub others: usize,
    /// Stands at the end. He loses nothing by it.
    pub also: Vec<String>,
}

/// What he loses by a yes. In every question it stands in one block, each thing in a line of its own that the page shows large, a whole save the largest; and once below all of them how
/// he keeps it. What he does not lose stands below that.
#[derive(Default)]
pub struct Losses {
    all: Vec<Lost>,
    /// One of the two saves that he can choose loses something: which one. It stands before what depends on that.
    of_one: Option<String>,
}

struct Lost {
    what: String,
    /// Directly below it. Empty: it needs no word more.
    why: String,
    whole: bool,
    /// "them", and not "it".
    many: bool,
    is_the_run: bool,
    /// Only when he takes the one of the two saves of which that is so.
    depends: bool,
}

/// What it means for a save when the game becomes an older one. Seen on a real headset, and read in the game: a page of the stash is written as it is shown, so with the
/// first thing that is put in or taken out everything goes that the older version does not know.
pub const GOES_TO_AN_OLDER_ONE: &str = "Items that only the newer version has will be lost.";
const IN_A_NEWER_WAY: &str = "Some of your things can come back changed, or not at all.";
const THE_RUN_STAYS: &str = "The run that you have saved will be lost.";
const FROM_THE_BEGINNING: &str = "You start from the beginning.";
/// Another one takes its place there.
pub const THE_ONE_IN_THE_GAME_GOES: &str = "The save in the game now will be replaced.";
const COMES_ALONG: &str = "money, level, stash, merchants and statistics";

impl Losses {
    pub fn is_empty(&self) -> bool {
        self.all.is_empty()
    }

    fn add(&mut self, what: impl Into<String>, why: impl Into<String>, whole: bool, many: bool) {
        self.all.push(Lost { what: what.into(), why: why.into(), whole, many, is_the_run: false, depends: self.of_one.is_some() });
    }

    /// A whole save goes, or doesn't come along.
    pub fn a_save(&mut self, what: impl Into<String>, why: impl Into<String>) {
        self.add(what, why, true, false);
    }

    /// Of a save that a newer version has written, when the older one opens it.
    pub fn items(&mut self) {
        self.add(GOES_TO_AN_OLDER_ONE, "", false, true);
    }

    /// The same, with everything else that this means for a save.
    fn of_a_newer_save(&mut self, judged: &[&Judged]) {
        self.items();
        if judged.iter().any(|j| j.has_a_run) {
            self.the_run(THE_RUN_STAYS, "Finish it first if you want to keep it.");
        }
        self.saved_in_a_newer_way(judged);
    }

    pub fn the_run(&mut self, what: &str, why: &str) {
        self.add(what, why, false, false);
        self.all.last_mut().expect("just added").is_the_run = true;
    }

    pub fn saved_in_a_newer_way(&mut self, judged: &[&Judged]) {
        if judged.iter().any(|j| j.fits == Fits::NotAllOfIt) {
            self.add(IN_A_NEWER_WAY, "The newer version has saved them in a new way.", false, true);
        }
    }

    /// The game goes, and with it what the headset has not let anybody copy. `whose`: "your save".
    fn what_cant_be_copied(&mut self, save: &Save, whose: &str) {
        let gone = |missing: &[String], it: &str, they: &str| match missing.len() {
            1 => format!("{it} can't be copied, and nobody can bring it back: {}.", all_called(missing)),
            _ => format!("{they} can't be copied, and nobody can bring them back: {}.", all_called(missing)),
        };
        let parts_of = |missing: &[String], whose: &str| if missing.len() == 1 { format!("A part of {whose} will be deleted.") } else { format!("Parts of {whose} will be deleted.") };
        match &save.missing[..] {
            [] => {}
            _ if save.files.is_empty() => self.a_save(format!("{} will be deleted.", large(whose)), "It can't be copied, and nobody can bring it back."),
            missing => self.add(parts_of(missing, whose), gone(missing, "It", "They"), false, missing.len() > 1),
        }
        if !save.missing_beside.is_empty() {
            let missing = &save.missing_beside;
            self.add(parts_of(missing, "an earlier save"), format!("That one lies beside your save on the headset. {}", gone(missing, "This part", "These parts")), false, missing.len() > 1);
        }
    }

    /// The game goes from every account of the headset, and comes back for this one only.
    fn of_the_others(&mut self, others: usize) {
        match others {
            0 => {}
            1 => self.a_save("The save of the other account will be deleted.", "1 other account on this headset has the game too. It loses the game and its save. Nothing can copy that."),
            n => self.a_save("The saves of the other accounts will be deleted.", format!("{n} other accounts on this headset have the game too. They lose the game and their saves. Nothing can copy those.")),
        }
    }

    /// The version that comes from this PC brings nothing of that.
    fn the_pre_order(&mut self) {
        self.add("Things from your pre-order will be lost.", "This version doesn't have them.", false, true);
    }

    /// `way_out`: what he does when he wants to keep it: "press Cancel".
    pub fn tell(mut self, text: &mut Text, way_out: &str) {
        let Some(first) = self.all.first() else { return };
        let (is_one, many, run) = (self.all.len() == 1, self.all.len() > 1 || first.many, first.is_the_run);
        let wants = if self.all.iter().any(|l| l.whole) { "that" } else if many { "to lose them" } else { "to lose it" };
        let mut out = format!("If you don't want {wants}, {way_out}.");
        self.all.sort_by_key(|l| (l.depends, !l.whole));
        for l in self.all {
            if l.depends {
                text.say(self.of_one.take().unwrap_or_default());
            }
            text.loses(l.what, l.whole);
            text.say(l.why + if is_one && !run { " " } else { "\n" } + &if is_one { std::mem::take(&mut out) } else { String::new() });
        }
        text.say(out);
    }
}

fn large(what: &str) -> String {
    format!("{}{}", what[..1].to_uppercase(), &what[1..])
}

/// "Your save", or as much of it as this program can copy.
fn what_there_is_of(save: &Save, what: &str) -> String {
    if save.missing.is_empty() { large(what) } else { format!("What can be copied of {what}") }
}

/// The same behind "you can have": what nobody could copy nobody can bring back.
fn it(save: &Save) -> &'static str {
    if save.missing.is_empty() { "it" } else { "that" }
}

/// The save that goes on.
#[derive(Default)]
pub struct Choice {
    /// As it gets into the version that comes: what that can't open is not in it.
    pub save: Option<Save>,
    /// It is not the one that is in the game now.
    pub is_the_earlier_one: bool,
    /// He has had two, and could say which one he wants.
    pub was_a_choice: bool,
}

/// The two are not the same. Whoever has only one of them has no choice.
fn differ(now: &Option<Save>, earlier: &Option<Save>) -> bool {
    matches!((now, earlier), (Some(n), Some(e)) if n.files != e.files)
}

/// "from version 20261221A". Empty: nobody knows it.
fn from(save: &Save) -> String {
    save.of.name().map_or(String::new(), |v| format!(", from {v}"))
}

fn there_are_two(now: &Option<Save>, earlier: &Save, places: &Places, is_of_the_older_version: bool) -> String {
    let (when, saves) = (when(&earlier.id), places.saves());
    let and = "and the one in the game now. Which one do you want to keep playing?";
    if is_of_the_older_version {
        return format!(
            "Two saves can go along: the one in the game now{}, and one on this PC from {when}{}, the version that comes now. Which one do you want to keep playing? Both stay on this PC, in {}.",
            now.as_ref().map_or(String::new(), from),
            from(earlier),
            saves.display()
        );
    }
    match earlier.of.name().filter(|_| now.as_ref().is_some_and(|n| n.of != earlier.of)) {
        Some(version) => format!("There are two saves: one from {when}, from {version}, {and} Both stay on this PC, in {}.", saves.display()),
        None => format!("There are two saves: one from {when}, which was waiting to be put back, {and} If you have only opened the game since then, take the earlier one. Both stay on this PC, in {}.", saves.display()),
    }
}

/// What becomes of the parts of a save that nobody but the game can read.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Unread {
    /// They stay where they are, in the game.
    Stay,
    /// Another save takes the place of this one, so they are moved aside with it. There they lie until the game goes.
    AreMovedAside,
    /// The game goes, and with it whatever lies in its folder: also those of saves that have been moved aside before.
    AreLost,
}

/// What the headset doesn't let anybody copy, by name. `whose`: "your save".
pub fn cant_be_read(save: &Save, whose: &str, then: Unread) -> Option<String> {
    let about = |missing: &[String], one: &str, more: &str| if missing.len() == 1 { one.to_string() } else { more.to_string() };
    let mut text = Vec::new();
    if !save.missing.is_empty() {
        let what = about(&save.missing, "This part", "These parts");
        let becomes = match then {
            Unread::Stay => String::new(),
            Unread::AreMovedAside => about(&save.missing, " It stays on the headset, beside the save, until the game is exchanged.", " They stay on the headset, beside the save, until the game is exchanged."),
            Unread::AreLost => about(&save.missing, " It is deleted with the game, and nobody can bring it back.", " They are deleted with the game, and nobody can bring them back."),
        };
        text.push(format!("{what} of {whose} can't be copied: {}.{becomes}", all_called(&save.missing)));
    }
    if then == Unread::AreLost && !save.missing_beside.is_empty() {
        text.push(format!(
            "An earlier save, moved aside on the headset, has parts that can't be copied: {}. {}, and nobody can bring {} back.",
            all_called(&save.missing_beside),
            about(&save.missing_beside, "It is deleted with the game too", "They are deleted with the game too"),
            about(&save.missing_beside, "it", "them")
        ));
    }
    (!text.is_empty()).then(|| text.join("\n"))
}

/// This version can't open it. It is not thrown away. `what`: "your save".
fn cant_open(save: &Save, what: &str) -> String {
    format!("This version can't open {what}. {} stays on the headset and on this PC.", if save.missing.is_empty() { "A copy" } else { "What can be copied of it" })
}

/// `now`: the save that is in the game. `earlier`: one that was waiting to be put back, or one on this PC out of the version that comes (`About`). Two different ones: he is
/// asked which one he wants, unless only one of them can go along. An error when he does not want to go on.
pub fn ask(about: About, now: Option<Save>, earlier: Option<Save>, places: &Places, r: &Report) -> Result<Choice, Stop> {
    let (all, nothing_can_be_read) = (now.clone(), now.as_ref().is_some_and(|n| n.files.is_empty() && !n.missing.is_empty()));
    let now = now.filter(|n| !n.files.is_empty());
    let two = differ(&now, &earlier);
    let earlier = earlier.filter(|_| two || now.is_none());
    let whose = if now.is_some() && !two || earlier.is_none() { "your save" } else { "the save in the game now" };
    let judged = |save: &Option<Save>| save.as_ref().filter(|_| about.the_mods_version_comes).map_or(Judged::fits(), |s| judge(s, r));
    let (of_now, of_the_earlier) = (judged(&now), judged(&earlier));
    let (now_fits, earlier_fits) = (of_now.fits, of_the_earlier.fits);
    let goes = |save: &Option<Save>, judged: &Judged| save.as_ref().and_then(|s| judged.goes_along(s));
    let (saves, back) = (places.saves(), if about.save_comes_back.is_empty() { String::new() } else { format!(" {}", about.save_comes_back) });
    let saves = saves.display();

    // What becomes of the save that goes along, when that is so in the version that comes.
    let changes = |save: &Save, judged: &Judged| about.the_mods_version_comes && (save.is_later_than(BUILD) || judged.fits != Fits::Yes || judged.leaves_something());
    let moves = |which: &str, save: &Save, lost: &mut Losses, judged: &Judged| {
        lost.of_a_newer_save(&[judged]);
        let (what, whole, as_it_was) = if save.missing.is_empty() { (format!(": {COMES_ALONG}"), " whole", " as it was") } else { Default::default() };
        let kept = format!(
            "{} is kept{whole}, on the headset and on this PC, in {saves}: {}, checked. If you go back, you can have {} back{as_it_was}.",
            what_there_is_of(save, "your save of the newer version"),
            so_many(save.files.len()),
            it(save)
        );
        format!("{} comes along{what}.\n{kept}", what_there_is_of(save, which))
    };
    let is_here = |what: &str, them: &str| format!("{what} in {saves}. If you go back to the newest version later, you can have {them} back.");
    // The one that comes along beside one that doesn't can lose something as well.
    let comes_along = |which: &str, save: &Save, lost: &mut Losses, judged: &Judged| {
        if changes(save, judged) {
            lost.of_a_newer_save(&[judged]);
        }
        format!("{} comes along: {}, checked.\n{}", what_there_is_of(save, which), so_many(save.files.len()), is_here("The copy of the other one on this PC is", "that one"))
    };
    let was_a_choice = two && now_fits != Fits::No && earlier_fits != Fits::No;
    let (mut text, mut lost, mut way_out) = (Text::from(about.text.join("\n")), Losses::default(), "press Cancel");
    let rest = match (&now, &earlier) {
        (Some(_), Some(e)) if now_fits == Fits::No && earlier_fits == Fits::No => {
            lost.a_save(FROM_THE_BEGINNING, format!("This version can't open your saves, the one from {} and the one in the game now. Both stay on the headset and on this PC.", when(&e.id)));
            is_here("The copies on this PC are", "them")
        }
        (Some(n), Some(e)) if now_fits == Fits::No => {
            lost.a_save("The save in the game now doesn't come along.", cant_open(n, "it"));
            comes_along(&format!("your earlier save, from {},", when(&e.id)), e, &mut lost, &of_the_earlier)
        }
        (Some(n), Some(e)) if earlier_fits == Fits::No => {
            lost.a_save("Your earlier save doesn't come along.", format!("It is from {}. {}", when(&e.id), cant_open(e, "it")));
            comes_along("the save in the game now", n, &mut lost, &of_now)
        }
        (Some(n), Some(e)) => {
            text.say(there_are_two(&now, e, places, about.is_of_the_older_version));
            let (which, are_whole) = match (changes(n, &of_now), changes(e, &of_the_earlier)) {
                (true, true) => ("Both are", n.missing.is_empty() && e.missing.is_empty()),
                (true, false) => ("The one in the game now is", n.missing.is_empty()),
                (false, true) => ("The earlier one is", e.missing.is_empty()),
                (false, false) => ("", true),
            };
            way_out = if which.is_empty() || which == "Both are" { "press Stop" } else { "take the other one, or press Stop" };
            if which.is_empty() {
                String::new()
            } else {
                lost.of_one = Some(format!("{which} from a newer version.{}", if which == "Both are" { "" } else { " If you take that one:" }));
                lost.of_a_newer_save(&[&of_now, &of_the_earlier]);
                match (which == "Both are", are_whole) {
                    (false, true) => "It is kept whole all the same. If you go back, you can have it back as it was.",
                    (true, true) => "They are kept whole all the same. If you go back, you can have them back as they were.",
                    (false, false) => "What can be copied of it is kept all the same. If you go back, you can have that back.",
                    (true, false) => "What can be copied of them is kept all the same. If you go back, you can have that back.",
                }
                .into()
            }
        }
        (Some(n), None) if now_fits == Fits::No => {
            lost.a_save(FROM_THE_BEGINNING, cant_open(n, "your save"));
            is_here("The copy on this PC is", it(n))
        }
        (None, Some(e)) if earlier_fits == Fits::No => {
            lost.a_save(FROM_THE_BEGINNING, cant_open(e, &format!("your save from {}", when(&e.id))));
            is_here("The copy on this PC is", it(e))
        }
        (Some(s), None) if changes(s, &of_now) => moves("your save", s, &mut lost, &of_now),
        (None, Some(e)) if changes(e, &of_the_earlier) => moves(&format!("your save from {}", when(&e.id)), e, &mut lost, &of_the_earlier),
        (Some(s), None) => format!("{} is safe: {}, copied to this PC and checked.{back} The copy stays in {saves}.", what_there_is_of(s, "your save"), so_many(s.files.len())),
        (None, Some(e)) => format!("{} is safe: {}, checked.{back} A copy is in {saves}.", what_there_is_of(e, &format!("your save from {}", when(&e.id))), so_many(e.files.len())),
        (None, None) if nothing_can_be_read => if about.takes_the_game_away { FROM_THE_BEGINNING.into() } else { String::new() },
        (None, None) => {
            let on_the_pc = fs::read_dir(places.saves()).into_iter().flatten().flatten().next().is_some();
            let copies = |them: &str| if on_the_pc { format!("This PC has copies of earlier saves, in {saves}: you can put {them} back afterwards.") } else { String::new() };
            match (&about.lies_aside, about.without_a_game) {
                (Some(version), _) => {
                    lost.a_save(FROM_THE_BEGINNING, format!("Your save from {version} stays on the headset, for the day when you go back to the newest version. There is no other one."));
                    copies("another one")
                }
                (None, true) => format!("There is no save on this headset, so you start from the beginning. {}", copies("one of them")),
                (None, false) => format!("There is no save of this game on this headset. If you have played it here, press Cancel: your save would be lost. {}", copies("one of them")),
            }
        }
    };
    // Whatever comes from here on is so whichever of two he takes.
    let depends = lost.of_one.take();
    // Nobody can copy anything of the one in the game, and the earlier one takes its place there: as with "Put an earlier one back" (`restore::before_it_goes_in`).
    let gives_way = nothing_can_be_read && !about.takes_the_game_away && goes(&earlier, &of_the_earlier).is_some();
    if gives_way {
        lost.a_save(THE_ONE_IN_THE_GAME_GOES, "");
    }
    let stays = all.as_ref().filter(|_| !about.takes_the_game_away).and_then(|n| cant_be_read(n, whose, if gives_way { Unread::AreMovedAside } else { Unread::Stay }));
    let before = lost.all.len();
    if let Some(n) = all.as_ref().filter(|_| about.takes_the_game_away) {
        lost.what_cant_be_copied(n, whose);
    }
    let loses_what_cant_be_copied = lost.all.len() > before;
    lost.of_the_others(about.others);
    if about.loses_the_pre_order {
        lost.the_pre_order();
    }
    lost.of_one = depends;
    if was_a_choice && lost.all.iter().any(|l| !l.depends) {
        way_out = "press Stop"; // the other one is no way around that
    }
    lost.tell(&mut text, way_out);
    text.say(rest);
    text.say(stays.unwrap_or_default());
    text.say(about.also.join("\n"));

    // No weaker than what stands above it.
    let tick = match (about.others, loses_what_cant_be_copied) {
        (0, false) => None,
        (0, true) => Some("What can't be copied is lost".into()),
        (1, false) => Some("The save of the other account will be deleted".into()),
        (_, false) => Some("The saves of the other accounts will be deleted".into()),
        (1, true) => Some("The other account's save and what can't be copied are lost".into()),
        (_, true) => Some("The other accounts' saves and what can't be copied are lost".into()),
    };
    if was_a_choice {
        let says = |save: &Save, judged: &Judged| if changes(save, judged) { copies::LOSES } else { "" };
        let offers = [now.as_ref().map(|n| Offer { when: NOW.into(), ..offer(n, says(n, &of_now)) }), earlier.as_ref().map(|e| offer(e, says(e, &of_the_earlier)))];
        let (now, earlier) = (goes(&now, &of_now), goes(&earlier, &of_the_earlier));
        return which_one(text, tick, now, earlier, offers, about.is_of_the_older_version, r);
    }
    match r.ask(Question { title: about.title.into(), text, yes: about.yes.into(), no: "Cancel".into(), tick, ..Question::default() })? {
        true => {
            let earlier = goes(&earlier, &of_the_earlier);
            Ok(Choice { is_the_earlier_one: earlier.is_some(), save: earlier.or(goes(&now, &of_now)), was_a_choice })
        }
        false => Err(Stop::Cancelled),
    }
}

/// Before the game is downloaded, and only when he would lose something of which the first page has not spoken: nobody should hear that after an hour. It decides nothing.
/// What counts is what the headset has when the files are here.
pub fn before_the_download(save: Option<(Save, Judged)>, others: usize, loses_the_pre_order: bool, r: &Report) -> Result<(), Stop> {
    let mut lost = Losses::default();
    if let Some((s, judged)) = &save {
        if judged.fits == Fits::No {
            lost.a_save(FROM_THE_BEGINNING, cant_open(s, "your save"));
        } else if !s.files.is_empty() && (judged.has_a_run || judged.fits == Fits::NotAllOfIt || loses_the_pre_order || others > 0 || !s.missing.is_empty() || !s.missing_beside.is_empty()) {
            lost.of_a_newer_save(&[judged]); // the first page has said the first of it, but a list has to be whole
        }
        lost.what_cant_be_copied(s, "your save");
    }
    lost.of_the_others(others);
    if loses_the_pre_order {
        lost.the_pre_order();
    }
    if lost.is_empty() {
        return Ok(());
    }
    let mut text = Text::from(format!("If you go on, version {VERSION} of the game is downloaded first. You are asked once more before your headset is changed."));
    lost.tell(&mut text, "press Cancel");
    if r.ask(Question { title: "Before you download".into(), text, yes: "Go on".into(), no: "Cancel".into(), ..Question::default() })? { Ok(()) } else { Err(Stop::Cancelled) }
}

/// The same for whatever goes on: he has agreed to it already, so he is only asked when there are two.
pub fn which(now: Option<Save>, earlier: Option<Save>, places: &Places, r: &Report) -> Result<Choice, Stop> {
    let now = now.filter(|n| !n.files.is_empty());
    match &earlier {
        Some(e) if differ(&now, &earlier) => {
            let offers = [now.as_ref().map(|n| Offer { when: NOW.into(), ..offer(n, "") }), Some(offer(e, ""))];
            which_one(there_are_two(&now, e, places, false).into(), None, now, earlier, offers, false, r)
        }
        _ => Ok(Choice { is_the_earlier_one: earlier.is_some(), save: earlier.or(now), was_a_choice: false }),
    }
}

const NOW: &str = "In the game now";

fn offer(save: &Save, says: &str) -> Offer {
    Offer { when: when(&save.id), from: copies::from(save), files: save.files.len(), says: says.into() }
}

/// Both answers go on. `offers`: the one in the game, and the earlier one. The first button is mostly the earlier one, because he has been waiting for that; but of the
/// saves of two versions that of the later one stands first.
fn which_one(text: Text, tick: Option<String>, now: Option<Save>, earlier: Option<Save>, offers: [Option<Offer>; 2], that_of_the_later_first: bool, r: &Report) -> Result<Choice, Stop> {
    let mut saves: Vec<Offer> = offers.into_iter().flatten().collect();
    let mut buttons = ["The save in the game now", if that_of_the_later_first { "The one from the older version" } else { "The earlier save" }];
    if !that_of_the_later_first {
        saves.reverse();
        buttons.reverse();
    }
    let q = Question { title: "Which save do you want to keep playing?".into(), text, yes: buttons[0].into(), no: buttons[1].into(), tick, both: true, saves };
    let is_the_earlier_one = r.ask(q)? != that_of_the_later_first;
    Ok(Choice { save: if is_the_earlier_one { earlier } else { now }, is_the_earlier_one, was_a_choice: true })
}
