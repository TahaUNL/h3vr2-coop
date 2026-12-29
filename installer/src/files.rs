//! Files on the PC: hashes, copies, hard links, free space.

use crate::system::wide;
use sha2::{Digest, Sha256};
use std::fs::{self, File, OpenOptions};
use std::io::{self, Read, Write};
use std::os::windows::fs::OpenOptionsExt;
use std::os::windows::io::AsRawHandle;
use std::path::{Path, PathBuf};
use std::ptr::null_mut;
use std::thread;
use std::time::{Duration, Instant};
use windows_sys::Win32::Storage::FileSystem::{BY_HANDLE_FILE_INFORMATION, DELETE, GetDiskFreeSpaceExW, GetFileInformationByHandle, GetVolumeInformationW, GetVolumePathNameW};

/// Is told how many more bytes are done; an error of it ends the work.
pub type OnBytes<'a> = &'a mut dyn FnMut(u64) -> io::Result<()>;

pub fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

pub fn sha256_of(bytes: &[u8]) -> String {
    hex(&Sha256::digest(bytes))
}

/// The SHA-256 of a file; what is read goes to the other one, if there is one.
fn run_through(from: &Path, mut to: Option<&mut File>, on: OnBytes) -> io::Result<String> {
    let (mut file, mut sha, mut b) = (patiently(10, || File::open(from))?, Sha256::new(), vec![0; 4 << 20]);
    loop {
        let n = file.read(&mut b)?;
        if n == 0 {
            return Ok(hex(&sha.finalize()));
        }
        sha.update(&b[..n]);
        if let Some(f) = &mut to {
            f.write_all(&b[..n])?;
        }
        on(n as u64)?;
    }
}

pub fn sha256(file: &Path, on: OnBytes) -> io::Result<String> {
    run_through(file, None, on)
}

/// What is not finished has another name: a whole file is one that carries its own.
pub fn unfinished(file: &Path) -> PathBuf {
    let mut n = file.as_os_str().to_owned();
    n.push(".part");
    n.into()
}

/// Windows says so when somebody else has a file open: access denied, sharing violation, lock violation, a part of it is mapped.
pub fn in_use(e: &io::Error) -> bool {
    matches!(e.raw_os_error(), Some(5 | 32 | 33 | 1224))
}

/// An antivirus can hold a fresh file for a while, and so can others: then it is tried again, for so many seconds at most.
pub fn patiently<T>(seconds: u64, mut what: impl FnMut() -> io::Result<T>) -> io::Result<T> {
    let until = Instant::now() + Duration::from_secs(seconds);
    loop {
        match what() {
            Err(e) if in_use(&e) && Instant::now() < until => thread::sleep(Duration::from_millis(200)),
            end => return end,
        }
    }
}

/// All of a file that has only just been written.
pub fn fresh(file: &Path) -> io::Result<Vec<u8>> {
    patiently(10, || fs::read(file))
}

/// Gives what is finished its own name; what had that name before goes.
pub fn put_in_place(part: &Path, to: &Path) -> io::Result<()> {
    patiently(10, || match fs::rename(part, to) {
        // Nothing can take the place of a write-protected file, but it can be removed. The other names that it may have stay.
        Err(e) if in_use(&e) && fs::metadata(to).is_ok_and(|m| m.is_file() && m.permissions().readonly()) => fs::remove_file(to).and_then(|_| fs::rename(part, to)),
        end => end,
    })
}

/// Copies a file and returns the SHA-256 of what has been read.
pub fn copy(from: &Path, to: &Path, on: OnBytes) -> io::Result<String> {
    let mut f = File::create(to)?;
    let sha = run_through(from, Some(&mut f), on)?;
    f.sync_all().map(|_| sha)
}

/// Writes a file whole or not at all, and reads it again. Its folder is made if it is not there.
pub fn write(to: &Path, bytes: &[u8]) -> io::Result<()> {
    let part = unfinished(to);
    let written = || {
        fs::create_dir_all(to.parent().unwrap_or(to))?;
        let mut f = File::create(&part)?;
        // What only stands in the memory of the PC is gone when its plug is pulled, and the name would already be the right one.
        f.write_all(bytes).and_then(|_| f.sync_all())?;
        drop(f);
        if fresh(&part)? != bytes {
            return Err(io::Error::other("it is not what has been written"));
        }
        put_in_place(&part, to)
    };
    written().inspect_err(|_| _ = fs::remove_file(&part))
}

/// One file under two names, or by two ways? An error when that cannot be known.
pub fn same_file(a: &Path, b: &Path) -> io::Result<bool> {
    let id = |p: &Path| {
        let f = File::open(p)?;
        let mut i: BY_HANDLE_FILE_INFORMATION = unsafe { std::mem::zeroed() };
        if unsafe { GetFileInformationByHandle(f.as_raw_handle(), &mut i) } == 0 {
            return Err(io::Error::last_os_error());
        }
        Ok((i.dwVolumeSerialNumber, i.nFileIndexHigh, i.nFileIndexLow))
    };
    let (x, y) = (id(a)?, id(b)?);
    // Some network drives give every file the number 0.
    Ok(x == y && (x.1 | x.2 != 0 || fs::canonicalize(a)? == fs::canonicalize(b)?))
}

/// What a drive has room for.
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Disk {
    /// None: Windows does not say it.
    pub free: Option<u64>,
    /// The largest file that it can hold, whatever room there is.
    pub largest: u64,
}

/// The folder itself, or the one in which it will be made.
pub fn nearest(folder: &Path) -> Option<&Path> {
    folder.ancestors().find(|p| p.is_dir())
}

/// The drive on which this folder is or will be.
pub fn disk(folder: &Path) -> Disk {
    let mut disk = Disk { free: None, largest: u64::MAX };
    let Some(there) = nearest(folder) else { return disk };
    let name = wide(there);
    let (mut free, mut drive, mut system) = (0, [0u16; 512], [0u16; 32]);
    unsafe {
        if GetDiskFreeSpaceExW(name.as_ptr(), &mut free, null_mut(), null_mut()) != 0 {
            disk.free = Some(free);
        }
        if GetVolumePathNameW(name.as_ptr(), drive.as_mut_ptr(), drive.len() as u32) != 0
            && GetVolumeInformationW(drive.as_ptr(), null_mut(), 0, null_mut(), null_mut(), null_mut(), system.as_mut_ptr(), system.len() as u32) != 0
        {
            let end = system.iter().position(|c| *c == 0).unwrap_or(system.len());
            disk.largest = largest_on(&String::from_utf16_lossy(&system[..end]));
        }
    }
    disk
}

/// Sticks and cards often have one of the old kinds, FAT32 or FAT.
fn largest_on(file_system: &str) -> u64 {
    if file_system.starts_with("FAT") { u64::from(u32::MAX) } else { u64::MAX }
}

/// Can something be written into this folder? What Windows says about rights is not always so (a protected folder, a locked stick), so it is tried.
pub fn can_be_written(folder: &Path) -> bool {
    let probe = folder.join(format!(".h3vr2-coop-{}", std::process::id()));
    let made = File::create_new(&probe).is_ok();
    let _ = fs::remove_file(&probe);
    made
}

/// May this file get another name? Somebody else can have put it there: then it is protected, although anybody may lay something beside it. That it is open just
/// now, or runs, does not matter.
pub fn can_be_renamed(file: &Path) -> bool {
    !patiently(1, || OpenOptions::new().access_mode(DELETE).open(file)).is_err_and(|e| e.raw_os_error() == Some(5))
}

/// All files below a folder, as paths below it, in a fixed order.
pub fn below(folder: &Path) -> io::Result<Vec<PathBuf>> {
    let (mut all, mut folders) = (Vec::new(), vec![PathBuf::new()]);
    while let Some(f) = folders.pop() {
        for e in fs::read_dir(folder.join(&f))? {
            let e = e?;
            let name = f.join(e.file_name());
            if e.file_type()?.is_dir() { folders.push(name) } else { all.push(name) }
        }
    }
    all.sort();
    Ok(all)
}

/// "2.4 GB", "106 MB", "7 KB"
pub fn size_text(bytes: u64) -> String {
    match bytes {
        0x4000_0000.. => format!("{:.1} GB", bytes as f64 / (1u64 << 30) as f64),
        0x10_0000.. => format!("{:.0} MB", bytes as f64 / (1u64 << 20) as f64),
        _ => format!("{} KB", bytes.div_ceil(1 << 10)),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::report::{Report, Stop};
    use std::process::Command;

    struct Folder(PathBuf);

    impl Drop for Folder {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    fn folder(name: &str) -> Folder {
        let f = std::env::temp_dir().join(format!("h3vr2-coop-files-{}-{name}", std::process::id()));
        fs::create_dir_all(&f).unwrap();
        Folder(f)
    }

    /// An antivirus looks at a file as soon as it is there.
    #[test]
    fn somebody_has_it_open_for_a_moment() {
        let f = folder("open");
        let file = f.0.join("a file");
        write(&file, b"before").unwrap();
        let held = OpenOptions::new().read(true).share_mode(1).open(&file).unwrap(); // others may read it, and nothing else
        let lets_go = thread::spawn(move || {
            thread::sleep(Duration::from_millis(500));
            drop(held);
        });
        write(&file, b"after").unwrap();
        lets_go.join().unwrap();
        // Alone: nobody else may even read it.
        let held = OpenOptions::new().read(true).share_mode(0).open(&file).unwrap();
        let lets_go = thread::spawn(move || {
            thread::sleep(Duration::from_millis(500));
            drop(held);
        });
        assert_eq!(fresh(&file).unwrap(), b"after");
        lets_go.join().unwrap();
        assert_eq!(fs::read(&file).unwrap(), b"after");
        assert_eq!(below(&f.0).unwrap(), [PathBuf::from("a file")]);
        // For good: he hears what the matter is.
        let Stop::Say(says) = Report::quiet().no(io::Error::from_raw_os_error(32), &file) else { panic!() };
        assert!(says.contains("Another program may have it open"), "{says}");
    }

    #[test]
    fn the_drive_and_what_goes_onto_it() {
        assert_eq!((largest_on("FAT32"), largest_on("FAT")), (4_294_967_295, 4_294_967_295));
        assert_eq!((largest_on("exFAT"), largest_on("NTFS"), largest_on("")), (u64::MAX, u64::MAX, u64::MAX));
        let f = folder("drive");
        let will_be = f.0.join("not").join("there yet");
        assert!(disk(&will_be).free.is_some_and(|free| free > 0) && nearest(&will_be) == Some(&f.0));
        assert_eq!(disk(Path::new(r"\\?\nowhere")).free, None);
        assert!(can_be_written(&f.0) && !can_be_written(&will_be));
        assert_eq!(below(&f.0).unwrap(), Vec::<PathBuf>::new(), "nothing is left of it");
    }

    #[test]
    fn a_file_that_keeps_its_name() {
        let f = folder("protected");
        let (file, me) = (f.0.join("Installer.exe"), std::env::var("USERNAME").unwrap());
        fs::copy(r"C:\Windows\System32\PING.EXE", &file).unwrap();
        let mut child = patiently(10, || Command::new(&file).args(["-n", "60", "127.0.0.1"]).stdout(std::process::Stdio::null()).spawn()).unwrap();
        assert!(can_be_renamed(&file), "while it runs");
        child.kill().and_then(|_| child.wait()).unwrap();
        let rights = |of: &Path, change: &[&str]| assert!(Command::new("icacls").arg(of).args(change).output().unwrap().status.success());
        // The folder takes new files, and this one is not for him to touch.
        rights(&f.0, &["/deny", &format!("{me}:(DC)")]);
        rights(&file, &["/deny", &format!("{me}:(DE)")]);
        let (may, takes_more) = (can_be_renamed(&file), can_be_written(&f.0));
        let moved = fs::rename(&file, f.0.join("another name.exe"));
        rights(&file, &["/remove:d", &me]);
        rights(&f.0, &["/remove:d", &me]);
        assert!(!may && takes_more && moved.is_err(), "{may} {takes_more} {moved:?}");
        assert!(can_be_renamed(&file));
    }

    #[test]
    fn a_copy_and_a_second_name() {
        let f = folder("copy");
        let (a, b, c) = (f.0.join("a"), f.0.join("b"), f.0.join("c"));
        let bytes: Vec<u8> = (0..5_000_000u32).map(|n| (n * 7 / 3) as u8).collect();
        fs::write(&a, &bytes).unwrap();
        let mut done = 0;
        assert_eq!(copy(&a, &b, &mut |n| { done += n; Ok(()) }).unwrap(), sha256_of(&bytes));
        assert!(fs::read(&b).unwrap() == bytes && done == bytes.len() as u64);
        fs::hard_link(&a, &c).unwrap();
        assert!(same_file(&a, &c).unwrap() && !same_file(&a, &b).unwrap());
        assert_eq!(copy(&a, &b, &mut |_| Err(io::Error::other("stopped"))).unwrap_err().to_string(), "stopped");
    }
}
