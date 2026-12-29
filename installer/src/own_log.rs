//! What this program does itself: the same as stands under Details, in a file of its own. So it is still there when the window is gone, when somebody has restarted the PC, and when the program
//! has come to a bad end. One file for each start, the last five of them, in the program's own folder, and nobody gets them but whoever is given what "Save logs" makes.
//!
//! No line says who sits here: no number of an account or of a headset, no key, no address, no name that a player has given himself, and none of Windows. Each line is looked through before it is
//! written, by the same rules as the logs of the mod (src/hide.rs).

use crate::hide::{HIDDEN, Hider, Text};
use crate::people;
use crate::report::{Event, HIS_NAME_IS, Mark, with_his_folder_as};
use crate::system;
use std::collections::HashSet;
use std::fs::{self, File, OpenOptions};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::sync::mpsc::{Receiver, Sender, channel};
use std::thread;
use std::time::Duration;

/// So many starts are kept, and so large one of them can get.
const STARTS: usize = 5;
const MOST: u64 = 1 << 20;

/// Until it has begun nothing is written, and when nothing can be, the program goes on without it: it needs none of it.
#[derive(Default)]
pub struct OwnLog {
    inside: Mutex<Inside>,
    /// Those that are known from elsewhere: his own in the game, and that of Windows.
    names: Mutex<Vec<String>>,
}

#[derive(Default)]
struct Inside {
    /// None: it has not begun.
    folder: Option<PathBuf>,
    open: Option<Open>,
    /// The disk has not taken a line: there was no room, or another program had the file. The next one tries again, and says so.
    lacks: bool,
}

struct Open {
    file: File,
    path: PathBuf,
    size: u64,
    /// Whoever sees to it that it is on the disk.
    disk: Sender<Option<File>>,
}

impl OwnLog {
    pub fn begins(&self, folder: &Path, first: &str) {
        self.knows(&std::env::var("USERNAME").unwrap_or_default());
        *self.inside.lock().unwrap() = Inside { folder: Some(folder.into()), ..Inside::default() };
        self.line(first);
    }

    pub fn knows(&self, name: &str) {
        let mut names = self.names.lock().unwrap();
        if !name.trim().is_empty() && !names.iter().any(|n| n == name.trim()) {
            names.push(name.trim().into());
        }
    }

    pub fn names(&self) -> Vec<String> {
        self.names.lock().unwrap().clone()
    }

    /// Windows has it at once: whatever ends the program next, this line is there. A moment later it is on the disk as well, for a PC that loses its power; the work doesn't wait for that.
    pub fn line(&self, text: &str) {
        let mut inside = self.inside.lock().unwrap();
        let Some(folder) = inside.folder.clone() else { return };
        let line = |text: &str| format!("{} {}\r\n", &system::now()[11..].replace('.', ":"), text.replace('\n', "\r\n         "));
        let missing = if inside.lacks { line("... some lines are missing here: this PC didn't take them") } else { String::new() };
        inside.lacks = inside.write(&folder, &(missing + &line(&self.clean(text)))).is_err();
    }

    /// As under Details. How far something is changes ten times a second, and nobody needs that afterwards.
    pub fn event(&self, e: &Event) {
        self.line(&match e {
            Event::Part { .. } | Event::All { .. } | Event::On => return,
            Event::Plan { steps } => format!("steps: {}", steps.iter().map(|s| s.id).collect::<Vec<_>>().join(", ")),
            Event::Step { text, .. } => format!("== {text}"),
            Event::End { text, .. } => format!("== done: {text}"),
            Event::Line { mark, text } => format!("{}{text}", match mark { Mark::Plain => "   ", Mark::Good => " + ", Mark::Careful => " ! ", Mark::Run => " > " }),
            Event::Ask { title, text, tick, .. } => format!(" ? {title}\n{text}{}", tick.as_ref().map_or(String::new(), |t| format!("\n[ ] {t}"))),
            Event::Wait { title, text, .. } => format!(" ? waits: {title}\n{text}"),
            Event::Done { title, .. } => format!("== the end: {title}"),
            Event::Failed { text, .. } => format!("== it stopped here: {text}"),
            Event::Stopped { text, .. } => format!("== {text}"),
            Event::News { version } => format!("a newer version is out: {version}"),
        });
    }

    /// Everything that somebody may see. For what he copies out of the window, too.
    pub fn clean(&self, text: &str) -> String {
        let text = with_his_folder_as(text, r"%USERPROFILE%\");
        // A name can be a word like any other one, and then only this sentence says that it is one.
        let without = |line: &str| match line.split_once(HIS_NAME_IS) {
            Some((before, name)) if !name.trim().is_empty() => format!("{before}{HIS_NAME_IS}{HIDDEN}{}", if name.ends_with('\r') { "\r" } else { "" }),
            _ => line.into(),
        };
        let text = text.split('\n').map(without).collect::<Vec<String>>().join("\n");
        let (all, known) = (Text(&text, |_| false), self.names());
        // To look up the words of the logs takes a moment. It needs none of them as long as nobody's name stands there.
        let (none, is_there) = (HashSet::new(), known.iter().any(|n| text.contains(&n[..])));
        Hider::for_all(&[Text(&text, |_| false)], &known, if is_there { people::words_of_the_mod() } else { &none }).hide(&all)
    }
}

impl Inside {
    fn write(&mut self, folder: &Path, line: &str) -> io::Result<()> {
        let o = match &mut self.open {
            Some(o) => o,
            none => none.insert(new_file(folder)?),
        };
        let mut line = line.to_string();
        if self.lacks {
            // The file can be another one by now, or gone, and half of a line can be the last thing in it.
            o.file = opens(&o.path)?;
            let size = o.file.metadata()?.len();
            if size > o.size {
                line.insert_str(0, "\r\n");
            }
            o.size = size;
            let _ = o.disk.send(o.file.try_clone().ok());
        }
        if o.size + line.len() as u64 > MOST {
            shorten(o)?;
        }
        o.file.write_all(line.as_bytes())?;
        o.size += line.len() as u64;
        let _ = o.disk.send(None);
        Ok(())
    }
}

/// The files of the last starts, the oldest first: their names begin with the time.
fn files_in(folder: &Path) -> Vec<PathBuf> {
    let mut all: Vec<PathBuf> = fs::read_dir(folder).into_iter().flatten().flatten().map(|e| e.path()).filter(|p| p.is_file() && p.extension().is_some_and(|e| e == "log")).collect();
    all.sort();
    all
}

/// The same with what stands in them.
pub fn of_the_last_starts(folder: &Path) -> Vec<(String, String)> {
    let read = |p: PathBuf| Some((p.file_name()?.to_string_lossy().into_owned(), String::from_utf8_lossy(&fs::read(&p).ok()?).into_owned()));
    files_in(folder).into_iter().filter_map(read).collect()
}

fn opens(path: &Path) -> io::Result<File> {
    OpenOptions::new().append(true).create(true).open(path)
}

/// Hears of each line, and of another file. It ends with the log.
fn onto_the_disk(hears: Receiver<Option<File>>) {
    let mut file = None;
    while let Ok(new) = hears.recv() {
        file = new.or(file);
        thread::sleep(Duration::from_millis(150));
        while let Ok(new) = hears.try_recv() {
            file = new.or(file);
        }
        let _ = file.as_ref().map(File::sync_data);
    }
}

fn new_file(folder: &Path) -> io::Result<Open> {
    fs::create_dir_all(folder)?;
    let all = files_in(folder);
    for old in &all[..all.len().saturating_sub(STARTS - 1)] {
        let _ = fs::remove_file(old);
    }
    let time = system::now();
    let path = (1..).map(|n| folder.join(if n == 1 { format!("{time}.log") } else { format!("{time}-{n}.log") })).find(|p| !p.exists()).expect("one of them is free");
    let (file, (disk, hears)) = (opens(&path)?, channel());
    let _ = disk.send(file.try_clone().ok());
    thread::spawn(move || onto_the_disk(hears));
    Ok(Open { file, path, size: 0, disk })
}

/// How it began and what was last: whoever looks for a fault needs both. What is between them goes.
fn shorten(o: &mut Open) -> io::Result<()> {
    let all = fs::read(&o.path)?;
    let ends = |at: usize| all[at..].iter().position(|b| *b == b'\n').map_or(all.len(), |n| at + n + 1);
    let (first, last) = (ends(MOST as usize / 4), ends(all.len() - MOST as usize / 2));
    let short = [&all[..first], b"         ... what was here is left out, because the file is too large\r\n", &all[last..]].concat();
    let new = o.path.with_extension("new");
    fs::write(&new, &short)?;
    // It can't take the place of a file that is open.
    o.file = opens(&new)?;
    fs::remove_file(&o.path)?;
    fs::rename(&new, &o.path)?;
    (o.file, o.size) = (opens(&o.path)?, short.len() as u64);
    let _ = o.disk.send(o.file.try_clone().ok());
    Ok(())
}
