//! The game in a folder on this PC: the store's own APK and the game's data (OBB), a few levels deep, whatever else lies there.

use crate::apk::archive::Peek;
use crate::apk::signature;
use crate::files;
use crate::game::{self, BUILD, DATA_FILE, Edition, Kind, PACKAGE, VERSION};
use crate::source::Right;
use std::collections::VecDeque;
use std::fs::{self, File};
use std::io::ErrorKind;
use std::path::{Path, PathBuf};

const LEVELS: usize = 4;
const FOLDERS: usize = 3000;

pub struct Game {
    pub apk: PathBuf,
    pub data: PathBuf,
    /// The files of the data, as paths below their folder.
    pub files: Vec<PathBuf>,
}

/// What somebody has shown of the game, with the makers' own signature.
pub enum Shown {
    /// The version that the mod needs, with its data: files can be made of it.
    Whole(Game),
    /// Another version, or only its APK. That is enough for the right one to come from Meta. What it is, in words.
    ButNotThat(String),
}

/// One APK and one set of data, or the sentence that says why it can't be used, or what is not clear. `own`: where this program puts its own files; what lies there is
/// not looked at. `maker`: the certificate that the store's APK has to carry.
pub fn find(root: &Path, own: &Path, maker: &str) -> Result<Shown, String> {
    may_be_read(root)?;
    let folders = folders(root, own);
    let named = |ending: &'static str| folders.iter().flat_map(|(_, files)| files).filter(move |f| ends(f, &[ending]));
    let copies: Vec<(&PathBuf, game::Copy)> = named("apk").filter(|f| is_the_game(f)).filter_map(|f| Some((f, game::what_is(&fs::read(f).ok()?, maker)?))).collect();
    let store: Vec<_> = copies.iter().filter(|(_, c)| c.kind == Kind::Store).collect();
    let Some((_, first)) = store.first() else {
        return Err(no_store_copy(named("apk"), copies.first().map(|(f, c)| (f.as_path(), c.kind))).into());
    };
    let Some((apk, _)) = store.iter().find(|(_, c)| c.edition.build == Some(BUILD)) else {
        return Ok(Shown::ButNotThat(another_version(&first.edition)));
    };
    // Two of them are enough, as they are called below this folder: more has no room on the page.
    let two = |one: &Path, other: &Path| [one, other].map(|f| f.strip_prefix(root).unwrap_or(f).display().to_string()).join(" and ") + ". Choose a folder with only one of them.";
    let store: Vec<&Path> = store.iter().map(|(f, _)| f.as_path()).collect();
    if let Some(other) = unlike_the_first(&store) {
        return Err(format!("There are different APKs of the game in this folder: {}", two(store[0], other)));
    }

    let data: Vec<&Path> = folders.iter().filter(|(_, files)| files.iter().any(|f| is_data(f))).map(|(folder, _)| folder.as_path()).collect();
    let Some(first) = data.first() else {
        return Ok(Shown::ButNotThat(no_data()));
    };
    let size = |folder: &Path| fs::metadata(folder.join(DATA_FILE)).map(|m| m.len()).ok();
    if let Some(other) = data.iter().find(|d| size(d) != size(first)) {
        return Err(format!("There are different files {DATA_FILE} in this folder: {}", two(&first.join(DATA_FILE), &other.join(DATA_FILE))));
    }
    let files = belonging(first, own).map_err(|e| format!("{}: {e}", first.display()))?;
    Ok(Shown::Whole(Game { apk: apk.to_path_buf(), data: first.to_path_buf(), files }))
}

/// The version that the mod needs, and no other one.
pub struct Found {
    pub apk: PathBuf,
    /// Files that are called like the data and are as large. Whether one of them is what it should be is known when it has been read, and that takes its time.
    pub data: Vec<PathBuf>,
}

/// The two files of that version, whatever else lies in this folder, also other versions; or the sentence that says what is missing.
pub fn exact(root: &Path, own: &Path, maker: &str, right: &Right) -> Result<Found, String> {
    may_be_read(root)?;
    let folders = folders(root, own);
    let all = || folders.iter().flat_map(|(_, files)| files);
    let is_as_large = |f: &Path, as_this: u64| fs::metadata(f).is_ok_and(|m| m.len() == as_this);
    let copies: Vec<&PathBuf> = all().filter(|f| ends(f, &["apk"]) && is_the_game(f)).collect();
    let is_it = |f: &Path| is_as_large(f, right.apk.size) && files::sha256(f, &mut |_| Ok(())).is_ok_and(|sha| sha == right.apk.sha256);
    let Some(apk) = copies.iter().find(|f| is_it(f)) else {
        let others: Vec<(&Path, game::Copy)> = copies.iter().filter_map(|f| Some((f.as_path(), game::what_is(&fs::read(f).ok()?, maker)?))).collect();
        return Err(match others.iter().find(|(_, c)| c.kind == Kind::Store) {
            Some((_, other)) => another_version(&other.edition),
            None => no_store_copy(all().filter(|f| ends(f, &["apk"])), others.first().map(|(f, c)| (*f, c.kind))).into(),
        });
    };
    let data: Vec<&PathBuf> = all().filter(|f| is_data(f)).collect();
    if data.is_empty() {
        return Err(no_data());
    }
    let data: Vec<PathBuf> = data.into_iter().filter(|f| is_as_large(f, right.data.size)).cloned().collect();
    if data.is_empty() { Err(format!("The game's APK is there, but its data ({DATA_FILE}) isn't that of version {VERSION}.")) } else { Ok(Found { apk: apk.to_path_buf(), data }) }
}

fn another_version(of: &Edition) -> String {
    format!("The game in this folder is {}. The mod is made for version {VERSION}.", of.name().unwrap_or("another version".into()))
}

/// `all`: every APK in the folder. `copy`: one of them that is the game, and not the store's copy of it.
fn no_store_copy<'a>(all: impl Iterator<Item = &'a PathBuf>, copy: Option<(&Path, Kind)>) -> &'static str {
    match copy {
        Some((_, Kind::Modded)) => "The APK in this folder is modded already. It has to be the game's own, as it comes from the store.",
        // It says itself that it is the game, and what is in it is not what has been signed.
        Some((apk, _)) if fs::read(apk).is_ok_and(|bytes| signature::signer(&bytes).is_err()) => "The APK in this folder is damaged, or somebody has changed it, so it can't be used.",
        Some(_) => "The APK in this folder isn't the copy from the store: somebody else has signed it.",
        None => match &all.map(|f| app_in(f)).collect::<Vec<_>>()[..] {
            [] => "The game's APK isn't in this folder.",
            // Nobody can read one of them, or it only says of itself that it is the game.
            apps if apps.iter().any(|app| app.as_deref().is_none_or(|a| a == PACKAGE)) => "The APK in this folder can't be read: it is damaged, or only a part of it is there.",
            _ => "The APK in this folder isn't H3VR2. It is another app.",
        },
    }
}

fn no_data() -> String {
    format!("The game's APK is there, but not its data ({DATA_FILE}).")
}

fn is_the_game(apk: &Path) -> bool {
    app_in(apk).is_some_and(|app| app == PACKAGE)
}

/// Which app it is, without reading all of it. None: that can't be read.
fn app_in(apk: &Path) -> Option<String> {
    let manifest = Peek::new(File::open(apk).ok()?).ok()?.unpacked("AndroidManifest.xml")?;
    Some(crate::apk::manifest::identity(&manifest)?.package)
}

/// Nobody can say what isn't in a folder that he may not look into.
fn may_be_read(root: &Path) -> Result<(), String> {
    match fs::read_dir(root) {
        Err(e) if e.kind() == ErrorKind::PermissionDenied => Err("Windows doesn't let this program read this folder. Copy the game to another folder and choose that one.".into()),
        _ => Ok(()),
    }
}

/// This folder and those below it, a few levels deep, with the files in each. What may not be read is passed over, and so are links that lead elsewhere.
fn folders(root: &Path, own: &Path) -> Vec<(PathBuf, Vec<PathBuf>)> {
    let (mut all, mut queue) = (Vec::new(), VecDeque::from([(root.to_path_buf(), 0)]));
    let own = fs::canonicalize(own).ok();
    while let Some((folder, level)) = queue.pop_front() {
        if own.is_some() && level > 0 && fs::canonicalize(&folder).ok() == own {
            continue;
        }
        let mut entries: Vec<_> = fs::read_dir(&folder).into_iter().flatten().flatten().collect();
        entries.sort_by_key(|e| e.file_name());
        let mut files = Vec::new();
        for e in entries {
            if !e.path().is_dir() {
                files.push(e.path());
            } else if level < LEVELS && !e.file_type().is_ok_and(|t| t.is_symlink()) {
                queue.push_back((e.path(), level + 1));
            }
        }
        all.push((folder, files));
        if all.len() == FOLDERS {
            break;
        }
    }
    all
}

fn is_data(file: &Path) -> bool {
    file.file_name().is_some_and(|n| n.eq_ignore_ascii_case(DATA_FILE))
}

fn ends(file: &Path, with: &[&str]) -> bool {
    file.extension().is_some_and(|e| with.iter().any(|x| e.eq_ignore_ascii_case(x)))
}

/// The files of the game's data, as paths below their folder. A copy of the headset's own folder is taken whole. Elsewhere other things can lie beside
/// them, also those of other games, and other copies of this one.
fn belonging(data: &Path, own: &Path) -> std::io::Result<Vec<PathBuf>> {
    if data.file_name().is_some_and(|n| n == PACKAGE) {
        let mut files = files::below(data)?;
        let mine = fs::canonicalize(own).ok().and_then(|o| o.strip_prefix(fs::canonicalize(data).ok()?).ok().map(Path::to_path_buf));
        files.retain(|f| !ends(f, &["apk", "part"]) && !mine.as_ref().is_some_and(|m| !m.as_os_str().is_empty() && f.starts_with(m)));
        return Ok(files);
    }
    let of_the_game = |f: &Path| ends(f, &["hdog"]) || ends(f, &["obb"]) && f.to_string_lossy().contains(PACKAGE);
    let mut files: Vec<PathBuf> = Vec::new();
    for (folder, inside) in folders(data, own) {
        if folder == data || !inside.iter().any(|f| is_data(f)) {
            files.extend(inside.iter().filter(|f| of_the_game(f)).filter_map(|f| Some(f.strip_prefix(data).ok()?.to_path_buf())));
        }
    }
    Ok(files)
}

/// One of these that isn't the same as the first of them.
fn unlike_the_first<'a>(all: &[&'a Path]) -> Option<&'a Path> {
    let (first, others) = all.split_first().filter(|(_, others)| !others.is_empty())?;
    let sha = |f: &Path| files::sha256(f, &mut |_| Ok(())).ok();
    let of_the_first = sha(first);
    others.iter().copied().find(|f| of_the_first.is_none() || !files::same_file(f, first).unwrap_or(false) && sha(f) != of_the_first)
}
