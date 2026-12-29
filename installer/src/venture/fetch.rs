//! The download. When the connection is lost the tool waits for it by itself, for five minutes and more, and goes on at the byte that is here. This program
//! only starts it, and starts it anew when it has ended: the connection was gone for longer, or it broke in the few seconds before the first byte, or Meta's
//! servers are out of order. Each start asks Meta eight things before the first byte comes. So there are five new ones in one work at the most, whatever the
//! reason was, with more and more time between them. When the tool has made all its tries and Meta was there each time, it has asked as often as three starts
//! do, and counts for as many. When the connection was gone meanwhile the tries have reached nobody, and it counts for one: so several long breaks in one evening
//! do no harm. Without internet nothing is started; only when Windows says so for a long time it is tried all the same, because it can be wrong. If it was right,
//! nobody was asked for anything, and that start does not count.
//!
//! The tool says nothing while it waits, so whether something comes is seen on the files. And it goes on asking in two cases, of which only its log knows: when
//! Meta has blocked the account or wants a pause; and when the rest of the APK has not come three times, although the server is there. Then it would look
//! through all the other builds of the game, with fifty requests and more. There it is ended.

use super::awake::Awake;
use super::log::Log;
use super::words::{self, Means, meaning};
use super::{MINUTE, SECOND, Venture, at};
use crate::files;
use crate::game::{APP, APP_BUILD, BUILD, Kind, VERSION, what_is};
use crate::report::{Report, Step, Stop};
use std::fs;
use std::io;
use std::time::Duration;

pub const FETCH: Step = Step("fetch", "Download the game from Meta", 400.0);

/// So many minutes pass before each new start. When they are used up somebody has to press the button.
const AGAIN: [u64; 5] = [1, 5, 10, 15, 15];
/// And so many when Meta has said that it is too much. These new starts are of the same five.
const PAUSES: [u64; 2] = [15, 30];
/// A start in which the tool has made its twelve tries, each of them with an answer, asks as often as so many that end at once.
const AS_OFTEN: usize = 3;
/// After so much more time it is tried although Windows says that there is no internet: behind a VPN or a filter at home it can say that for ever.
const ALL_THE_SAME: Duration = Duration::from_secs(15 * 60);
/// After that he reads that nothing comes. The tool itself doesn't say it.
const SILENT: Duration = Duration::from_secs(15);
/// How often its log is looked at: between two of the requests that nobody needs lies about as much time.
const LOOKS: Duration = Duration::from_millis(150);

/// How one start has ended.
enum End {
    All,
    Not(Means, String),
}

struct Download<'a> {
    v: &'a Venture,
    r: &'a Report,
    /// So much of the bar has been filled. When a file has to be fetched once more it waits there.
    most: f64,
    /// A file that had come was not the right one, and comes a second time. Then less is here than before, and he reads why.
    once_more: bool,
    /// For so long he has read in this start that nothing comes, all in all.
    silent: Duration,
    /// So much of the two files was here when this start began.
    before: [u64; 2],
}

/// `pause`: Meta has asked for one already, at the sign-in.
pub fn fetch(v: &Venture, r: &Report, pause: bool) -> Result<(), Stop> {
    r.step(FETCH.0, format!("Download version {VERSION} from Meta"))?;
    let mut d = Download { v, r, most: 0.0, once_more: false, silent: Duration::ZERO, before: [0; 2] };
    let (mut again, mut pauses, mut another_key) = (0, 0, false);
    let mut end = if pause { End::Not(Means::Pause, String::new()) } else { d.one_start()? };
    loop {
        let (means, said) = match end {
            End::All if d.is_genuine()? => return Ok(()),
            // Whatever was wrong is deleted by now. It is fetched once more, and only once.
            End::All if d.once_more => return Err(words::NOT_THEIRS.into()),
            End::All => {
                d.once_more = true;
                end = d.one_start()?;
                continue;
            }
            End::Not(means, said) => (means, said),
        };
        let minutes = match means {
            Means::Connection => {
                again += if d.has_asked_each_time(&said) { AS_OFTEN } else { 1 };
                AGAIN.get(again - 1)
            }
            Means::Pause => {
                (again, pauses) = (again + 1, pauses + 1);
                PAUSES.get(pauses - 1).filter(|_| again <= AGAIN.len())
            }
            // After a break the rest is refused. The key for the files may be too old, and each start gets a new one. When that doesn't help it is a no.
            Means::Refused | Means::NotHandedOut if !another_key && again < AGAIN.len() && d.has_brought_a_part() => {
                (again, another_key) = (again + 1, true);
                Some(&0)
            }
            _ => None,
        };
        let Some(&minutes) = minutes else { return Err(v.no(means, &said, r)) };
        v.tells(&said, r);
        let minutes = match means {
            Means::Pause => d.waits_for_meta(minutes).map(|_| 0)?,
            Means::Connection => minutes,
            _ => {
                r.line("A part of this file has come, and the rest is refused. The key for the files may be too old. A new start gets another one, and that is tried once");
                0
            }
        };
        let is_there = d.waits_for_the_internet(minutes)?;
        r.line(if is_there { "New start" } else { "Windows still says that there is no internet. It is tried all the same." });
        end = d.one_start()?;
        if !is_there && !d.has_waited() && v.pieces() == d.before && matches!(&end, End::Not(Means::Connection, said) if words::has_reached_nobody(said, false)) {
            again -= 1;
        }
    }
}

impl Download<'_> {
    /// He has read for 100 seconds and more that nothing comes: so long it takes until the tool has made its twelve tries.
    fn has_waited(&self) -> bool {
        self.silent >= self.v.parts.hangs / 6
    }

    /// The tool has made them all, and somebody was there.
    fn has_asked_each_time(&self, said: &str) -> bool {
        self.has_waited() && !words::has_ended_at_once(said) && !words::has_reached_nobody(said, (self.v.parts.internet)())
    }

    /// Of one of the files something has come in this start, and not all.
    fn has_brought_a_part(&self) -> bool {
        let now = self.v.pieces();
        (0..2).any(|n| (self.before[n] + 1..self.v.parts.files[n].size).contains(&now[n]))
    }

    /// How much is here, and what else there is to say about it.
    fn is(&mut self, what: &str) {
        let (here, what) = (self.v.here(), if what.is_empty() && self.once_more { "once more" } else { what });
        self.most = self.most.max(here.part());
        self.r.part_that_is_here(self.most, [&here.text()[..], what].into_iter().filter(|t| !t.is_empty()).collect::<Vec<_>>().join(", "), here.percent());
    }

    /// The tool is there, and nothing comes.
    fn is_silent(&mut self) {
        self.is("waiting for the connection");
        self.r.line("Nothing comes any more. It goes on by itself when the connection is back.");
    }

    /// Everything stands still for so many minutes, and until Windows says that there is internet, and he sees why. When Windows has seen it come back, a minute
    /// is enough. `false`: it still says that there is none.
    fn waits_for_the_internet(&mut self, minutes: u64) -> Result<bool, Stop> {
        let clock = &self.v.parts.clock;
        let (mut until, mut looks, mut said) = (clock.now() + minutes as u32 * MINUTE, clock.now(), None);
        loop {
            self.r.go_on()?;
            let now = clock.now();
            if now >= looks {
                let is_there = (self.v.parts.internet)();
                if now >= until && (is_there || now >= until + ALL_THE_SAME) {
                    return Ok(is_there);
                }
                // Whoever sees that his internet works has to read why nothing happens, and until when.
                if said != Some(is_there) {
                    until = if said == Some(false) { until.min(now + MINUTE) } else { until };
                    said = Some(is_there);
                    let goes_on = format!("goes on at {}", at(until.saturating_sub(now)));
                    self.is(if is_there { &goes_on } else { "waiting for the internet" });
                    self.r.line(if is_there { format!("The connection was lost. This {goes_on} by itself") } else { "Windows says that there is no internet. This goes on by itself when it is back".into() });
                }
                looks = now + 2 * SECOND;
            }
            clock.pause(SECOND / 4);
        }
    }

    fn waits_for_meta(&self, minutes: u64) -> Result<(), Stop> {
        let (clock, how_long) = (&self.v.parts.clock, minutes as u32 * MINUTE);
        let until = clock.now() + how_long;
        let text = format!("You don't have to sign in again. This goes on by itself at {}.", at(how_long));
        self.r
            .wait("Meta wants us to wait a while", &text, None, || {
                clock.pause(SECOND / 4);
                Ok(clock.now() >= until)
            })
            .map(|_| ())
    }

    fn one_start(&mut self) -> Result<End, Stop> {
        let (v, r, clock) = (self.v, self.r, &self.v.parts.clock);
        let (_awake, log) = (Awake::from_now_on(), Log::from_now_on(&v.account()));
        fs::create_dir_all(v.game()).map_err(|e| r.no(e, &v.game()))?;
        // What it has noted about an earlier start. With that it asks for more than without it, and an APK that has come alone is all of the game for it, for ever.
        for note in files::below(&v.game()).unwrap_or_default().iter().filter(|f| f.ends_with("plan.json")) {
            let _ = fs::remove_file(v.game().join(note));
        }
        let mut tool = v.start(&["install", APP, "--build", APP_BUILD, "--to", &v.game().to_string_lossy()], r)?;
        let (mut here, mut since, mut looks, mut is_silent) = (v.pieces(), clock.now(), clock.now(), false);
        (self.silent, self.before) = (Duration::ZERO, here);
        self.is("");
        loop {
            r.go_on()?;
            let now = clock.now();
            // The PC was asleep. The tool goes on by itself now, and nobody has waited for it yet.
            if now > looks + v.parts.hangs / 2 {
                since = now;
            }
            let (ended, hangs, only_in_the_log) = (tool.ended(), now - since > v.parts.hangs, log.says());
            if ended.is_some() || hangs || !only_in_the_log.is_empty() {
                tool.end();
                self.silent += (now - since).saturating_sub(SILENT);
                let said = format!("{}\n{only_in_the_log}", tool.said().all());
                return Ok(match meaning(&said, true) {
                    // Whatever it complains about besides: everything is here, and it is compared byte by byte.
                    _ if v.whole_files().is_some() => End::All,
                    _ if hangs => End::Not(Means::Connection, words::HANGS.into()),
                    // The connection was good a moment ago, and now somebody else answers: a router without its line does that, or the page of a hotel.
                    Means::NotSafe if v.here().bytes > 0 => End::Not(Means::Connection, said),
                    means => End::Not(means, said),
                });
            }
            if now >= looks {
                looks = now + SECOND / 2;
                let pieces = v.pieces();
                if pieces != here {
                    self.silent += (now - since).saturating_sub(SILENT);
                    (here, since, is_silent) = (pieces, now, false);
                    self.is("");
                } else if now - since > SILENT && !is_silent {
                    is_silent = true;
                    self.is_silent();
                }
            }
            clock.pause(LOOKS);
        }
    }

    fn is_genuine(&mut self) -> Result<bool, Stop> {
        self.is("checking the files");
        is_genuine(self.v, self.r)
    }
}

/// Are the two files what they should be, byte for byte, and the APK as the makers of the game have signed it? Whatever is not is deleted.
pub fn is_genuine(v: &Venture, r: &Report) -> Result<bool, Stop> {
    let Some(there) = v.whole_files() else { return Ok(false) };
    let (_awake, mut good) = (Awake::from_now_on(), true);
    for (n, (file, wanted)) in there.iter().zip(&v.parts.files).enumerate() {
        let sha256 = files::sha256(file, &mut |_| r.go_on().map_err(|_| io::Error::other("stopped"))).map_err(|e| r.no(e, file))?;
        let is_theirs = || fs::read(file).is_ok_and(|apk| what_is(&apk, &v.parts.maker).is_some_and(|c| c.kind == Kind::Store && c.edition.build == Some(BUILD)));
        if sha256 == wanted.sha256 && (n > 0 || is_theirs()) {
            continue;
        }
        good = false;
        r.careful(format!("{} isn't the file that it should be: its SHA-256 is {sha256}", wanted.name));
        fs::remove_file(file).map_err(|e| r.no(e, file))?;
    }
    Ok(good)
}
