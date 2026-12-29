//! Looks at everything that goes from the pretend headset: is there still a copy of it, and has somebody compared that? What should never have happened is
//! written down, and the tests ask for it.

use super::Inside;
use crate::files::{self, sha256_of};
use crate::journal::{Journal, What};
use crate::paths::{DATA, DATA_COPY, FILES, JOURNAL, LIBRARY, LOADER, LOGS, MOD, OFF, SAVE_BEING_LAID, SAVE_NEWER, SAVE_ON_ITS_WAY, SETTINGS, WAITING_SAVE, WORK};
use std::collections::{BTreeMap, BTreeSet, HashSet};
use std::fs;
use std::path::PathBuf;

/// The SHA-256 of every file in the copies of his saves on these PCs.
fn on_the_pcs(pcs: &[PathBuf]) -> HashSet<String> {
    let all = pcs.iter().flat_map(|pc| files::below(pc).unwrap_or_default().into_iter().map(move |f| pc.join(f)));
    all.filter_map(|f| fs::read(f).ok()).map(|b| sha256_of(&b)).collect()
}

impl Inside {
    /// Is there another copy of every file below this path, on one of the PCs? What nobody but the game can read nobody can copy: that he hears of it before is looked for
    /// in the tests.
    fn is_on_a_pc(&mut self, what: &str, paths: &[String]) {
        let copies = on_the_pcs(&self.pcs);
        for p in paths.iter().filter(|p| self.storage.the_shell_may(p, 4)).cloned().collect::<Vec<_>>().iter() {
            if !copies.contains(self.storage.file(p).unwrap().sha256()) {
                self.wrong.push(format!("{what}: no copy on a PC of {p}"));
            }
        }
    }

    fn his_saves(&self) -> Vec<String> {
        self.storage.below(FILES).into_iter().filter(|p| ["/SaveData", "/Vault"].iter().any(|part| p[FILES.len()..].starts_with(part))).collect()
    }

    pub(super) fn watch_the_uninstall(&mut self) {
        self.is_on_a_pc("uninstall", &self.his_saves());
        let journal = self.storage.file(JOURNAL).and_then(|f| Journal::read(&String::from_utf8_lossy(&f.bytes)).ok().flatten());
        let Some(j) = journal else {
            self.wrong.push("uninstall: without a journal".into());
            return;
        };
        self.watch_a_later_save(&j);
        for path in [WORK, SAVE_ON_ITS_WAY, SAVE_NEWER].iter().flat_map(|f| self.storage.below(f)) {
            if !self.storage.file(&path).unwrap().on_the_disk {
                self.wrong.push(format!("uninstall: only the memory of the headset has {path}"));
            }
        }
        if let Some((apk, sha)) = &j.apk {
            if !self.storage.file(apk).is_some_and(|f| f.sha256() == sha && f.compared) {
                self.wrong.push("uninstall: the other APK is not there, or nobody has compared it".into());
            }
            let data = self.right_data(j.build).to_vec();
            if data.is_empty() {
                self.wrong.push(format!("uninstall: nobody knows the data of {:?}, which comes", j.build));
            }
            for (name, sha) in data {
                if !self.storage.file(&format!("{DATA_COPY}/{name}")).is_some_and(|f| *f.sha256() == sha && f.compared) {
                    self.wrong.push(format!("uninstall: no whole copy of the data, or nobody has compared it: {name}"));
                }
            }
        }
        if let Some(kept) = &j.save {
            let mut waits = self.storage.below(SAVE_ON_ITS_WAY);
            let ready = self.storage.file(&format!("{SAVE_ON_ITS_WAY}/ready")).map(|f| String::from_utf8_lossy(&f.bytes).into_owned()).unwrap_or_default();
            waits.retain(|p| !p.ends_with("/ready"));
            let mut there = self.storage.contents(SAVE_ON_ITS_WAY);
            there.remove("ready");
            if !ready.starts_with(&format!("{}\n{}\n", kept.id, waits.len())) || there != kept.files || waits.is_empty() || !waits.iter().all(|p| self.storage.file(p).unwrap().compared) {
                self.wrong.push(format!("uninstall: the save does not lie ready on the headset ({ready:?}, {} files)", waits.len()));
            }
            self.is_on_a_pc("the save that lies ready", &waits);
        } else if self.his_saves().iter().any(|p| self.storage.the_shell_may(p, 4)) && self.build() <= j.build {
            // An older version could not open it: then it lies aside, see `watch_a_later_save`.
            self.wrong.push("uninstall: there is a save, and the journal knows of none".into());
        }
    }

    /// An older version of the game comes: what the later one has written stays on the headset as well, whole, and says from which version it is.
    fn watch_a_later_save(&mut self, j: &Journal) {
        let (Some(there), Some(comes)) = (self.build(), j.build) else { return };
        let its_own: BTreeMap<String, String> = self.his_saves().into_iter().filter(|p| self.storage.the_shell_may(p, 4)).map(|p| (p[FILES.len() + 1..].to_string(), self.storage.file(&p).unwrap().sha256().to_string())).filter(|(n, _)| !n.starts_with("SaveData.before-")).collect();
        if j.what != What::Install || there <= comes || its_own.is_empty() {
            return;
        }
        let aside = format!("{WAITING_SAVE}-old-");
        let folders: BTreeSet<String> = self.storage.below(MOD).into_iter().filter(|p| p.starts_with(&aside) || p.starts_with(SAVE_NEWER)).filter_map(|p| Some(p[..MOD.len() + 1 + p[MOD.len() + 1..].find('/')?].to_string())).collect();
        let has_it = |folder: &String| {
            let mut all = self.storage.contents(folder);
            let ready = self.storage.file(&format!("{folder}/ready")).map(|f| String::from_utf8_lossy(&f.bytes).into_owned()).unwrap_or_default();
            all.remove("ready").is_some() && all == its_own && ready.lines().nth(3).is_some_and(|l| l.starts_with(&there.to_string())) && self.storage.below(folder).iter().all(|p| self.storage.file(p).is_some_and(|f| f.compared && f.on_the_disk))
        };
        if !folders.iter().any(has_it) {
            self.wrong.push(format!("uninstall: the save of the later version is not kept on the headset: {folders:?}"));
        }
    }

    pub(super) fn watch_a_removal(&mut self, path: &str) {
        if !self.storage.exists(path) {
            return;
        }
        let its_data = path == WORK || path == DATA_COPY;
        if its_data && self.data_is_whole(DATA_COPY) && !self.data_is_whole(DATA) && !self.the_store_brings_it && !self.a_pc_has_the_data {
            self.wrong.push(format!("rm {path}: the only whole copy of the data goes"));
        }
        // What the store has laid there is on the disk; what this program has copied is there after a `sync`.
        if its_data && self.data_is_whole(DATA) && self.storage.below(DATA).iter().map(|p| self.storage.file(p).unwrap()).any(|f| f.owner == super::storage::Owner::Shell && !f.on_the_disk) {
            self.wrong.push(format!("rm {path}: the data of the game are only in the memory of the headset"));
        }
        if path == JOURNAL && self.apk_of(crate::game::PACKAGE).is_none() && !self.the_store_brings_it {
            self.wrong.push("rm of the journal while the game is gone".into());
        }
        if path == SAVE_ON_ITS_WAY || path == SAVE_NEWER {
            let mut files = self.storage.below(path);
            files.retain(|p| !p.ends_with("/ready"));
            self.is_on_a_pc("rm of the save that lies ready", &files);
        }
        if path.starts_with(FILES) {
            self.is_on_a_pc("rm in the folder of the game", &self.storage.below(path));
        }
        let ours = [WORK, SAVE_ON_ITS_WAY, SAVE_NEWER, SAVE_BEING_LAID].iter().any(|f| path == *f || path.starts_with(&format!("{f}/")));
        let is_no_data = path.starts_with(&format!("{DATA}/")) && self.storage.file(path).is_some_and(|f| !self.right_data(self.build()).iter().any(|(_, sha)| sha == f.sha256()));
        let of_the_mod = [LOGS, OFF, LIBRARY].contains(&path) || path == format!("{MOD}/Modloader");
        // What it has laid beside one of its own files and could not give its name.
        let half_way = [LOADER, LIBRARY, SETTINGS, OFF].iter().any(|f| path == format!("{f}.new"));
        if !ours && !of_the_mod && !half_way && !is_no_data && !path.starts_with(&format!("{FILES}/SaveData/")) {
            self.wrong.push(format!("rm of something that nobody should delete: {path}"));
        }
    }
}
