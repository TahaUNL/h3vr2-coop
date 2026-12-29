//! What the player does with the pretend headset on his head, and what the game does when he opens it: with the mod's own half of putting a save back.

use super::shell::identity_of;
use super::storage::{Owner, Stored, parent};
use super::{Connected, Inside, Pretend, apk};
use crate::apk::archive::Archive;
use crate::files::sha256_of;
use crate::game::{BUILD, DATA_FILE, PACKAGE};
use crate::paths::{DATA, FILES, LIBRARY, LOADER, MOD, OFF, PUT_BACK, WAITING_SAVE};
use crate::parts;
use crate::source::{Exact, Right};
use std::collections::BTreeMap;
use std::sync::Arc;

/// Something that he does while the program waits for him.
#[derive(Clone, Debug, PartialEq)]
pub enum Deed {
    Nothing,
    /// Opens the game.
    Open,
    /// Quits it from its own menu.
    Quit,
    /// Installs the game from his library.
    Install,
    /// Meta's cloud puts an older save into it.
    CloudSave,
    /// Puts the cable in again.
    PlugIn,
}

/// How a start of the game has gone.
#[derive(Clone, PartialEq, Debug)]
pub enum Start {
    NotInstalled,
    BlackScreen(String),
    /// With so many files of a save. None: it has begun a new one.
    Plays { save: Option<usize>, the_mod: Option<String> },
}

impl Start {
    pub fn with_a_save(&self) -> bool {
        matches!(self, Start::Plays { save: Some(_), .. })
    }
}

/// The two files of the version that the mod needs, as the pretend makers have made them.
pub fn right() -> Right {
    let exact = |bytes: &[u8]| Exact { sha256: sha256_of(bytes), size: bytes.len() as u64 };
    Right { apk: exact(&apk::store(BUILD)), data: exact(&data_of(BUILD)) }
}

/// In the window the big file is as large as the real one: these bytes, and behind them zeros. The SHA-256 of all that.
#[cfg(any(feature = "venture", feature = "pretend"))]
pub const FIRST_BYTES: &[u8] = b"the first bytes of the data";
#[cfg(any(feature = "venture", feature = "pretend"))]
pub const SHA256_OF_LARGE_DATA: &str = "9955dbb2a2d726c61a41c6db1b39b3dab644e48e8a1b59b88d6d932d76ebcda5";

/// The big file of the data of this build. Each build has another one, and of another size, as with the real ones.
pub fn data_of(build: u32) -> Vec<u8> {
    let seed = if build == BUILD { 0 } else { build };
    (0..(if build == BUILD { 200_000u32 } else { 150_000 + build % 1000 * 100 })).map(|i| (seed.wrapping_add(i).wrapping_mul(2654435761) >> 11) as u8).collect()
}

fn of_the_game(bytes: impl Into<Vec<u8>>) -> Stored {
    let bytes = bytes.into();
    let size = bytes.len() as u64;
    Stored::new(Arc::new(bytes), size, Owner::Game, 0o660)
}

/// A file as the game writes it: a number that says in which way it is saved, and what is in it, packed. `things`: how many it has, and in which way those are
/// saved.
pub fn saved(way: u32, words: &str, things: &[u32]) -> Vec<u8> {
    let things: Vec<_> = things.iter().map(|n| serde_json::json!({ "State": { "Version": n, "Name": words } })).collect();
    packed(&serde_json::json!({ "Version": way, "Data": { "Words": words, "Things": [{ "contents": things }] } }))
}

/// In the vault a file has no number of its own.
pub fn in_the_vault(words: &str, thing: u32) -> Vec<u8> {
    packed(&serde_json::json!({ "Name": words, "Objects": [{ "State": { "Version": thing } }] }))
}

pub(super) fn packed(all: &serde_json::Value) -> Vec<u8> {
    let mut gz = flate2::write::GzEncoder::new(Vec::new(), flate2::Compression::fast());
    std::io::Write::write_all(&mut gz, all.to_string().as_bytes()).and_then(|_| gz.finish()).unwrap()
}

/// In which way this file is saved. What is no such file is as old as anything can be.
fn way_of(file: &[u8]) -> u64 {
    let mut text = String::new();
    let read = std::io::Read::read_to_string(&mut flate2::read::GzDecoder::new(file), &mut text);
    read.ok().and_then(|_| serde_json::from_str::<serde_json::Value>(&text).ok()?["Version"].as_u64()).unwrap_or(0)
}

/// What he has after some evenings: three profiles, and in the vault names of his own.
pub fn a_save() -> BTreeMap<String, Vec<u8>> {
    let mut all = BTreeMap::new();
    for profile in 0..3 {
        for part in ["Cosmetics", "Flags", "HubItemsAutosave", "Inventory", "PlayerHubState", "PlayStats", "Settings", "WorkOrders"] {
            all.insert(format!("SaveData/Profile{profile}/footlong.base/{part}.json.gz"), saved(0, &format!("the player's own {profile} {part}"), &[0, 0]));
        }
    }
    for name in ["Objects/My AK 5.45", "Objects/Keleş it's mine", "Loadouts/oda 1 (yeni) $x", "Scenes/100% & [test]"] {
        all.insert(format!("Vault/{name}.json.gz"), in_the_vault(&format!("vault {name}"), 0));
    }
    all
}

impl Pretend {
    pub fn does(&self, deed: Deed) {
        match deed {
            Deed::Nothing => {}
            Deed::Open => _ = self.opens_the_game(),
            Deed::Quit => self.inside().quits(),
            Deed::PlugIn => {
                let mut inside = self.inside();
                (inside.cable_is_out, inside.connected) = (false, Connected::Headset);
            }
            Deed::Install => {
                let build = self.inside().in_the_store;
                self.installs_from_the_store(build)
            }
            Deed::CloudSave => self.inside().saves(&BTreeMap::from([("SaveData/Profile0/footlong.base/Old.json.gz".into(), b"an older one".to_vec())])),
        }
    }

    /// The program waits for him: he quits the game, or gets it and opens it once. Unless this story has something else for him to do.
    pub fn does_what_is_wanted(&self) {
        let mut inside = self.inside();
        if inside.deeds.is_empty() {
            let deeds: &[Deed] = match (inside.game_runs, inside.apk_of(PACKAGE).is_some()) {
                _ if inside.cable_is_out || inside.connected == Connected::Nothing => &[Deed::Nothing, Deed::PlugIn],
                (true, _) => &[Deed::Nothing, Deed::Quit],
                (false, true) => &[Deed::Nothing, Deed::Open, Deed::Quit],
                (false, false) => &[Deed::Nothing, Deed::Install, Deed::Open, Deed::Quit],
            };
            inside.deeds.extend(deeds.iter().cloned());
        }
    }

    /// From his library: APK and data as the store has them.
    pub fn installs_from_the_store(&self, build: u32) {
        let data = data_of(build);
        let size = data.len() as u64;
        self.installs_with_data(build, vec![(DATA_FILE, Arc::new(data), size), ("update files/it's 1 (new).hdog", Arc::new(vec![7; 7000]), 7000)]);
    }

    pub fn installs_with_data(&self, build: u32, data: Vec<(&str, Arc<Vec<u8>>, u64)>) {
        let apk = apk::store(build);
        let size = apk.len() as u64;
        let mut inside = self.inside();
        inside.lose_the_game();
        inside.lay_apk(PACKAGE, Stored::new(Arc::new(apk), size, Owner::System, 0o644));
        let files: Vec<(&str, Stored)> = data.into_iter().map(|(name, bytes, size)| (name, Stored::new(bytes, size, Owner::System, 0o644))).collect();
        inside.right_data.insert(build, files.iter().map(|(name, file)| (name.to_string(), file.sha256().into())).collect());
        for (name, file) in files {
            inside.storage.write(&format!("{DATA}/{name}"), file);
        }
    }

    /// He opens it, waits for its menu, and is in it then.
    pub fn opens_the_game(&self) -> Start {
        let mut inside = self.inside();
        let come = inside.start();
        inside.game_runs = matches!(come, Start::Plays { .. });
        if inside.game_runs {
            let its_save = format!("{FILES}/SaveData");
            inside.has_read = inside.storage.below(&its_save).into_iter().map(|p| (p.clone(), inside.storage.file(&p).unwrap().clone())).collect();
        }
        come
    }

    pub fn opens_and_quits(&self) -> Start {
        let come = self.opens_the_game();
        self.inside().quits();
        come
    }

    /// He plays for a while, and his progress is another one then.
    pub fn plays(&self) -> Start {
        let come = self.opens_and_quits();
        let mut inside = self.inside();
        if matches!(come, Start::Plays { .. }) {
            let n = inside.calls.len();
            inside.writes("SaveData/Profile0/footlong.base/PlayStats.json.gz", &saved(0, &format!("played after call {n}"), &[]));
        }
        come
    }
}

impl Inside {
    /// From its own menu: then it saves, and that is what it had read when it was opened, whatever lies there by now.
    fn quits(&mut self) {
        self.game_runs = false;
        for (path, file) in std::mem::take(&mut self.has_read) {
            self.storage.write_into(&path, Stored::new(file.bytes, file.size, Owner::Game, 0o660));
        }
    }

    /// Another copy of the game is there, wherever he has got it.
    pub fn lay(&mut self, apk: Vec<u8>) {
        let size = apk.len() as u64;
        self.lay_apk(PACKAGE, Stored::new(Arc::new(apk), size, Owner::System, 0o644));
    }

    /// He has Tailscale already, wherever he has got it.
    pub fn lays_tailscale(&mut self, apk: Vec<u8>) {
        let size = apk.len() as u64;
        self.lay_apk(crate::tailscale::PACKAGE, Stored::new(Arc::new(apk), size, Owner::System, 0o644));
    }

    /// Lays a file there that this story needs.
    pub fn puts(&mut self, path: &str, bytes: &[u8]) {
        self.storage.write(path, Stored::new(Arc::new(bytes.to_vec()), bytes.len() as u64, Owner::Shell, 0o666));
    }

    /// As if this program had done it: then it is looked at, and so the looking itself is tested.
    #[cfg(test)]
    pub fn uninstalled_by_somebody(&mut self) {
        self.watch_the_uninstall();
    }

    /// In the headset's own menu.
    pub fn takes_the_game_away(&mut self) {
        self.lose_the_game();
    }

    /// What the game itself has written, in the place of what was there.
    pub fn saves(&mut self, files: &BTreeMap<String, Vec<u8>>) {
        self.storage.make_folder(FILES, Owner::Game);
        for part in ["SaveData", "Vault"] {
            self.storage.remove(&format!("{FILES}/{part}"));
        }
        for (name, bytes) in files {
            self.storage.write(&format!("{FILES}/{name}"), of_the_game(bytes.clone()));
        }
    }

    /// The game writes one file of its save, below its own folder. It opens the one that is there; one that is new gets the group of the folder, or its own.
    pub fn writes(&mut self, name: &str, bytes: &[u8]) {
        self.storage.write_into(&format!("{FILES}/{name}"), of_the_game(bytes));
    }

    /// Somebody has put a save there over a cable in another way, or with an earlier version of this program, and has played since. What the game has made anew in it only
    /// the game can read: a file, and a whole slot.
    pub fn keeps_a_part_for_itself(&mut self) {
        for (folder, file) in [("SaveData/Profile1/footlong.base", "MeatmasGifts2026.json.gz"), ("SaveData/Profile2", "footlong.base/Stores.json.gz")] {
            let folder = format!("{FILES}/{folder}");
            self.storage.remove(&folder);
            self.storage.make_folder(&folder, Owner::Shell);
            for made in std::iter::successors(Some(&folder[..]), |f| Some(parent(f))).take_while(|f| f.len() > FILES.len()) {
                if matches!(self.storage.rights(made), Some((Owner::Shell, ..))) {
                    self.storage.set_mode(made, 0o777);
                }
            }
            self.writes(&format!("{}/{file}", &folder[FILES.len() + 1..]), &saved(0, "nobody else can read this", &[]));
        }
    }

    /// The same of all of it: there is a save, and nobody can copy anything of it.
    pub fn keeps_all_for_itself(&mut self) {
        ["SaveData", "Vault"].iter().for_each(|part| self.storage.remove(&format!("{FILES}/{part}")));
        self.storage.make_folder(&format!("{FILES}/SaveData"), Owner::Shell);
        self.storage.set_mode(&format!("{FILES}/SaveData"), 0o777);
        self.writes("SaveData/Profile0/footlong.base/Stores.json.gz", &saved(0, "nobody else can read this", &[]));
    }

    /// His save as it is now.
    pub fn save_bytes(&self) -> BTreeMap<String, Vec<u8>> {
        self.save().into_keys().map(|n| (n.clone(), self.storage.file(&format!("{FILES}/{n}")).unwrap().bytes.to_vec())).collect()
    }

    /// Everything that has been written down so far: a new story begins.
    pub fn forget_what_was(&mut self) {
        self.calls.clear();
        self.wrong.clear();
        self.written_into_the_game.clear();
        self.pcs.clear();
        self.pull_at = None;
    }

    pub fn save(&self) -> BTreeMap<String, String> {
        self.storage.contents(FILES).into_iter().filter(|(n, _)| n.starts_with("SaveData/") || n.starts_with("Vault/")).collect()
    }

    /// What the shell has made the game may only use when everybody may.
    fn the_game_may(&self, path: &str, needed: u32) -> bool {
        self.storage.rights(path).is_none_or(|(owner, _, mode)| owner != Owner::Shell || mode & needed == needed)
    }

    /// The files of the version that the mod needs are on a PC. Of these there are only the APK and the big one.
    pub fn has_files_on_a_pc(&mut self) {
        self.has_on_a_pc(&sha256_of(&data_of(BUILD)));
    }

    /// `sha256`: that of the big one.
    pub fn has_on_a_pc(&mut self, sha256: &str) {
        self.right_data.insert(BUILD, vec![(DATA_FILE.into(), sha256.into())]);
        self.a_pc_has_the_data = true;
    }

    /// The build of the game that is there, modded or not.
    pub fn build(&self) -> Option<u32> {
        identity_of(&self.storage.file(&self.apk_of(PACKAGE)?)?.bytes)?.build
    }

    /// Every file of the data there, whole: in the game's own folder those of the game that is there, elsewhere those of one build and no other.
    pub fn data_is_whole(&self, folder: &str) -> bool {
        let build = self.build().filter(|_| folder == DATA);
        let is_whole = |files: &[(String, String)]| !files.is_empty() && files.iter().all(|(name, sha)| self.storage.file(&format!("{folder}/{name}")).is_some_and(|f| f.sha256() == sha));
        self.right_data.iter().filter(|(b, _)| build.is_none_or(|build| build == **b)).any(|(_, files)| is_whole(files))
    }

    pub(super) fn right_data(&self, build: Option<u32>) -> &[(String, String)] {
        build.and_then(|b| self.right_data.get(&b)).map_or(&[], |files| &files[..])
    }

    fn is_modded(&self, apk: &str) -> bool {
        let bytes = &self.storage.file(apk).unwrap().bytes;
        Archive::new(bytes).and_then(|a| a.unpacked("lib/arm64-v8a/libmain.so")).is_ok_and(|l| sha256_of(&l) == parts::MAIN.sha256)
    }

    fn start(&mut self) -> Start {
        let Some(apk) = self.apk_of(PACKAGE) else { return Start::NotInstalled };
        let data = self.right_data(self.build());
        if data.is_empty() {
            return Start::BlackScreen("nobody knows the data of this build".into());
        }
        if let Some((name, _)) = data.iter().find(|(name, sha)| self.storage.file(&format!("{DATA}/{name}")).is_none_or(|f| f.sha256() != sha)) {
            return Start::BlackScreen(format!("the data are missing or damaged: {name}"));
        }
        if let Some((name, _)) = data.iter().find(|(name, _)| !self.the_game_may(&format!("{DATA}/{name}"), 0o4)) {
            return Start::BlackScreen(format!("the game may not read its data: {name}"));
        }
        for folder in [parent(FILES), FILES] {
            if !self.the_game_may(folder, 0o7777) {
                return Start::BlackScreen(format!("the game may not touch {folder}"));
            }
        }
        self.storage.make_folder(FILES, Owner::Game);
        let its_files = |path: &str| self.storage.file(path).is_some();
        let the_mod = (self.is_modded(&apk) && its_files(LOADER) && its_files(LIBRARY) && self.storage_is_allowed && !self.storage.exists(OFF)).then(|| self.put_the_save_back());
        let there = self.storage.below(&format!("{FILES}/SaveData"));
        if there.is_empty() {
            self.storage.write(&format!("{FILES}/SaveData/Profile0/footlong.base/Settings.json.gz"), of_the_game(saved(0, "a new game", &[])));
            return Start::Plays { save: None, the_mod };
        }
        // It refuses such a file each time that it is asked for it, and it is asked all the time.
        if let Some(newer) = there.iter().find(|p| self.build() == Some(BUILD) && way_of(&self.storage.file(p).unwrap().bytes) > 0) {
            self.wrong.push(format!("this version of the game can't open {newer}"));
        }
        let mut all = there.clone();
        all.extend(self.storage.below(&format!("{FILES}/Vault")));
        for file in &all {
            let folders = std::iter::successors(Some(parent(file)), |p| Some(parent(p))).take_while(|p| p.len() > FILES.len());
            if let Some(path) = std::iter::once((&file[..], 0o6)).chain(folders.map(|f| (f, 0o7))).find(|(p, needed)| !self.the_game_may(p, *needed)) {
                return Start::BlackScreen(format!("the game may not touch {}", path.0));
            }
        }
        Start::Plays { save: Some(all.len()), the_mod }
    }

    /// The mod's half (src/mod/save_back.cpp in its repository), told again.
    fn put_the_save_back(&mut self) -> String {
        let text = |s: &Self, path: &str| s.storage.file(path).map(|f| String::from_utf8_lossy(&f.bytes).into_owned());
        let Some(ready) = text(self, &format!("{WAITING_SAVE}/ready")) else { return "nothing waits".into() };
        let mut lines = ready.lines();
        let (id, count) = (lines.next().unwrap_or_default().to_string(), lines.next().unwrap_or_default().to_string());
        let away = format!("{MOD}/coop-restored-{}", super::one_more());
        if text(self, PUT_BACK).as_deref() == Some(&id) {
            self.storage.rename(WAITING_SAVE, &away);
            return "this one is back already".into();
        }
        if id.is_empty() || !id.bytes().all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b)) {
            return "FAILED: the backup has no name".into();
        }
        let (saves, vault) = (self.storage.below(&format!("{WAITING_SAVE}/SaveData")), self.storage.below(&format!("{WAITING_SAVE}/Vault")));
        if (saves.len() + vault.len()).to_string() != count {
            return "FAILED: the backup is not complete".into();
        }
        if !saves.is_empty() && self.storage.exists(&format!("{FILES}/SaveData")) {
            self.storage.rename(&format!("{FILES}/SaveData"), &format!("{FILES}/SaveData.before-{id}"));
        }
        for f in saves.iter().chain(&vault) {
            let bytes = self.storage.file(f).unwrap().bytes.to_vec();
            self.storage.write(&format!("{FILES}{}", &f[WAITING_SAVE.len()..]), of_the_game(bytes));
        }
        self.storage.write(PUT_BACK, of_the_game(id.clone()));
        self.storage.rename(WAITING_SAVE, &away);
        format!("the save {id} is back")
    }
}
