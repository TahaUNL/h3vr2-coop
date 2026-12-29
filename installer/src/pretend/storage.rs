//! The storage of the pretend headset: what lies in it, who has written it, and who may use it. That matters here, in both directions: what a cable writes into
//! the folder of the game belongs to the shell, and the game may not touch it; and what the game makes anew the shell may only read when it gets the group of
//! the folder in which it lies. The game's own folders hand theirs on (drwxrws---, ext_data_rw). One that the shell has made does that only when it has the bit
//! for it. Seen on a real headset.

use sha2::{Digest, Sha256};
use std::collections::BTreeMap;
use std::sync::{Arc, OnceLock};

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Owner {
    Shell,
    Game,
    System,
}

/// The group that a file belongs to.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Group {
    /// That of whoever has made it, and nobody else is in it.
    Own,
    /// ext_data_rw or ext_obb_rw: adb's shell is in both of them.
    Shared,
}

/// A folder with this bit hands its group on to everything that is made in it, and to the folders in it the bit as well.
pub const HANDS_ON: u32 = 0o2000;
/// Everything elsewhere is there for everybody who may use the storage at all.
const WITH_OWNERS: &str = "/sdcard/Android/";

/// A file. It can be larger than what is really there of it: the rest are zeros, and take no room.
#[derive(Clone, Debug)]
pub struct Stored {
    pub bytes: Arc<Vec<u8>>,
    pub size: u64,
    pub owner: Owner,
    /// It is given when the file is made: `Storage::write`.
    pub group: Group,
    pub mode: u32,
    /// Somebody has asked for its SHA-256 since it was written.
    pub compared: bool,
    /// It would still be there if the headset lost its power now.
    pub on_the_disk: bool,
    sha256: Arc<OnceLock<String>>,
}

/// An empty one of the game.
impl Default for Stored {
    fn default() -> Self {
        Stored::new(Arc::default(), 0, Owner::Game, 0o660)
    }
}

impl Stored {
    pub fn new(bytes: Arc<Vec<u8>>, size: u64, owner: Owner, mode: u32) -> Self {
        Stored { bytes, size, owner, group: Group::Own, mode, compared: false, on_the_disk: false, sha256: Arc::default() }
    }

    pub fn sha256(&self) -> &str {
        self.sha256.get_or_init(|| {
            let mut sha = Sha256::new();
            sha.update(&self.bytes[..self.bytes.len().min(self.size as usize)]);
            let (zeros, mut rest) = (vec![0; 1 << 20], self.size.saturating_sub(self.bytes.len() as u64));
            while rest > 0 {
                let n = rest.min(zeros.len() as u64);
                sha.update(&zeros[..n as usize]);
                rest -= n;
            }
            crate::files::hex(&sha.finalize())
        })
    }

    /// The first half of it.
    pub fn half(&self) -> Self {
        Stored::new(self.bytes.clone(), self.size / 2, self.owner, self.mode)
    }

    /// With one other bit.
    pub fn spoiled(&self) -> Self {
        let mut bytes = self.bytes.to_vec();
        match bytes.len() / 2 {
            0 => bytes.push(1),
            middle => bytes[middle] ^= 1,
        }
        Stored::new(Arc::new(bytes), self.size.max(1), self.owner, self.mode)
    }
}

#[derive(Clone, Default)]
pub struct Storage {
    files: BTreeMap<String, Stored>,
    folders: BTreeMap<String, (Owner, Group, u32)>,
}

pub fn parent(path: &str) -> &str {
    path.rsplit_once('/').map_or("", |(p, _)| p)
}

fn is_below(path: &str, folder: &str) -> bool {
    path.strip_prefix(folder).is_some_and(|rest| rest.starts_with('/'))
}

impl Storage {
    pub fn file(&self, path: &str) -> Option<&Stored> {
        self.files.get(path)
    }

    pub fn file_mut(&mut self, path: &str) -> Option<&mut Stored> {
        self.files.get_mut(path)
    }

    pub fn all_is_on_the_disk(&mut self) {
        self.files.values_mut().for_each(|f| f.on_the_disk = true);
    }

    pub fn is_folder(&self, path: &str) -> bool {
        self.folders.contains_key(path)
    }

    pub fn exists(&self, path: &str) -> bool {
        self.files.contains_key(path) || self.is_folder(path)
    }

    /// Who has made this file or folder, and who may use it.
    pub fn rights(&self, path: &str) -> Option<(Owner, Group, u32)> {
        self.files.get(path).map(|f| (f.owner, f.group, f.mode)).or_else(|| self.folders.get(path).copied())
    }

    /// May adb's shell do this with it: 4 is to read, 2 to write, 1 to go into a folder? For that it has to get there first.
    pub fn the_shell_may(&self, path: &str, needed: u32) -> bool {
        let may = |path: &str, needed: u32| {
            self.rights(path).filter(|_| path.starts_with(WITH_OWNERS)).is_none_or(|(owner, group, mode)| {
                let mine = if owner == Owner::Shell { mode >> 6 } else if group == Group::Shared { mode >> 3 } else { mode };
                mine & needed == needed
            })
        };
        may(path, needed) && std::iter::successors(Some(parent(path)), |p| Some(parent(p))).take_while(|p| !p.is_empty()).all(|p| may(p, 1))
    }

    /// The folders below this one, and itself, into which the shell can't look. Of those inside of another one nobody hears.
    pub fn closed_below(&self, path: &str) -> Vec<String> {
        let closed = |p: &str| !self.the_shell_may(p, 5);
        self.folders_below(path).into_iter().filter(|p| closed(p) && (p == path || !closed(parent(p)))).collect()
    }

    pub fn set_mode(&mut self, path: &str, mode: u32) {
        if let Some(f) = self.files.get_mut(path) {
            f.mode = mode;
        } else if let Some(f) = self.folders.get_mut(path) {
            f.2 = mode;
        }
    }

    /// All files below a folder, or the file of this name.
    pub fn below(&self, path: &str) -> Vec<String> {
        self.files.keys().filter(|p| *p == path || is_below(p, path)).cloned().collect()
    }

    /// All folders below a folder, and itself.
    pub fn folders_below(&self, path: &str) -> Vec<String> {
        self.folders.keys().filter(|p| *p == path || is_below(p, path)).cloned().collect()
    }

    /// The names that stand directly in this folder.
    pub fn names_in(&self, folder: &str) -> Vec<String> {
        let mut names: Vec<String> = self.files.keys().chain(self.folders.keys()).filter(|p| parent(p) == folder).map(|p| p[folder.len() + 1..].into()).collect();
        names.sort();
        names
    }

    pub fn make_folder(&mut self, path: &str, owner: Owner) {
        if !path.is_empty() && !self.is_folder(path) {
            self.make_folder(parent(path), owner);
            let (group, hands_on) = self.group_in(parent(path));
            self.folders.insert(path.into(), (owner, group, (if owner == Owner::Game { 0o770 } else { 0o755 }) | hands_on));
        }
    }

    /// What is made in this folder gets this group, and a folder this bit.
    fn group_in(&self, folder: &str) -> (Group, u32) {
        self.folders.get(folder).filter(|(_, _, mode)| mode & HANDS_ON != 0).map_or((Group::Own, 0), |(_, group, _)| (*group, HANDS_ON))
    }

    /// The folder in which Android has the folders of all apps.
    pub fn make_folder_of_the_apps(&mut self, path: &str) {
        self.make_folder(path, Owner::System);
        self.folders.insert(path.into(), (Owner::System, Group::Shared, 0o771 | HANDS_ON));
    }

    /// Makes it anew, also when there is one.
    pub fn write(&mut self, path: &str, file: Stored) {
        self.make_folder(parent(path), file.owner);
        let (group, _) = self.group_in(parent(path));
        self.files.insert(path.into(), Stored { group, ..file });
    }

    /// The same by somebody who only opens what is there: then it stays whose it was.
    pub fn write_into(&mut self, path: &str, file: Stored) {
        match self.files.get(path).map(|f| (f.owner, f.group, f.mode)) {
            Some((owner, group, mode)) => _ = self.files.insert(path.into(), Stored { owner, group, mode, ..file }),
            None => self.write(path, file),
        }
    }

    pub fn remove(&mut self, path: &str) {
        self.files.retain(|p, _| p != path && !is_below(p, path));
        self.folders.retain(|p, _| p != path && !is_below(p, path));
    }

    pub fn rename(&mut self, from: &str, to: &str) {
        self.make_folder(parent(to), Owner::Shell);
        let new = |p: &str| if p == from { to.to_string() } else { format!("{to}{}", &p[from.len()..]) };
        for p in self.below(from) {
            let f = self.files.remove(&p).unwrap();
            self.files.insert(new(&p), f);
        }
        for p in self.folders.keys().filter(|p| *p == from || is_below(p, from)).cloned().collect::<Vec<_>>() {
            let f = self.folders.remove(&p).unwrap();
            self.folders.insert(new(&p), f);
        }
    }

    pub fn used(&self) -> u64 {
        self.files.values().map(|f| f.size).sum()
    }

    /// What is in the files below a folder, by their names below it.
    pub fn contents(&self, folder: &str) -> BTreeMap<String, String> {
        self.files.iter().filter(|(p, _)| is_below(p, folder)).map(|(p, f)| (p[folder.len() + 1..].to_string(), f.sha256().to_string())).collect()
    }
}
