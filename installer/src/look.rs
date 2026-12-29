//! What there is on the headset. The page asks for it every other second while nothing else is done, and every work begins with it.

use crate::exchange;
use crate::files::{self, sha256_of};
use crate::game::{self, BUILD, Edition, Kind, PACKAGE, VERSION};
use crate::headset::{Absent, Headset, Others, apk_in, ask_for_storage, quoted, says_allowed};
use crate::journal::{Journal, Kept, What};
use crate::parts;
use crate::paths::{DATA, DATA_BEING_SENT, DATA_COPY, JOURNAL, JOURNAL_BEING_SENT, LIBRARY, LOADER, MODDED_APK, OFF, READY, SAVE_BEING_LAID, SAVE_NEWER, SAVE_ON_ITS_WAY, SETTINGS, STORE_APK, WAITING_SAVE, WORK};
use crate::places::Places;
use crate::question::GOES_TO_AN_OLDER_ONE;
use crate::release;
use crate::report::{Report, Stop, without_his_name};
use crate::save::{self, Laid};
use crate::settings;
use crate::setup::Setup;
use crate::shapes::Shapes;
use crate::tailscale::{self, Offer};
use crate::version;
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;

/// What has been found out already. To know what an APK is it has to come to the PC, and that takes some seconds. What an APK with this SHA-256 is never changes, so
/// that is kept on the PC for the next time, too.
#[derive(Default)]
pub struct Known {
    /// Where that is kept. None: nowhere.
    file: Option<PathBuf>,
    /// The SHA-256 of the APK in this place. It never changes there: each installation has another one.
    places: HashMap<String, String>,
    /// What the APK with this SHA-256 is.
    copies: HashMap<String, game::Copy>,
    /// The version of a mod, by the SHA-256 of its library.
    mods: HashMap<String, String>,
    /// Of the store's copy in this place: has the save in it something that nobody can copy?
    closed: HashMap<String, bool>,
}

/// As it stands in the file. Only the same version of this program believes it: another one can judge an APK in another way.
#[derive(Serialize, Deserialize)]
struct OnThePc {
    program: String,
    /// SHA-256, what it is, and its build and version in one line.
    copies: Vec<(String, String, String)>,
}

const KINDS: [(Kind, &str); 3] = [(Kind::Store, "store"), (Kind::Modded, "modded"), (Kind::Foreign, "foreign")];

impl Known {
    pub fn on(places: &Places) -> Self {
        let file = places.known();
        let kept = fs::read(&file).ok().and_then(|b| serde_json::from_slice::<OnThePc>(&b).ok()).filter(|k| k.program == release::mine().to_string());
        let copy = |(sha, kind, edition): (String, String, String)| Some((sha, game::Copy { kind: KINDS.iter().find(|(_, n)| *n == kind)?.0, edition: Edition::of_line(&edition) }));
        Known { copies: kept.into_iter().flat_map(|k| k.copies).filter_map(copy).collect(), file: Some(file), ..Known::default() }
    }

    pub fn learn(&mut self, sha256: &str, kind: Kind, edition: Edition) {
        let copy = game::Copy { kind, edition };
        if self.copies.get(sha256) == Some(&copy) {
            return;
        }
        self.copies.insert(sha256.into(), copy);
        let Some(file) = &self.file else { return };
        // The store's copies and those of this PC: there are never many.
        let copies = self.copies.iter().map(|(sha, c)| (sha.clone(), KINDS.iter().find(|(k, _)| *k == c.kind).map_or("", |(_, n)| n).to_string(), c.edition.line())).collect();
        if let Ok(text) = serde_json::to_vec_pretty(&OnThePc { program: release::mine().to_string(), copies }) {
            let _ = files::write(file, &text);
        }
    }
}

/// The game on the headset.
#[derive(Clone, PartialEq, Debug)]
pub struct Installed {
    /// Where its APK lies there, and the SHA-256 of that.
    pub place: String,
    pub sha256: String,
    pub kind: Kind,
    pub edition: Edition,
}

pub struct There {
    pub game: Option<Installed>,
    /// What was being done. If the headset has no journal, or one that is none, this is what the things that lie there say.
    pub journal: Option<Journal>,
    /// It does not lie on the headset: it has been found out like that.
    guessed: bool,
    /// What lies ready for the exchange.
    pub laid: Option<Laid>,
    /// The save that a later version of the game has written, laid aside while an older one is there.
    pub newer: Option<Laid>,
    /// Something was cut off, and everything that it still needs lies on the headset: as far as the sizes say it. When it goes on the sums are compared.
    pub lies_ready: bool,
    /// Without a game on this account: the other accounts of the headset that have it.
    pub others: Others,
    /// Those of our own files and folders that are there.
    ours: Vec<&'static str>,
    /// A save waits for the next start of the game.
    pub save_waits: bool,
    /// In a copy of the game that is neither the store's nor modded. Nobody has copied it.
    pub save_in_a_foreign_game: bool,
    /// The SHA-256 of the mod's library and of its loader.
    pub library: Option<String>,
    pub loader: Option<String>,
    pub off: bool,
    pub storage_is_allowed: bool,
    /// The version of Tailscale that is there, as it says it itself.
    pub tailscale: Option<String>,
    /// coop.cfg, as a text: enough to know his name.
    pub settings: String,
}

impl There {
    pub fn kind(&self) -> Option<Kind> {
        self.game.as_ref().map(|g| g.kind)
    }

    /// Where the APK of the game lies. Empty: it is not there.
    pub fn place(&self) -> &str {
        self.game.as_ref().map_or("", |g| &g.place)
    }

    /// Which version of the game is there.
    pub fn edition(&self) -> Edition {
        self.game.as_ref().map(|g| g.edition.clone()).unwrap_or_default()
    }

    pub fn build(&self) -> Option<u32> {
        self.game.as_ref().and_then(|g| g.edition.build)
    }

    /// The save of a later version, when it is one for the game that is there, or for the one that comes: `comes`, and None is the newest that the store has. An
    /// older version never gets it. As long as the game from which it was copied is still there this is only an earlier state of the save in that.
    pub fn save_for(&self, comes: Option<u32>) -> Option<&Laid> {
        let newest = |build: Option<u32>| build.unwrap_or(u32::MAX);
        let latest = newest(comes).max(self.game.as_ref().map_or(0, |g| newest(g.edition.build)));
        self.newer.as_ref().filter(|n| n.whole && !n.is_in(self.place()) && n.of.build.unwrap_or(BUILD + 1) <= latest)
    }

    /// The copy that has to go for this is still where it was.
    pub fn is_where_it_was(&self, j: &Journal) -> bool {
        self.game.as_ref().is_some_and(|g| g.place == j.was)
    }

    /// The journal, and nothing has been taken away yet.
    fn nothing_is_gone(&self) -> bool {
        self.journal.as_ref().is_some_and(|j| self.is_where_it_was(j))
    }

    /// What has to go on. As long as nothing has been taken away everything begins anew. But an earlier save that only the journal knows of is not
    /// forgotten, and neither is that the copy that is there was not finished.
    pub fn cut_off(&self) -> Option<Journal> {
        self.journal.clone().filter(|j| !self.nothing_is_gone() || j.save_is_an_earlier_one || j.was_unfinished)
    }

    /// The new copy is there, and an installation was cut off before everything else was: nobody can play with it.
    pub fn is_unfinished(&self) -> bool {
        self.kind() == Some(Kind::Modded) && self.cut_off().is_some_and(|j| j.was_unfinished || j.what == What::Install && !self.is_where_it_was(&j))
    }

    /// Whoever goes on finishes a way back, and no installation.
    pub fn a_way_back_goes_on(&self) -> bool {
        let of_itself = |j: Journal| j.what == What::Restore && (self.kind() != Some(Kind::Modded) || self.is_where_it_was(&j)) && !(j.only_the_save_is_left() && self.kind() == Some(Kind::Store));
        self.cut_off().is_some_and(of_itself)
    }

    /// The save waits for the first start of the modded game, and nothing else is in that yet.
    pub fn save_to_come(&self, h: &Headset) -> Result<bool, Stop> {
        Ok(self.save_waits && self.kind() == Some(Kind::Modded) && !save::is_in_the_game(h)?)
    }

    /// The mod of this program is there with its loader, and may be read by the game.
    pub fn mod_is_current(&self) -> bool {
        self.library.as_deref() == Some(parts::MOD.sha256) && self.loader.as_deref() == Some(parts::LOADER.sha256) && self.storage_is_allowed
    }
}

pub fn look(h: &Headset, setup: &Setup) -> Result<There, Stop> {
    look_and_fetch(h, setup, true).and_then(|there| there.ok_or(Stop::Gone))
}

/// `may_fetch`: its APK may come to the PC, when nobody knows it yet. If not, there is no answer then: None.
fn look_and_fetch(h: &Headset, setup: &Setup, may_fetch: bool) -> Result<Option<There>, Stop> {
    let ([place, tailscale, journal, names, laid, newer, sums, storage, settings], complaints) = h.ask([
        format!("pm path {PACKAGE}"),
        format!("pm path {0}; dumpsys package {0}", tailscale::PACKAGE),
        format!("cat {JOURNAL}"),
        format!("ls -d {}", OURS.iter().map(|p| quoted(p)).chain([quoted(&format!("{WAITING_SAVE}/ready")), quoted(OFF)]).collect::<Vec<_>>().join(" ")),
        save::ask_what_is_laid(SAVE_ON_ITS_WAY),
        save::ask_what_is_laid(SAVE_NEWER),
        format!("sha256sum {LIBRARY} {LOADER}"),
        ask_for_storage(),
        format!("cat {SETTINGS}"),
    ])?;
    h.note(&place);
    h.note(&storage);
    let place = apk_in(&place, &complaints)?;

    // Whether there is a journal has to be certain, and what it says.
    if complaints.lines().any(|l| [WORK, SAVE_ON_ITS_WAY, SAVE_NEWER].iter().any(|p| l.contains(p)) && !l.contains("No such file")) {
        return Err("The note about the last installation can't be read. Restart the headset and try again.".into());
    }
    let there = |path: &str| names.lines().any(|l| l == path);
    let journal = if there(JOURNAL) { Journal::read(&journal)? } else { None };
    // Of another build it does not say how that is called. Then the APK itself is asked.
    if let Some((j, (_, sha))) = journal.as_ref().filter(|j| j.build == Some(BUILD)).and_then(|j| Some((j, j.apk.as_ref()?))) {
        setup.known.lock().unwrap().learn(sha, if j.what == What::Install { Kind::Modded } else { Kind::Store }, Edition::of_the_mod());
    }
    let game = place.map(|place| installed(h, setup, place, may_fetch)).transpose()?;
    if game == Some(None) {
        return Ok(None);
    }
    let sum = |path: &str| sums.lines().find_map(|l| l.split_once("  ").filter(|(_, p)| *p == path)).map(|(sha, _)| sha.to_string());
    let mut all = There {
        game: game.flatten(),
        guessed: journal.is_none(),
        journal,
        laid: there(SAVE_ON_ITS_WAY).then(|| Laid::read(SAVE_ON_ITS_WAY, &laid)),
        newer: there(SAVE_NEWER).then(|| Laid::read(SAVE_NEWER, &newer)),
        lies_ready: false,
        others: Others::default(),
        ours: OURS.into_iter().filter(|p| there(p)).collect(),
        save_waits: there(&format!("{WAITING_SAVE}/ready")),
        save_in_a_foreign_game: false,
        library: sum(LIBRARY),
        loader: sum(LOADER),
        off: there(OFF),
        storage_is_allowed: says_allowed(&storage),
        tailscale: tailscale.lines().any(|l| l.starts_with("package:")).then(|| tailscale.lines().find_map(|l| l.trim().strip_prefix("versionName=")).unwrap_or_default().into()),
        settings,
    };
    if all.guessed && !all.ours.is_empty() {
        all.journal = guess(h, &all)?;
    }
    all.save_in_a_foreign_game = all.kind() == Some(Kind::Foreign) && save::is_in_the_game(h)?;
    if let Some(j) = all.cut_off().filter(|j| j.what == What::Install) {
        all.lies_ready = lies_ready(h, &all, &j)?;
    } else if all.game.is_none() {
        all.others = h.other_accounts(false)?;
    }
    Ok(Some(all))
}

/// The APK, unless it is installed already, and each file of the data: there, or in the game. A journal that has been guessed does not know them.
fn lies_ready(h: &Headset, there: &There, j: &Journal) -> Result<bool, Stop> {
    // A modded copy can also be the one that has to go.
    let (has, is_installed) = (|p: &str| there.ours.contains(&p), there.kind() == Some(Kind::Modded) && !there.is_where_it_was(j));
    let Some((apk, _)) = &j.apk else { return Ok(is_installed) };
    if !is_installed && !has(apk) || j.data.is_empty() && !has(DATA_COPY) {
        return Ok(false);
    }
    let in_folder = |folder: &str| j.data.iter().map(|f| format!("{folder}/{}", f.name)).collect::<Vec<_>>();
    let (here, in_the_game) = (in_folder(DATA_COPY), in_folder(DATA));
    let sizes = h.sizes(&if is_installed { [&here[..], &in_the_game].concat() } else { here.clone() })?;
    Ok(j.data.iter().zip(here.iter().zip(&in_the_game)).all(|(f, (one, other))| [one, other].iter().any(|p| sizes.get(*p) == Some(&f.size))))
}

/// What an exchange lays onto the headset.
const OURS: [&str; 11] = [JOURNAL, WORK, READY, SAVE_ON_ITS_WAY, SAVE_BEING_LAID, MODDED_APK, STORE_APK, DATA_COPY, SAVE_NEWER, DATA_BEING_SENT, JOURNAL_BEING_SENT];

/// Things of an exchange lie there, and no journal says what was being done: somebody has emptied the folder, or the headset has lost its power and what
/// stands in the journal is none. It is only written when everything else is there, compared; so where one was, everything beside it is whole.
fn guess(h: &Headset, there: &There) -> Result<Option<Journal>, Stop> {
    let (has, kind) = (|p: &str| there.ours.contains(&p), there.kind());
    let kept = there.laid.as_ref().filter(|l| l.whole && !l.is_in(there.place())).map(|l| Kept { id: l.id.clone(), files: Default::default() });
    let (what, apk) = if has(STORE_APK) { (What::Restore, STORE_APK) } else { (What::Install, MODDED_APK) };
    let data_are_missing = kind.is_some() && has(DATA_COPY) && exchange::copy_is_needed(h)?;
    let journal = |what, apk| Journal { what, apk, ..Journal::only_the_save(Kept { id: String::new(), files: Default::default() }) };
    Ok(match kind {
        Some(Kind::Foreign) => None,
        // The rest of what is written here is asked for when somebody goes on: `look_and_note`.
        None if has(JOURNAL) && has(apk) => Some(Journal { save: kept, ..journal(what, Some((apk.into(), String::new()))) }),
        Some(Kind::Modded) if data_are_missing || kept.is_some() => Some(Journal { save: kept, ..journal(What::Install, data_are_missing.then(|| (MODDED_APK.into(), String::new()))) }),
        Some(Kind::Store) if data_are_missing && what == What::Restore => Some(Journal { save: kept, ..journal(What::Restore, Some((apk.into(), String::new()))) }),
        _ => kept.map(Journal::only_the_save),
    })
}

/// For whoever does something then: what has been guessed is written down on the headset, with what belongs to it.
pub fn look_and_note(h: &Headset, setup: &Setup, r: &Report) -> Result<There, Stop> {
    let mut there = look(h, setup)?;
    let game = there.game.as_ref().map(|g| g.sha256.clone());
    if let Some(j) = there.journal.as_mut().filter(|_| there.guessed) {
        if let Some((apk, sha)) = &mut j.apk {
            r.careful("The note about the last installation is gone or damaged. What lies on the headset is used");
            *sha = game.or(h.hash(apk)?).ok_or("The game's APK can't be read on the headset. Restart the headset and try again.")?;
            j.data = exchange::hashed(h, DATA_COPY, exchange::sizes_in(h, DATA_COPY)?)?;
        }
        j.write(h, r)?;
        there.guessed = false;
    }
    Ok(there)
}

/// What nobody needs any more goes. The cable can have come out before an earlier work could put away its things, and they can be 2.5 GB. What the game does
/// not have stays, whoever looks: his save, and its data.
pub fn tidy(h: &Headset, there: &There) -> Result<(), Stop> {
    let has = |p: &&str| there.ours.contains(p);
    // The data have just got their name, and the journal that belongs to them has not: they have come from a PC, and nothing has been taken away for them.
    let nobody_waits_for_them = has(&JOURNAL_BEING_SENT) && !has(&JOURNAL);
    let mut goes: Vec<&str> = match there.cut_off() {
        // There is only an earlier save that waits.
        Some(j) if there.nothing_is_gone() || j.only_the_save_is_left() && there.kind() == Some(Kind::Store) && !(has(&DATA_COPY) && exchange::copy_is_needed(h)?) => {
            // Unless the copy that is still there has never got all of them.
            let its_data_are_there = !(j.was_unfinished && has(&DATA_COPY) && exchange::copy_is_needed(h)?);
            [MODDED_APK, STORE_APK, DATA_COPY].into_iter().filter(|p| has(p) && (*p != DATA_COPY || its_data_are_there)).collect()
        }
        Some(_) => Vec::new(),
        None if there.kind() == Some(Kind::Foreign) || there.game.is_none() && has(&DATA_COPY) && !nobody_waits_for_them => Vec::new(),
        None => {
            let of_no_use = there.laid.as_ref().is_some_and(|l| l.is_in(there.place()) || l.id.is_empty());
            exchange::ALL.into_iter().filter(has).filter(|p| of_no_use || ![READY, SAVE_ON_ITS_WAY].contains(p)).collect()
        }
    };
    // What the cable has left of data that were being sent. That is there also when there is no game, and when something else was cut off.
    if has(&DATA_BEING_SENT) && !goes.contains(&WORK) {
        goes.push(DATA_BEING_SENT);
    }
    // It was laid there for an exchange that has not come. The game still has it, or what he has made of it since.
    if there.newer.as_ref().is_some_and(|n| n.is_in(there.place())) {
        goes.push(SAVE_NEWER);
    }
    if goes.is_empty() { Ok(()) } else { h.remove(&goes) }
}

/// What the copy in this place is. If nobody knows its APK yet, that comes to the PC for it. None: it would have to, and may not.
fn installed(h: &Headset, setup: &Setup, place: String, may_fetch: bool) -> Result<Option<Installed>, Stop> {
    let known = setup.known.lock().unwrap().places.get(&place).cloned();
    let sha256 = match known {
        Some(sha) => sha,
        None => h.hash(&place)?.ok_or("The game's APK can't be read on the headset. Restart the headset and try again.")?,
    };
    let known = setup.known.lock().unwrap().copies.get(&sha256).cloned();
    let copy = match known {
        Some(copy) => copy,
        None if !may_fetch => return Ok(None),
        None => {
            let unknown = Installed { place: place.clone(), sha256: sha256.clone(), kind: Kind::Foreign, edition: Edition::default() };
            game::what_is(&apk_from(h, setup, &unknown)?, &setup.maker).unwrap_or(game::Copy { kind: Kind::Foreign, edition: Edition::default() })
        }
    };
    let mut all = setup.known.lock().unwrap();
    all.learn(&sha256, copy.kind, copy.edition.clone());
    all.places.insert(place.clone(), sha256.clone());
    Ok(Some(Installed { place, sha256, kind: copy.kind, edition: copy.edition }))
}

/// Its APK, as it lies there. The last one that has been fetched stays on the PC until the program ends: whoever installs needs it next.
pub fn apk_from(h: &Headset, setup: &Setup, game: &Installed) -> Result<Vec<u8>, Stop> {
    let r = Report::quiet();
    let here = setup.places.passing().join("installed.apk");
    let read = || files::fresh(&here).ok().filter(|bytes| sha256_of(bytes) == game.sha256);
    if let Some(bytes) = read() {
        return Ok(bytes);
    }
    fs::create_dir_all(setup.places.passing()).map_err(|e| r.no(e, &here))?;
    h.pull_and_tell(&game.place, &here)?;
    read().ok_or_else(|| "The game's APK arrived damaged on this PC. Try again, with another cable if it stays like that.".into())
}

// -------------------------------------------------------------------- for the page

#[derive(Serialize, Default, Debug, Clone, PartialEq)]
pub struct Mod {
    pub version: String,
    /// The one of this program, whole.
    pub current: bool,
    /// A later one than that of this program.
    pub newer: bool,
    pub off: bool,
}

/// The headset needs the version that the mod is made for, and that does not lie ready there: the page asks where it comes from.
#[derive(Serialize, Default, Debug, Clone, PartialEq)]
pub struct Older {
    pub text: String,
    /// What he loses by it, in one sentence, and what becomes of the save. Empty: there is none, or nothing has to be said before.
    pub loses: &'static str,
    pub save: &'static str,
}

/// What an earlier time has fetched of that version.
#[derive(Serialize, Default, Debug, Clone, PartialEq)]
pub struct Fetched {
    /// "1.4 of 2.5 GB are on this PC already.", or empty.
    pub text: String,
    /// All of it is here, and nobody has to do anything for it.
    pub all: bool,
}

#[derive(Serialize, Default, Debug, Clone, PartialEq)]
pub struct Seen {
    /// "none", "asks", "silent", "several", "there"
    pub headset: &'static str,
    /// One sentence for whoever has to do something. Empty: nothing has to be done.
    pub says: String,
    pub model: String,
    /// "missing", "store", "modded", "unfinished", "foreign"
    pub game: &'static str,
    /// While the game is being exchanged: that of the copy that comes back.
    pub build: Option<u32>,
    /// False: the mod is made for another build, or nobody can read which one it is.
    pub known: bool,
    #[serde(rename = "mod")]
    pub the_mod: Option<Mod>,
    /// His name in the game. Empty: he has none there.
    pub name: String,
    /// Whose shapes the Chinese signs in it have there. None: nobody has said it.
    pub shapes: Option<Shapes>,
    /// The box for Tailscale. None: he has the newest one, or nobody knows of a newer one.
    pub tailscale: Option<Offer>,
    /// The original game is back, and his save has still to be put into it.
    pub save_waits: bool,
    /// The mod puts his save into the game at the first start, and until then there is none in it that could be copied.
    pub save_to_come: bool,
    pub older: Option<Older>,
    /// The game is the store's, and something of the save in it can't be copied. An exchange deletes that, so nobody may say that the save stays.
    pub closed: bool,
    /// The version that the mod needs is there, but its data are gone: no files can be made of it.
    pub no_data: bool,
    /// None: this program can't fetch the game. It has nothing to do with the headset, so it is there without one as well.
    pub fetched: Option<Fetched>,
}

/// What the page shows. It asks by itself, so nothing is said here that nobody could do anything about. `r` hears how far the game's APK is while it comes to
/// the PC (`Report::looking`).
pub fn seen(setup: &Setup, r: &Report) -> Seen {
    let seen = with_what_is_fetched(setup, of_the_headset(setup, r, true).unwrap_or_default());
    *setup.seen.lock().unwrap() = Some(seen.clone());
    seen
}

fn with_what_is_fetched(setup: &Setup, seen: Seen) -> Seen {
    Seen { fetched: setup.fetches.as_ref().map(|f| Fetched { text: f.here(), all: f.is_here() }), ..seen }
}

/// The same at the end of a work, before the page hears of that: then the first page can be there at once. The work knows the game that it has left on the headset, so
/// nothing has to be read again. What would take long is left out: then nobody knows anything, and the page looks for itself, as at the beginning.
pub fn seen_after_a_work(setup: &Setup) {
    setup.known.lock().unwrap().closed.clear();
    let seen = of_the_headset(setup, &Report::quiet(), false).filter(|s| s.headset != "silent").map(|s| with_what_is_fetched(setup, s));
    *setup.seen.lock().unwrap() = seen;
}

fn of_the_headset(setup: &Setup, r: &Report, may_fetch: bool) -> Option<Seen> {
    let h = match Headset::find(&setup.cable, r) {
        Ok(Ok(h)) => h,
        Ok(Err(absent)) => {
            let headset = match absent {
                Absent::None => "none",
                Absent::Asks => "asks",
                Absent::Silent => "silent",
                Absent::Several => "several",
            };
            return Some(Seen { headset, says: absent.says().into(), ..Seen::default() });
        }
        Err(e) => return Some(silent(e)),
    };
    let there = look_and_fetch(&h, setup, may_fetch).map(|there| there.inspect(|there| _ = tidy(&h, there)));
    match there.and_then(|there| there.map(|there| describe(&h, setup, there)).transpose()) {
        Ok(seen) => seen,
        Err(e) => Some(silent(e)),
    }
}

fn silent(e: Stop) -> Seen {
    Seen { headset: "silent", says: if let Stop::Say(text) | Stop::Final(text) = e { by_itself(&without_his_name(&text)) } else { Absent::Silent.says().into() }, ..Seen::default() }
}

/// These sentences are for whoever has pressed a button and can press it again. While the page only looks there is none for that: it looks again by itself.
fn by_itself(says: &str) -> String {
    let says = says.replace("Try again, with another cable if it stays like that.", "This is tried again by itself. If it stays like that, take another cable.");
    says.replace(", and try again.", " and try again.").replace(" and try again.", ". This goes on by itself.").replace("Try again.", "This is tried again by itself.")
}

fn describe(h: &Headset, setup: &Setup, there: There) -> Result<Seen, Stop> {
    let journal = there.cut_off();
    let only_the_save = journal.as_ref().is_some_and(Journal::only_the_save_is_left);
    let the_mod = match &there.library {
        Some(sha) if there.kind() == Some(Kind::Modded) => {
            let version = version_of(h, setup, sha)?;
            Some(Mod { newer: version::is_newer(&version, parts::MOD_VERSION), version, current: there.mod_is_current(), off: there.off })
        }
        _ => None,
    };
    let no_data = journal.is_none() && lacks_its_data(h, &there)?;
    let (game, says) = match (there.kind(), &journal) {
        (Some(Kind::Foreign), _) => ("foreign", game_is_foreign(&there).into()),
        (Some(Kind::Store), Some(_)) if only_the_save => ("store", "The original game is back. Your save still has to be put into it.".into()),
        (None, Some(_)) if only_the_save => ("unfinished", "Install the game from your library in the headset. Then press Continue, and your save is put into it.".into()),
        (_, Some(j)) if j.what == What::Restore => ("unfinished", "Going back to the original game was cut off. Don't open the game before it is finished.".into()),
        (Some(Kind::Store), Some(j)) => {
            let save = if j.save.is_some() { " Your earlier save is still there." } else { "" };
            ("unfinished", format!("An installation was cut off, and the game was installed from the store again since.{save}{}", lies_there(&there, j)))
        }
        (_, Some(j)) => ("unfinished", format!("The last installation was cut off. Don't open the game before it is finished.{}", lies_there(&there, j))),
        (Some(Kind::Modded), None) => match the_mod.as_ref().filter(|m| m.newer) {
            Some(m) => ("modded", mod_is_newer(&m.version)),
            None if no_data => ("modded", LACKS_ITS_DATA.into()),
            None => ("modded", String::new()),
        },
        (Some(Kind::Store), None) => ("store", String::new()),
        (None, None) if there.others.have_it > 0 => ("missing", format!("{} {} back here afterwards: this page goes on by itself.", another_has_it(there.others), if there.others.have_played > 0 { "If you do, come" } else { "Come" })),
        (None, None) => ("missing", format!("{} This page goes on by itself when it is there.", game_is_missing())),
    };
    let older = needs_another_version(&there, journal.as_ref());
    // Of a save that is not there nothing is said. One can also wait for the first start of the game.
    let goes_down = older.is_some() && there.edition().is_later_than(BUILD) && (there.save_waits || save::is_in_the_game(h)?);
    let older = older.map(|text| if goes_down { Older { text, loses: GOES_TO_AN_OLDER_ONE, save: A_COPY_STAYS } } else { Older { text, ..Older::default() } });
    let build = there.game.as_ref().map_or(journal.and_then(|j| j.build), |g| g.edition.build);
    let called = settings::called_in(there.settings.as_bytes());
    Ok(Seen {
        headset: "there",
        says,
        model: h.model.clone(),
        game,
        build,
        // Without a game, and without a journal that knows it, there is nothing that nobody has tried.
        known: build == Some(BUILD) || build.is_none() && there.game.is_none(),
        the_mod,
        name: called.name,
        shapes: called.shapes,
        // It comes with an installation, and not with a way back.
        tailscale: if there.a_way_back_goes_on() { None } else { setup.tailscale.offer(there.tailscale.as_deref()) },
        save_waits: only_the_save && game == "store",
        save_to_come: there.save_to_come(h)?,
        closed: older.is_none() && is_closed(h, setup, &there)?,
        no_data,
        older,
        fetched: None,
    })
}

/// As `install::check` says it at the end of an installation of the mod alone, for whoever has not pressed anything yet. The page offers him no installation then: that would only end there.
const LACKS_ITS_DATA: &str = "The game's data isn't on the headset. Choose \"Restore original game\". Open that once, and then install the mod again.";

/// The game is there, and nobody can play with it. Another version of it gets its data together with the right one. What can't be found out now is not said.
fn lacks_its_data(h: &Headset, there: &There) -> Result<bool, Stop> {
    if there.kind() == Some(Kind::Foreign) || there.build() != Some(BUILD) {
        return Ok(false);
    }
    match exchange::sizes_in(h, DATA) {
        Err(Stop::Say(_) | Stop::Final(_)) => Ok(false),
        other => Ok(other?.is_empty()),
    }
}

/// Looked at once for each installation, and again after a work: that takes some calls. What it can't find out now is no reason to say nothing else.
fn is_closed(h: &Headset, setup: &Setup, there: &There) -> Result<bool, Stop> {
    if there.kind() != Some(Kind::Store) {
        return Ok(false);
    }
    let known = setup.known.lock().unwrap().closed.get(there.place()).copied();
    if let Some(closed) = known {
        return Ok(closed);
    }
    let closed = match save::something_is_closed(h) {
        Err(Stop::Say(_) | Stop::Final(_)) => return Ok(false),
        other => other?,
    };
    setup.known.lock().unwrap().closed.insert(there.place().into(), closed);
    Ok(closed)
}

/// Stands on the first page, before he signs in and waits for the download. So much is known without reading the save. What of it the older version can open is looked at
/// as soon as he has pressed the button, and what he would lose he hears before the download (`question::before_the_download`).
const A_COPY_STAYS: &str = "A copy of your save stays on this PC.";

/// For whoever wonders whether it has to be downloaded once more.
fn lies_there(there: &There, j: &Journal) -> String {
    if there.lies_ready && j.build == Some(BUILD) && there.kind() != Some(Kind::Modded) { format!(" Version {VERSION} lies ready on the headset.") } else { String::new() }
}

/// What the player reads when the version that the mod needs has to come from somewhere else. None: it is there, or lies ready, or nothing can be done now.
fn needs_another_version(there: &There, journal: Option<&Journal>) -> Option<String> {
    let its = |whose: &str| match there.edition().name() {
        Some(name) => format!("{whose} is {name}. This mod is made for version {VERSION}, so your headset needs that one."),
        None => format!("The version of your game can't be read. This mod is made for version {VERSION}."),
    };
    let is_needed = match (journal, there.kind()) {
        (_, Some(Kind::Foreign)) => false,
        // Whoever goes back needs no other version, and what lies ready is enough. The right one can also have come from the store since.
        (Some(j), kind) => j.what == What::Install && !there.lies_ready && !(kind == Some(Kind::Store) && there.build() == Some(BUILD)),
        // He has to have the game, and to have it here, before anything can be made of it.
        (None, None) => false,
        (None, Some(_)) => there.build() != Some(BUILD),
    };
    is_needed.then(|| match there.kind() {
        None => format!("The game isn't on this headset. The installer can get version {VERSION}, for which this mod is made."),
        Some(Kind::Modded) if there.build() == Some(BUILD) => format!("The data of the game isn't on this headset as a whole. The installer can get version {VERSION} once more."),
        Some(Kind::Modded) => its("The modded game on your headset"),
        Some(_) => its("Your game"),
    })
}

/// The mod on the headset has this version, and that is a later one than ours. All friends need the same one.
pub fn mod_is_newer(version: &str) -> String {
    format!("The mod on your headset, {version}, is newer than the one in this program, {}. Get the newest program instead of putting the older mod back.", parts::MOD_VERSION)
}

pub fn game_is_missing() -> &'static str {
    "H3VR2 isn't on this headset. Buy the game in the Meta store and install it on your headset first."
}

/// The headset has one copy of each app for all of its accounts, so nobody can put a second one there.
pub fn another_has_it(others: Others) -> &'static str {
    if others.have_played == 0 {
        return "Another account on this headset has the game, but has never opened it. Two versions of it can't be on one headset. Uninstall it there: nothing is lost by that.";
    }
    "Another account on this headset has the game. Two versions of it can't be on one headset. If you uninstall it there, the save of that account is deleted, and this program can't copy it."
}

pub fn game_is_foreign(there: &There) -> &'static str {
    match there.save_in_a_foreign_game {
        true => "This copy of the game isn't the one from the store, so nothing is changed on it. First copy your save to this PC: it is deleted together with this copy. Then uninstall this copy, install the game from your library in the headset, open it once and quit it.",
        false => "This copy of the game isn't the one from the store, so nothing is changed on it. Uninstall it, install the game from your library in the headset, open it once and quit it.",
    }
}

/// The version of the mod whose library has this SHA-256. "?": it doesn't say it.
pub fn version_of(h: &Headset, setup: &Setup, sha: &str) -> Result<String, Stop> {
    if sha == parts::MOD.sha256 {
        return Ok(parts::MOD_VERSION.into());
    }
    if let Some(version) = setup.known.lock().unwrap().mods.get(sha) {
        return Ok(version.clone());
    }
    let version = h.fetch(LIBRARY)?.and_then(|library| version::version_of(&library)).unwrap_or_else(|| "?".into());
    setup.known.lock().unwrap().mods.insert(sha.into(), version.clone());
    Ok(version)
}
