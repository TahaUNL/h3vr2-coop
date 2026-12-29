//! The version of the game that the mod needs, when the headset does not have it: out of a folder on this PC, or from somebody who can fetch it. Either way these
//! are two files, the APK and the data, and only exactly these two are taken. "Create files only" asks for the second way itself (create.rs).

use crate::files::{self, sha256_of};
use crate::folder;
use crate::game::{APK_SHA256, APK_SIZE, DATA_FILE, DATA_SHA256, DATA_SIZE, VERSION};
use crate::job::Job;
use crate::report::{Report, Step, Stop};
use crate::setup::Setup;
use std::fs;
use std::path::{Path, PathBuf};

const FIND: Step = Step("find", "Check the game's files", 10.0);

pub const STAYS: &str = "What was downloaded stays on this PC.";

/// A file that has to be exactly this one.
#[derive(Clone, Debug)]
pub struct Exact {
    pub sha256: String,
    pub size: u64,
}

/// The two files of the version that the mod needs.
#[derive(Clone, Debug)]
pub struct Right {
    pub apk: Exact,
    pub data: Exact,
}

impl Right {
    pub fn real() -> Self {
        let exact = |sha256: &str, size| Exact { sha256: sha256.into(), size };
        Right { apk: exact(APK_SHA256, APK_SIZE), data: exact(DATA_SHA256, DATA_SIZE) }
    }
}

/// Somebody who can get these two files onto this PC, and asks the player for whatever that takes.
pub trait Fetches: Send + Sync {
    fn steps(&self) -> Vec<Step>;
    /// How much of it is on this PC, for the page: "1.4 of 2.5 GB are on this PC already." Empty: nothing.
    fn here(&self) -> String;
    /// Both files are here, and nobody has to be asked for them.
    fn is_here(&self) -> bool;
    /// Goes through these steps, one after the other. Returns the folder in which the two files are, whole and as the makers have made them.
    fn get(&self, r: &Report) -> Result<PathBuf, Stop>;
    /// What of it stays on this PC when he closes the window now, and what does not. Empty: there is nothing yet.
    fn stays(&self) -> String;
    /// Nobody needs them any more. Returns what he has to know when not everything could be put away.
    fn is_done(&self) -> Option<String>;
}

pub enum Source<'a> {
    Folder(&'a Path),
    Fetched(&'a dyn Fetches),
}

/// The two files, on this PC. A modded copy is made of the APK, so it is in the memory; the data stay where they are.
pub struct Files {
    pub apk: Vec<u8>,
    pub data: PathBuf,
}

impl<'a> Source<'a> {
    /// What the job says. What has been fetched already comes first: nobody has to do anything for it. None: it says nothing.
    pub fn of(setup: &'a Setup, job: &'a Job) -> Option<Self> {
        let fetches = setup.fetches.as_deref();
        match (fetches.filter(|f| job.meta || f.is_here()), &job.folder) {
            (Some(fetches), _) => Some(Source::Fetched(fetches)),
            (None, Some(folder)) => Some(Source::Folder(Path::new(folder))),
            (None, None) => None,
        }
    }

    pub fn steps(&self) -> Vec<Step> {
        match self {
            Source::Folder(_) => vec![FIND],
            Source::Fetched(fetches) => fetches.steps(),
        }
    }

    /// It can take an hour, and so nobody should hear only after it what he would have liked to know before.
    pub fn takes_long(&self) -> bool {
        matches!(self, Source::Fetched(fetches) if !fetches.is_here())
    }

    /// Stands behind the sentence with which the work has ended when it has not come to its end.
    pub fn stays(&self) -> &'static str {
        if let Source::Fetched(_) = self { STAYS } else { "" }
    }

    pub fn get(&self, setup: &Setup, job: &Job, r: &Report) -> Result<Files, Stop> {
        let right = &setup.right;
        let in_folder = |folder: &Path| {
            let found = folder::exact(folder, Path::new(job.target.trim()), &setup.maker, right).map_err(Stop::Final)?;
            let apk = fs::read(&found.apk).map_err(|e| r.no(e, &found.apk))?;
            if sha256_of(&apk) == right.apk.sha256 { Ok((apk, found)) } else { Err(Stop::Say(format!("This file has just been changed: {}. Try again.", found.apk.display()))) }
        };
        match self {
            Source::Fetched(fetches) => {
                let (apk, mut found) = in_folder(&fetches.get(r)?)?;
                Ok(Files { apk, data: found.data.swap_remove(0) })
            }
            Source::Folder(folder) => {
                r.step("find", "Checking the game's files")?;
                let (apk, found) = in_folder(folder)?;
                r.line(format!("APK: {}", found.apk.display()));
                let mut meter = r.meter(right.data.size * found.data.len() as u64);
                for data in found.data {
                    r.line(format!("Data: {}", data.display()));
                    if files::sha256(&data, &mut |n| meter.add(n)).map_err(|e| r.no(e, &data))? == right.data.sha256 {
                        r.end(format!("Version {VERSION} is in {}, and it is genuine: 2 files, checked", folder.display()));
                        return Ok(Files { apk, data });
                    }
                }
                Err(Stop::last(format!("The game's data in this folder ({DATA_FILE}) isn't as the game's makers have made it, so it isn't used. Choose another folder.")))
            }
        }
    }
}
