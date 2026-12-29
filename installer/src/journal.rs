//! What is being done to the headset, written down on the headset itself, just before the game is taken away. Whoever opens this program on any PC with a
//! headset that has one can finish it: everything that is needed for that lies there as well, compared. Without a journal nothing has been taken away.

use crate::headset::Headset;
use crate::paths::{DATA_BEING_SENT, DATA_COPY, JOURNAL};
use crate::report::{Report, Stop};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;

#[derive(Serialize, Deserialize, Clone, Copy, PartialEq, Debug)]
#[serde(rename_all = "lowercase")]
pub enum What {
    /// The store's copy goes, the modded one comes.
    Install,
    /// The modded copy goes, the store's one comes, and with it the save.
    Restore,
}

/// A file of the game's data, as it was before.
#[derive(Serialize, Deserialize, Clone, PartialEq, Debug)]
pub struct DataFile {
    /// Its path below the folder of the data.
    pub name: String,
    pub size: u64,
    pub sha256: String,
}

/// A save that comes back.
#[derive(Serialize, Deserialize, Clone, PartialEq, Debug)]
pub struct Kept {
    /// Its name: on the headset, and with blanks for lines also on the PC that has copied it.
    pub id: String,
    /// Its files and the SHA-256 of each. None of them: nobody knows it any more.
    pub files: BTreeMap<String, String>,
}

#[derive(Serialize, Deserialize, Clone, PartialEq, Debug)]
pub struct Journal {
    pub what: What,
    /// Where the APK of the copy lay that has to go. Each installation has another place, so this one is there only as long as nothing has been taken away.
    /// Empty: everything has been exchanged.
    pub was: String,
    /// The build of that copy.
    pub build: Option<u32>,
    /// The APK that comes: where it lies on the headset, and its SHA-256. None: he gets the game from his library.
    pub apk: Option<(String, String)>,
    /// The save that comes back. None: there was none.
    pub save: Option<Kept>,
    /// That is not the one that was in the game, but one from before: nowhere else on the headset is a copy of it.
    #[serde(default)]
    pub save_is_an_earlier_one: bool,
    /// The data that come back. None of them when the store brings its own.
    pub data: Vec<DataFile>,
    /// The copy that has to go was never finished itself: its data can be missing, or its save. So it is not enough that it is still there.
    #[serde(default)]
    pub was_unfinished: bool,
    /// This save is on its way into the original game, and the player has said that he wants it. These files were in the game until then, each with its SHA-256. So
    /// whoever goes on knows what is a part of the one or of the other, and that nobody has played with that.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub gives_way: Option<BTreeMap<String, String>>,
    /// On the way back he has taken the save that is in the game, and another one lies aside for the version that comes (`SAVE_NEWER`). That one is not offered to him any
    /// more; but only when this game has gone. Before that he can still stop, and then it has to be there as if nobody had asked.
    #[serde(default, skip_serializing_if = "std::ops::Not::not")]
    pub the_other_is_settled: bool,
}

impl Journal {
    /// None: this is no journal. It can be empty, or full of zeros, when the headset has lost its power.
    pub fn read(text: &str) -> Result<Option<Journal>, Stop> {
        let Ok(it) = serde_json::from_str::<serde_json::Value>(text) else { return Ok(None) };
        serde_json::from_value(it).map(Some).map_err(|_| Stop::last("This headset has an unfinished installation by a newer version of this program. Get that one and open it."))
    }

    /// Nothing is taken away before it is on the disk of the headset, and everything that it speaks of with it.
    pub fn write(&self, h: &Headset, r: &Report) -> Result<(), Stop> {
        h.put(&[(self.text().as_bytes(), JOURNAL)], &mut r.no_meter())?;
        h.shell("sync").map(|_| ())
    }

    /// The same, and with it the data that have been sent from the PC get the name by which it knows them. Before that nobody would know what they are.
    /// Nobody stops it in the middle of that: he would read that nothing has changed, and it could have been written.
    pub fn write_with_the_data(&self, h: &Headset, r: &Report) -> Result<(), Stop> {
        let r = r.putting_away();
        let h = h.telling(r.clone());
        h.put_and_rename(&[(self.text().as_bytes(), JOURNAL)], (DATA_BEING_SENT, DATA_COPY), &mut r.no_meter())?;
        h.shell("sync").map(|_| ())
    }

    fn text(&self) -> String {
        serde_json::to_string_pretty(self).expect("nothing in it can fail")
    }

    /// The original game is there, or he gets it himself. Only this save has still to be put into it.
    pub fn only_the_save(save: Kept) -> Self {
        Journal { what: What::Restore, was: String::new(), build: None, apk: None, save: Some(save), save_is_an_earlier_one: true, data: Vec::new(), was_unfinished: false, gives_way: None, the_other_is_settled: false }
    }

    /// The original game is back. What is still missing is the save in it.
    pub fn only_the_save_is_left(&self) -> bool {
        self.what == What::Restore && self.save.is_some() && self.was.is_empty() && self.apk.is_none() && self.data.is_empty()
    }

    pub fn data_size(&self) -> u64 {
        self.data.iter().map(|f| f.size).sum()
    }
}
