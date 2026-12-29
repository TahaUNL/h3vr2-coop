//! The tool as a process: what it is given, what it says, and that it ends. Instead of Venture's own this very program is started once more.
//!
//! A few things are asked of the one that lies in this program as well. It is never given a way to Meta: it is told to stay offline, or it is sent to a port
//! of this PC behind which nobody is.

use super::Folder;
use super::the_link::{behind, once_more, wait};
use crate::report::Stop;
use crate::venture::tool::{self, NAME, Program, Running, Said, Tool, VentureCli};
use crate::venture::words::{self, Means};
use crate::{game::{APP, APP_BUILD}, parts::VENTURE, venture};
use std::ffi::OsStr;
use std::fs;
use std::io::{BufRead, Write};
use std::path::PathBuf;
use std::process::Stdio;
use std::thread;
use std::time::{Duration, Instant};
use windows_sys::Win32::Foundation::{CloseHandle, WAIT_TIMEOUT};
use windows_sys::Win32::System::Diagnostics::Debug::GetErrorMode;
use windows_sys::Win32::System::Diagnostics::ToolHelp::{CreateToolhelp32Snapshot, PROCESSENTRY32W, Process32FirstW, Process32NextW, TH32CS_SNAPPROCESS};
use windows_sys::Win32::System::Threading::{OpenProcess, PROCESS_SYNCHRONIZE, WaitForSingleObject};

/// What the tool does here.
#[test]
#[ignore = "is started by the others"]
fn tool() {
    let words = behind();
    let words: Vec<_> = words.iter().map(|w| w.to_string_lossy()).collect();
    let (mut out, mut err) = (std::io::stdout(), std::io::stderr());
    match &words[..] {
        [w] if w == "around" => {
            let mut of_ours: Vec<_> = std::env::vars().filter(|(n, _)| n.to_uppercase().starts_with("VENTURE_") || n.to_uppercase().starts_with("QUESTPORT_")).collect();
            of_ours.sort();
            println!("\n{of_ours:?}\n{}\n{}\n", std::env::current_dir().unwrap().display(), unsafe { GetErrorMode() });
        }
        [w, ..] if w == "repeats" => println!("\n{words:?}"),
        [w] if w == "speaks" => {
            // A letter can come in two halves.
            for piece in [&b"https://a\n\xc4"[..], b"\x9f\n"] {
                err.write_all(piece).unwrap();
                err.flush().unwrap();
                thread::sleep(Duration::from_millis(100));
            }
            for line in std::io::stdin().lock().lines().map_while(Result::ok) {
                writeln!(err, "{} letters", line.len()).unwrap();
                if line == "enough" {
                    write!(out, "its last word").unwrap();
                    std::process::exit(0);
                }
            }
            std::process::exit(3);
        }
        [w] if w == "deaf" => thread::sleep(Duration::from_secs(100)),
        [w] if w == "fails" => std::process::exit(1),
        _ => {}
    }
}

fn made_up(folder: &Folder) -> VentureCli {
    let me = std::env::current_exe().unwrap();
    let sha256 = crate::files::sha256(&me, &mut |_| Ok(())).unwrap();
    let front = ["--exact", "--ignored", "--nocapture", "tests::the_tool::tool", "--"].map(String::from).into();
    VentureCli::new(Program { sha256, bytes: Box::new(move || fs::read(&me).unwrap()), front, text: None, around: vec![] }, folder.0.join("tool"), folder.0.join("account"))
}

fn starts(tool: &VentureCli, word: &str) -> Box<dyn Running> {
    tool.start(&[OsStr::new(word)]).unwrap()
}

fn runs(process: u32) -> bool {
    unsafe {
        let it = OpenProcess(PROCESS_SYNCHRONIZE, 0, process);
        let runs = !it.is_null() && WaitForSingleObject(it, 0) == WAIT_TIMEOUT;
        CloseHandle(it);
        runs
    }
}

const SHORT: Duration = Duration::from_secs(20);

#[test]
fn what_is_around_it() {
    let folder = Folder::new();
    let t = made_up(&folder);
    // One of the tests has to be the one that sets them. No other one reads or starts anything that looks at these.
    unsafe {
        std::env::set_var("VENTURE_RUNTIME", "another");
        std::env::set_var("venture_data_dir", r"C:\another");
        std::env::set_var("QUESTPORT_X", "another");
    }
    let (good, said) = tool::run(&t, &["around"], SHORT).unwrap();
    let should = format!("\n{:?}\n{}\n3\n", [("VENTURE_DATA_DIR".to_string(), folder.0.join("account").display().to_string())], folder.0.join("tool").display());
    // Windows makes no difference between large and small letters in a name.
    assert!(good && said.out.to_lowercase().contains(&should.to_lowercase()), "{said:?}\n{should}");
    assert!(!said.out.contains("another"), "{said:?}");
}

#[test]
fn what_it_says_and_hears() {
    let folder = Folder::new();
    let t = made_up(&folder);
    let mut it = starts(&t, "speaks");
    assert!(wait(20, || it.said().err.contains("ğ\n")), "{:?}", it.said());
    assert!(it.said().err.contains("https://a\n") && !it.said().err.contains('\u{fffd}'));
    assert_eq!(it.ended(), None);
    it.give("x".repeat(30_000));
    it.give("enough".into());
    assert!(wait(20, || it.ended() == Some(true)));
    assert!(it.said().err.contains("30000 letters\n6 letters\n") && it.said().out.ends_with("its last word"), "{:?}", it.said());
    assert_eq!(tool::run(&t, &["fails"], SHORT).unwrap().0, false);
}

/// Each word arrives as it was given: a folder can have nearly everything in its name.
#[test]
fn it_hears_every_word_as_it_is() {
    let folder = Folder::new();
    let words = ["repeats", "a b", r"C:\Çağrı's 名\100% & ^x\", r#"say "yes" or \"no\\""#, "", r"\\", "%PATH% *.rs", "\u{1f32d}"];
    let (good, said) = tool::run(&made_up(&folder), &words, SHORT).unwrap();
    assert!(good && said.out.contains(&format!("\n{words:?}\n")), "{}", said.out);
}

/// It does not read, and more is given to it than its input holds: nobody waits for it.
#[test]
fn a_deaf_one() {
    let folder = Folder::new();
    let t = made_up(&folder);
    let mut it = starts(&t, "deaf");
    let began = Instant::now();
    for _ in 0..9 {
        it.give("x".repeat(30_000));
    }
    assert!(it.ended().is_none() && began.elapsed() < Duration::from_secs(2));
    it.end();
    assert!(wait(10, || it.ended() == Some(false)));
    assert!(matches!(tool::run(&t, &["deaf"], Duration::from_millis(300)), Err(Stop::Say(_))));
    drop(it);
    // Nothing holds its folder any more.
    fs::remove_dir_all(folder.0.join("tool")).unwrap();
}

/// Somebody has put another file in its place. It is not started, and the right one takes its place again.
#[test]
fn it_is_always_the_right_file() {
    let folder = Folder::new();
    let t = made_up(&folder);
    let exe = folder.0.join("tool").join(NAME);
    fs::create_dir_all(exe.parent().unwrap()).unwrap();
    fs::write(&exe, "another program").unwrap();
    assert!(tool::run(&t, &["around"], SHORT).unwrap().0);
    // As long as it runs nobody can exchange it; and in between it is looked at each time.
    let it = starts(&t, "deaf");
    assert!(fs::write(&exe, "another program").is_err());
    drop(it);
    fs::write(&exe, "another program").unwrap();
    assert!(tool::run(&t, &["around"], SHORT).unwrap().0);

    // What this program has in itself is not what it should be, or something exchanges it at once: then nothing is started.
    let wrong = VentureCli::new(Program { sha256: "0".repeat(64), bytes: Box::new(|| b"x".into()), front: vec![], text: None, around: vec![] }, folder.0.join("wrong"), folder.0.join("account"));
    let Err(Stop::Say(says)) = tool::run(&wrong, &[], SHORT) else { panic!() };
    assert!(says.contains("An antivirus may be in the way"), "{says}");
}

/// The program ends while it runs. Nothing is started after that.
#[test]
fn it_ends_when_the_program_ends() {
    let folder = Folder::new();
    let t = made_up(&folder);
    let mut it = starts(&t, "deaf");
    t.close();
    assert!(wait(5, || it.ended() == Some(false)));
    assert!(matches!(tool::run(&t, &["around"], SHORT), Err(Stop::Cancelled)));
}

#[test]
#[ignore = "is started by the others"]
fn the_program_that_crashes() {
    if let [folder] = &behind()[..] {
        let folder = Folder(PathBuf::from(folder));
        let t = made_up(&folder);
        let _it = starts(&t, "deaf");
        println!("it runs");
        std::io::stdout().flush().unwrap();
        thread::sleep(Duration::from_secs(100));
    }
}

/// Nobody is left who could end it, and it ends all the same.
#[test]
fn it_ends_when_the_program_crashes() {
    let folder = Folder::new();
    let mut program = once_more("tests::the_tool::the_program_that_crashes").arg(&folder.0).stdout(Stdio::piped()).spawn().unwrap();
    let mut lines = std::io::BufReader::new(program.stdout.take().unwrap()).lines();
    assert!(lines.any(|l| l.unwrap().contains("it runs")));
    let list = || {
        let said = std::process::Command::new("powershell").args(["-NoProfile", "-Command", "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ExecutablePath)\" }"]).output().unwrap();
        String::from_utf8_lossy(&said.stdout).lines().filter(|l| l.contains(&*folder.0.to_string_lossy())).filter_map(|l| l.split(' ').next()?.parse().ok()).collect::<Vec<u32>>()
    };
    let running = list();
    assert_eq!(running.len(), 1);
    assert!(runs(running[0]));
    program.kill().unwrap();
    program.wait().unwrap();
    assert!(wait(5, || !runs(running[0])));
}

#[test]
#[ignore = "is started by the others"]
fn the_program_that_starts_it_all_the_time() {
    if let [folder, exe] = &behind()[..] {
        let (folder, exe) = (PathBuf::from(folder), fs::read(exe).unwrap());
        let sha256 = crate::files::sha256_of(&exe);
        let t = VentureCli::new(Program { sha256, bytes: Box::new(move || exe.clone()), front: vec![], text: None, around: vec![] }, folder.join("tool"), folder.join("account"));
        drop(starts(&t, "/?"));
        println!("it begins");
        std::io::stdout().flush().unwrap();
        loop {
            drop(starts(&t, "/?"));
        }
    }
}

/// The processes that this one has started, and that are still there. Of one that has not begun yet Windows says neither its path nor anything else.
pub fn started_by(process: u32) -> Vec<u32> {
    unsafe {
        let (all, mut it): (_, PROCESSENTRY32W) = (CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0), std::mem::zeroed());
        it.dwSize = size_of::<PROCESSENTRY32W>() as u32;
        let (mut more, mut found) = (Process32FirstW(all, &mut it), vec![]);
        while more != 0 {
            let name: Vec<u16> = it.szExeFile.iter().copied().take_while(|c| *c != 0).collect();
            if it.th32ParentProcessID == process && String::from_utf16_lossy(&name) == NAME {
                found.push(it.th32ProcessID);
            }
            more = Process32NextW(all, &mut it);
        }
        CloseHandle(all);
        found
    }
}

/// The program is killed while it starts the tool, at whatever moment of that. The tool does not stay behind.
#[test]
fn nothing_stays_whenever_the_program_is_killed() {
    let folder = Folder::new();
    // A small one, so that nearly all of the time goes into the start itself.
    let small = PathBuf::from(std::env::var_os("SystemRoot").unwrap()).join(r"System32\cmd.exe");
    let mut left = 0;
    for turn in 0..60 {
        let mut program = once_more("tests::the_tool::the_program_that_starts_it_all_the_time").args([&folder.0, &small]).stdout(Stdio::piped()).spawn().unwrap();
        let mut lines = std::io::BufReader::new(program.stdout.take().unwrap()).lines();
        assert!(lines.any(|l| l.unwrap().contains("it begins")));
        thread::sleep(Duration::from_micros(turn * 977 % 40_000));
        program.kill().unwrap();
        program.wait().unwrap();
        let mut still = vec![];
        if !wait(2, || { still = started_by(program.id()); still.is_empty() }) {
            left += 1;
            for process in still {
                let _ = std::process::Command::new("taskkill").args(["/F", "/PID", &process.to_string()]).output();
            }
        }
    }
    assert_eq!(left, 0, "of 60");
}

// ---------------------------------------------------------------- the one that lies in this program

/// It is told to stay offline. Even if it forgot that, there would be no way out.
fn ours(folder: &Folder) -> VentureCli {
    let nowhere = ["HTTPS_PROXY", "HTTP_PROXY", "ALL_PROXY"].map(|n| (n.into(), "http://127.0.0.1:9".into())).into();
    VentureCli::new(Program { around: nowhere, ..Program::ours() }, folder.0.join("tool"), folder.0.join("account"))
}

fn run_ours(folder: &Folder, words: &[&str]) -> (bool, Said) {
    tool::run(&ours(folder), words, Duration::from_secs(60)).unwrap()
}

#[test]
fn the_tool_itself() {
    assert_eq!(venture::what_the_tool_says().unwrap(), format!("Venture {}", venture::TOOL));
    let folder = Folder::new();
    let (good, said) = run_ours(&folder, &["--offline", "install", APP, "--build", APP_BUILD, "--to", "x"]);
    assert!(!good && words::meaning(&said.all(), false) != Means::Nothing, "{said:?}");
    let (_, said) = run_ours(&folder, &["--offline", "accounts", "remove", "1", "--yes"]);
    assert!(said.all().contains(words::NOBODY), "{said:?}");
    let (good, said) = run_ours(&folder, &["--offline", "accounts"]);
    assert!(good && said.out.trim() == "[]", "{said:?}");
    assert!(folder.0.join("account").is_dir(), "it keeps its things where it is told to");
    // Its licence, and where its source is, lie beside it.
    let text = fs::read_to_string(folder.0.join("tool").join("VENTURE.txt")).unwrap();
    assert!(text.contains("GNU GENERAL PUBLIC LICENSE") && text.contains("https://github.com/Villagers654/Venture"));
}

/// The one thing for which it would go to Meta, and it is sent to a port of this PC behind which nobody is.
#[test]
#[ignore = "starts the tool's sign-in, with a closed port of this PC as its only way out"]
fn without_a_way_out() {
    let folder = Folder::new();
    let (good, said) = run_ours(&folder, &["accounts", "sign-in"]);
    assert_eq!((good, words::meaning(&said.all(), false)), (false, Means::Connection), "{said:?}");
}

/// A new release could say something in other words, and then every refusal would be one that nobody knows.
#[test]
fn every_word_stands_in_it() {
    // Those with a number in them are put together when it runs.
    let as_it_has_them = |word: &'static str| match word {
        "(HTTP 429)" => "File server refused the transfer (HTTP ",
        "(HTTP 5" | "(HTTP 403)" | "(HTTP 401)" => "failed (HTTP ",
        word => word,
    };
    for word in words::all() {
        let word = as_it_has_them(word).as_bytes();
        assert!(VENTURE.bytes().windows(word.len()).any(|w| w == word), "{}", String::from_utf8_lossy(word));
    }
}
