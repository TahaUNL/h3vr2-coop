//! What the work needs around it: the folders of this PC, the cable to the headset, and what it takes for genuine. In the tests, and in a program that is
//! built to be tried, another one takes its place (src/pretend).

use crate::adb::GoogleAdb;
use crate::files::{self, Disk};
use crate::game;
use crate::headset::Cable;
use crate::look::{Known, Seen};
use crate::own_log::OwnLog;
use crate::places::Places;
use crate::release::GitHub;
use crate::source::{Fetches, Right};
use crate::system;
use crate::tailscale::Tailscale;
use crate::update::Own;
use std::path::Path;
use std::sync::{Arc, Mutex};

pub struct Setup {
    pub places: Places,
    pub cable: Cable,
    pub log: Arc<OwnLog>,
    /// The certificate that the store's copy of the game has to carry, by its SHA-256.
    pub maker: String,
    /// The two files of the version that the mod needs.
    pub right: Right,
    /// Whoever can get that version onto this PC. None: this program can't, and it takes it out of a folder.
    pub fetches: Option<Arc<dyn Fetches>>,
    pub tailscale: Arc<Tailscale>,
    /// Where newer versions of this program come from.
    pub github: Arc<GitHub>,
    pub own: Own,
    /// The drive on which this folder is or will be.
    pub disk: fn(&Path) -> Disk,
    /// The languages of this PC, as Windows names them. Asked each time: he can have added one a moment ago, to write his name.
    pub languages: Box<dyn Fn() -> Vec<String> + Send + Sync>,
    /// What has been found out about the headset since the program was opened.
    pub known: Mutex<Known>,
    /// What the page has seen last, or what the last work has left there. None: nobody knows it.
    pub seen: Mutex<Option<Seen>>,
    /// For the files he has shown the store's copy since the program was opened, and the right version was about to come: with his coop.cfg, when that was on the headset. So it goes
    /// on without the headset and without his folder when it breaks off.
    pub shown: Mutex<Option<Option<Vec<u8>>>>,
    #[cfg(feature = "venture")]
    pub venture: Arc<crate::venture::Venture>,
}

impl Setup {
    pub fn real() -> Self {
        let places = Places::of_this_pc();
        #[cfg(feature = "venture")]
        let venture = Arc::new(crate::venture::Venture::real(&places));
        Setup {
            cable: Cable::new(Box::new(GoogleAdb::new(places.adb())), places.passing()),
            tailscale: Arc::new(Tailscale::real(places.passing())),
            github: Arc::new(GitHub::real(places.passing())),
            own: Own::new(std::env::current_exe().unwrap_or_default()),
            log: Default::default(),
            known: Mutex::new(Known::on(&places)),
            seen: Default::default(),
            shown: Default::default(),
            places,
            maker: game::MAKER.into(),
            right: Right::real(),
            #[cfg(feature = "venture")]
            fetches: Some(venture.clone()),
            #[cfg(not(feature = "venture"))]
            fetches: None,
            disk: files::disk,
            languages: Box::new(system::languages),
            #[cfg(feature = "venture")]
            venture,
        }
    }
}
