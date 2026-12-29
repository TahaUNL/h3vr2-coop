//! He signs in on Meta's own page, in his own browser. This program opens it, and hands the answer that comes back to the tool, unread. It opens only
//! together with something that stands nowhere but in the memory of the tool that waits for it.
//!
//! One request for the page, and six when he has signed in. The page is asked for anew only when he wants it: that ends after half an hour.

use super::link::{Held, No};
use super::log::Log;
use super::tool::Running;
use super::words::{self, Means, NOT_OURS, meaning};
use super::{SECOND, Venture};
use crate::report::{Report, Stop};
use std::sync::atomic::Ordering;
use std::time::Duration;

/// The tool takes an answer for ten minutes. Before that it is ended.
const PAGE_ENDS: Duration = Duration::from_secs(9 * 60);
/// For so long "Open the page again" opens the same one. After that he could not get through with it in time.
const SAME_PAGE: Duration = Duration::from_secs(8 * 60);
const ALL_ENDS: Duration = Duration::from_secs(30 * 60);

const TITLE: &str = "Sign in at Meta in your browser";
const TEXT: &str = "The page that opens is Meta's: its address starts with https://auth.meta.com/ (with the slash). If you sign in with Facebook or Instagram, it goes on at facebook.com or instagram.com. Type your password nowhere else. At the end press Continue there. If the browser asks whether it may open H3VR2 Co-op Installer, allow it: that brings you back here.";
const OPEN_AGAIN: &str = "Open the page again";
const EXPIRED: &str = "This page has expired. Open it again.";
/// So much of the step is done when the answer is there. It never begins a second time, and what is done never gets less.
const CAME_BACK: f64 = 0.5;

/// How a page has ended.
enum Page {
    SignedIn,
    /// Meta has taken the sign-in, and wants a pause now.
    SignedInAndPause,
    /// He was too slow. Nothing is asked before he wants another one.
    Expired,
    /// He wants another one.
    Another,
}

/// What has happened while this program waits for him.
enum Came {
    Answer(String),
    Ended,
    TooLate,
    SomebodyElse,
}

/// The address goes to his browser and nowhere else. Anything but Meta's own host is not opened.
fn is_metas_page(address: &str) -> bool {
    address.starts_with("https://auth.meta.com/") && address.bytes().all(|b| b.is_ascii_graphic() && !b"\"`<>\\".contains(&b))
}

/// `true`: Meta has taken it, and wants a pause before the next request.
pub fn sign_in(v: &Venture, r: &Report) -> Result<bool, Stop> {
    let (clock, began) = (&v.parts.clock, v.parts.clock.now());
    let is_over = || clock.now() - began >= ALL_ENDS;
    loop {
        match one_page(v, r, began)? {
            Page::SignedIn => return Ok(false),
            Page::SignedInAndPause => return Ok(true),
            Page::Another => {}
            Page::Expired if is_over() => break,
            Page::Expired => {
                let another = r.wait(TITLE, &format!("{EXPIRED} {TEXT}"), Some(OPEN_AGAIN), || {
                    clock.pause(SECOND / 4);
                    Ok(is_over())
                })?;
                if !another {
                    break;
                }
            }
        }
    }
    Err(words::NOTHING_CAME.into())
}

fn one_page(v: &Venture, r: &Report, began: Duration) -> Result<Page, Stop> {
    let clock = &v.parts.clock;
    // Before Meta is asked for a page whose answer could not come back.
    v.parts.way.can_be_had().map_err(|no| no_way(no, r))?;
    let log = Log::from_now_on(&v.account());
    let mut tool = v.start(&["accounts", "sign-in"], r)?;
    let Some(link) = its_link(v, &mut *tool, r)? else {
        let said = tool.said().all();
        return Err(v.no(meaning(&said, false), &words::of_the_sign_in(&said), r));
    };
    if !is_metas_page(&link) {
        return Err(v.no(Means::Unknown, "the page is not Meta's", r));
    }
    let held = v.parts.way.take().map_err(|no| no_way(no, r))?;
    let pages = v.pages.fetch_add(1, Ordering::Relaxed) + 1;
    (v.parts.browser)(&link);
    let opened = clock.now();
    // What it has said so far has been dealt with.
    let mut heard = tool.said().err.len();
    loop {
        match waits(v, r, &mut *tool, &*held, &link, opened, began)? {
            None => return Ok(Page::Another),
            Some(Came::TooLate) => return Ok(Page::Expired),
            Some(Came::SomebodyElse) => return Err(words::TAKEN_AWAY.into()),
            Some(Came::Ended) => break,
            Some(Came::Answer(answer)) => {
                v.is_wanted();
                r.part(CAME_BACK, "Meta is checking the sign-in");
                tool.give(answer);
                // One at a time. When this one was right nobody reads the next one any more.
                let is_right = is_right(v, r, &mut *tool, &mut heard, &log);
                r.part(CAME_BACK, "");
                if is_right? {
                    break;
                }
                // This program has opened no other page: so it was meant for somebody else. Otherwise it is most likely an old one of our own, and that one
                // can be from a work before this.
                if pages == 1 {
                    held.hand_on();
                }
                r.careful("An answer has come that belongs to another page. This program goes on waiting for the right one.");
            }
        }
    }
    drop(held); // the link goes back before anything else is done
    let said = NOT_OURS.iter().fold(tool.said().all(), |all, words| all.replace(words, "")) + &log.says();
    let reasons = words::of_the_sign_in(&said) + &log.says();
    if !v.is_signed_in() {
        return match meaning(&said, false) {
            Means::TooOld => Ok(Page::Expired),
            means => Err(v.no(means, &reasons, r)),
        };
    }
    // The list of his games comes with it, and that can have been refused. Whatever else went wrong with it shows at the next request.
    match meaning(&said, true) {
        no @ (Means::Refused | Means::Blocked) => Err(v.no(no, &reasons, r)),
        means => {
            r.end("Signed in");
            Ok(if means == Means::Pause { Page::SignedInAndPause } else { Page::SignedIn })
        }
    }
}

/// The page that Meta wants him to open. None: the tool has ended without one. It is never written down.
fn its_link(v: &Venture, tool: &mut dyn Running, r: &Report) -> Result<Option<String>, Stop> {
    let until = v.parts.clock.now() + v.parts.hangs / 10; // for one request
    loop {
        r.go_on()?;
        let ended = tool.ended().is_some();
        let whole_lines = |t: &str| t[..t.rfind('\n').map_or(0, |n| n + 1)].to_string();
        if let Some(link) = whole_lines(&tool.said().err).lines().map(str::trim).find(|l| l.starts_with("https://")) {
            return Ok(Some(link.into()));
        }
        if ended {
            return Ok(None);
        }
        if v.parts.clock.now() > until {
            return Err(v.no(Means::Connection, "no page has come within a minute", r));
        }
        v.parts.clock.pause(SECOND / 10);
    }
}

/// Until something happens. None: he wants another page.
fn waits(v: &Venture, r: &Report, tool: &mut dyn Running, held: &dyn Held, link: &str, opened: Duration, began: Duration) -> Result<Option<Came>, Stop> {
    let clock = &v.parts.clock;
    let mut looks = clock.now() + 2 * SECOND;
    loop {
        let mut came = None;
        let again = r.wait(TITLE, TEXT, Some(OPEN_AGAIN), || {
            clock.pause(SECOND / 4);
            let now = clock.now();
            came = if let Some(answer) = held.answer() {
                Some(Came::Answer(answer))
            } else if tool.ended().is_some() {
                Some(Came::Ended)
            } else if now - opened >= PAGE_ENDS || now - began >= ALL_ENDS {
                Some(Came::TooLate)
            } else if now >= looks {
                looks = now + 2 * SECOND;
                (!held.stays()).then_some(Came::SomebodyElse)
            } else {
                None
            };
            Ok(came.is_some())
        })?;
        if !again {
            return Ok(came);
        }
        if clock.now() - opened >= SAME_PAGE {
            return Ok(None);
        }
        (v.parts.browser)(link);
    }
}

/// Whether the tool has taken this answer. Then it has come to its end by now, with whatever Meta has said.
fn is_right(v: &Venture, r: &Report, tool: &mut dyn Running, heard: &mut usize, log: &Log) -> Result<bool, Stop> {
    let until = v.parts.clock.now() + v.parts.hangs / 2;
    loop {
        r.go_on()?;
        let ended = tool.ended().is_some();
        let new = tool.said().err.get(*heard..).unwrap_or_default().to_string();
        // Up to the end of this line: what stands behind it belongs to the next answer.
        if let Some(line) = NOT_OURS.iter().filter_map(|w| new.find(w)).min().and_then(|at| Some(at + new[at..].find('\n')? + 1)) {
            *heard += line;
            return Ok(false);
        }
        if ended {
            return Ok(true);
        }
        // Meta has blocked the account, and the tool goes on asking.
        if words::meta_says(&log.says()) == Some(Means::Blocked) {
            tool.end();
            return Ok(true);
        }
        if v.parts.clock.now() > until {
            return Err(v.no(Means::Connection, "Meta has not answered for five minutes", r));
        }
        v.parts.clock.pause(SECOND / 10);
    }
}

fn no_way(no: No, r: &Report) -> Stop {
    match no {
        No::Chosen => Stop::last(words::ANOTHER_PROGRAM),
        No::Percent => words::PERCENT.into(),
        No::Windows(e) => {
            r.careful(format!("The link of Meta's page: {e}"));
            words::NOT_ALLOWED.into()
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_metas_own_page_is_opened() {
        assert!(is_metas_page("https://auth.meta.com/native_sso/confirm?native_app_id=1&native_sso_etoken=Ab%2B-_&utm_source=x"));
        for no in [
            "http://auth.meta.com/x",
            "https://auth.meta.com",
            "https://auth.meta.com:8443/x",
            "https://auth.meta.com.example.org/x",
            "https://auth.meta.com@example.org/x",
            "https://example.org/https://auth.meta.com/",
            "https://www.meta.com/x",
            "https://AUTH.meta.com/x",
            "https://auth.meta.com/a b",
            "https://auth.meta.com/a\"b",
            "https://auth.meta.com/\\\\x",
            "https://auth.meta.com/\u{202e}x",
            r"C:\Windows\x.exe",
            "",
        ] {
            assert!(!is_metas_page(no), "{no}");
        }
    }
}
