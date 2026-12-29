//! What the work tells whoever has started it, what it asks him, and how he stops it.

use crate::files::size_text;
use crate::hide::HIDDEN;
use serde::Serialize;
use std::collections::HashSet;
use std::io;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Condvar, Mutex};
use std::time::{Duration, Instant};

#[derive(Serialize, Clone, Copy, PartialEq, Debug)]
#[serde(rename_all = "lowercase")]
pub enum Mark {
    Plain,
    Good,
    Careful,
    /// What is about to be run.
    Run,
}

/// As the page gets it, in the event "said".
#[derive(Serialize, Clone, PartialEq, Debug)]
#[serde(tag = "kind", rename_all = "lowercase")]
pub enum Event {
    /// All steps of this work, in their order.
    Plan { steps: Vec<Planned> },
    /// This one begins, and is called so from now on. Those before it are done.
    Step { id: &'static str, text: String },
    /// This one is done, and that has come of it.
    End { id: &'static str, text: String },
    /// How much of the step is done, 0 to 1, and in words. `percent`: so much of the game has come from Meta, counted from the same bytes as the words. The bar
    /// can be further than that: it never goes back, also when a file has to be fetched once more.
    Part {
        part: f64,
        text: String,
        #[serde(skip_serializing_if = "Option::is_none")]
        percent: Option<u8>,
    },
    /// How much of the whole is done.
    All { part: f64 },
    /// For the details.
    Line { mark: Mark, text: String },
    /// Waits for his answer. `losses`: which lines of the text say what he loses by it. `tick`: what he has to confirm before "yes" counts. `both`: before "no" counts, too,
    /// because that goes on as well. `saves`: when he is asked which save he wants, the two of them, the one for "yes" first.
    Ask {
        title: String,
        text: String,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        losses: Vec<Loss>,
        yes: String,
        no: String,
        tick: Option<String>,
        both: bool,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        saves: Vec<Offer>,
    },
    /// He has something to do in the headset; it goes on by itself. `other`: a second button, which answers "yes".
    Wait { title: String, text: String, other: Option<String> },
    /// The question or the waiting is over.
    On,
    /// `next`: what he does now. `open`: what the button for it opens, "result" or "saves".
    Done { title: String, next: Vec<String>, open: Option<&'static str> },
    /// `again`: the same once more can help.
    Failed { text: String, again: bool },
    /// `again`: the game is away or not ready, and the same button finishes that.
    Stopped { text: String, again: bool },
    /// A newer version of this program is out.
    News { version: String },
}

impl Event {
    /// What he reads he may send to somebody as a picture, and in many folders of Windows stands his name.
    fn without_his_name(mut self) -> Self {
        let texts: Vec<&mut String> = match &mut self {
            Event::Plan { .. } | Event::All { .. } | Event::On | Event::News { .. } => Vec::new(),
            Event::Step { text, .. } | Event::End { text, .. } | Event::Part { text, .. } | Event::Line { text, .. } | Event::Failed { text, .. } | Event::Stopped { text, .. } => vec![text],
            Event::Ask { title, text, yes, no, tick, .. } => [title, text, yes, no].into_iter().chain(tick).collect(),
            Event::Wait { title, text, other } => [title, text].into_iter().chain(other).collect(),
            Event::Done { title, next, .. } => std::iter::once(title).chain(next).collect(),
        };
        texts.into_iter().for_each(|t| *t = without_his_name(t));
        self
    }
}

/// A line of a question that says what he loses. The page shows it large, so that nobody reads over it.
#[derive(Serialize, Clone, Copy, PartialEq, Debug)]
pub struct Loss {
    /// Which line of the text, counted from 0.
    pub line: usize,
    /// It is about a whole save, and not about a part of one.
    pub whole: bool,
}

/// A save that he can choose.
#[derive(Serialize, Clone, PartialEq, Debug, Default)]
pub struct Offer {
    /// "26 Dec 2026, 15:43", or "In the game now".
    pub when: String,
    /// "from version 20261221A", or that nobody knows it.
    pub from: String,
    pub files: usize,
    /// What it means to take this one. Empty: nothing that has to be said.
    pub says: String,
}

#[derive(Serialize, Clone, PartialEq, Debug)]
pub struct Planned {
    pub id: &'static str,
    pub text: String,
}

/// A step of a plan, and about how many seconds it takes. Only the bar for the whole asks for that.
#[derive(Clone)]
pub struct Step(pub &'static str, pub &'static str, pub f64);

/// Why the work has not come to its end.
#[derive(Debug, PartialEq)]
pub enum Stop {
    /// Said to him as it stands: what has happened, and what he can do. After that the same button once more can help.
    Say(String),
    /// The same, but this button does not help him any more, whatever he does: he needs another one, or another folder.
    Final(String),
    /// The headset does not answer any more.
    Gone,
    /// He has stopped it.
    Cancelled,
}

impl Stop {
    pub fn last(text: impl Into<String>) -> Self {
        Stop::Final(text.into())
    }
}

impl From<String> for Stop {
    fn from(s: String) -> Self {
        Stop::Say(s)
    }
}

impl From<&str> for Stop {
    fn from(s: &str) -> Self {
        Stop::Say(s.into())
    }
}

/// How things stand if the work ended right now.
#[derive(Clone, PartialEq, Debug)]
pub enum Standing {
    /// This says it.
    Is(String),
    /// The game is away, or not all of it is there. The same button finishes that, and nothing else does. `save`: there is one, and it is safe.
    Halfway { save: bool },
}

impl<T: Into<String>> From<T> for Standing {
    fn from(sentence: T) -> Self {
        Standing::Is(sentence.into())
    }
}

#[derive(Default)]
pub struct Question {
    pub title: String,
    pub text: Text,
    pub yes: String,
    pub no: String,
    pub tick: Option<String>,
    /// "No" goes on as well.
    pub both: bool,
    pub saves: Vec<Offer>,
}

/// What a question says, line by line.
#[derive(Default)]
pub struct Text {
    lines: Vec<String>,
    losses: Vec<Loss>,
}

impl Text {
    pub fn say(&mut self, text: impl Into<String>) {
        self.lines.extend(text.into().lines().map(str::trim).filter(|l| !l.is_empty()).map(String::from));
    }

    /// In one line: what he loses.
    pub fn loses(&mut self, what: String, whole: bool) {
        self.losses.push(Loss { line: self.lines.len(), whole });
        self.lines.push(what);
    }
}

impl<T: Into<String>> From<T> for Text {
    fn from(text: T) -> Self {
        let mut all = Text::default();
        all.say(text);
        all
    }
}

#[derive(Default)]
struct Plan {
    steps: Vec<(&'static str, f64)>,
    now: usize,
}

#[derive(Clone)]
pub struct Report(Arc<Inside>);

struct Inside {
    tell: Box<dyn Fn(Event) + Send + Sync>,
    /// Hears the same, for the program's own log.
    note: Box<dyn Fn(&Event) + Send + Sync>,
    stopped: AtomicBool,
    standing: Mutex<Option<Standing>>,
    added: Mutex<String>,
    plan: Mutex<Plan>,
    answer: Mutex<Option<bool>>,
    answered: Condvar,
    /// The lines that are not said a second time for now, and None when every one of them is said.
    once: Mutex<Option<HashSet<String>>>,
    /// Nobody hears of it, and nobody is there to stop it.
    quiet: bool,
}

impl Report {
    pub fn new(tell: impl Fn(Event) + Send + Sync + 'static) -> Self {
        Self::with(tell, false)
    }

    /// The same, and all of it is noted as well. What stands before the folders of Windows is still there then.
    pub fn noted(tell: impl Fn(Event) + Send + Sync + 'static, note: impl Fn(&Event) + Send + Sync + 'static) -> Self {
        let mut r = Self::new(tell);
        Arc::get_mut(&mut r.0).expect("nobody else has it yet").note = Box::new(note);
        r
    }

    /// For what nobody has asked for, and nobody hears of.
    pub fn quiet() -> Self {
        Self::with(|_| (), true)
    }

    /// For the page that looks by itself: it hears how far a large file is, and nothing else.
    pub fn looking(tell: impl Fn(f64, String) + Send + Sync + 'static) -> Self {
        Self::with(move |e| if let Event::Part { part, text, .. } = e { tell(part, text) }, true)
    }

    /// For what nobody stops, and what he only reads under Details: what is put away when the work has failed, or when he has stopped it.
    pub fn putting_away(&self) -> Self {
        let r = self.clone();
        Self::with(move |e| if let Event::Line { .. } = e { r.tell(e) }, true)
    }

    fn with(tell: impl Fn(Event) + Send + Sync + 'static, quiet: bool) -> Self {
        Report(Arc::new(Inside { tell: Box::new(tell), note: Box::new(|_| ()), stopped: Default::default(), standing: Default::default(), added: Default::default(), plan: Default::default(), answer: Default::default(), answered: Default::default(), once: Default::default(), quiet }))
    }

    pub fn is_quiet(&self) -> bool {
        self.0.quiet
    }

    pub fn tell(&self, event: Event) {
        if let (Event::Line { text, .. }, Some(said)) = (&event, &mut *self.0.once.lock().unwrap())
            && !said.insert(text.clone())
        {
            return;
        }
        (self.0.note)(&event);
        (self.0.tell)(event.without_his_name());
    }

    /// His name in the game. He has given it to himself, for everybody to see: so it stands there as it is, also when it looks like a folder of Windows. But what is noted, and what he copies out of
    /// the window, goes to somebody else.
    pub fn good_with_his_name(&self, name: &str) {
        let line = |name: &str| Event::Line { mark: Mark::Good, text: format!("{HIS_NAME_IS}{name}") };
        (self.0.note)(&line(HIDDEN));
        (self.0.tell)(line(name));
    }

    // ---------------------------------------------------------------- how far it is

    pub fn plan(&self, steps: &[Step]) {
        *self.0.plan.lock().unwrap() = Plan { steps: steps.iter().map(|s| (s.0, s.2)).collect(), now: 0 };
        self.tell(Event::Plan { steps: steps.iter().map(|s| Planned { id: s.0, text: s.1.into() }).collect() });
    }

    /// So much of the present step is done.
    fn all(&self, part: f64) {
        let plan = self.0.plan.lock().unwrap();
        let weight = |steps: &[(&str, f64)]| steps.iter().map(|s| s.1).sum::<f64>();
        let now = plan.steps.get(plan.now).map_or(0.0, |s| s.1);
        let all = (weight(&plan.steps[..plan.now.min(plan.steps.len())]) + part * now) / weight(&plan.steps).max(f64::MIN_POSITIVE);
        drop(plan);
        self.tell(Event::All { part: all.min(1.0) });
    }

    pub fn step(&self, id: &'static str, text: impl Into<String>) -> Result<(), Stop> {
        self.go_on()?;
        {
            let mut plan = self.0.plan.lock().unwrap();
            plan.now = plan.steps.iter().position(|s| s.0 == id).unwrap_or(plan.now);
        }
        self.tell(Event::Step { id, text: text.into() });
        self.all(0.0);
        Ok(())
    }

    /// The step that has begun last, and whether this one is in the plan.
    pub fn is_at(&self, id: &str) -> (bool, bool) {
        let plan = self.0.plan.lock().unwrap();
        (plan.steps.get(plan.now).is_some_and(|s| s.0 == id), plan.steps.iter().any(|s| s.0 == id))
    }

    pub fn part(&self, part: f64, text: impl Into<String>) {
        self.tell(Event::Part { part, text: text.into(), percent: None });
        self.all(part);
    }

    /// The same of a download, which says besides how many percent of it are here.
    #[cfg(feature = "venture")]
    pub fn part_that_is_here(&self, part: f64, text: impl Into<String>, percent: u8) {
        self.tell(Event::Part { part, text: text.into(), percent: Some(percent) });
        self.all(part);
    }

    pub fn end(&self, text: impl Into<String>) {
        let id = {
            let plan = self.0.plan.lock().unwrap();
            plan.steps.get(plan.now).map_or("", |s| s.0)
        };
        self.tell(Event::End { id, text: text.into() });
        self.all(1.0);
    }

    /// For the bytes that this step is about, all of them.
    pub fn meter(&self, total: u64) -> Meter<'_> {
        Meter { report: self, total, done: 0, told: None, silent: false }
    }

    /// For something so small that nobody has to hear how far it is.
    pub fn no_meter(&self) -> Meter<'_> {
        Meter { silent: true, ..self.meter(0) }
    }

    pub fn line(&self, text: impl Into<String>) {
        self.tell(Event::Line { mark: Mark::Plain, text: text.into() });
    }

    pub fn good(&self, text: impl Into<String>) {
        self.tell(Event::Line { mark: Mark::Good, text: text.into() });
    }

    pub fn careful(&self, text: impl Into<String>) {
        self.tell(Event::Line { mark: Mark::Careful, text: text.into() });
    }

    pub fn run(&self, command: impl Into<String>) {
        self.tell(Event::Line { mark: Mark::Run, text: command.into() });
    }

    /// As long as this is held each line is said once: the same is asked again and again until something has come of it.
    pub fn each_once(&self) -> Once<'_> {
        let begins = self.0.once.lock().unwrap().is_none();
        if begins {
            *self.0.once.lock().unwrap() = Some(HashSet::new());
        }
        Once(begins.then_some(self))
    }

    // ---------------------------------------------------------------- what he answers, and that he stops it

    pub fn stop(&self) {
        self.0.stopped.store(true, Ordering::Relaxed);
        self.0.answered.notify_all();
    }

    pub fn go_on(&self) -> Result<(), Stop> {
        if self.0.stopped.load(Ordering::Relaxed) { Err(Stop::Cancelled) } else { Ok(()) }
    }

    pub fn answer(&self, yes: bool) {
        *self.0.answer.lock().unwrap() = Some(yes);
        self.0.answered.notify_all();
    }

    pub fn ask(&self, q: Question) -> Result<bool, Stop> {
        *self.0.answer.lock().unwrap() = None;
        self.tell(Event::Ask { title: q.title, text: q.text.lines.join("\n"), losses: q.text.losses, yes: q.yes, no: q.no, tick: q.tick, both: q.both, saves: q.saves });
        let yes = {
            let mut answer = self.0.answer.lock().unwrap();
            loop {
                self.go_on()?;
                if let Some(yes) = answer.take() {
                    break yes;
                }
                answer = self.0.answered.wait_timeout(answer, Duration::from_millis(200)).unwrap().0;
            }
        };
        self.tell(Event::On);
        Ok(yes)
    }

    /// The same for something that he does in several steps: he reads what is next, and it changes when he has done it. `next`: title and text, and None when all of it
    /// is done. It is asked before anything is said, so nobody reads what he has done already.
    pub fn wait_and_say(&self, mut next: impl FnMut() -> Result<Option<(&'static str, &'static str)>, Stop>) -> Result<(), Stop> {
        let _once = self.each_once();
        let mut said = None;
        loop {
            self.go_on()?;
            let now = next()?;
            if now.is_none() {
                break;
            }
            if now != said
                && let Some((title, text)) = now
            {
                self.tell(Event::Wait { title: title.into(), text: text.into(), other: None });
            }
            said = now;
        }
        if said.is_some() {
            self.tell(Event::On);
        }
        Ok(())
    }

    /// Until `done` says so, or he takes the second button: then `true`. `done` lets some time pass before it looks.
    pub fn wait(&self, title: &str, text: &str, other: Option<&str>, mut done: impl FnMut() -> Result<bool, Stop>) -> Result<bool, Stop> {
        *self.0.answer.lock().unwrap() = None;
        self.tell(Event::Wait { title: title.into(), text: text.into(), other: other.map(String::from) });
        let _once = self.each_once();
        let taken = loop {
            self.go_on()?;
            if self.0.answer.lock().unwrap().take() == Some(true) {
                break true;
            }
            if done()? {
                break false;
            }
        };
        self.tell(Event::On);
        Ok(taken)
    }

    /// Whoever changes how things stand says so.
    pub fn stands(&self, now: impl Into<Standing>) {
        *self.0.standing.lock().unwrap() = Some(now.into());
    }

    /// Nothing before the work has really begun.
    pub fn standing(&self) -> Option<Standing> {
        self.0.standing.lock().unwrap().clone()
    }

    /// What he reads behind that when the work ends now: about something that is neither his game nor his save. Empty: nothing.
    pub fn adds(&self, sentence: impl Into<String>) {
        *self.0.added.lock().unwrap() = sentence.into();
    }

    pub fn added(&self) -> String {
        self.0.added.lock().unwrap().clone()
    }

    /// Something with a file on the PC has failed.
    pub fn no(&self, e: io::Error, file: &Path) -> Stop {
        if self.go_on().is_err() {
            return Stop::Cancelled;
        }
        self.careful(format!("{}: {e}", file.display()));
        if e.kind() == io::ErrorKind::StorageFull {
            return disk_is_full(file);
        }
        let file = file.display();
        Stop::Say(match e.kind() {
            _ if crate::files::in_use(&e) => format!("Windows doesn't let this program use {file}. Another program may have it open, or an antivirus protects this folder. Change that and try again."),
            io::ErrorKind::NotFound => format!("This file is gone: {file}. Try again."),
            _ => format!("This file can't be used: {file}. Try again."),
        })
    }
}

pub struct Once<'a>(Option<&'a Report>);

impl Drop for Once<'_> {
    fn drop(&mut self) {
        if let Some(r) = self.0 {
            *r.0.once.lock().unwrap() = None;
        }
    }
}

pub fn disk_is_full(file: &Path) -> Stop {
    Stop::Say(format!("This PC's disk is full: {}. Make some room and try again.", file.display()))
}

/// What stands before his name in the game, in the only line in which it does.
pub const HIS_NAME_IS: &str = "Your name in the game: ";

/// Every "C:\Users\<his name>\" in it goes: what is behind it says enough. Windows can write the name in a short way as well.
pub fn without_his_name(text: &str) -> String {
    with_his_folder_as(text, "")
}

/// The same with something in its place.
pub fn with_his_folder_as(text: &str, put: &str) -> String {
    let (small, mut new, mut from) = (text.to_ascii_lowercase(), String::with_capacity(text.len()), 0);
    let is_slash = |c: char| c == '\\' || c == '/';
    for (at, users) in small.match_indices("users") {
        let drive = text[..at].trim_end_matches(is_slash);
        let begins = drive.len().saturating_sub(2);
        let is_a_drive = drive.len() < at && drive.is_char_boundary(begins) && drive[begins..].ends_with(':') && drive[begins..].starts_with(|c: char| c.is_ascii_alphabetic());
        let behind = &text[at + users.len()..];
        let name = behind.trim_start_matches(is_slash);
        let Some(ends) = name.find(is_slash).filter(|_| is_a_drive && begins >= from && name.len() < behind.len()) else { continue };
        if !["public", "default"].contains(&&name[..ends].to_ascii_lowercase()[..]) {
            new += &text[from..begins];
            new += put;
            from = text.len() - name[ends..].trim_start_matches(is_slash).len();
        }
    }
    new + &text[from..]
}

pub struct Meter<'a> {
    report: &'a Report,
    total: u64,
    done: u64,
    told: Option<Instant>,
    silent: bool,
}

impl Meter<'_> {
    pub fn done(&self) -> u64 {
        self.done
    }

    pub fn add(&mut self, bytes: u64) -> io::Result<()> {
        self.set(self.done + bytes)
    }

    /// An error when the work is to stop.
    pub fn set(&mut self, bytes: u64) -> io::Result<()> {
        self.done = bytes.min(self.total);
        if !self.silent && (self.done == self.total || self.told.is_none_or(|t| t.elapsed() > Duration::from_millis(100))) {
            self.told = Some(Instant::now());
            self.report.part(self.done as f64 / self.total.max(1) as f64, of_text(self.done, self.total));
        }
        self.report.go_on().map_err(|_| io::Error::other("stopped"))
    }
}

/// "1.5 of 2.4 GB"
fn of_text(done: u64, total: u64) -> String {
    let (all, unit) = size_text(total).split_once(' ').map(|(n, u)| (n.to_string(), u.to_string())).unwrap();
    let one = match &unit[..] {
        "GB" => 1u64 << 30,
        "MB" => 1 << 20,
        _ => 1 << 10,
    };
    let digits = if unit == "GB" { 1 } else { 0 };
    format!("{:.*} of {all} {unit}", digits, done as f64 / one as f64)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn how_much_in_words() {
        assert_eq!(of_text(1_600_000_000, 2_564_252_738), "1.5 of 2.4 GB");
        assert_eq!(of_text(0, 110_786_172), "0 of 106 MB");
        assert_eq!(of_text(700, 7000), "1 of 7 KB");
    }

    #[test]
    fn his_name_in_a_folder() {
        for (text, shown) in [
            (r"C:\Users\Ada Lovelace\Documents\H3VR2 Co-op\Saves", r"Documents\H3VR2 Co-op\Saves"),
            (r"adb: error: cannot write 'c:\users\ADALOV~1\x.apk': no | C:/Users/Çağrı/a b", "adb: error: cannot write 'x.apk': no | a b"),
            (r"\\?\D:\Users\Ada\OneDrive\Belgeler", r"\\?\OneDrive\Belgeler"),
            (r"C:\Users\Public\x and D:\Games\Users\Ada\x", r"C:\Users\Public\x and D:\Games\Users\Ada\x"),
            ("Users: ç:\\users\\a\\, other users/x C:\\Users", "Users: ç:\\users\\a\\, other users/x C:\\Users"),
            (r#"{"a":"C:\\Users\\Ada\\x"}"#, r#"{"a":"x"}"#),
        ] {
            assert_eq!(without_his_name(text), shown);
        }
        let told = Arc::new(Mutex::new(Vec::new()));
        let heard = told.clone();
        let r = Report::new(move |e| heard.lock().unwrap().push(e));
        r.line(r"C:\Users\Ada\x");
        r.tell(Event::Done { title: "t".into(), next: vec![r"C:\Users\Ada\x".into()], open: None });
        assert!(!format!("{:?}", told.lock().unwrap()).contains("Ada"));
        r.good_with_his_name("C:/Users/Ada/x");
        assert!(matches!(told.lock().unwrap().last(), Some(Event::Line { text, .. }) if text == "Your name in the game: C:/Users/Ada/x"));
    }

    #[test]
    fn the_bar_for_the_whole_never_goes_back() {
        let told = Arc::new(Mutex::new(Vec::new()));
        let heard = told.clone();
        let r = Report::new(move |e| if let Event::All { part } = e { heard.lock().unwrap().push(part) });
        r.plan(&[Step("a", "", 1.0), Step("b", "", 2.0), Step("c", "", 1.0)]);
        for id in ["a", "b", "c"] {
            r.step(id, "").unwrap();
            r.part(0.5, "");
            r.end("");
        }
        assert_eq!(*told.lock().unwrap(), [0.0, 0.125, 0.25, 0.25, 0.5, 0.75, 0.75, 0.875, 1.0]);
    }
}
