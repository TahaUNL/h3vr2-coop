//! "Install on this headset": what it does depends on what is there. The store's copy is exchanged for a modded one; a modded one gets the mod; and what
//! was cut off goes on. When the game is not of the version that the mod needs, that version comes from this PC (src/source.rs). When there is none, and none of ours was on its way, nothing is done:
//! he has to have the game on the headset first.

use crate::apk::signature;
use crate::exchange::{self, clear, copy_data, exchange, has_room, try_apk};
use crate::files::{self, sha256_of, size_text};
use crate::game::{self, BUILD, DATA_FILE, Edition, Kind, PRE_ORDER, VERSION};
use crate::headset::Headset;
use crate::job::{AS_THEY_WERE, Done, Job, NOTHING_HAS_CHANGED, close_the_game, halfway};
use crate::journal::{DataFile, Journal, What};
use crate::key::Key;
use crate::look::{Installed, There, another_has_it, apk_from, game_is_foreign, game_is_missing, look, look_and_note, mod_is_newer, tidy, version_of};
use crate::mod_files;
use crate::parts::MOD_VERSION;
use crate::paths::{DATA, DATA_BEING_SENT, DATA_COPY, FILES, JOURNAL, MODDED_APK, READY, SAVE_BEING_LAID, SAVE_NEWER, SAVE_ON_ITS_WAY, STORE_APK, WAITING_SAVE, WORK};
use crate::question::{self, About, Choice};
use crate::report::{Question, Report, Standing, Step, Stop};
use crate::restore;
use crate::save::{self, Fits, Handed, Laid, Lies, Rank, Save};
use crate::setup::Setup;
use crate::source::{Files, Source};
use crate::tailscale::{self, Fetching};
use crate::version::is_newer;
use std::fs;

pub const SAVE: Step = Step("save", "Copy your save to this PC", 5.0);
const GAME: Step = Step("game", "Make a modded copy of the game", 8.0);
pub const SEND: Step = Step("send", "Send everything to the headset", 12.0);
/// When the data come from this PC as well: they are the next step, and the longest one.
const SEND_THE_TWO: Step = Step("send", "Send the modded game and the mod", 12.0);
pub const COPY: Step = Step("data", "Copy the game's data on the headset", 30.0);
const OVER_THE_CABLE: Step = Step("data", "Send the game's data to the headset", 90.0);
const LIES_THERE: Step = Step("data", "Check the game's data on the headset", 12.0);
pub const EXCHANGE: Step = Step("exchange", "Exchange the game", 45.0);
const THE_MOD: Step = Step("mod", "Send the mod to the headset", 5.0);
const CHECK: Step = Step("check", "Check everything", 3.0);

pub fn run(setup: &Setup, h: &mut Headset, job: &Job, r: &Report) -> Result<Done, Stop> {
    let there = look_and_note(h, setup, r)?;
    if there.kind() == Some(Kind::Foreign) {
        return Err(Stop::last(game_is_foreign(&there)));
    }
    let journal = there.cut_off();
    if there.a_way_back_goes_on() {
        // As long as the modded copy is there nothing has gone, and it begins anew.
        return if there.kind() == Some(Kind::Modded) { restore::run(setup, h, r) } else { restore::go_on(setup, h, journal.expect("it says so"), r) };
    }
    let (source, is_right) = (Source::of(setup, job), there.build() == Some(BUILD));
    // Fetched beside everything else, from the first moment on.
    let tailscale = if job.tailscale { Fetching::begin(setup, there.tailscale.as_deref()) } else { None };
    let extra = &tailscale.iter().map(Fetching::step).collect::<Vec<_>>()[..];
    let was_installing = |j: &Journal| j.what == What::Install;
    let mut done = match (journal, there.kind()) {
        // The version that the mod needs is there, and from the store. Also when he has got it once more since an exchange was cut off: that begins anew, and there is
        // a save from before.
        (_, Some(Kind::Store)) if is_right => {
            r.plan(&[&[SAVE, GAME, SEND, COPY, EXCHANGE, CHECK], extra].concat());
            whole(setup, h, job, &there, Comes::TheSame, r)?
        }
        // Whoever has modded the game again in the middle of the way back wants to keep the mod: then there is nothing that has to go.
        (Some(j), Some(Kind::Modded)) if j.what == What::Restore => go_on(setup, h, job, &there, Journal { what: What::Install, was: String::new(), apk: None, the_other_is_settled: false, ..j }, extra, r)?,
        (Some(j), None | Some(Kind::Modded)) if was_installing(&j) && there.lies_ready && !there.is_where_it_was(&j) => go_on(setup, h, job, &there, j, extra, r)?,
        // His library has brought another version in the middle, or a modded copy of another one has not gone yet. What was agreed is that this one comes, and it
        // lies there.
        (Some(j), Some(Kind::Store | Kind::Modded)) if was_installing(&j) && there.lies_ready && j.build == Some(BUILD) => {
            r.plan(&[&[SAVE, LIES_THERE, SEND, EXCHANGE, CHECK], extra].concat());
            whole(setup, h, job, &there, Comes::LiesReady(j), r)?
        }
        (None, None) if there.others.have_it > 0 => return Err(Stop::last(another_has_it(there.others))),
        // Without a game only that goes on which was begun here.
        (None, None) => return Err(Stop::last(game_is_missing())),
        _ if source.is_some() => with_files_of_this_pc(setup, h, job, there, source.expect("there is one"), extra, r)?,
        // Never with another version than the one that was on its way.
        (Some(j), kind) if was_installing(&j) && (kind != Some(Kind::Store) || j.build == Some(BUILD)) => return Err(Stop::last(exchange::GONE)),
        // Another version, and nobody says where the right one is. The question tells him.
        (_, Some(Kind::Store)) => {
            r.plan(&[&[SAVE, GAME, SEND, COPY, EXCHANGE, CHECK], extra].concat());
            whole(setup, h, job, &there, Comes::TheSame, r)?
        }
        (None, Some(_)) => only_the_mod(setup, h, job, &there, extra, r)?,
        (Some(_), _) => return Err(Stop::last(game_is_missing())),
    };
    if let Some(fetching) = tailscale {
        r.stands(fetching.standing());
        done.next.extend(tailscale::install(h, fetching, r)?);
    }
    Ok(done)
}

/// The modded game is there already, whoever has made it. Neither the game nor its data nor its signature is touched.
fn only_the_mod(setup: &Setup, h: &Headset, job: &Job, there: &There, extra: &[Step], r: &Report) -> Result<Done, Stop> {
    r.plan(&[&[SAVE, THE_MOD, CHECK], extra].concat());
    r.stands(AS_THEY_WERE);
    an_older_mod(setup, h, there, r)?;
    tidy(h, there)?;
    close_the_game(h, r)?;
    copy_save(setup, h, &there.edition(), r)?;
    r.step("mod", "Sending the mod to the headset")?;
    mod_files::put(h, setup, &job.in_the_field(), &mut r.meter(mod_files::size()), r)?;
    h.allow_storage()?;
    r.end(format!("Mod {MOD_VERSION} is on the headset"));
    check(setup, h, r)?;
    Ok(Done::ready(there.save_waits))
}

/// The mod on the headset is a later one: all friends need the same one, so he is asked before ours takes its place.
fn an_older_mod(setup: &Setup, h: &Headset, there: &There, r: &Report) -> Result<(), Stop> {
    let Some(version) = newer_mod(setup, h, there)? else { return Ok(()) };
    let q = Question { title: "Put an older mod on the headset?".into(), text: mod_is_newer(&version).into(), yes: format!("Put {MOD_VERSION} on it"), no: "Cancel".into(), ..Question::default() };
    if r.ask(q)? { Ok(()) } else { Err(Stop::Cancelled) }
}

fn newer_mod(setup: &Setup, h: &Headset, there: &There) -> Result<Option<String>, Stop> {
    let version = there.library.as_ref().map(|sha| version_of(h, setup, sha)).transpose()?;
    Ok(version.filter(|v| is_newer(v, MOD_VERSION)))
}

/// `of`: the version of the game that is there.
pub fn copy_save(setup: &Setup, h: &Headset, of: &Edition, r: &Report) -> Result<Option<Save>, Stop> {
    r.step("save", "Copying your save to this PC")?;
    let save = save::copy_to_pc(h, FILES, &setup.places.saves(), None, of, r)?;
    match &save {
        Some(s) if s.files.is_empty() && s.missing.is_empty() => r.end("There is no save in the game"),
        Some(s) if s.files.is_empty() => r.end("Nothing of your save can be read"),
        Some(s) => {
            r.line(s.folder.display().to_string());
            let missing = if s.missing.is_empty() { String::new() } else { format!(", {} can't be read", s.missing.len()) };
            let done = if s.was_here { "The copy on this PC is still the same" } else { "Save copied to this PC" };
            r.end(format!("{done}, {} checked{missing}", save::so_many(s.files.len())));
        }
        None => r.end("There is no save in the game"),
    }
    Ok(save)
}

/// Before anything has been taken away. But an earlier time can have been cut off, and what it has left may be of no use: no game, or the new one without its data.
fn as_it_was(there: &There) -> Standing {
    match there.cut_off() {
        Some(j) if there.game.is_none() || there.is_unfinished() => halfway(&j),
        _ if there.game.is_none() => NOTHING_HAS_CHANGED.into(),
        _ => AS_THEY_WERE.into(),
    }
}

/// How much room it needs when APK and data come from this PC. What an earlier work has left there goes first.
fn room_for_files_of_this_pc(setup: &Setup, h: &Headset) -> Result<(), Stop> {
    let size = |folder: &str| Ok::<u64, Stop>(exchange::total(&exchange::sizes_in(h, folder)?));
    has_room(h, exchange::needed_from_a_pc(setup.right.apk.size, setup.right.data.size, size(DATA)?).saturating_sub(size(WORK)?))
}

/// The version that the mod needs comes from this PC. To get it can take an hour, and the cable can be out meanwhile, the game can be played or updated, or another
/// headset can be there afterwards. So what is seen before is only good for a warning, and what counts is what the headset has when the files are here.
fn with_files_of_this_pc(setup: &Setup, h: &mut Headset, job: &Job, first: There, source: Source, extra: &[Step], r: &Report) -> Result<Done, Stop> {
    r.plan(&[&source.steps()[..], &[SAVE, GAME, SEND_THE_TWO, OVER_THE_CABLE, EXCHANGE, CHECK], extra].concat());
    r.stands(as_it_was(&first));
    room_for_files_of_this_pc(setup, h)?;
    if source.takes_long() {
        let save = if first.game.is_some() && first.build().is_none_or(|b| b > BUILD) { save::at_first_sight(h, &setup.places, r)? } else { None };
        question::before_the_download(save, if first.game.is_some() { h.other_accounts(true)?.have_played } else { 0 }, has_a_pre_order(h)?, r)?;
    }
    let files = source.get(setup, job, r)?;
    r.adds(source.stays()); // from here on, whatever stops it
    h.comes_back()?;
    let there = look_and_note(h, setup, r)?;
    r.stands(as_it_was(&there));
    is_still_meant(&first, &there)?;
    whole(setup, h, job, &there, Comes::FromThisPc(files), r)
}

/// Is this a headset for which the files have been got?
fn is_still_meant(first: &There, there: &There) -> Result<(), Stop> {
    match (there.cut_off(), there.kind()) {
        (_, Some(Kind::Foreign)) => Err(Stop::last(game_is_foreign(there))),
        (Some(j), _) if Some(&j) != first.cut_off().as_ref() => Err(Stop::last("Something was cut off on this headset, and that has to be finished first. Press Back, and then Continue.")),
        (None, Some(Kind::Modded)) if there.build() == Some(BUILD) => Err(Stop::last(format!("Version {VERSION} with a mod is on this headset already, so nothing was done. Press Back to see what it still needs."))),
        (None, None) if there.others.have_it > 0 => Err(Stop::last(another_has_it(there.others))),
        (None, None) => Err(Stop::last(game_is_missing())),
        _ => Ok(()),
    }
}

/// What takes the place of the game that is there, or comes where there is none.
enum Comes {
    /// The store's copy that is there, modded.
    TheSame,
    /// What lies ready on the headset, since an exchange was cut off.
    LiesReady(Journal),
    FromThisPc(Files),
}

/// Exchanges the game, or installs it where an earlier time has already taken the old one away. An exchange can have been cut off, and the store's copy can have been installed again since.
fn whole(setup: &Setup, h: &Headset, job: &Job, there: &There, comes: Comes, r: &Report) -> Result<Done, Stop> {
    let (place, before) = (there.place(), there.cut_off());
    let build = if let Comes::TheSame = comes { there.build() } else { Some(BUILD) };
    let (mut store, mut data) = (Vec::new(), Vec::new());
    match &comes {
        Comes::TheSame => {
            r.stands(AS_THEY_WERE);
            store = apk_from(h, setup, there.game.as_ref().ok_or(Stop::Gone)?)?;
            data = exchange::data_sizes(h)?;
            match before {
                None => tidy(h, there)?,
                // The save of before, and the journal that speaks of it, stay until there is a new one.
                Some(_) => h.remove(&[DATA_COPY, MODDED_APK, STORE_APK])?,
            }
            has_room(h, exchange::total(&data) + 2 * store.len() as u64)?;
        }
        Comes::LiesReady(j) => {
            r.stands(as_it_was(there));
            has_room(h, setup.right.apk.size + j.data_size().saturating_sub(exchange::total(&exchange::sizes_in(h, DATA)?)))?;
        }
        Comes::FromThisPc(_) => {
            if before.is_none() {
                tidy(h, there)?;
            }
            room_for_files_of_this_pc(setup, h)?;
        }
    }
    close_the_game(h, r)?;
    let now = copy_save(setup, h, &there.edition(), r)?;
    let earlier = save::earlier(h, &setup.places, there, before.as_ref().and_then(|j| j.save.as_ref()), build, r)?;
    let lies = earlier.as_ref().map(|e| e.lies);
    // A later version gives way to this one: he can also go on where he was in this one the last time.
    let goes_down = now.as_ref().filter(|n| build == Some(BUILD) && earlier.is_none() && n.is_later_than(BUILD) && save::judge(n, &Report::quiet()).goes_along(n).is_some());
    let of_the_older = goes_down.and_then(|n| save::of_the_older_version(&setup.places.saves(), n));
    let is_of_the_older_version = of_the_older.is_some();
    let earlier = earlier.map(|e| e.save).or(of_the_older);
    let about = About {
        the_mods_version_comes: build == Some(BUILD),
        without_a_game: there.game.is_none(),
        takes_the_game_away: there.game.is_some(),
        is_of_the_older_version,
        lies_aside: there.newer.as_ref().filter(|n| n.whole && !n.is_in(place) && lies != Some(Lies::Aside)).and_then(|n| n.of.name()),
        loses_the_pre_order: loses_the_pre_order(h, &comes)?,
        others: h.other_accounts(there.game.is_some())?.have_played,
        ..about(there, &comes, newer_mod(setup, h, there)?)
    };
    let choice = question::ask(about, now.clone(), earlier.clone(), &setup.places, r)?;

    let modded = match &comes {
        Comes::TheSame => make_copy(setup, &store, &there.edition(), true, r)?,
        Comes::FromThisPc(files) => make_copy(setup, &files.apk, &Edition::of_the_mod(), false, r)?,
        Comes::LiesReady(j) => {
            r.step("data", "Checking the game's data on the headset")?;
            if !exchange::lies_whole(h, j, r)? {
                return Err(Stop::last(exchange::GONE));
            }
            r.end(format!("Game data checked, {}", size_text(j.data_size())));
            Vec::new()
        }
    };
    let comes_over_the_cable = matches!(comes, Comes::FromThisPc(_));
    r.step("send", if comes_over_the_cable { "Sending the modded game and the mod" } else { "Sending everything to the headset" })?;
    // What a later version has written stays on the headset, whether it goes along or not. The earlier one first: where it lies now nothing stays.
    let is_from_later = |s: &&Save| !s.files.is_empty() && (build.is_some_and(|b| s.is_later_than(b)) || build == Some(BUILD) && save::judge(s, &Report::quiet()).fits == Fits::No);
    let he_wants_the_one_in_the_game = choice.was_a_choice && !choice.is_the_earlier_one;
    if let Some(e) = earlier.as_ref().filter(is_from_later).filter(|_| lies != Some(Lies::Aside)) {
        save::keep_for_later(h, e, "", if he_wants_the_one_in_the_game { Rank::Last } else { Rank::IfFree }, r)?;
    }
    let Choice { save, is_the_earlier_one, was_a_choice } = choice;
    // Not all of it can go along: then what lies there is not what comes back.
    let is_all_of_it = |s: &Save| earlier.as_ref().is_some_and(|e| e.files == s.files);
    let lies_ready = lies == Some(Lies::Ready) && is_the_earlier_one && save.as_ref().is_some_and(is_all_of_it);
    match (&comes, &before) {
        (_, None) => {}
        // From here on only the save counts that he has chosen.
        (Comes::TheSame, Some(_)) if !lies_ready => clear(h)?,
        (Comes::TheSame, Some(_)) => {}
        // The journal stays until there is a new one. It can be the only one that knows of a save that this PC has.
        (_, Some(_)) if !lies_ready => h.remove(&[READY, SAVE_ON_ITS_WAY])?,
        (_, Some(_)) => {}
    }
    if let Comes::FromThisPc(_) = comes {
        h.remove(&[DATA_BEING_SENT, DATA_COPY, MODDED_APK, STORE_APK])?;
    }
    let mut meter = r.meter(modded.len() as u64 + mod_files::size());
    if !modded.is_empty() {
        h.put(&[(&modded, MODDED_APK)], &mut meter)?;
    }
    if let Some(s) = save.as_ref().filter(|_| !lies_ready) {
        save::lay_ready(h, s, if is_the_earlier_one { "" } else { place }, r)?;
    }
    mod_files::put(h, setup, &job.in_the_field(), &mut meter, r)?;
    let mut j = Journal {
        what: What::Install,
        was: place.into(),
        build,
        apk: Some((MODDED_APK.into(), sha256_of(&modded))),
        save: save.map(|s| s.kept()),
        save_is_an_earlier_one: is_the_earlier_one,
        data: Vec::new(),
        was_unfinished: there.is_unfinished(),
        gives_way: None,
        the_other_is_settled: false,
    };
    if let Comes::LiesReady(before) = &comes {
        (j.apk, j.data) = (before.apk.clone(), before.data.clone());
    }
    let (has_to_go, says) = match &there.game {
        Some(game) if !is_signed_by_this_pc(setup, h, game, &comes)? => {
            let what = if game.kind == Kind::Store { "the store's copy" } else { "the copy that is on it now" };
            match try_apk(h, MODDED_APK, what, there.edition().is_later_than(BUILD) && build == Some(BUILD), r)? {
                true if comes_over_the_cable => (true, "The modded game and the mod are on the headset, and it accepts the copy"),
                true => (true, "The headset has everything, and accepts the modded copy"),
                false => (false, "The game had the signature of this PC already, so nothing has to go"),
            }
        }
        // Without a game it would be installed, and that before its data are there. Over a copy with the same signature as well, and that one the headset has accepted before.
        _ => (true, "The modded game and the mod are on the headset"),
    };
    r.end(says);
    match &comes {
        Comes::TheSame if !has_to_go => {
            j = Journal { was: String::new(), apk: None, save: j.save.filter(|_| is_the_earlier_one), ..j };
            j.write(h, r)?;
            return take_away_and_finish(setup, h, &j, r);
        }
        Comes::TheSame => {
            r.step("data", "Copying the game's data on the headset")?;
            r.part(0.0, size_text(exchange::total(&data)));
            j.data = exchange::hashed(h, DATA, data)?;
            copy_data(h, DATA, DATA_COPY, &j.data, r)?;
            r.end(format!("Game data copied, {} checked", size_text(j.data_size())));
        }
        Comes::LiesReady(_) => {}
        Comes::FromThisPc(files) => {
            r.step("data", "Sending the game's data to the headset")?;
            let it = DataFile { name: DATA_FILE.into(), size: setup.right.data.size, sha256: setup.right.data.sha256.clone() };
            r.part(0.0, size_text(it.size));
            h.send_file(&files.data, &format!("{DATA_BEING_SENT}/{DATA_FILE}"), &it.sha256, &mut r.meter(it.size))?;
            j.data = vec![it];
            r.end(format!("Game data sent, {} checked", size_text(j.data_size())));
        }
    }
    if !has_to_go {
        j.was = String::new(); // it is in its place already, and only the data are missing
    }
    if let Some(n) = now.as_ref().filter(is_from_later) {
        let goes_along = j.save.is_some() && !is_the_earlier_one;
        let rank = match (was_a_choice, goes_along) {
            // What he has taken is from the older version. When he goes back it is this one that he looks for.
            (true, false) if is_of_the_older_version => Rank::First,
            (true, false) => Rank::Last,
            // He has this one in the game that comes, so the one that lies there already is the one that he would miss.
            (false, true) => Rank::IfFree,
            // Neither goes along: what was played last is what he looks for one day.
            _ => Rank::First,
        };
        save::keep_for_later(h, n, place, rank, r)?;
    }
    if has_to_go {
        is_as_it_was(h, place, now.as_ref())?;
    }
    if there.game.is_none() {
        r.stands(halfway(&j)); // nothing has to go, so from the journal on it only goes forward
    }
    if let Comes::FromThisPc(_) = comes { j.write_with_the_data(h, r)? } else { j.write(h, r)? }
    save::was_in_the_game_that_goes(now.as_ref().filter(|_| has_to_go));
    take_away_and_finish(setup, h, &j, r)
}

/// A modded copy of another version that this PC has made. Over that one Android would install a later one.
fn is_signed_by_this_pc(setup: &Setup, h: &Headset, game: &Installed, comes: &Comes) -> Result<bool, Stop> {
    if game.kind != Kind::Modded || matches!(comes, Comes::TheSame) {
        return Ok(false);
    }
    let Ok((key, false)) = Key::of(&setup.places.key()) else { return Ok(false) };
    Ok(signature::signer(&apk_from(h, setup, game)?).is_ok_and(|c| c == key.certificate()))
}

/// The version that comes brings nothing of that, and here is something of it.
fn loses_the_pre_order(h: &Headset, comes: &Comes) -> Result<bool, Stop> {
    let brings_it = match comes {
        Comes::TheSame => true,
        Comes::LiesReady(j) => j.data.iter().any(|f| f.name == PRE_ORDER),
        Comes::FromThisPc(_) => false,
    };
    Ok(!brings_it && has_a_pre_order(h)?)
}

fn has_a_pre_order(h: &Headset) -> Result<bool, Stop> {
    h.has(&format!("{DATA}/{PRE_ORDER}"))
}

fn about(there: &There, comes: &Comes, newer_mod: Option<String>) -> About {
    let build = there.build();
    let mut text = Vec::new();
    match comes {
        Comes::TheSame => {
            text.push("The copy from the store is removed and a modded copy of it is installed. This takes a few minutes.".to_string());
            if build != Some(BUILD) {
                let is = build.map_or("The build of your game can't be read".into(), |b| format!("Your game is build {b}"));
                text.push(format!("{is}. The mod is made for build {BUILD}, and nobody has tried it with another one."));
            }
        }
        _ if there.game.is_none() => text.push(format!("Version {VERSION} with the mod is installed. This takes a few minutes.")),
        // An earlier time was cut off, and that copy is of no use without its data.
        _ if build == Some(BUILD) => {
            let what = if there.kind() == Some(Kind::Store) { "The copy from the store" } else { "The unfinished copy of the game" };
            text.push(format!("{what} is removed, and version {VERSION} with the mod is installed. This takes a few minutes."));
        }
        _ => {
            let edition = there.edition();
            let is = edition.version.map(|v| format!("Version {v} of the game")).or(edition.build.map(|b| format!("Build {b} of the game"))).unwrap_or("The game on your headset".into());
            text.push(format!("{is} is removed, and version {VERSION} with the mod is installed. This takes a few minutes."));
        }
    }
    text.extend(newer_mod.map(|v| mod_is_newer(&v)));
    let (title, yes) = if there.game.is_none() { ("Finish the installation now?", "Finish it") } else { ("Exchange the game now?", "Exchange it") };
    About { title, yes, text, save_comes_back: "It is back in the game when you first open it.", ..About::default() }
}

/// `stays`: the store's own copy stays on this PC for the way back. Whoever had another version goes back to the newest one, and not to this.
fn make_copy(setup: &Setup, store: &[u8], edition: &Edition, stays: bool, r: &Report) -> Result<Vec<u8>, Stop> {
    r.step("game", "Making a modded copy of the game")?;
    let kept = setup.places.store_apk(edition.build.unwrap_or_default());
    if stays && !fs::read(&kept).is_ok_and(|k| k == store) {
        files::write(&kept, store).map_err(|e| r.no(e, &kept))?;
    }
    let modded = modded_copy(setup, store, r)?;
    setup.known.lock().unwrap().learn(&sha256_of(&modded), Kind::Modded, edition.clone());
    r.end("Modded copy made and checked: a loader, three permissions, nothing else");
    Ok(modded)
}

/// The modded copy of the store's APK, signed with the key of this PC and compared.
pub fn modded_copy(setup: &Setup, store: &[u8], r: &Report) -> Result<Vec<u8>, Stop> {
    let folder = setup.places.key();
    let (key, new) = Key::of(&folder).map_err(|why| {
        r.line(why);
        Stop::Say(format!("The key that this PC signs with can't be used: {}. Move this folder somewhere else and try again. Then a new key is made.", folder.display()))
    })?;
    if new {
        r.line(format!("A key for signing was made on this PC: {}", folder.display()));
    }
    let modded = game::modded(store, &key).map_err(|why| {
        r.line(why);
        Stop::last("This program can't make a modded copy of this build of the game. The reason is under Details.")
    })?;
    r.line("The store's copy (<) and the modded one (>):");
    modded.differences.iter().for_each(|l| r.line(format!("  {l}")));
    Ok(modded.apk)
}

/// The last look before the game is taken away: has he played in the meantime, or has the store brought another version? `place`: empty when there was no game.
pub fn is_as_it_was(h: &Headset, place: &str, save: Option<&Save>) -> Result<(), Stop> {
    if h.game_runs()? || !save::is_still(h, save)? {
        return Err("The game was opened while this was going on. Quit it from its own menu and try again.".into());
    }
    if h.apk_of(game::PACKAGE)?.unwrap_or_default() != place {
        return Err("The store has updated the game while this was going on. Open it once, quit it and try again.".into());
    }
    Ok(())
}

/// What was cut off goes on. Everything that it needs lies on the headset.
fn go_on(setup: &Setup, h: &Headset, job: &Job, there: &There, mut j: Journal, extra: &[Step], r: &Report) -> Result<Done, Stop> {
    j.build = j.build.or(there.build()); // one that has been guessed does not say it
    // The modded game can have been in its place already, but for the last touch. Then he can have played.
    let has_played = there.game.is_some() && save::is_in_the_game(h)?;
    let first: &[Step] = if has_played { &[SAVE] } else { &[] };
    r.plan(&[first, &[EXCHANGE, CHECK], extra].concat());
    r.stands(halfway(&j));
    an_older_mod(setup, h, there, r)?;
    close_the_game(h, r)?;
    if has_played {
        let now = copy_save(setup, h, &there.edition(), r)?;
        let mut earlier = save::earlier(h, &setup.places, there, j.save.as_ref(), there.build(), r)?.map(|e| e.save);
        // Nobody is asked about one that this version can't open.
        if there.build() == Some(BUILD)
            && let Some(e) = &earlier
        {
            earlier = save::what_goes_along(h, e, r)?;
        }
        let choice = question::which(now, earlier, &setup.places, r)?;
        let comes_back = choice.save.filter(|_| choice.is_the_earlier_one).map(|s| s.kept());
        if j.save != comes_back {
            j.save = comes_back;
            j.write(h, r)?;
        }
    }
    // The mod went there before the game was taken away. This program can have another one by now.
    mod_files::put(h, setup, &job.in_the_field(), &mut r.no_meter(), r)?;
    take_away_and_finish(setup, h, &j, r)
}

fn take_away_and_finish(setup: &Setup, h: &Headset, j: &Journal, r: &Report) -> Result<Done, Stop> {
    let mut stays = if j.save.is_none() { without_a_save(setup, h, j, r)? } else { None };
    r.step("exchange", "Exchanging the game")?;
    exchange(h, j, r)?;
    // A journal that has been guessed does not know which version it is.
    let mut j = Journal { build: if j.build.is_some() { j.build } else { look(h, setup)?.build() }, ..j.clone() };
    let handed = match &j.save {
        Some(kept) => save::hand_over(h, &setup.places, kept, j.build, r)?,
        None => Handed::Over,
    };
    if handed == Handed::Aside {
        j.save = None;
        j.write(h, r)?;
        h.remove(&[READY, SAVE_ON_ITS_WAY])?;
        stays = without_a_save(setup, h, &j, r)?;
    }
    r.end("The modded game and its data are in place");
    check(setup, h, r)?;
    // Also when an earlier work has fetched it, and this one goes on with what lay ready on the headset.
    let fetches = setup.fetches.as_deref().filter(|f| j.build == Some(BUILD) && !f.here().is_empty());
    let is_left = fetches.and_then(|f| f.is_done());
    r.adds("");
    let mut done = finish(setup, h, &j, handed != Handed::Nowhere, stays)?;
    done.next.extend(is_left);
    Ok(done)
}

/// `stays`: where the save is that does not come along, if there is one.
fn finish(setup: &Setup, h: &Headset, j: &Journal, handed_over: bool, stays: Option<String>) -> Result<Done, Stop> {
    if handed_over {
        exchange::is_done(h)?;
        let mut done = Done::ready(j.save.is_some());
        if let Some(where_it_is) = stays {
            // The game can have been in its place already, with the save that he goes on with.
            let begins = if save::is_in_the_game(h)? { "" } else { "You start from the beginning. " };
            done.next.insert(1, format!("{begins}{where_it_is}"));
        }
        return Ok(done);
    }
    // What lies there is not the save that it should be. Somebody can still make something of it.
    save::put_aside(h, SAVE_ON_ITS_WAY)?;
    h.remove(&[JOURNAL, WORK, SAVE_BEING_LAID])?;
    let mut done = Done::ready(false);
    done.next.push(format!(
        "Your save doesn't lie on the headset any more, and this PC has no copy of it. The PC where the installation began has one, in {}. Open this program there and press \"Your save\", then \"Put an earlier one back\".",
        setup.places.saves().display()
    ));
    Ok(done)
}

/// No save comes along. One that was waiting for the first start is put aside: the mod would put it into the game all the same, and that may not be able to open it.
/// Returns what he has to know about the one that waits for a later version.
fn without_a_save(setup: &Setup, h: &Headset, j: &Journal, r: &Report) -> Result<Option<String>, Stop> {
    let stays = waits_for_a_later_one(setup, h, j, r)?;
    save::put_aside(h, WAITING_SAVE)?;
    Ok(stays)
}

/// One of a later version lies aside. The player hears where it is, so it has to be on this PC as well: another one
/// can have begun this. When it can't be copied nothing has to wait for that, because the headset has it.
fn waits_for_a_later_one(setup: &Setup, h: &Headset, j: &Journal, r: &Report) -> Result<Option<String>, Stop> {
    let laid = Laid::read(SAVE_NEWER, &h.shell(&save::ask_what_is_laid(SAVE_NEWER))?.out);
    if !laid.whole || !j.build.is_some_and(|b| laid.of.build.is_none_or(|of| of > b)) {
        return Ok(None);
    }
    let it = laid.of.name().map_or("Your earlier save".into(), |name| format!("Your save from {name}"));
    Ok(Some(match save::copy_to_pc(h, SAVE_NEWER, &setup.places.saves(), Some(&laid.id), &laid.of, r) {
        Ok(_) => format!("{it} is safe on the headset and on this PC."), // in one line, or the last page is too long
        Err(Stop::Say(_) | Stop::Final(_)) => format!("{it} is safe on the headset."),
        Err(stop) => return Err(stop),
    }))
}

/// Looks at everything once more, from the beginning.
fn check(setup: &Setup, h: &Headset, r: &Report) -> Result<(), Stop> {
    r.step("check", "Checking everything")?;
    let there = look(h, setup)?;
    if there.kind() != Some(Kind::Modded) {
        return Err("The modded game isn't on the headset after all. Try again.".into());
    }
    if exchange::sizes_in(h, DATA)?.is_empty() {
        return Err(Stop::last("The game's data isn't on the headset. Press Back and choose \"Restore original game\". Open that once, and then install the mod again."));
    }
    if !there.mod_is_current() || there.off {
        return Err("The mod isn't on the headset as it should be. Try again.".into());
    }
    r.end(format!("Everything is in its place, with mod {MOD_VERSION}"));
    Ok(())
}
