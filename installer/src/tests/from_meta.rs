//! The game comes from Meta, with the account of the player: signing in, the download with everything that can break it off, and that nothing of the account
//! stays. Meta, the tool and the browser are made up (src/pretend/meta.rs), and time goes on only when somebody waits: half an hour takes no time.

use super::what_he_reads::judge;
use super::{Folder, Told};
use crate::files::Disk;
use crate::job::{Done, how_it_ends};
use crate::places::Places;
use crate::pretend::meta::{Answer, Comes, FOR_GOOD, Inside, LinkIs, Meta, Page, SECRETS, STATES, SignIn};
use crate::report::{Event, Report, Stop};
use crate::venture::awake::Awake;
use crate::venture::link::{Held, No, Way};
use crate::venture::{FETCH, SIGN_IN as SIGN_IN_STEP, Venture, words};
use std::io;
use std::os::windows::fs::OpenOptionsExt;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant, SystemTime};

struct Pc {
    meta: Arc<Meta>,
    venture: Arc<Venture>,
    folder: Folder,
    /// What he has been told in this work so far.
    events: Arc<Mutex<Vec<Event>>>,
}

const fn minutes(n: u64) -> Duration {
    Duration::from_secs(n * 60)
}

impl Pc {
    fn new() -> Self {
        let (meta, folder) = (Meta::new(), Folder::new());
        let venture = meta.venture(&Places::below(&folder.0));
        Self::of(meta, venture, folder)
    }

    fn of(meta: Arc<Meta>, venture: Venture, folder: Folder) -> Self {
        let seen = meta.clone();
        venture.comes_to_the_front(move || seen.inside().front += 1);
        Pc { meta, venture: Arc::new(venture), folder, events: Arc::default() }
    }

    /// With so much room on the drive.
    fn with_room(disk: fn(&Path) -> Disk) -> Self {
        let (meta, folder) = (Meta::new(), Folder::new());
        let fetch = Places::below(&folder.0).fetch();
        let mut parts = meta.parts(fetch.clone());
        parts.disk = disk;
        Self::of(meta, Venture::new(fetch, parts), folder)
    }

    /// The program is opened once more.
    fn is_opened_anew(&mut self) {
        self.venture = Arc::new(self.meta.venture(&Places::below(&self.folder.0)));
        self.venture.begins();
        self.venture.is_quiet();
    }

    fn with(what: impl FnOnce(&mut Inside)) -> Self {
        let pc = Self::new();
        what(&mut pc.meta.inside());
        pc
    }

    fn gets(&self) -> Told {
        self.gets_while(&[], &[])
    }

    /// He presses the second button at these times, and stops it at those.
    fn is_told(&self, presses: &[Duration], stops: &[Duration]) -> Told {
        self.events.lock().unwrap().clear();
        let heard = self.events.clone();
        let r = Report::new(move |e| heard.lock().unwrap().push(e));
        for when in presses {
            let r = r.clone();
            self.meta.clock.at(*when, move || r.answer(true));
        }
        for when in stops {
            let r = r.clone();
            self.meta.clock.at(*when, move || r.stop());
        }
        r.plan(&[SIGN_IN_STEP, FETCH]);
        let come = self.venture.get(&r);
        let result = come.as_ref().ok().cloned();
        r.tell(how_it_ends(come.map(|_| Done::default()), &r).0);
        let told = Told { events: self.events.lock().unwrap().clone(), calls: vec![], result };
        assert!(judge(&told.events).is_empty(), "{:?}\n{}", judge(&told.events), told.story());
        told
    }

    /// What he has done, and nothing of the account stays.
    fn gets_while(&self, presses: &[Duration], stops: &[Duration]) -> Told {
        let told = self.is_told(presses, stops);
        self.nothing_stays(&told);
        told
    }

    /// The link is back, no account is left, and nothing of it stands in what he reads or in any file.
    fn nothing_stays(&self, told: &Told) {
        let fetch = Places::below(&self.folder.0).fetch();
        let left: Vec<PathBuf> = crate::files::below(&fetch).unwrap_or_default().into_iter().filter(|f| !f.starts_with("game")).collect();
        assert!(left.is_empty(), "{left:?}");
        assert!(!self.meta.inside().link_is_ours, "the link is still here");
        let all = told.all();
        for secret in SECRETS {
            assert!(!all.contains(secret), "{secret}: {}", told.story());
        }
        assert!(!all.contains("https://auth.meta.com/native"), "the address of the page is written down");
        assert!(!all.to_lowercase().contains("paste"), "how to do it by hand is of no use to him: {}", told.story());
    }

    fn asked(&self) -> Vec<String> {
        self.meta.inside().asked.iter().map(|(_, what)| what.clone()).filter(|w| !w.starts_with("--offline")).collect()
    }
}

/// Text and second button of each waiting.
fn waits(told: &Told) -> Vec<(String, Option<String>)> {
    told.events.iter().filter_map(|e| if let Event::Wait { text, other, .. } = e { Some((text.clone(), other.clone())) } else { None }).collect()
}

fn again(told: &Told) -> bool {
    matches!(told.events.last(), Some(Event::Failed { again: true, .. }))
}

const SIGN_IN: &str = "accounts sign-in";

// ---------------------------------------------------------------- signing in

#[test]
fn he_signs_in() {
    let pc = Pc::new();
    let told = pc.gets();
    let story = told.is_done().story();
    let order = ["Step { id: \"sign-in\", text: \"Sign in at Meta\" }", "Wait { title: \"Sign in at Meta in your browser\"", "On", "End { id: \"sign-in\", text: \"Signed in\" }"];
    let mut from = 0;
    for piece in order {
        from += story[from..].find(piece).unwrap_or_else(|| panic!("{piece}\n{story}")) + piece.len();
    }
    let [(text, other)] = &waits(&told)[..] else { panic!("{story}") };
    assert!(text.contains("https://auth.meta.com/ (with the slash)") && other.as_deref() == Some("Open the page again"));
    assert_eq!(told.events.iter().filter(|e| matches!(e, Event::Part { text, .. } if text == "Meta is checking the sign-in")).count(), 1);
    let inside = pc.meta.inside();
    // "That brings you back here": so the window comes to the front.
    assert_eq!((inside.opened.len(), inside.taken, inside.handed_on.len(), inside.front), (1, 1, 0, 1));
    assert!(inside.asked.iter().any(|(_, w)| w == "--offline accounts remove 1 --yes"), "the tool itself takes the account away first: {:?}", inside.asked);
}

/// He stops it, or it fails, and he tries again. The page of the first time is still open in his browser, and that one he finishes: nobody else gets its answer.
#[test]
fn the_page_of_the_work_before() {
    let pc = Pc::with(|m| m.does = Box::new(|n| if n == 1 { vec![] } else { vec![(5, Answer::OfAnEarlierPage), (30, Answer::Right)] }));
    pc.gets_while(&[], &[minutes(1)]);
    let told = pc.gets();
    told.is_done();
    let inside = pc.meta.inside();
    assert!(told.all().contains("belongs to another page") && inside.opened.len() == 2 && inside.handed_on.is_empty(), "{:?}", inside.handed_on);
}

/// Whatever the tool gives him to open: only a page of Meta's own is opened. And when nothing comes, nobody waits for ever.
#[test]
fn another_page_or_none() {
    for address in ["https://auth.meta.com.example.org/x", "https://auth.meta.com@example.org/x", "https://example.org/https://auth.meta.com/"] {
        let pc = Pc::with(|m| m.page = Page::Another(address));
        let told = pc.gets();
        assert!(told.sentence().starts_with("Meta has answered something that this program doesn't know"), "{}", told.story());
        let inside = pc.meta.inside();
        assert_eq!((inside.opened.len(), inside.taken), (0, 0), "{address}");
    }
    let pc = Pc::with(|m| m.page = Page::None);
    let told = pc.gets();
    assert!(told.sentence().starts_with("This PC can't reach Meta.") && again(&told) && pc.asked() == [SIGN_IN], "{}", told.story());
    let took = pc.meta.clock.now();
    assert!(took >= minutes(1) && took < minutes(1) + Duration::from_secs(2), "{took:?}");

    // The answer is there, and after that not a word.
    let pc = Pc::with(|m| m.sign_in = SignIn::Silent);
    let told = pc.gets();
    assert!(told.sentence().starts_with("This PC can't reach Meta.") && again(&told) && pc.asked() == [SIGN_IN], "{}", told.story());
    let took = pc.meta.clock.now();
    assert!(took >= minutes(5) && took < minutes(6), "{took:?}");
}

/// Meta's own app has opened its page as well, and that answer comes first. It is his, and he gets it.
#[test]
fn an_answer_for_somebody_else() {
    let pc = Pc::with(|m| m.does = Box::new(|_| vec![(5, Answer::SomebodyElses), (9, Answer::SomebodyElses), (30, Answer::Right)]));
    let told = pc.gets();
    told.is_done();
    assert_eq!(waits(&told).len(), 3);
    assert!(told.all().contains("belongs to another page"));
    let inside = pc.meta.inside();
    assert!(inside.handed_on.iter().all(|a| a.contains("MADEUPTOKEN999")) && !inside.handed_on.is_empty() && inside.opened.len() == 1, "{:?}", inside.handed_on);
}

/// Within eight minutes it is the same page, and nobody is asked for another one.
#[test]
fn he_opens_the_page_again() {
    let pc = Pc::with(|m| m.does = Box::new(|n| if n == 3 { vec![(20, Answer::Right)] } else { vec![] }));
    pc.gets_while(&[minutes(2), minutes(7)], &[]).is_done();
    assert_eq!(pc.asked()[..1], [SIGN_IN]);
    let inside = pc.meta.inside();
    assert!(inside.opened.len() == 3 && inside.opened.iter().all(|p| *p == inside.opened[0]));
    assert_eq!(inside.asked.iter().filter(|(_, w)| w == SIGN_IN).count(), 1);
}

/// After that it is a new one. What comes from the old one then is most likely ours: nobody else gets it.
#[test]
fn he_opens_it_again_when_it_is_nearly_too_old() {
    let pc = Pc::with(|m| m.does = Box::new(|n| if n == 2 { vec![(5, Answer::OfAnEarlierPage), (40, Answer::Right)] } else { vec![] }));
    pc.gets_while(&[minutes(8) + Duration::from_secs(20)], &[]).is_done();
    let inside = pc.meta.inside();
    assert!(inside.opened.len() == 2 && inside.opened[0] != inside.opened[1] && inside.handed_on.is_empty());
    assert_eq!((inside.asked.iter().filter(|(_, w)| w == SIGN_IN).count(), inside.taken), (2, 2));
}

/// After nine minutes the page is too old. The link goes back, and nothing is asked before he wants another one.
#[test]
fn he_is_too_slow() {
    let pc = Pc::with(|m| m.does = Box::new(|n| if n == 2 { vec![(20, Answer::Right)] } else { vec![] }));
    let told = pc.gets_while(&[minutes(15)], &[]);
    told.is_done();
    let texts = waits(&told);
    assert!(texts.len() == 3 && texts[1].0.starts_with("This page has expired. Open it again. The page that opens is Meta's"), "{texts:?}");
    let inside = pc.meta.inside();
    let pages: Vec<Duration> = inside.asked.iter().filter(|(_, w)| w == SIGN_IN).map(|(when, _)| *when).collect();
    assert!(pages.len() == 2 && pages[1] >= minutes(15) && pages[1] < minutes(16), "{pages:?}");
}

/// Half an hour, and that is the end, whether he does nothing at all or opens the page again and again.
#[test]
fn nothing_comes_back() {
    let pc = Pc::with(|m| m.does = Box::new(|_| vec![]));
    let told = pc.gets();
    assert_eq!((told.sentence(), again(&told)), (words::NOTHING_CAME, true));
    assert_eq!(pc.asked(), [SIGN_IN]);
    let took = pc.meta.clock.now();
    assert!(took >= minutes(30) && took < minutes(31), "{took:?}");

    let pc = Pc::with(|m| m.does = Box::new(|_| vec![]));
    let each: Vec<Duration> = (1..200).map(|n| Duration::from_secs(n * 10)).collect();
    let told = pc.gets_while(&each, &[]);
    assert_eq!(told.sentence(), words::NOTHING_CAME);
    assert!(pc.meta.clock.now() < minutes(31) && pc.asked().len() <= 4, "{:?}", pc.asked());
}

/// What Meta says instead of taking the sign-in, or together with it.
#[test]
fn meta_says_something_else() {
    for (sign_in, begins, may_try_again) in [
        (SignIn::Refused("error: Request failed (HTTP 403, code 190). Try signing in again.\n"), "Meta didn't accept the sign-in", false),
        (SignIn::Refused("error: Request failed (HTTP 403, code 368 subcode 1357031). Try signing in again.\n"), "Meta says that this account is blocked for a while", false),
        (SignIn::Refused("error: Meta is limiting requests. Sign in again later.\n"), "Meta still wants us to wait, so leave it alone until tomorrow.", false),
        (SignIn::Refused("error: x (HTTP 400, code 4). Try signing in again.\n"), "Meta still wants us to wait, so leave it alone until tomorrow.", false),
        (SignIn::Refused("error: Network transfer failed (Recv failure)\n"), "This PC can't reach Meta.", true),
        (SignIn::Refused("error: The secure connection could not be verified.\n"), "This PC can't make a safe connection", true),
        (SignIn::Refused("error: something that nobody knows\n"), "Meta has answered something that this program doesn't know", true),
        (SignIn::Refused(""), "The program that fetches the game has ended without a word", true),
        // Taken, and the list of his games is refused: nothing more is asked.
        (SignIn::GoodBut("error: could not refresh the Meta library (HTTP 403, code 368)\n"), "Meta says that this account is blocked for a while", false),
        (SignIn::GoodBut("error: could not refresh the Meta library: Made Up Name (HTTP 403, code 10). Try signing in again.\n"), "Meta has refused this", false),
        // The tool is content, and only its log says that Meta has blocked the account.
        (SignIn::GoodAndLogs("[meta] Trial grants are unavailable; the ones known before stay: x failed (HTTP 403 OAuthException code 368 subcode 1357031)"), "Meta says that this account is blocked for a while", false),
    ] {
        let pc = Pc::with(|m| m.sign_in = sign_in);
        let told = pc.gets();
        assert!(told.sentence().starts_with(begins), "{sign_in:?}\n{}", told.story());
        assert_eq!((again(&told), pc.asked()), (may_try_again, vec![SIGN_IN.to_string()]), "{sign_in:?}");
        // What it was stands under Details, without the name.
        if let SignIn::Refused(said) | SignIn::GoodBut(said) | SignIn::GoodAndLogs(said) = sign_in
            && let Some(number) = said.split("code ").nth(1).map(|n| &n[..n.find([')', ' ']).unwrap()])
        {
            assert!(told.all().contains(&format!("code {number}")), "{}", told.story());
        }
    }
}

/// The tool says that the page is too old, although this program has counted fewer minutes: the PC was asleep.
#[test]
fn the_tool_finds_the_page_too_old() {
    let pc = Pc::with(|m| m.sign_in = SignIn::Refused("error: Sign-in expired. Start again.\n"));
    let meta = pc.meta.clone();
    pc.meta.clock.at(minutes(2), move || meta.inside().sign_in = SignIn::Good);
    let told = pc.gets_while(&[minutes(3)], &[]);
    told.is_done();
    assert!(waits(&told)[1].0.starts_with("This page has expired."));
}

#[test]
fn the_link_cannot_be_had() {
    // What is known before is known before Meta is asked for a page.
    for (link, says, may_try_again, opened, asked) in [(LinkIs::Chosen, words::ANOTHER_PROGRAM, false, 0, 0), (LinkIs::NotAllowed, words::NOT_ALLOWED, true, 0, 1), (LinkIs::TakenBack, words::TAKEN_AWAY, true, 1, 1)] {
        let pc = Pc::with(|m| {
            m.link = link;
            m.does = Box::new(|_| vec![(60, Answer::Right)]);
        });
        let told = pc.gets();
        assert_eq!((told.sentence(), again(&told), pc.asked().len()), (says, may_try_again, asked), "{link:?}");
        assert_eq!(pc.meta.inside().opened.len(), opened);
        assert_eq!(says.to_lowercase().contains("try again"), may_try_again);
    }
}

/// Before anything is asked: no internet, or no room for what comes.
#[test]
fn nothing_begins() {
    let pc = Pc::with(|m| m.offline_until = minutes(1));
    let told = pc.gets();
    assert_eq!((told.sentence(), told.waited(), pc.meta.inside().reached), ("This PC can't reach Meta. Look at your internet connection and try again.", 0, 0));

    let pc = Pc::with_room(|_| Disk { free: Some(200 << 20), largest: u64::MAX });
    let told = pc.gets();
    assert!(told.sentence().starts_with("This needs 303 MB of free space on drive ") && told.sentence().ends_with(", and it has 200 MB. Make some room and try again."), "{}", told.sentence());
    assert_eq!(pc.asked().len(), 0);
}

/// What is here already needs no room any more. And when the disk is full later, he reads how much he has to make free.
#[test]
fn how_much_room_it_needs() {
    static FREE: AtomicU64 = AtomicU64::new(u64::MAX);
    let pc = Pc::with_room(|_| Disk { free: Some(FREE.load(Ordering::Relaxed)), largest: u64::MAX });
    let apk = pc.venture.here().all - 3_000_000;
    let needs = 3_000_000 + 3 * apk + (300 << 20);
    pc.meta.inside().starts = [Comes::Breaks(2_000_000, "Could not write download. Check free disk space and folder permissions.")].into();
    pc.meta.clock.at(Duration::from_secs(24), || FREE.store(1 << 20, Ordering::Relaxed));
    let told = pc.gets();
    assert!(told.sentence().starts_with("This needs ") && told.sentence().ends_with(", and it has 1 MB. Make some room and try again.") && pc.downloads() == 1, "{}", told.story());
    FREE.store(needs - 1_500_000, Ordering::Relaxed);
    pc.gets().is_done();
    std::fs::remove_dir_all(pc.venture.game()).unwrap();
    assert!(pc.gets().sentence().starts_with("This needs "));
    FREE.store(needs, Ordering::Relaxed);
    pc.gets().is_done();
}

#[test]
fn he_stops_while_the_page_is_open() {
    let pc = Pc::with(|m| m.does = Box::new(|_| vec![(200, Answer::Right)]));
    let told = pc.gets_while(&[], &[minutes(1)]);
    assert!(matches!(told.events.last(), Some(Event::Stopped { .. })) && pc.meta.clock.now() < minutes(1) + Duration::from_secs(2));
    assert!(!told.all().contains("is deleted from this PC"), "Meta has not given it anything yet");
}

// ---------------------------------------------------------------- the download

/// The server has closed the connection in good order. For that the tool does not wait: it ends at once.
const LOST: &str = "Network transfer failed (Transferred a partial file). Check your connection and retry.";

impl Pc {
    /// What comes of each start of the download, one after the other. After these everything goes well.
    fn that(starts: &[Comes]) -> Self {
        Self::with(|m| m.starts = starts.iter().copied().collect())
    }

    fn downloads(&self) -> usize {
        self.meta.downloads().len()
    }

    /// So many minutes lie between the end of one start and the beginning of the next. In between nothing takes longer than some seconds here.
    fn minutes_between(&self) -> Vec<u64> {
        self.meta.downloads().windows(2).map(|w| (w[1] - w[0]).as_secs() / 60).collect()
    }

    fn has_the_game(&self, told: &Told) {
        told.is_done();
        assert!(self.meta.is_the_game(told.result.as_ref().unwrap()));
        assert_eq!(self.asked()[0], SIGN_IN);
        assert_eq!(self.asked().iter().filter(|w| *w == SIGN_IN).count(), 1, "nobody signs in twice");
    }
}

/// Each time that he is told how much is here: how far the bar is, the words, and how many percent. The files are checked only when both are whole: so "48% downloaded" never
/// stands below that.
fn percent(told: &Told) -> Vec<(f64, String, u8)> {
    let all: Vec<_> = told.events.iter().filter_map(|e| if let Event::Part { part, text, percent: Some(p) } = e { Some((*part, text.clone(), *p)) } else { None }).collect();
    assert!(all.iter().all(|(_, text, p)| !text.contains("checking") || *p == 100), "{all:?}");
    all
}

#[test]
fn everything_comes() {
    let pc = Pc::new();
    let told = pc.gets();
    pc.has_the_game(&told);
    assert_eq!((pc.asked().len(), told.waited()), (2, 1));
    let story = told.story();
    assert!(story.contains("Step { id: \"fetch\", text: \"Download version 20261115D from Meta\" }") && story.contains("Version 20261115D is here, and it is genuine: 2 files, checked"), "{story}");
    assert!(story.contains("The key that Meta gave back is deleted from this PC, with everything else about the account. Your browser can still be signed in at Meta."), "{story}");
    let parts: Vec<f64> = told.events.iter().skip_while(|e| !matches!(e, Event::Step { id: "fetch", .. })).filter_map(|e| if let Event::Part { part, .. } = e { Some(*part) } else { None }).collect();
    assert!(parts.is_sorted() && parts.last() == Some(&1.0), "{parts:?}");
    assert!(percent(&told).last().is_some_and(|(_, text, p)| text.ends_with(", checking the files") && *p == 100), "{:?}", percent(&told));

    // It is all here: nobody signs in, and nobody is asked for anything.
    let asked = pc.asked().len();
    let told = pc.gets();
    told.is_done();
    assert_eq!((pc.asked().len(), told.waited()), (asked, 0));
    assert!(told.story().contains("Version 20261115D is on this PC already"), "{}", told.story());
}

/// The connection is gone, and comes back. The tool waits for that by itself, and he reads what is going on. Nobody is asked anew.
#[test]
fn the_tool_waits_by_itself() {
    for (seconds, he_reads_it) in [(5, false), (60, true), (240, true)] {
        let pc = Pc::that(&[Comes::Gone(2_000_000, seconds)]);
        let told = pc.gets();
        pc.has_the_game(&told);
        assert_eq!((pc.downloads(), told.all().contains("New start")), (1, false), "{seconds}: {}", told.story());
        let texts: Vec<String> = percent(&told).into_iter().map(|(_, text, _)| text).collect();
        let waits = texts.iter().position(|t| t == "2 of 3 MB, waiting for the connection");
        assert_eq!(waits.is_some(), he_reads_it, "{seconds}: {texts:?}");
        assert!(waits.is_none_or(|n| texts[n + 1..].iter().all(|t| !t.contains("waiting"))), "it goes on, and he reads that: {texts:?}");
    }
}

/// It ends where the tool doesn't wait: in the seconds before the first byte, or because Meta's server is out of order.
#[test]
fn the_tool_ends_at_once() {
    let pc = Pc::that(&[Comes::Breaks(2_000_000, LOST)]);
    let told = pc.gets();
    pc.has_the_game(&told);
    assert_eq!(pc.minutes_between(), [1]);
    assert!(told.all().contains("The connection was lost. This goes on at ") && told.all().contains("New start") && told.all().contains("partial file"), "{}", told.story());
    // How much is here stays in sight. The page puts that into sentences of its own: "Stopped here, at ...".
    let is_a_time = |t: &str| t.split_once(':').is_some_and(|(h, m)| h.parse::<u32>().is_ok_and(|h| h < 24) && m.len() == 2 && m.parse::<u32>().is_ok_and(|m| m < 60));
    assert!(told.events.iter().any(|e| matches!(e, Event::Part { text, .. } if text.strip_prefix("2 of 3 MB, goes on at ").is_some_and(is_a_time))), "{:?}", told.events);
    // Again and again: five new starts, with more and more time between them, and then somebody has to press the button.
    for (bytes, should) in [(0, "This PC can't reach Meta. Look at your internet connection and try again."), (40_000, "The connection to Meta didn't come back. 0 of 3 MB stay on this PC for 14 days. Try again when you are online: you sign in once more, and only the rest is downloaded.")] {
        let pc = Pc::that(&[Comes::Breaks(bytes, LOST); 20]);
        let told = pc.gets();
        assert_eq!((pc.minutes_between(), again(&told), told.sentence()), (vec![1, 5, 10, 15, 15], true, should));
        // He presses it, and only the rest is fetched.
        pc.meta.inside().starts.clear();
        let here = pc.venture.here().bytes;
        pc.gets().is_done();
        assert!(here == 6 * bytes && pc.meta.inside().came == pc.venture.here().all, "{here}");
    }
}

/// The tool has tried twelve times, in some five minutes, and gives up. When somebody was there each time that counts for three starts: it has asked as often. When
/// the connection was gone nobody was asked, and it counts for one.
#[test]
fn the_tool_waits_in_vain() {
    const CUT: Comes = Comes::Cut(40_000);
    const GONE: Comes = Comes::Gone(40_000, FOR_GOOD);
    const ENDS: Comes = Comes::Breaks(0, LOST);
    for (starts, minutes, is_done) in [
        (&[CUT][..], &[14][..], true),
        (&[CUT; 9], &[14], false),
        (&[CUT, ENDS, ENDS], &[14, 15, 15], true),
        (&[CUT, ENDS, ENDS, ENDS], &[14, 15, 15], false),
        (&[ENDS, ENDS, CUT], &[1, 5, 19], true),
        (&[ENDS, ENDS, ENDS, CUT], &[1, 5, 10], false),
        (&[GONE; 5], &[5, 9, 14, 19, 19], true),
        (&[GONE; 9], &[5, 9, 14, 19, 19], false),
        (&[GONE, GONE, CUT], &[5, 9, 19], true),
        // It has waited for a long time, and has gone on. Then Meta is out of order: that is another thing, and counts as it does otherwise.
        (&[Comes::GoneAndBreaks(40_000, 150, "x failed (HTTP 503)")], &[3], true),
    ] {
        let pc = Pc::that(starts);
        let told = pc.gets();
        assert_eq!((pc.minutes_between(), told.done(), again(&told)), (minutes.to_vec(), is_done, !is_done), "{starts:?}\n{}", told.story());
    }
}

/// Without internet nobody is asked for anything, however long that takes. Windows can be wrong, so it is tried from time to time; as long as it is right
/// that does not count.
#[test]
fn there_is_no_internet_for_hours() {
    for (back, starts_in_vain, line_is_silent) in [(3, 0, false), (10, 0, false), (200, 12, false), (3, 0, true), (12, 0, true), (200, 11, true)] {
        let pc = Pc::with(|m| (m.speed, m.line_is_silent) = (100_000.0, line_is_silent));
        let meta = pc.meta.clone();
        pc.meta.clock.at(Duration::from_secs(40), move || meta.inside().offline_until = minutes(back));
        let told = pc.gets();
        pc.has_the_game(&told);
        // The tool finds out by itself that it is back, or Windows does.
        let (starts, new) = (pc.meta.downloads(), usize::from(back > 5));
        assert_eq!((starts.len(), pc.meta.inside().reached), (1 + starts_in_vain + new, 2 + new), "{back}: {starts:?}");
        assert!(new == 0 || (minutes(back)..minutes(back + 2)).contains(starts.last().unwrap()), "{back}: {starts:?}");
        assert!(starts[1..starts.len() - new].windows(2).all(|w| w[1] - w[0] >= minutes(15)), "{starts:?}");
        let waits = |what: &str| told.events.iter().any(|e| matches!(e, Event::Part { text, .. } if text.ends_with(what)));
        assert!(waits(", waiting for the connection") && waits(", waiting for the internet") == (new > 0), "{}", told.story());
    }
}

/// The internet is gone again and again, each time for longer than the tool waits, and Windows knows it. Each time it goes on by itself, a minute after it is back.
#[test]
fn several_long_breaks_in_one_evening() {
    for (breaks, line_is_silent, is_done) in [(2, false, true), (5, false, true), (6, false, false), (2, true, true), (5, true, true)] {
        let pc = Pc::with(|m| (m.speed, m.line_is_silent) = (2_000.0, line_is_silent));
        // Each of them lasts ten minutes.
        let back: Vec<Duration> = (0..breaks).map(|n| minutes(12 + 14 * n)).collect();
        for back in back.clone() {
            let meta = pc.meta.clone();
            pc.meta.clock.at(back - minutes(10), move || meta.inside().offline_until = back);
        }
        let told = pc.gets();
        let starts = pc.meta.downloads();
        assert_eq!((told.done(), starts.len(), pc.meta.inside().reached), (is_done, 1 + breaks.min(5) as usize, 2 + breaks.min(5) as usize), "{breaks} {line_is_silent}: {starts:?}\n{}", told.story());
        for (start, back) in starts[1..].iter().zip(back) {
            assert!((back..back + minutes(2)).contains(start), "{breaks} {line_is_silent}: {starts:?}");
        }
    }
}

/// Behind a VPN, or a filter at home, Windows says for ever that there is no internet. Everything works all the same.
#[test]
fn windows_is_wrong_about_the_internet() {
    // Whoever has what he needs from the tool doesn't ask Windows.
    for (starts, minutes, is_done) in [(&[Comes::Gone(1_000_000, 60)][..], &[][..], true), (&[Comes::Breaks(1_000_000, LOST)], &[16], true), (&[Comes::Breaks(1_000, LOST); 20], &[16, 20, 25, 30, 30], false),
        // The tool gives up because nobody is there. But it has asked for everything before that, and something has come.
        (&[Comes::Gone(1_000, FOR_GOOD); 20], &[20, 24, 29, 34, 34], false)] {
        let pc = Pc::that(starts);
        pc.meta.inside().windows_is_wrong = true;
        let told = pc.gets();
        // Each of these starts reaches Meta, so each of them counts.
        assert_eq!((pc.minutes_between(), told.done(), again(&told)), (minutes.to_vec(), is_done, !is_done), "{}", told.story());
    }
}

/// The PC was asleep for hours. The tool goes on by itself then, and is not ended because nothing has come for so long.
#[test]
fn the_pc_was_asleep() {
    for (comes, seconds) in [(Comes::All, 28), (Comes::Gone(1_000_000, 60), 50)] {
        let pc = Pc::that(&[comes]);
        let clock = pc.meta.clock.clone();
        pc.meta.clock.at(Duration::from_secs(seconds), move || clock.pause(minutes(180)));
        pc.has_the_game(&pc.gets());
        assert_eq!(pc.downloads(), 1, "{comes:?}");
    }
}

/// In the middle of the download somebody answers who is not Meta: a router that has lost its line, or the page of a hotel. That is a lost connection as well.
/// As long as nothing has come the clock of the PC can be wrong, and he has to read that.
#[test]
fn somebody_else_answers() {
    const ANOTHER: &str = "The secure connection could not be verified (SSL peer certificate or SSH remote key was not OK). This system's certificate store may be out of date.";
    let pc = Pc::that(&[Comes::Breaks(700_000, ANOTHER), Comes::Breaks(0, ANOTHER)]);
    pc.has_the_game(&pc.gets());
    assert_eq!(pc.minutes_between(), [1, 5]);
    let pc = Pc::that(&[Comes::Breaks(0, ANOTHER)]);
    let told = pc.gets();
    assert!(told.sentence().starts_with("This PC can't make a safe connection") && again(&told) && pc.downloads() == 1, "{}", told.story());
}

/// Meta's list of the files is out of order. Then the tool takes the APK for all of the game, notes that, and would never fetch the rest. He tries it again later,
/// and it comes.
#[test]
fn only_the_apk_comes() {
    let pc = Pc::that(&[Comes::OnlyTheApk]);
    let told = pc.gets();
    assert!(told.sentence().starts_with("Meta has answered something that this program doesn't know") && again(&told) && pc.downloads() == 1, "{}", told.story());
    let told = pc.gets();
    assert!(told.done() && pc.meta.is_the_game(told.result.as_ref().unwrap()) && pc.meta.inside().came == pc.venture.here().all, "{}", told.story());
}

/// Meta wants a pause. He keeps his sign-in, and reads when it goes on.
#[test]
fn meta_wants_a_pause() {
    for says in ["The file server is limiting requests (HTTP 429). Wait a while, then resume.", "Meta is limiting requests", "Request failed (HTTP 400, code 613). Try signing in again."] {
        let pc = Pc::that(&[Comes::Breaks(500_000, says)]);
        let told = pc.gets();
        pc.has_the_game(&told);
        assert_eq!(pc.minutes_between(), [15], "{says}");
        let [_, (text, None)] = &waits(&told)[..] else { panic!("{}", told.story()) };
        let time = text.strip_prefix("You don't have to sign in again. This goes on by itself at ").and_then(|t| t.strip_suffix('.')).unwrap();
        assert!(time.split_once(':').is_some_and(|(h, m)| h.parse::<u32>().unwrap() < 24 && m.len() == 2 && m.parse::<u32>().unwrap() < 60), "{time}");

        let pc = Pc::that(&[Comes::Breaks(500_000, says); 9]);
        let told = pc.gets();
        assert_eq!((pc.minutes_between(), told.sentence(), again(&told)), (vec![15, 30], "Meta still wants us to wait, so leave it alone until tomorrow. 1 of 3 MB stay on this PC for 14 days. You sign in once more then, and only the rest is downloaded.", false));
        assert_eq!(pc.asked().iter().filter(|w| *w == SIGN_IN).count(), 1);
    }
    // It has said so at the sign-in already.
    let pc = Pc::with(|m| m.sign_in = SignIn::GoodBut("error: Meta is limiting requests\n"));
    let told = pc.gets();
    pc.has_the_game(&told);
    let start = pc.meta.downloads()[0];
    assert!(start >= minutes(15) && start < minutes(17), "{start:?}");
    // Or only its log says it.
    for says in ["[meta] Trial grants are unavailable: x failed (HTTP 400 OAuthException code 4)", "[meta] Trial grants are unavailable: Meta is limiting requests. Wait a while, then try again."] {
        let pc = Pc::with(|m| m.sign_in = SignIn::GoodAndLogs(says));
        pc.has_the_game(&pc.gets());
        assert!(pc.meta.downloads()[0] >= minutes(15), "{says}");
    }
}

/// The tool goes on asking after Meta has blocked the account, or has said that it is too much: only its log knows. It is ended there.
#[test]
fn only_the_log_says_it() {
    let pc = Pc::that(&[Comes::Logs(0, "[meta] Trial grants are unavailable; the ones known before stay: x failed (HTTP 403 OAuthException code 368 subcode 1357031)"); 3]);
    let told = pc.gets();
    assert!(told.sentence().starts_with("Meta says that this account is blocked for a while") && told.all().contains("code 368 subcode 1357031"), "{}", told.story());
    assert!(pc.downloads() == 1 && pc.meta.inside().others_asked <= 1);
    for says in ["[library] x failed (HTTP 400 OAuthException code 17)", "[launcher] Meta is limiting requests. Wait a while, then try again."] {
        let pc = Pc::that(&[Comes::Logs(1_000, says)]);
        pc.has_the_game(&pc.gets());
        assert!(pc.minutes_between() == [15] && pc.meta.inside().others_asked <= 1, "{says}");
    }
}

/// All new starts together are five, whatever they were for. Only a file that was not the right one comes once more besides.
#[test]
fn five_and_no_more() {
    let (lost, pause) = (Comes::Breaks(1_000, LOST), Comes::Breaks(1_000, "Meta is limiting requests"));
    for (starts, minutes, ends) in [
        (&[lost, pause, lost, lost, lost, lost][..], &[1, 15, 10, 15, 15][..], "The connection to Meta didn't come back."),
        (&[lost, lost, lost, lost, lost, pause], &[1, 5, 10, 15, 15], "Meta still wants us to wait, so leave it alone until tomorrow."),
        (&[pause, lost, pause, lost, pause], &[15, 5, 30, 15], "Meta still wants us to wait, so leave it alone until tomorrow."),
        (&[Comes::Other(0), lost, Comes::GivesUp(10, LOST), pause, lost, lost, lost], &[0, 1, 5, 15, 15, 15], "The connection to Meta didn't come back."),
        (&[lost, lost, lost, lost, lost, Comes::Other(1), Comes::Other(1)], &[1, 5, 10, 15, 15, 0], words::NOT_THEIRS),
        (&[lost, lost, lost, lost, lost, Comes::Breaks(1_000, "File server refused the transfer (HTTP 403)")], &[1, 5, 10, 15, 15], "Meta has refused this"),
        // One long break, or two, and Meta's pause before that.
        (&[pause, Comes::Gone(1_000, FOR_GOOD), Comes::Gone(1_000, FOR_GOOD), pause], &[15, 9, 14, 30], ""),
    ] {
        let pc = Pc::that(starts);
        let told = pc.gets();
        assert_eq!((pc.minutes_between(), told.done()), (minutes.to_vec(), ends.is_empty()), "{starts:?}\n{}", told.story());
        assert!(ends.is_empty() || told.sentence().starts_with(ends), "{starts:?}\n{}", told.story());
    }
}

/// Whatever the tool complains about after the last byte: everything is here, and it is what it should be.
#[test]
fn it_complains_when_everything_is_here() {
    for says in ["File server refused the transfer (HTTP 403). Sign in again.", LOST, "Meta is limiting requests", "something new"] {
        let pc = Pc::that(&[Comes::AllBut(says)]);
        pc.has_the_game(&pc.gets());
        assert_eq!(pc.downloads(), 1, "{says}");
    }
}

/// A no is a no: it is asked once, and nobody reads that he shall sign in again.
#[test]
fn meta_refuses() {
    for (says, begins, may_try_again) in [
        ("File server refused the transfer (HTTP 403). Sign in again.", "Meta has refused this", false),
        ("File server refused the transfer (HTTP 410)", "Meta has refused this", false),
        ("the file server returned an error page", "Meta has refused this", false),
        ("Request failed (HTTP 403, code 368 subcode 1357031). Try signing in again.", "Meta says that this account is blocked for a while", false),
        ("Request failed (HTTP 401, code 190). Try signing in again.", "Meta has refused this", false),
        ("Meta won't send this game to this account (HTTP 404), as with apps that came with the headset.", "Meta doesn't hand out version 20261115D to this account any more", false),
        ("the game has no version 28960827050264271", "Meta doesn't hand out version 20261115D to this account any more", false),
        ("No signed-in account owns 26291709480509388. Made Up Name does not have it", "Meta doesn't list this game for the account that you have used", true),
        ("something (HTTP 404)", "Meta has answered something that this program doesn't know", true),
        ("Could not write download", "Something keeps this program from writing into its folder on this PC, so nothing was installed: ", true),
        ("Could not replace local file. Check folder permissions.", "Something keeps this program from writing into its folder on this PC, so nothing was installed: ", true),
        // Meta has answered, only not with a list: that is no lost connection, and it is not tried for an hour.
        ("warning: could not refresh the Meta library (Meta returned an invalid list. Previous library was kept.); showing the saved library.", "Meta has answered something that this program doesn't know", true),
    ] {
        let pc = Pc::that(&[Comes::Breaks(0, says); 3]);
        let told = pc.gets();
        assert!(told.sentence().starts_with(begins), "{says}\n{}", told.story());
        assert_eq!((again(&told), pc.downloads()), (may_try_again, 1), "{says}");
        assert!(!told.all().contains("26291709480509388. "), "{}", told.story());
    }
}

/// After a break the rest of a file is refused, though the first part has just come. That can be the key for the files, which is a new one in each start. When it is
/// refused then as well it is a no, also when a little has come before. He is online all the time, and nobody tells him anything else.
#[test]
fn meta_refuses_to_go_on() {
    for says in ["File server refused the transfer (HTTP 401). Sign in again, then resume.", "Meta won't send this game to this account (HTTP 404)"] {
        let pc = Pc::that(&[Comes::Breaks(700_000, says)]);
        pc.has_the_game(&pc.gets());
        assert_eq!(pc.minutes_between(), [0], "{says}");
        for more in [0, 700_000] {
            let pc = Pc::that(&[Comes::Breaks(700_000, says), Comes::Breaks(more, says)]);
            let told = pc.gets();
            assert!(!told.done() && !again(&told) && pc.downloads() == 2, "{says}\n{}", told.story());
            assert!(told.all().contains("A new start gets another one"), "{}", told.story());
            assert!(["The connection", ", goes on at", ", waiting for"].iter().all(|w| !told.all().contains(w)), "{}", told.story());
        }
    }
}

/// The rest of the APK does not come. The tool is ended before it asks for all the other builds.
#[test]
fn the_apk_is_given_up() {
    let pc = Pc::that(&[Comes::GivesUp(5_000, LOST)]);
    pc.has_the_game(&pc.gets());
    assert!(pc.minutes_between() == [1] && pc.meta.inside().others_asked <= 1, "{}", pc.meta.inside().others_asked);
    let why = "File server refused the transfer (HTTP 403). Sign in again, then resume.";
    let pc = Pc::that(&[Comes::GivesUp(5_000, why), Comes::GivesUp(0, why)]);
    assert!(pc.gets().sentence().starts_with("Meta has refused this") && pc.downloads() == 2);
    // Again and again: each log is another one, and counts once.
    let pc = Pc::that(&[Comes::GivesUp(1_000, LOST); 9]);
    let told = pc.gets();
    assert_eq!(pc.minutes_between(), [1, 5, 10, 15, 15], "{}", told.story());
}

/// No byte comes, and the tool does not end. After a quarter of a minute he sees that.
#[test]
fn it_hangs() {
    let pc = Pc::that(&[Comes::Hangs(1_500_000)]);
    let seen = Arc::new(Mutex::new(Vec::new()));
    for seconds in [38, 48] {
        let (events, seen) = (pc.events.clone(), seen.clone());
        pc.meta.clock.at(Duration::from_secs(seconds), move || seen.lock().unwrap().push(events.lock().unwrap().iter().any(|e| matches!(e, Event::Part { text, .. } if text.ends_with(", waiting for the connection")))));
    }
    let told = pc.gets();
    pc.has_the_game(&told);
    assert_eq!((pc.minutes_between(), &*seen.lock().unwrap()), (vec![20], &vec![false, true]));
}

/// Nobody touches the PC while the game comes, and it does not fall asleep. In a pause it may.
#[test]
fn the_pc_stays_awake() {
    let pc = Pc::that(&[Comes::Breaks(500_000, LOST), Comes::Breaks(500_000, "Meta is limiting requests")]);
    let seen = Arc::new(Mutex::new(Vec::new()));
    // The page is open; the first start; the connection is gone; the second start; the pause.
    for seconds in [10, 26, 60, 91, 600] {
        let seen = seen.clone();
        pc.meta.clock.at(Duration::from_secs(seconds), move || seen.lock().unwrap().push(Awake::is_there()));
    }
    pc.has_the_game(&pc.gets());
    assert_eq!((&*seen.lock().unwrap(), Awake::is_there()), (&vec![false, true, false, true, false], false), "{:?}", pc.meta.downloads());
}

/// The tool does not say who is signed in. Then nobody knows what must not be shown, and nothing of its words is.
#[test]
fn it_does_not_tell_the_names() {
    let pc = Pc::that(&[Comes::Breaks(0, "Made Up Name is not amused")]);
    pc.meta.inside().names_nobody = true;
    let told = pc.gets();
    assert!(told.all().contains("the name of an account could stand in it, so it isn't shown here") && !told.all().contains("amused"), "{}", told.story());
}

/// Somebody has ended it, or it has crashed. That is no answer of Meta's, and nothing is started by itself.
#[test]
fn it_dies() {
    let pc = Pc::that(&[Comes::Dies(1_500_000)]);
    let told = pc.gets();
    assert!(told.sentence().starts_with("The program that fetches the game has ended without a word. An antivirus may be in the way.") && again(&told) && pc.downloads() == 1);
}

/// What has come is not the game. It is deleted and fetched once more, and then it is enough.
#[test]
fn another_file_comes() {
    for n in [0, 1] {
        let pc = Pc::that(&[Comes::Other(n)]);
        let told = pc.gets(); // the bar does not go back: `judge` looks at that
        pc.has_the_game(&told);
        assert_eq!(pc.minutes_between(), [0]);
        // The percent do, as the words beside them: they say what is here.
        let (first, second): (Vec<_>, Vec<_>) = { let all = percent(&told); let n = all.iter().position(|(_, t, _)| t.ends_with("checking the files")).unwrap() + 1; (all[..n].to_vec(), all[n..].to_vec()) };
        assert!(second.iter().any(|(part, _, p)| *part == 1.0 && *p < 100) && second.last().is_some_and(|(part, _, p)| (*part, *p) == (1.0, 100)), "{second:?}");
        // And why there are fewer of them than a moment ago.
        assert!(first.iter().all(|(_, t, _)| !t.contains("once more")), "{first:?}");
        assert!(second.iter().all(|(_, t, _)| t.ends_with(", once more") || t.ends_with(", checking the files")), "{second:?}");
        assert!(told.all().contains("isn't the file that it should be"));

        let pc = Pc::that(&[Comes::Other(n); 3]);
        let told = pc.gets();
        assert_eq!((told.sentence(), again(&told), pc.downloads()), (words::NOT_THEIRS, true, 2));
        let left = crate::files::below(&pc.venture.game()).unwrap();
        assert!(left.len() == 1, "the other file may stay: {left:?}");
    }
    // It has been exchanged since the last time.
    let pc = Pc::new();
    let folder = pc.gets().result.unwrap();
    let data = crate::files::below(&folder).unwrap().into_iter().find(|f| f.ends_with("footlong.base.hdog")).unwrap();
    std::fs::write(folder.join(data), "something else").unwrap();
    let told = pc.gets();
    told.is_done();
    assert!(pc.meta.is_the_game(&folder) && pc.downloads() == 2);
}

/// He stops it, and comes back another day.
#[test]
fn he_stops_in_the_middle() {
    let pc = Pc::with(|m| m.speed = 100_000.0);
    let told = pc.gets_while(&[], &[Duration::from_secs(45)]);
    assert!(matches!(told.events.last(), Some(Event::Stopped { .. })));
    let here = pc.venture.here();
    assert!(here.bytes > 1_000_000 && here.bytes < here.all, "{here:?}");
    let told = pc.gets();
    told.is_done();
    assert_eq!(pc.meta.inside().came, here.all, "nothing has come twice");

    // While it waits for the connection, or for Meta, he can stop it as well.
    for comes in [Comes::Gone(1000, FOR_GOOD), Comes::Breaks(1000, LOST), Comes::Breaks(1000, "Meta is limiting requests")] {
        let pc = Pc::that(&[comes]);
        let told = pc.gets_while(&[], &[Duration::from_secs(50)]);
        assert!(matches!(told.events.last(), Some(Event::Stopped { .. })) && pc.meta.clock.now() < Duration::from_secs(52), "{}", told.story());
    }
}

/// What he reads when he has stopped it is what `job::run` puts behind "Stopped."
#[test]
fn how_it_stands_when_he_has_stopped_it() {
    for (seconds, should) in [(10, ""), (45, "2 of 3 MB stay on this PC for 14 days, so next time only the rest is downloaded. The key that Meta gave back is deleted, so you sign in once more the next time.")] {
        let pc = Pc::with(|m| m.speed = 100_000.0);
        let r = Report::quiet();
        let stops = r.clone();
        pc.meta.clock.at(Duration::from_secs(seconds), move || stops.stop());
        assert_eq!(pc.venture.get(&r), Err(Stop::Cancelled));
        assert_eq!((r.added(), r.standing()), (should.into(), None), "of the game and the save says something who knows them");
    }
}

// ---------------------------------------------------------------- nothing of the account stays

impl Pc {
    fn fetch(&self) -> PathBuf {
        Places::below(&self.folder.0).fetch()
    }

    /// The program crashes at this time, or somebody ends it, or the PC goes off: nobody puts anything away. Then it is opened again.
    fn crashes_at(&self, when: Duration) {
        let (r, copy) = (Report::quiet(), self.folder.0.join("as it was"));
        let (stops, fetch, to) = (r.clone(), self.fetch(), copy.clone());
        self.meta.clock.at(when, move || {
            for f in crate::files::below(&fetch).unwrap_or_default() {
                std::fs::create_dir_all(to.join(&f).parent().unwrap()).unwrap();
                std::fs::copy(fetch.join(&f), to.join(&f)).unwrap();
            }
            stops.stop();
        });
        assert_eq!(self.venture.get(&r), Err(Stop::Cancelled));
        let _ = std::fs::remove_dir_all(self.fetch());
        std::fs::rename(copy, self.fetch()).unwrap();
        self.meta.inside().link_is_ours = true;
    }

    fn is_opened(&self) {
        self.venture.begins();
        assert!(!self.meta.inside().link_is_ours, "the link goes back first of all");
        self.venture.is_quiet();
    }

    fn left(&self) -> Vec<PathBuf> {
        crate::files::below(&self.fetch()).unwrap_or_default().into_iter().filter(|f| !f.starts_with("game")).collect()
    }
}

/// The link, the account and all the rest are gone before anything else is done. What has come of the game stays.
#[test]
fn it_crashes_and_is_opened_again() {
    let pc = Pc::with(|m| m.speed = 100_000.0);
    pc.crashes_at(Duration::from_secs(45));
    assert!(pc.fetch().join("account/accounts/1/session.dpapi").exists());
    std::fs::write(pc.fetch().join("answer.part"), "MADEUPTOKEN").unwrap();
    std::fs::create_dir_all(pc.fetch().join("tool")).unwrap();
    std::fs::write(pc.fetch().join("tool/venture-cli.exe"), "").unwrap();
    let here = pc.venture.here();
    pc.is_opened();
    assert_eq!((pc.left(), pc.venture.here()), (vec![], here));
    assert!(here.bytes > 1_000_000);
    pc.gets().is_done();
    // When nothing is there nothing is made.
    pc.venture.is_used();
    pc.is_opened();
    assert!(!pc.fetch().exists());
}

/// Whoever wants to fetch something at once waits until that is done.
#[test]
fn he_is_quicker_than_the_cleaning() {
    let pc = Pc::with(|m| m.speed = 100_000.0);
    pc.crashes_at(Duration::from_secs(45));
    pc.venture.begins();
    pc.gets().is_done();
}

/// Something holds a file of the account, so the cleaning takes its time. He has pressed the button: he sees that something is being done, and he can stop it.
#[test]
fn he_stops_it_while_it_is_being_cleaned() {
    let pc = Pc::with(|m| m.speed = 100_000.0);
    pc.crashes_at(Duration::from_secs(45));
    let held = std::fs::OpenOptions::new().read(true).share_mode(1).open(pc.fetch().join("account/accounts/1/session.dpapi")).unwrap();
    pc.venture.begins();
    let heard = pc.events.clone();
    let r = Report::new(move |e| heard.lock().unwrap().push(e));
    let (stops, began) = (r.clone(), Instant::now());
    let presses = thread::spawn(move || {
        thread::sleep(Duration::from_millis(300));
        stops.stop();
    });
    assert_eq!(pc.venture.get(&r), Err(Stop::Cancelled));
    let took = began.elapsed();
    presses.join().unwrap();
    assert!(took < Duration::from_secs(1), "{took:?}");
    let events = pc.events.lock().unwrap();
    // The page says "Stopped here, at ..." with the last text, so none is left of what is over.
    assert!(matches!(events.iter().rfind(|e| matches!(e, Event::Part { .. })), Some(Event::Part { text, .. }) if text.is_empty()), "{events:?}");
    assert!(matches!(&events[0], Event::Step { id: "sign-in", .. }) && events.iter().any(|e| matches!(e, Event::Part { text, .. } if text == "Putting away what the last time has left")), "{events:?}");
    assert!(!r.added().is_empty() && !r.added().contains("deleted"), "{:?}", r.added());
    drop(held);
    pc.venture.is_quiet();
}

fn come_at(game: &Path, then: SystemTime) {
    for f in crate::files::below(game).unwrap() {
        std::fs::OpenOptions::new().write(true).open(game.join(f)).unwrap().set_modified(then).unwrap();
    }
}

/// What nobody has used for two weeks goes, and what is younger stays. Also what has come tomorrow: the clock was wrong then, or it is now.
#[test]
fn two_weeks_later() {
    let days = |n: u64| Duration::from_secs(n * 24 * 3600);
    for (then, stays) in [(SystemTime::now() - days(13), true), (SystemTime::now() - days(15), false), (SystemTime::now() + days(1), true), (SystemTime::now() + days(4000), true)] {
        let pc = Pc::with(|m| m.speed = 100_000.0);
        pc.gets_while(&[], &[Duration::from_secs(45)]);
        let (game, here) = (pc.venture.game(), pc.venture.here());
        come_at(&game, then);
        pc.is_opened();
        assert_eq!((game.exists(), pc.fetch().exists(), pc.venture.here().bytes), (stays, stays, if stays { here.bytes } else { 0 }), "{then:?}");
    }
}

/// Drive C is full, so he has moved the folder to another one, and has left a way there. That stays, whatever happens to what lies in it; and what else he has
/// there is his, whatever it is called and however old it is.
#[test]
fn the_folder_is_on_another_drive() {
    let (meta, folder) = (Meta::new(), Folder::new());
    let (way, other) = (Places::below(&folder.0).fetch(), folder.0.join("D"));
    std::fs::create_dir_all(way.parent().unwrap()).unwrap();
    let his: Vec<PathBuf> = ["account/2025.xlsx", "game/Half-Life 3/save.sav", "game.used", "his own/a letter", "tool/drill.txt"].map(|f| f.split('/').collect()).into();
    for f in &his {
        crate::files::write(&other.join(f), b"x").unwrap();
    }
    come_at(&other, SystemTime::now() - Duration::from_secs(20 * 24 * 3600));
    assert!(std::process::Command::new("cmd").args(["/c", "mklink", "/J"]).arg(&way).arg(&other).output().unwrap().status.success());
    meta.inside().starts = [Comes::Breaks(1_500_000, "something new")].into();
    let venture = meta.venture(&Places::below(&folder.0));
    let mut pc = Pc::of(meta, venture, folder);
    assert_eq!(pc.fetch(), way.join("h3vr2-coop-fetch"));
    pc.is_told(&[], &[]);
    let here = pc.venture.here();
    pc.is_opened_anew();
    assert!(here.bytes == 1_500_000 && pc.venture.here() == here && std::fs::symlink_metadata(&way).is_ok(), "{here:?} {:?}", pc.venture.here());
    pc.is_told(&[], &[]).is_done();
    pc.venture.is_used();
    assert!(std::fs::symlink_metadata(&way).is_ok());
    assert_eq!(crate::files::below(&other).unwrap(), his, "everything of ours is gone there, and nothing of his");
    // After two weeks what is there goes as well.
    pc.meta.inside().starts = [Comes::Breaks(1_500_000, "something new")].into();
    pc.is_told(&[], &[]);
    come_at(&pc.venture.game(), SystemTime::now() - Duration::from_secs(15 * 24 * 3600));
    pc.is_opened_anew();
    assert_eq!(crate::files::below(&other).unwrap(), his);
    assert!(!other.join("h3vr2-coop-fetch").exists());
}

/// The files have been used, and on one drive his folder has the same file under a second name. Somebody reads it here just now: it is not emptied, because that would
/// empty his as well. At the next start it goes, and not only after two weeks. But when it is needed once more before that, it is there, and stays.
#[test]
fn somebody_reads_the_game_when_it_goes() {
    for is_needed_again in [false, true] {
        let pc = Pc::new();
        let folder = pc.gets().is_done().result.clone().unwrap();
        let data = crate::files::below(&folder).unwrap().into_iter().find(|f| f.ends_with(crate::game::DATA_FILE)).unwrap();
        let (here, his) = (folder.join(&data), pc.folder.0.join("his.hdog"));
        std::fs::hard_link(&here, &his).unwrap();
        // As every fopen of C and open of Python does it.
        let held = std::fs::OpenOptions::new().read(true).share_mode(3).open(&here).unwrap();
        pc.venture.is_used();
        assert!(std::fs::metadata(&his).unwrap().len() == 3_000_000 && here.exists());
        assert_eq!(crate::files::below(&pc.fetch()).unwrap().len(), 2, "that one, and the note that nobody needs it");
        drop(held);
        if is_needed_again {
            pc.meta.inside().starts = [Comes::Breaks(0, "something new")].into();
            pc.is_told(&[], &[]);
        }
        pc.is_opened();
        assert_eq!((here.exists(), pc.fetch().exists()), (is_needed_again, is_needed_again));
        assert_eq!(std::fs::metadata(&his).unwrap().len(), 3_000_000);
    }
}

/// The tool is not there any more, or may not run. Then the folder goes without it.
#[test]
fn the_tool_cannot_help() {
    let pc = Pc::with(|m| m.starts = [Comes::Dies(1000)].into());
    pc.meta.inside().may_not_run_after = 2;
    let told = pc.gets();
    assert!(!told.done());
    assert_eq!(pc.left(), Vec::<PathBuf>::new());
}

/// Windows ends, or he has closed the window and it goes at once: from that moment on nothing is started, and nothing is left.
#[test]
fn the_program_ends_in_the_middle() {
    for seconds in [10, 22, 45] {
        let pc = Pc::with(|m| m.speed = 100_000.0);
        let (it, folder, meta) = (pc.venture.clone(), pc.fetch(), pc.meta.clone());
        pc.meta.clock.at(Duration::from_secs(seconds), move || {
            it.ends();
            // At this moment, and not when the work finds out: it may never get so far.
            assert!(!folder.join("account").exists() && !meta.inside().link_is_ours);
        });
        let asked = pc.gets();
        assert!(!asked.done() && pc.meta.clock.now() < Duration::from_secs(seconds + 2), "{}", asked.story());
        assert!(!pc.meta.inside().link_is_ours);
        assert_eq!(pc.left(), Vec::<PathBuf>::new());
    }
}

/// A link that takes its time to go back: a busy disk, or a program that hangs. It looks how long that costs the account.
struct SlowWay {
    account: PathBuf,
    /// The account has gone before this was through; and how soon this has begun.
    seen: Arc<Mutex<Option<(bool, Duration)>>>,
    began: Instant,
}

impl Way for SlowWay {
    fn can_be_had(&self) -> Result<(), No> {
        Ok(())
    }

    fn take(&self) -> Result<Box<dyn Held + '_>, No> {
        Err(No::Percent)
    }

    fn give_back(&self) -> io::Result<()> {
        Ok(())
    }

    fn close(&self) -> io::Result<()> {
        let began = self.began.elapsed();
        *self.seen.lock().unwrap() = Some((super::the_link::wait(4, || !self.account.exists()), began));
        Ok(())
    }
}

/// Windows gives a program that ends some five seconds. The link and the account do not wait for each other.
#[test]
fn neither_waits_for_the_other_at_the_end() {
    for is_held in [false, true] {
        let (meta, folder) = (Meta::new(), Folder::new());
        let fetch = Places::below(&folder.0).fetch();
        let (key, seen, mut parts) = (fetch.join("account/accounts/1/session.dpapi"), Arc::new(Mutex::new(None)), meta.parts(fetch.clone()));
        crate::files::write(&key, b"MADEUPSESSION").unwrap();
        parts.way = Box::new(SlowWay { account: fetch.join("account"), seen: seen.clone(), began: Instant::now() });
        let held = is_held.then(|| std::fs::OpenOptions::new().read(true).share_mode(1).open(&key).unwrap());
        Venture::new(fetch, parts).ends();
        let (is_gone, began) = seen.lock().unwrap().take().expect("the link goes back in any case");
        assert!(is_gone != is_held && began < Duration::from_secs(1), "{is_held}: {is_gone} {began:?}");
        drop(held);
    }
}

/// This program makes a mistake in the middle.
#[test]
fn a_mistake_of_ours() {
    let pc = Pc::new();
    pc.meta.clock.at(Duration::from_secs(25), || panic!("a mistake"));
    let r = Report::quiet();
    assert!(std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| pc.venture.get(&r))).is_err());
    assert!(pc.left().is_empty() && !pc.meta.inside().link_is_ours);
    pc.gets().is_done();
}

/// Somebody holds a file of it. He reads that it is still there, and at the end of the program it goes.
#[test]
fn somebody_holds_a_file_of_the_account() {
    let pc = Pc::new();
    let file = pc.fetch().join("account/accounts/1/session.dpapi");
    let held = Arc::new(Mutex::new(None));
    let (holds, name) = (held.clone(), file.clone());
    pc.meta.clock.at(Duration::from_secs(25), move || *holds.lock().unwrap() = Some(std::fs::OpenOptions::new().read(true).share_mode(3).open(name).unwrap()));
    let events = Arc::new(Mutex::new(Vec::new()));
    let heard = events.clone();
    assert!(pc.venture.get(&Report::new(move |e| heard.lock().unwrap().push(format!("{e:?}")))).is_ok());
    assert!(events.lock().unwrap().iter().any(|e| e.contains("Another program holds a file of the account")));
    assert_eq!((pc.left().len(), std::fs::read(&file).unwrap().len()), (1, 0), "the key itself is gone");
    // As long as that is there nobody is asked for anything new.
    std::fs::remove_dir_all(pc.venture.game()).unwrap();
    let asked = pc.asked().len();
    let Err(Stop::Say(says)) = pc.venture.get(&Report::quiet()) else { panic!() };
    assert!(says.starts_with("Another program holds a file that has to be deleted first: ") && pc.asked().len() == asked, "{says}");
    *held.lock().unwrap() = None;
    pc.venture.ends();
    assert_eq!(pc.left(), Vec::<PathBuf>::new());
}

/// Somebody holds the key, and lets nobody write into it. In large letters he must not read that it is deleted, in whatever way it ends.
#[test]
fn what_he_reads_when_the_key_is_still_there() {
    for how in ["stopped", "failed", "done"] {
        let pc = Pc::with(|m| {
            m.speed = 100_000.0;
            m.starts = if how == "failed" { [Comes::Breaks(500_000, "something new")].into() } else { [].into() };
        });
        let (key, held) = (pc.fetch().join("account/accounts/1/session.dpapi"), Arc::new(Mutex::new(None)));
        let (holds, name) = (held.clone(), key.clone());
        pc.meta.clock.at(Duration::from_secs(25), move || *holds.lock().unwrap() = Some(std::fs::OpenOptions::new().read(true).share_mode(1).open(name).unwrap()));
        let told = pc.is_told(&[], &[Duration::from_secs(45)][..usize::from(how == "stopped")]);
        assert_eq!(std::fs::read(&key).unwrap(), b"MADEUPSESSION", "it is there with everything in it");
        assert!(!told.all().contains("is deleted"), "{}", told.story());
        if how == "done" {
            // The last screen belongs to whoever has used the files. He asks for this.
            assert!(told.done() && pc.venture.what_is_left() == Some(words::STILL_THERE), "{}", told.story());
        } else {
            assert!(told.sentence().ends_with(words::STILL_THERE), "{}", told.sentence());
        }
        *held.lock().unwrap() = None;
        assert_eq!((pc.venture.what_is_left(), key.exists()), (None, false));
    }
}

/// He stops it while the files are being compared: then all of them are here.
#[test]
fn he_stops_it_when_everything_is_here() {
    let pc = Pc::new();
    let heard = pc.events.clone();
    let own: Arc<Mutex<Option<Report>>> = Arc::default();
    let stops = own.clone();
    let r = Report::new(move |e| {
        if matches!(&e, Event::Part { text, .. } if text == "3 of 3 MB, checking the files") {
            stops.lock().unwrap().as_ref().unwrap().stop();
        }
        heard.lock().unwrap().push(e);
    });
    *own.lock().unwrap() = Some(r.clone());
    assert_eq!(pc.venture.get(&r), Err(Stop::Cancelled), "{:?}", pc.events.lock().unwrap());
    assert_eq!(r.added(), "All of the game stays on this PC for 14 days, so next time nothing is downloaded. The key that Meta gave back is deleted.");
    *own.lock().unwrap() = None;
}

// ---------------------------------------------------------------- for whoever tries the window

/// Each of the states that the window can be brought into ends as it says.
#[test]
fn every_state_that_can_be_tried() {
    for state in STATES {
        let pc = Pc::new();
        pc.meta.becomes(state).unwrap();
        if state == "offline" {
            assert!(pc.gets().sentence().starts_with("This PC can't reach Meta."));
            pc.meta.clock.pause(minutes(10));
        }
        let told = pc.gets_while(&[minutes(11)][..usize::from(state == "slow-player")], &[]);
        let ends = match state {
            "good" | "slow-player" | "old-answer" | "pause-at-sign-in" | "breaks" | "offline" | "hangs" | "pause" | "given-up" => {
                told.is_done();
                continue;
            }
            "no-player" => words::NOTHING_CAME,
            "not-accepted" => "Meta didn't accept the sign-in",
            "blocked" => "Meta says that this account is blocked for a while",
            "refused" => "Meta has refused this",
            "breaks-for-good" => "The connection to Meta didn't come back.",
            "pause-for-good" => "Meta still wants us to wait, so leave it alone until tomorrow.",
            "not-handed-out" => "Meta doesn't hand out version 20261115D",
            "not-owned" => "Meta doesn't list this game",
            "unknown" => "Meta has answered something that this program doesn't know",
            "another-file" => words::NOT_THEIRS,
            "dies" => "The program that fetches the game has ended without a word.",
            "link-chosen" => words::ANOTHER_PROGRAM,
            "link-taken-back" => words::TAKEN_AWAY,
            _ => panic!("{state}"),
        };
        assert!(told.sentence().starts_with(ends), "{state}: {}", told.story());
    }
    assert!(Meta::new().becomes("something else").is_none());
}

/// In the window the files are as large as the real ones, so that he sees "1.1 of 2.4 GB". They take no room on the disk.
#[test]
fn as_large_as_the_real_one() {
    let (meta, folder) = (Meta::as_large_as_the_real_one(400.0), Folder::new());
    let venture = meta.venture(&Places::below(&folder.0));
    let pc = Pc::of(meta, venture, folder);
    let free = || crate::files::disk(&pc.folder.0).free.unwrap();
    let before = free();
    let told = pc.gets();
    told.is_done();
    assert!(before.saturating_sub(free()) < 1 << 30, "{} {}", before, free());
    assert!(told.events.iter().any(|e| matches!(e, Event::Part { text, .. } if text.ends_with(" of 2.4 GB"))), "{:?}", told.events);
    // The percent and the words are two ways to say one number. While he signs in there are none, and the last thing that he reads is 100.
    let (all, whole) = (percent(&told), pc.venture.here().all as f64 / (1u64 << 30) as f64);
    assert!(all.len() > 5 && all.last().unwrap().2 == 100, "{all:?}");
    for (_, text, p) in &all {
        let gb: f64 = text.split_once(" of ").unwrap().0.parse().unwrap();
        assert!((gb - whole * f64::from(*p) / 100.0).abs() < 0.05 + whole / 100.0 && (*p < 100 || text.starts_with("2.4 of 2.4 GB")), "{text}, {p} %");
    }
    assert!(told.events.iter().take_while(|e| !matches!(e, Event::Step { id: "fetch", .. })).all(|e| !matches!(e, Event::Part { percent: Some(_), .. })));
}

/// INSTALLER: the program itself, built with the feature "pretend". Its window opens beside the screen, and then Windows ends: every window of it hears that,
/// and nothing of an account is left when it is gone.
#[test]
#[ignore = "only with INSTALLER, the program built with the feature \"pretend\""]
fn windows_ends_while_the_window_is_open() {
    use windows_sys::Win32::Foundation::{HWND, LPARAM};
    use windows_sys::Win32::UI::WindowsAndMessaging::{EnumWindows, GetWindowThreadProcessId, SMTO_ABORTIFHUNG, SendMessageTimeoutW, WM_ENDSESSION, WM_QUERYENDSESSION};
    unsafe extern "system" fn each(window: HWND, all: LPARAM) -> i32 {
        let mut of = 0;
        unsafe {
            GetWindowThreadProcessId(window, &mut of);
            (*(all as *mut Vec<(u32, HWND)>)).push((of, window));
        }
        1
    }
    let exe = std::env::var_os("INSTALLER").expect("INSTALLER: the program, built with the feature \"pretend\"");
    let mut program = std::process::Command::new(exe).env("H3VR2_COOP_ASIDE", "1").env("H3VR2_COOP_PRETEND", "store").spawn().unwrap();
    std::thread::sleep(Duration::from_secs(5));
    let account = Places::below(&crate::pretend::apk::folder().join("PC")).fetch().join("account");
    crate::files::write(&account.join("accounts/1/session.dpapi"), b"MADEUPSESSION").unwrap();
    let mut all: Vec<(u32, HWND)> = Vec::new();
    unsafe { EnumWindows(Some(each), &raw mut all as LPARAM) };
    for (message, of_us) in [WM_QUERYENDSESSION, WM_ENDSESSION].into_iter().flat_map(|m| all.iter().filter(|(of, _)| *of == program.id()).map(move |w| (m, w.1))) {
        unsafe { SendMessageTimeoutW(of_us, message, usize::from(message == WM_ENDSESSION), 0, SMTO_ABORTIFHUNG, 5000, std::ptr::null_mut()) };
    }
    let ended = super::the_link::wait(5, || program.try_wait().unwrap().is_some());
    let _ = program.kill();
    assert!(ended && !account.exists());
}
