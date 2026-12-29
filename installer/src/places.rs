//! The folders on this PC that the program uses.

use crate::files::{self, can_be_written};
use std::fs;
use std::path::{Path, PathBuf};

const NAME: &str = "H3VR2 Co-op";
/// Where the folder of that name is the one with his saves: what he throws away one day must not lie beside them.
const NAME_BESIDE_THE_SAVES: &str = "H3VR2 Co-op files";

#[derive(Clone)]
pub struct Places {
    /// What only concerns the program itself.
    home: PathBuf,
    /// What is his: the copies of his saves, and the logs that he sends to somebody.
    documents: PathBuf,
    pub downloads: PathBuf,
    /// Where the program itself lies.
    program: PathBuf,
    /// Where Windows and others put what they need for a moment.
    temporary: PathBuf,
    /// Whatever lies in these OneDrive sends away.
    cloud: Vec<PathBuf>,
}

impl Places {
    pub fn of_this_pc() -> Self {
        let or_temp = |p: Option<PathBuf>| p.unwrap_or_else(std::env::temp_dir);
        let of_onedrive = |name: &str| std::env::var_os(name).filter(|folder| !folder.is_empty()).map(PathBuf::from);
        Places {
            home: or_temp(dirs::data_local_dir()).join(NAME),
            documents: or_temp(dirs::document_dir()).join(NAME),
            downloads: or_temp(dirs::download_dir()),
            program: or_temp(std::env::current_exe().ok().and_then(|exe| exe.parent().map(Path::to_path_buf))),
            temporary: std::env::temp_dir(),
            // OneDrive writes them down itself: its own folder, and that of a company.
            cloud: ["OneDrive", "OneDriveConsumer", "OneDriveCommercial"].into_iter().filter_map(of_onedrive).collect(),
        }
    }

    /// All of them in one folder: a PC on which nothing of this has happened yet.
    #[cfg(any(test, feature = "pretend"))]
    pub fn below(folder: &Path) -> Self {
        Places {
            home: folder.join("AppData").join(NAME),
            documents: folder.join("Documents").join(NAME),
            downloads: folder.join("Downloads"),
            program: folder.join("Program"),
            temporary: folder.join("Temp"),
            cloud: vec![folder.join("OneDrive")],
        }
    }

    /// One folder for each time that a save has been copied.
    pub fn saves(&self) -> PathBuf {
        self.documents.join("Saves")
    }

    /// One file for each time that the logs have been saved.
    pub fn logs(&self) -> PathBuf {
        self.documents.join("Logs")
    }

    /// What the program writes down about itself, a file for each start.
    pub fn own_logs(&self) -> PathBuf {
        self.home.join("logs")
    }

    /// Where "Create files only" puts them, if he does not say otherwise: beside the program. In his downloads when nothing can be written there, when
    /// OneDrive keeps that folder (often the desktop), because it would send 2.7 GB away, or when the program was opened out of a ZIP file: then it lies in a
    /// temporary folder, and whatever is beside it is soon gone.
    pub fn target(&self) -> PathBuf {
        let is_sent_away = self.cloud.iter().any(|folder| is_in(&self.program, folder));
        self.inside(if !is_sent_away && self.stays(&self.program) { &self.program } else { &self.downloads })
    }

    /// Can something be put into this folder, and is it still there the next time?
    pub fn stays(&self, folder: &Path) -> bool {
        !is_in(folder, &self.temporary) && can_be_written(folder)
    }

    /// The folder of this program inside the one that he has picked.
    pub fn inside(&self, folder: &Path) -> PathBuf {
        let mine = if folder.file_name().is_some_and(|n| n == NAME) { folder.into() } else { folder.join(NAME) };
        if one_name(&mine).starts_with(one_name(&self.documents)) { self.documents.with_file_name(NAME_BESIDE_THE_SAVES) } else { mine }
    }

    pub fn adb(&self) -> PathBuf {
        self.home.join("adb")
    }

    /// The key that this PC signs with. Always the same one: over an installed game only goes one that the same key has signed.
    pub fn key(&self) -> PathBuf {
        self.home.join("key")
    }

    /// The store's own APK of this build, kept for the way back.
    pub fn store_apk(&self, build: u32) -> PathBuf {
        self.home.join("store").join(format!("{}-{build}.apk", crate::game::PACKAGE))
    }

    /// What this program has found out about copies of the game.
    pub fn known(&self) -> PathBuf {
        self.home.join("known.json")
    }

    /// The name that he has typed the last time.
    pub fn name(&self) -> PathBuf {
        self.home.join("name.txt")
    }

    /// The shapes that somebody has chosen by hand the last time, with the name for which he has done it. Without such a choice it is not there.
    pub fn chosen_shapes(&self) -> PathBuf {
        self.home.join("name-shapes.txt")
    }

    /// Is there when he has stopped the animations of the window. What Windows says about its own has nothing to do with that: this window always moves until he stops it.
    fn stands_still(&self) -> PathBuf {
        self.home.join("animations-stopped.txt")
    }

    pub fn window_moves(&self) -> bool {
        !self.stands_still().exists()
    }

    /// Kept for the next time that he opens the program, also a newer one.
    pub fn let_the_window_move(&self, on: bool) {
        let file = self.stands_still();
        // When it can't be written it counts as long as this window is open.
        let _ = if on { fs::remove_file(file) } else { files::write(&file, b"Delete this file, or press \"Play the animations\" under \"More\" in the window.\r\n") };
    }

    pub fn licences(&self) -> PathBuf {
        self.home.join("LICENSES.txt")
    }

    /// What the browser in the window keeps. A folder for each version: at an update the windows of two are open for a moment, and when they want anything
    /// different of the browser they cannot share one.
    pub fn browser(&self) -> PathBuf {
        self.home.join("window").join(crate::release::mine().to_string())
    }

    /// Held as long as the program is open: two of them would get into each other's way.
    pub fn lock(&self) -> PathBuf {
        self.home.join("lock")
    }

    /// What is fetched from Meta, and what that needs. Whoever has too little room can put a way to another drive in the place of this folder. Whatever lies there is his,
    /// so this program makes a folder of its own there: in this one it deletes things.
    #[cfg(feature = "venture")]
    pub fn fetch(&self) -> PathBuf {
        let folder = self.home.join("fetch");
        if crate::venture::is_a_way(&folder) { folder.join("h3vr2-coop-fetch") } else { folder }
    }

    /// For files on their way. Whatever lies here nobody needs any more when the program ends.
    pub fn passing(&self) -> PathBuf {
        self.home.join("passing")
    }
}

fn is_in(folder: &Path, other: &Path) -> bool {
    one_name(folder).starts_with(one_name(other))
}

/// One folder can be named in two ways: with other letters, also by a short name, and over a link. Of one that is not there yet its parent decides.
fn one_name(folder: &Path) -> PathBuf {
    let there = folder.ancestors().find_map(|p| Some((fs::canonicalize(p).ok()?, folder.strip_prefix(p).ok()?)));
    let whole = there.map_or_else(|| folder.into(), |(p, rest)| if rest.as_os_str().is_empty() { p } else { p.join(rest) });
    PathBuf::from(whole.to_string_lossy().to_lowercase())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::process::Command;

    #[test]
    fn where_the_files_go() {
        let folder = std::env::temp_dir().join(format!("h3vr2-coop-places-{}", std::process::id()));
        let mut p = Places::below(&folder);
        // The folder is not there, or nothing can be written into it.
        assert_eq!(p.target(), folder.join("Downloads").join(NAME));
        fs::create_dir_all(&p.program).unwrap();
        fs::create_dir_all(&p.temporary).unwrap();
        let rights = |change: &str, who: &str| {
            let done = Command::new("icacls").arg(&p.program).args([change, who]).output().unwrap();
            assert!(done.status.success(), "{}", String::from_utf8_lossy(&done.stderr));
        };
        let me = std::env::var("USERNAME").unwrap();
        rights("/deny", &format!("{me}:(WD,AD)"));
        let locked = p.target();
        rights("/remove:d", &me);
        assert_eq!(locked, folder.join("Downloads").join(NAME));

        assert_eq!(p.target(), folder.join("Program").join(NAME));
        assert!(!p.target().exists() && fs::read_dir(&p.program).unwrap().count() == 0, "to ask makes nothing");
        // Opened out of a ZIP file.
        p.program = p.temporary.join("Temp1_H3VR2-Coop-Installer.zip");
        fs::create_dir_all(&p.program).unwrap();
        assert_eq!(p.target(), folder.join("Downloads").join(NAME));

        // On a desktop that OneDrive keeps. A folder that he picks himself is taken as it is.
        for beside in ["OneDrive", r"OneDrive\Masaüstü", r"ONEDRIVE\Masaüstü\new"] {
            p.program = folder.join(beside);
            fs::create_dir_all(&p.program).unwrap();
            assert_eq!(p.target(), folder.join("Downloads").join(NAME), "{beside}");
            assert_eq!(p.inside(&p.program), p.program.join(NAME));
        }
        p.program = folder.join("OneDrive is not here");
        fs::create_dir_all(&p.program).unwrap();
        assert_eq!(p.target(), p.program.join(NAME));

        assert_eq!(p.inside(Path::new(r"D:\Games")), Path::new(r"D:\Games\H3VR2 Co-op"));
        assert_eq!(p.inside(Path::new(r"D:\H3VR2 Co-op")), Path::new(r"D:\H3VR2 Co-op"));
        // What he throws away one day never lies beside the copies of his saves, whatever he picks.
        let documents = folder.join("Documents");
        for made in [false, true] {
            for picked in [documents.clone(), folder.join("DOCUMENTS"), documents.join(NAME), documents.join(NAME).join("Saves")] {
                assert_eq!(p.inside(&picked), documents.join("H3VR2 Co-op files"), "{made} {}", picked.display());
            }
            p.program = documents.clone();
            assert_eq!(p.target(), if made { documents.join("H3VR2 Co-op files") } else { folder.join("Downloads").join(NAME) });
            fs::create_dir_all(p.saves()).unwrap();
        }
        fs::remove_dir_all(&folder).unwrap();
    }

    /// The folder of the program, and not the one from which it was started.
    #[test]
    fn beside_this_program() {
        let p = Places::of_this_pc();
        assert_eq!(p.program, std::env::current_exe().unwrap().parent().unwrap());
        assert_ne!(p.program, std::env::current_dir().unwrap());
    }
}
