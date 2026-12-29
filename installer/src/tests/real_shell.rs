//! The lines for the headset's shell, understood by a real one. The pretend headset has a shell of its own, written by the same people as the program:
//! whatever both have misunderstood, only somebody else can find. Here a folder is the headset, and a real `sh` with real tools does what it is told.
//!
//! SH: where a shell is, for example that of Git for Windows (C:\Program Files\Git\bin\sh.exe).

use super::*;
use crate::adb::Adb;
use crate::files::below;
use crate::headset::Cable;
use crate::paths::{DATA, FILES, LIBRARY, SAVE_NEWER, SAVE_ON_ITS_WAY, SETTINGS, WAITING_SAVE, WORK};
use crate::process::{self, Answer, Meanwhile};
use crate::report::Stop;
use std::ffi::OsStr;

/// What only Android has, or has in another way.
const ANDROID: &str = r#"
sha256sum() { command sha256sum -t "$@"; }
getprop() { case $1 in *manufacturer) echo Oculus;; *model) echo Quest 3;; *) echo SHELL0HEADSET;; esac; }
pidof() { return 1; }
am() { :; }
dumpsys() { echo "    User 0: ceDataInode=1 installed=true hidden=false"; }
apk() { ls -d "$R/data/app/"*"/$1-"*/base.apk 2>/dev/null; }
pm() {
  case $1 in
    path) p=$(apk "$2") && echo "package:$p";;
    install)
      [ "$2 $3" = "--user 0" ] || { echo "Failure [not for his own account: $*]"; return 1; }
      shift 2
      if p=$(apk com.rustltd.h3vr2) && ! cmp -s "$p" "$2"; then echo "Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE: signatures do not match]"; return 1; fi
      n="$R/data/app/~~$RANDOM==/com.rustltd.h3vr2-$RANDOM=="; mkdir -p "$n" && cp "$2" "$n/base.apk" && echo Success;;
    uninstall) rm -rf "$R/data/app/"* "$R/sdcard/Android/data/$2" "$R/sdcard/Android/obb/$2" "$R/allowed"; echo Success;;
  esac
}
appops() { if [ "$1" = set ]; then : > "$R/allowed"; elif [ -e "$R/allowed" ]; then echo "Uid mode: MANAGE_EXTERNAL_STORAGE: allow"; else echo "Uid mode: MANAGE_EXTERNAL_STORAGE: default"; fi; }
"#;

struct RealShell {
    sh: PathBuf,
    /// The headset, with "/" in its path.
    root: String,
}

impl RealShell {
    fn here(&self, path: &str) -> PathBuf {
        PathBuf::from(format!("{}{path}", self.root))
    }
}

fn copy_all(from: &Path, to: &Path) {
    for f in below(from).unwrap() {
        fs::create_dir_all(to.join(&f).parent().unwrap()).unwrap();
        fs::copy(from.join(&f), to.join(&f)).unwrap();
    }
}

impl Adb for RealShell {
    fn exe(&self) -> Result<PathBuf, Stop> {
        Ok(self.sh.clone())
    }

    fn run(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
        self.answers(arguments, meanwhile).map(Answer::as_adb_writes_it)
    }

    fn pause(&self, _: std::time::Duration) {
        // He opens the game that is there, and quits it.
        fs::create_dir_all(self.here(FILES)).unwrap();
    }
}

impl RealShell {
    fn answers(&self, arguments: &[&OsStr], meanwhile: Meanwhile) -> Result<Answer, Stop> {
        let words: Vec<String> = arguments.iter().map(|a| a.to_string_lossy().into_owned()).collect();
        let fine = |out: &str| Ok(Answer { ok: true, out: out.into(), err: String::new() });
        match &words.iter().map(String::as_str).collect::<Vec<_>>()[..] {
            ["devices"] => fine("List of devices attached\nSHELL0HEADSET\tdevice\n\n"),
            [_, _, "shell", line] => {
                let mut line = line.to_string();
                for (before, folder) in [(" ", "sdcard"), ("'", "sdcard"), (" ", "data"), ("'", "data")] {
                    line = line.replace(&format!("{before}/{folder}/"), &format!("{before}{}/{folder}/", self.root));
                }
                let mut a = process::run(&self.sh, &["-c".as_ref(), format!("R='{}'\n{ANDROID}\n{line}", self.root).as_ref()], meanwhile)?;
                a.out = a.out.replace(&self.root, "");
                a.err = a.err.replace(&self.root, "");
                Ok(a)
            }
            [_, _, "push", from, to] => {
                let (from, there) = (Path::new(from), self.here(to));
                if from.is_dir() {
                    copy_all(from, &there.join(from.file_name().unwrap()));
                } else {
                    fs::copy(from, there).unwrap();
                }
                fine("")
            }
            [_, _, "pull", from, to] => {
                let (from, to) = (self.here(from), Path::new(to));
                if from.is_dir() {
                    copy_all(&from, &to.join(from.file_name().unwrap()));
                } else {
                    fs::copy(from, to).unwrap();
                }
                fine("")
            }
            other => panic!("{other:?}"),
        }
    }
}

/// What the pretend headset has lies in a folder from now on, and a real shell does what it is told. Returns where the folder is.
fn on_a_real_shell(w: &mut World) -> String {
    let sh = PathBuf::from(std::env::var_os("SH").expect("SH: a real shell"));
    let root = w.folder.0.join("headset");
    for path in ["/data/local/tmp", "/data/app", "/sdcard"] {
        fs::create_dir_all(root.join(&path[1..])).unwrap();
    }
    let storage = w.headset.inside().storage.clone();
    for path in storage.below("") {
        let file = root.join(&path[1..]);
        fs::create_dir_all(file.parent().unwrap()).unwrap();
        fs::write(file, &storage.file(&path).unwrap().bytes[..]).unwrap();
    }
    let root = root.display().to_string().replace('\\', "/");
    w.pc.cable = Cable::new(Box::new(RealShell { sh, root: root.clone() }), w.pc.places.passing());
    root
}

/// The files below this folder of the headset, and the SHA-256 of each.
fn contents_of(root: &str, path: &str) -> BTreeMap<String, String> {
    let folder = PathBuf::from(format!("{root}{path}"));
    below(&folder).unwrap_or_default().into_iter().map(|f| (f.to_string_lossy().replace('\\', "/"), crate::files::sha256_of(&fs::read(folder.join(&f)).unwrap()))).collect()
}

/// A later version gives way to the one that the mod needs, out of a folder on this PC, and what it has written lies aside.
#[test]
#[ignore = "only with SH, a real shell"]
fn a_later_version_gives_way() {
    for way in [0, 1] {
        let mut w = World::small();
        w.headset.installs_from_the_store(apk::LATER);
        w.headset.inside().saves(&BTreeMap::from([("SaveData/Profile0/footlong.base/Flags.json.gz".into(), crate::pretend::saved(way, "it's his", &[])), ("Vault/Objects/Keş it's 1 (new) $x.json.gz".into(), crate::pretend::in_the_vault("x", 0))]));
        let root = on_a_real_shell(&mut w);
        let contents = |path: &str| { let mut all = contents_of(&root, path); all.remove("ready"); all };
        let save = contents(FILES);
        let folder = w.folder.0.join("the game's files (1)");
        fs::create_dir_all(&folder).unwrap();
        fs::write(folder.join("game.apk"), apk::store(crate::game::BUILD)).unwrap();
        fs::write(folder.join(crate::game::DATA_FILE), crate::pretend::data_of(crate::game::BUILD)).unwrap();
        let told = w.job(Job { folder: Some(folder.display().to_string()), ..wanted(Wanted::Install) }, |e| matches!(e, Event::Ask { .. }));
        assert_eq!(told.is_done().next().contains("You start from the beginning."), way == 1);
        assert_eq!(contents(DATA), BTreeMap::from([(crate::game::DATA_FILE.to_string(), w.pc.right.data.sha256.clone())]));
        assert_eq!((contents(SAVE_NEWER), contents(WAITING_SAVE)), (save.clone(), if way == 0 { save } else { BTreeMap::new() }));
        assert!(!PathBuf::from(format!("{root}{WORK}")).exists() && contents(SAVE_ON_ITS_WAY).is_empty());
        let seen = w.looks();
        assert_eq!((seen.game, seen.build, seen.the_mod.unwrap().current, seen.older), ("modded", Some(crate::game::BUILD), true, None));
    }
}

#[test]
#[ignore = "only with SH, a real shell"]
fn there_and_back() {
    let mut w = World::small();
    let root = on_a_real_shell(&mut w);
    let there = |path: &str| PathBuf::from(format!("{root}{path}"));
    let contents = |path: &str| contents_of(&root, path);
    let (save, data) = (contents(FILES), contents(DATA));

    let told = w.job(Job { name: "Ada #1".into(), typed: true, ..wanted(Wanted::Install) }, |e| matches!(e, Event::Ask { .. }));
    told.is_done();
    let mut waits = contents(WAITING_SAVE);
    assert!(waits.remove("ready").is_some());
    assert_eq!((waits, contents(DATA)), (save.clone(), data.clone()));
    assert!(there(LIBRARY).is_file() && fs::read_to_string(there(SETTINGS)).unwrap().contains("name=Ada\u{a0}#1"));
    assert!(!there(WORK).exists() && !there(SAVE_ON_ITS_WAY).exists());
    let seen = w.looks();
    assert_eq!((seen.game, seen.the_mod.unwrap().current, &seen.name[..]), ("modded", true, "Ada #1"));

    // The mod puts the save in its place, he plays, and goes back to the original game.
    fs::rename(there(WAITING_SAVE).join("SaveData"), { fs::create_dir_all(there(FILES)).unwrap(); there(FILES).join("SaveData") }).unwrap();
    fs::rename(there(WAITING_SAVE).join("Vault"), there(FILES).join("Vault")).unwrap();
    fs::remove_dir_all(there(WAITING_SAVE)).unwrap();
    w.does(Wanted::Restore).is_done();
    assert_eq!((contents(FILES), contents(DATA), w.looks().game), (save, data, "store"));
    assert!(!there(LIBRARY).exists() && !there(WORK).exists() && !there(SAVE_ON_ITS_WAY).exists());
}
