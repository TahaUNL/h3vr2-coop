//! Every piece of work on the pretend headset, from its beginning to its end, and with everything that has ever gone wrong with it.

mod after_his_try;
mod cut_off;
mod files_only;
#[cfg(feature = "venture")]
mod from_meta;
mod his_save;
mod install;
mod look;
mod older_version;
#[cfg(feature = "venture")]
mod older_version_meta;
mod only_the_mod;
mod real_headset;
mod real_shell;
#[cfg(feature = "venture")]
mod real_tool;
mod restore;
mod second_look;
mod small;
#[cfg(feature = "venture")]
mod the_link;
mod the_logs;
#[cfg(feature = "venture")]
mod the_tool;
mod under_details;
mod what_he_loses;
mod what_he_reads;
mod with_tailscale;
mod without_the_game;

use crate::job::{self, Job, Wanted};
use crate::look::{Seen, seen};
use crate::pretend::{self, Deed, Pretend, Start, a_save, apk};
use crate::report::{Event, Mark, Report};
use crate::setup::Setup;
use std::cell::Cell;
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex, OnceLock};

/// A folder on this PC that goes with whoever has it.
struct Folder(PathBuf);

impl Folder {
    fn new() -> Self {
        static COUNT: AtomicU32 = AtomicU32::new(0);
        let folder = apk::folder().join(format!("test-{}-{}", std::process::id(), COUNT.fetch_add(1, Ordering::Relaxed)));
        fs::create_dir_all(&folder).unwrap();
        Folder(folder)
    }
}

impl Drop for Folder {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

/// A headset, and the PC that it is connected to.
struct World {
    headset: Arc<Pretend>,
    pc: Setup,
    folder: Folder,
    pcs: u32,
    /// Which version of Tailscale is the newest.
    has_asked: Cell<bool>,
}

/// Everything that a piece of work has told, and what has come of it.
struct Told {
    events: Vec<Event>,
    /// How many calls the headset had heard of when each of them was told.
    calls: Vec<usize>,
    result: Option<PathBuf>,
}

type Answers = fn(&Event) -> bool;

impl World {
    fn with(headset: Arc<Pretend>) -> Self {
        let folder = Folder::new();
        let pc = Self::pc(&headset, &folder, 1);
        World { headset, pc, folder, pcs: 1, has_asked: Cell::new(false) }
    }

    /// The store's game with his save in it, as it is after some evenings.
    fn new() -> Self {
        static READY: OnceLock<Arc<Pretend>> = OnceLock::new();
        let ready = READY.get_or_init(|| {
            let h = Pretend::new();
            h.installs_from_the_store(crate::game::BUILD);
            h.opens_and_quits();
            h.inside().saves(&a_save());
            h
        });
        Self::with(ready.another_like_it())
    }

    /// The same with a save of a few files, for whoever does it a thousand times.
    fn small() -> Self {
        let w = Self::new();
        w.headset.inside().saves(&a_save().into_iter().filter(|(n, _)| n.contains("Profile0/footlong.base/PlayStats") || n.contains("Profile1/footlong.base/Flags") || n.contains("Keleş")).collect());
        w
    }

    /// The mod is installed, he has played with it, and his save has gone on.
    fn modded() -> Self {
        static READY: OnceLock<Arc<Pretend>> = OnceLock::new();
        let ready = READY.get_or_init(|| {
            let w = World::small();
            w.does(Wanted::Install).is_done();
            assert!(w.headset.plays().with_a_save());
            w.headset.inside().forget_what_was();
            w.headset.another_like_it()
        });
        // His PC has the store's own APK.
        let w = Self::with(ready.another_like_it());
        let store = w.pc.places.store_apk(crate::game::BUILD);
        fs::create_dir_all(store.parent().unwrap()).unwrap();
        fs::write(store, apk::store(crate::game::BUILD)).unwrap();
        // His save has been copied before.
        for (name, bytes) in w.headset.inside().save_bytes() {
            let file = w.pc.places.saves().join("before").join(name);
            fs::create_dir_all(file.parent().unwrap()).unwrap();
            fs::write(file, bytes).unwrap();
        }
        w
    }

    fn pc(headset: &Arc<Pretend>, folder: &Folder, n: u32) -> Setup {
        let pc = pretend::pc(headset, &folder.0.join(format!("PC {n} (Çağrı's)")));
        // Making a key takes long. Each PC has one of its own.
        let _ = if n == 1 { apk::key() } else { apk::other_pcs_key() };
        for f in fs::read_dir(apk::folder().join("keys").join(if n == 1 { "pc" } else { "other pc" })).unwrap().flatten() {
            fs::create_dir_all(pc.places.key()).unwrap();
            fs::copy(f.path(), pc.places.key().join(f.file_name())).unwrap();
        }
        pc
    }

    /// He goes on at another PC, on which nothing of all this has ever been.
    fn at_another_pc(&mut self) {
        self.pcs += 1;
        self.pc = Self::pc(&self.headset, &self.folder, self.pcs);
        self.has_asked.set(false);
    }

    /// Until this is told; then he stops it.
    fn job_until(&self, job: Job, stops_at: fn(&Event) -> bool) -> Told {
        self.job_with(job, |e| matches!(e, Event::Ask { .. }), stops_at)
    }

    fn job(&self, job: Job, answers: Answers) -> Told {
        self.job_with(job, answers, |_| false)
    }

    fn job_with(&self, job: Job, answers: Answers, stops_at: fn(&Event) -> bool) -> Told {
        let events = Arc::new(Mutex::new(Vec::new()));
        // Whoever answers holds the report, and the report holds whoever answers: at the end somebody has to let go, or every headset stays in the memory.
        let answering: Arc<Mutex<Option<Report>>> = Arc::default();
        let (heard, asked) = (events.clone(), answering.clone());
        let (headset, log) = (self.headset.clone(), self.pc.log.clone());
        let r = Report::noted(move |e| {
            let answer = |with: &dyn Fn(&Report)| with(asked.lock().unwrap().as_ref().unwrap());
            if matches!(e, Event::Wait { .. }) {
                headset.does_what_is_wanted();
            }
            says_what_he_loses(&e);
            if stops_at(&e) {
                answer(&Report::stop);
            }
            if matches!(e, Event::Ask { .. } | Event::Wait { .. }) && (matches!(e, Event::Ask { .. }) || answers(&e)) {
                answer(&|r| r.answer(answers(&e)));
            }
            let calls = headset.inside().calls.len();
            heard.lock().unwrap().push((e, calls));
        }, move |e| log.event(e));
        *answering.lock().unwrap() = Some(r.clone());
        let (end, result) = job::run(&self.pc, &job, &r);
        r.tell(end);
        *answering.lock().unwrap() = None;
        let (events, calls) = std::mem::take(&mut *events.lock().unwrap()).into_iter().unzip();
        Told { events, calls, result }
    }

    /// With yes to everything that is asked, and nothing pressed while it waits for him.
    fn does(&self, what: Wanted) -> Told {
        self.job(wanted(what), |e| matches!(e, Event::Ask { .. }))
    }

    fn looks(&self) -> Seen {
        // In the window this goes on beside it, and only once.
        if !self.has_asked.replace(true) {
            self.pc.tailscale.ask();
        }
        seen(&self.pc, &Report::quiet())
    }

    fn save(&self) -> BTreeMap<String, String> {
        self.headset.inside().save()
    }

    /// Is his save somewhere, whole: in the game, laid ready on the headset, or on one of the PCs?
    fn has_his_save(&self, save: &BTreeMap<String, String>) -> bool {
        let inside = self.headset.inside();
        let on_the_headset = [crate::paths::FILES, crate::paths::SAVE_ON_ITS_WAY, crate::paths::WAITING_SAVE].iter().any(|folder| {
            let there = inside.storage.contents(folder);
            save.iter().all(|(name, sha)| there.get(name) == Some(sha))
        });
        on_the_headset || inside.pcs.iter().flat_map(|saves| fs::read_dir(saves).into_iter().flatten().flatten()).any(|copy| is_copy(&copy.path(), save))
    }

    /// What never may happen has not happened, and nothing is left lying around.
    fn is_clean(&self) {
        let inside = self.headset.inside();
        assert!(inside.wrong.is_empty(), "{:#?}\n{:#?}", inside.wrong, inside.calls);
        let left: Vec<String> = [crate::paths::WORK, crate::paths::SAVE_ON_ITS_WAY].iter().flat_map(|f| inside.storage.below(f)).collect();
        assert!(left.is_empty(), "left behind: {left:?}");
        assert!(!inside.storage.exists(crate::paths::WORK), "an empty folder is left behind");
        let passing: Vec<PathBuf> = crate::files::below(&self.pc.places.passing()).unwrap_or_default();
        assert!(passing.iter().all(|f| ["installed.apk", "tailscale.apk"].contains(&&*f.to_string_lossy())), "left on the PC: {passing:?}");
    }

    /// The modded game with this mod, its data, and the settings: ready for the first start.
    fn is_installed(&self) {
        self.is_clean();
        let seen = self.looks();
        assert_eq!((seen.game, seen.the_mod.as_ref().map(|m| (m.current, m.off))), ("modded", Some((true, false))), "{seen:?}");
        assert!(self.headset.inside().data_is_whole(crate::paths::DATA));
    }

    /// He opens the game: it is this save, byte for byte.
    fn plays_with(&self, save: &BTreeMap<String, String>) {
        let start = self.headset.opens_and_quits();
        assert!(start.with_a_save(), "{start:?}");
        assert_eq!(&self.save(), save);
        assert!(self.headset.inside().wrong.is_empty(), "{:?}", self.headset.inside().wrong);
    }
}

/// Of every question that comes in any of these tests: whatever he loses stands in a line that is marked, and once below all of them what he does to keep it, with the name that the button has.
fn says_what_he_loses(e: &Event) {
    let Event::Ask { text, no, both, .. } = e else { return };
    let (lines, json) = (text.lines().collect::<Vec<_>>(), serde_json::to_value(e).unwrap());
    let losses: Vec<usize> = json["losses"].as_array().into_iter().flatten().map(|l| l["line"].as_u64().unwrap() as usize).collect();
    let is_one = |l: &str| ["will be lost.", "will be deleted.", "will be replaced.", "come along.", "or not at all."].iter().any(|end| l.ends_with(end));
    let out: Vec<usize> = lines.iter().enumerate().filter(|(_, l)| l.contains("If you don't want ")).map(|(n, _)| n).collect();
    let all: Vec<usize> = lines.iter().enumerate().filter(|(_, l)| is_one(l)).map(|(n, _)| n).collect();
    assert!(all.iter().all(|n| losses.contains(n)) && losses.iter().all(|n| lines[*n].len() < 70), "{losses:?}\n{text}");
    assert_eq!(out.len(), usize::from(!losses.is_empty()), "{text}");
    if let (Some(out), Some(last)) = (out.first(), losses.last()) {
        assert!((last + 1..=last + 2).contains(out), "it stands directly below them\n{text}");
        assert!(lines[*out].ends_with(if *both { "press Stop." } else { "press Cancel." }) && (*both || no == "Cancel"), "{text}");
    }
}

fn is_copy(folder: &Path, save: &BTreeMap<String, String>) -> bool {
    save.iter().all(|(name, sha)| fs::read(folder.join(name)).is_ok_and(|b| crate::files::sha256_of(&b) == *sha))
}

fn wanted(what: Wanted) -> Job {
    Job { what, name: String::new(), typed: false, chosen: None, tailscale: false, folder: None, meta: false, goes_on: false, target: String::new() }
}

impl Told {
    fn is_done(&self) -> &Self {
        assert!(self.done(), "{}", self.story());
        self
    }

    /// For whoever has to find out why.
    fn story(&self) -> String {
        self.events.iter().filter(|e| !matches!(e, Event::Part { .. } | Event::All { .. } | Event::Plan { .. })).map(|e| format!("{e:?}\n")).collect()
    }

    fn done(&self) -> bool {
        matches!(self.events.last(), Some(Event::Done { .. }))
    }

    /// The sentence with which it has ended without coming to its end.
    fn sentence(&self) -> &str {
        match self.events.last() {
            Some(Event::Failed { text, .. } | Event::Stopped { text, .. }) => text,
            other => panic!("{other:?}"),
        }
    }

    fn next(&self) -> String {
        match self.events.last() {
            Some(Event::Done { next, .. }) => next.join("\n"),
            other => panic!("{other:?}"),
        }
    }

    /// Title and text of each question, and what has to be ticked.
    fn asked(&self) -> Vec<String> {
        self.events.iter().filter_map(|e| if let Event::Ask { title, text, tick, .. } = e { Some(format!("{title}\n{text}\n{}", tick.as_deref().unwrap_or_default())) } else { None }).collect()
    }

    fn waited(&self) -> usize {
        self.events.iter().filter(|e| matches!(e, Event::Wait { .. })).count()
    }

    /// Everything that has been told, in one text.
    fn all(&self) -> String {
        format!("{:?}", self.events)
    }

    /// The same without the commands: every look at a headset asks for Tailscale.
    fn words(&self) -> String {
        format!("{:?}", self.events.iter().filter(|e| !matches!(e, Event::Line { mark: Mark::Run, .. })).collect::<Vec<_>>())
    }
}
