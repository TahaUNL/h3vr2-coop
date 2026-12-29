//! The cable comes out at every single call, one after the other, and then the same button is pressed again. Whatever he does in between: his save is there
//! in the end, byte for byte, nothing is left lying around, and nothing was ever deleted without a copy that somebody had compared.

use super::*;
use crate::paths::SAVE_ON_ITS_WAY;
use crate::pretend::{Fault, Moment};
use std::sync::Condvar;
use std::thread;

/// What happens after the cable has come out, before he presses the button again.
pub(super) type Between = fn(&mut World);

pub(super) struct Story {
    pub(super) begins: fn() -> World,
    /// Which save counts, before anything has begun.
    pub(super) save: fn(&World) -> BTreeMap<String, String>,
    /// Does what he does until the work has come to its end; the last thing that it has told.
    pub(super) goes: fn(&World) -> Told,
    /// Is everything as it has to be in the end, with this save?
    pub(super) ends: fn(&World, &BTreeMap<String, String>),
}

/// Four at a time, whatever else is being tested: this PC may have something else to do.
fn when_it_is_our_turn<T>(what: impl FnOnce() -> T) -> T {
    static FREE: Mutex<u32> = Mutex::new(4);
    static ONE_IS_FREE: Condvar = Condvar::new();
    let mut free = ONE_IS_FREE.wait_while(FREE.lock().unwrap(), |n| *n == 0).unwrap();
    *free -= 1;
    drop(free);
    let come = what();
    *FREE.lock().unwrap() += 1;
    ONE_IS_FREE.notify_one();
    come
}

/// The story, with the cable coming out at each call.
pub(super) fn at_every_call(story: Story, moments: &[Moment], between: Between) {
    let w = (story.begins)();
    let save = (story.save)(&w);
    (story.goes)(&w).is_done();
    let calls = w.headset.inside().calls.clone();
    (story.ends)(&w, &save);
    drop(w);

    let places: Vec<(usize, Moment)> = (1..=calls.len()).flat_map(|n| moments.iter().map(move |m| (n, *m))).collect();
    println!("the cable comes out at {} places", places.len()); // seen with -- --nocapture
    let next = AtomicU32::new(0);
    let wrong = Mutex::new(Vec::new());
    thread::scope(|s| {
        for _ in 0..4 {
            s.spawn(|| {
                while let Some(&(n, moment)) = places.get(next.fetch_add(1, Ordering::Relaxed) as usize) {
                    let one = when_it_is_our_turn(|| std::panic::catch_unwind(|| cut_off_once(&story, n, moment, between)));
                    if let Err(e) = one {
                        let why = e.downcast_ref::<String>().cloned().or_else(|| e.downcast_ref::<&str>().map(|s| s.to_string())).unwrap_or_default();
                        wrong.lock().unwrap().push(format!("call {n}, {moment:?}: {}\n    {}", calls[n - 1], why.chars().take(1500).collect::<String>()));
                    }
                }
            });
        }
    });
    let wrong = wrong.into_inner().unwrap();
    assert!(wrong.is_empty(), "{} of {} places are wrong:\n{}", wrong.len(), places.len(), wrong.iter().take(4).cloned().collect::<Vec<_>>().join("\n"));
}

fn cut_off_once(story: &Story, n: usize, moment: Moment, between: Between) {
    let mut w = (story.begins)();
    let save = (story.save)(&w);
    w.headset.inside().pull_at = Some((n, moment));
    let first = (story.goes)(&w);
    assert!(w.has_his_save(&save), "his save is nowhere");
    if !first.done() {
        assert!(!first.sentence().is_empty() && !first.all().contains("made a mistake"), "{}", first.all());
    }
    {
        let mut inside = w.headset.inside();
        inside.cable_is_out = false;
        inside.pull_at = None;
    }
    between(&mut w);
    // When it had come to its end but for some rubbish, the page says so, and he presses the button once more.
    if !first.done() || w.looks().game == "unfinished" {
        (story.goes)(&w).is_done();
    }
    (story.ends)(&w, &save);
}

pub(super) const NOTHING: Between = |_| ();
/// He opens the game, although he has been told not to.
pub(super) const OPENS: Between = |w| _ = w.headset.opens_and_quits();
/// He goes on at another PC.
pub(super) const ANOTHER_PC: Between = World::at_another_pc;

fn install() -> Story {
    Story {
        begins: World::small,
        save: World::save,
        goes: |w| w.does(Wanted::Install),
        ends: |w, save| {
            assert!(w.headset.inside().written_into_the_game.is_empty(), "{:?}", w.headset.inside().written_into_the_game);
            w.is_installed();
            w.plays_with(save);
        },
    }
}

#[test]
fn installing_before_a_call() {
    at_every_call(install(), &[Moment::Before], NOTHING);
}

#[test]
fn installing_after_a_call() {
    at_every_call(install(), &[Moment::After], NOTHING);
}

#[test]
fn installing_without_a_word() {
    at_every_call(install(), &[Moment::Silent], NOTHING);
}

#[test]
fn installing_in_the_middle_of_a_call() {
    at_every_call(install(), &[Moment::Middle], NOTHING);
}

#[test]
fn installing_and_he_opens_the_game() {
    at_every_call(install(), &[Moment::Before, Moment::Middle, Moment::After], OPENS);
}

#[test]
fn installing_and_he_goes_on_at_another_pc() {
    at_every_call(install(), &[Moment::Before, Moment::Middle, Moment::After], ANOTHER_PC);
}

/// Tailscale comes last. When it does not get there the mod is installed all the same.
#[test]
fn installing_with_tailscale() {
    let story = Story { goes: |w| w.job(Job { tailscale: true, ..wanted(Wanted::Install) }, |e| matches!(e, Event::Ask { .. })), ..install() };
    at_every_call(story, &[Moment::Before, Moment::Middle, Moment::After], NOTHING);
}

/// An installation was cut off after the uninstall: the game is not there.
fn cut_off() -> World {
    let w = World::small();
    w.headset.goes_wrong("pm install", Fault::None);
    w.headset.goes_wrong("pm install", Fault::Refuse("the cable is out"));
    assert!(!w.does(Wanted::Install).done());
    w.headset.inside().calls.clear();
    w
}

fn laid_ready(w: &World) -> BTreeMap<String, String> {
    let mut all = w.headset.inside().storage.contents(SAVE_ON_ITS_WAY);
    all.remove("ready");
    all
}

/// The cable comes out once more while he finishes it.
#[test]
fn going_on() {
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(Story { begins: cut_off, save: laid_ready, ..install() }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// The way back. He opens the original game once when it waits for that, and quits it. When only the save is left, the page offers that.
fn restore() -> Story {
    Story {
        begins: World::modded,
        save: World::save,
        goes: |w| w.does(if w.looks().save_waits { Wanted::SaveBack } else { Wanted::Restore }),
        ends: |w, save| {
            w.is_clean();
            let seen = w.looks();
            assert_eq!((seen.game, seen.save_waits), ("store", false), "{seen:?}");
            assert!(w.headset.inside().data_is_whole(crate::paths::DATA));
            assert!(!w.headset.inside().storage.exists(crate::paths::LIBRARY));
            w.plays_with(save);
        },
    }
}

#[test]
fn going_back_before_or_after_a_call() {
    at_every_call(restore(), &[Moment::Before, Moment::After, Moment::Silent], NOTHING);
}

#[test]
fn going_back_in_the_middle_of_a_call() {
    at_every_call(restore(), &[Moment::Middle], NOTHING);
}

#[test]
fn going_back_and_he_opens_the_game() {
    at_every_call(restore(), &[Moment::Before, Moment::Middle, Moment::After], OPENS);
}

#[test]
fn going_back_and_he_goes_on_at_another_pc() {
    // There the store's own APK is not. But once it lies on the headset nobody needs it from the PC any more.
    let story = Story { begins: || { let w = World::modded(); w.headset.inside().the_store_brings_it = true; w }, ..restore() };
    at_every_call(story, &[Moment::Before, Moment::Middle, Moment::After], ANOTHER_PC);
}

/// This PC never had the store's own APK: he gets the game from his library.
#[test]
fn going_back_over_his_library() {
    let begins = || {
        let mut w = World::modded();
        w.at_another_pc();
        w.headset.inside().the_store_brings_it = true;
        w
    };
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(Story { begins, ..restore() }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// He does not want to finish an installation, and goes back.
#[test]
fn turning_back() {
    for between in [NOTHING, OPENS] {
        at_every_call(Story { begins: cut_off, save: laid_ready, ..restore() }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// An installation was cut off, he has got the original game from his library, and has begun to play.
fn cut_off_and_with_the_store_again() -> World {
    let w = cut_off();
    w.headset.installs_from_the_store(crate::game::BUILD);
    w.headset.plays();
    w.headset.inside().calls.clear();
    w
}

/// He stays with that one, and wants his earlier save.
#[test]
fn staying_with_the_original_game() {
    for between in [NOTHING, OPENS, ANOTHER_PC] {
        at_every_call(Story { begins: cut_off_and_with_the_store_again, save: laid_ready, ..restore() }, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], between);
    }
}

/// Or he plays on with the save that he has begun now.
#[test]
fn staying_with_the_original_game_and_its_save() {
    let story = Story { begins: cut_off_and_with_the_store_again, goes: |w| w.job(wanted(Wanted::Restore), |_| false), ..restore() };
    at_every_call(story, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], NOTHING);
}

/// Off, and on again.
#[test]
fn switching_the_mod() {
    let story = Story {
        begins: World::modded,
        save: World::save,
        goes: |w| w.does(Wanted::Off),
        ends: |w, save| {
            assert!(w.looks().the_mod.unwrap().off);
            w.does(Wanted::On).is_done();
            w.is_installed();
            w.plays_with(save);
        },
    };
    at_every_call(story, &[Moment::Before, Moment::Middle, Moment::After, Moment::Silent], NOTHING);
}

/// The store's game was installed again after an installation had been cut off, and he has begun to play with it. He is asked which save he wants to keep.
#[test]
fn installing_after_the_store_and_with_two_saves() {
    for earlier in [true, false] {
        let begins = cut_off_and_with_the_store_again;
        let w = begins();
        let (before, now) = (laid_ready(&w), w.save());
        assert_ne!(before, now);
        // Once he has chosen the one in the game it is only asked whether he wants to go on.
        let answers: Answers = if earlier { |e| matches!(e, Event::Ask { .. }) } else { |e| matches!(e, Event::Ask { title, .. } if !title.starts_with("Which save")) };
        let told = w.job(wanted(Wanted::Install), answers);
        assert!(told.is_done().asked().len() == 1 && told.asked()[0].contains("There are two saves"), "{:#?}", told.asked());
        w.is_installed();
        assert!(w.has_his_save(&before) && w.has_his_save(&now), "both stay");
        w.plays_with(if earlier { &before } else { &now });

        // And with the cable coming out at every call of that.
        let calls = w.headset.inside().calls.len();
        for (n, moment) in (1..=calls).step_by(3).flat_map(|n| [Moment::Before, Moment::Middle, Moment::After].map(|m| (n, m))) {
            let w = begins();
            w.headset.inside().pull_at = Some((n, moment));
            let first = w.job(wanted(Wanted::Install), answers);
            assert!(w.has_his_save(&before) && w.has_his_save(&now), "call {n}, {moment:?}");
            w.headset.inside().cable_is_out = false;
            w.headset.inside().pull_at = None;
            if !first.done() || w.looks().game == "unfinished" {
                let told = w.job(wanted(Wanted::Install), answers);
                assert!(told.done(), "call {n}, {moment:?}\n{}", told.story());
            }
            w.is_installed();
            w.plays_with(if earlier { &before } else { &now });
        }
    }
}
