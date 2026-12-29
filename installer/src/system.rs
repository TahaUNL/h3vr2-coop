//! Small things that Windows does for the program.

use std::ffi::OsStr;
use std::os::windows::ffi::OsStrExt;
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::ptr::{null, null_mut};
use windows::System::UserProfile::GlobalizationPreferences;
use windows_sys::Win32::Globalization::{WC_NO_BEST_FIT_CHARS, WideCharToMultiByte};
use windows_sys::Win32::System::Console::{ATTACH_PARENT_PROCESS, AttachConsole};
use windows_sys::Win32::System::LibraryLoader::{LOAD_LIBRARY_SEARCH_SYSTEM32, SetDefaultDllDirectories};
use windows_sys::Win32::System::Registry::{HKEY_CURRENT_USER, RRF_RT_REG_DWORD, RegGetValueW};
#[cfg(not(test))]
use windows_sys::Win32::System::SystemInformation::GetLocalTime;
use windows_sys::Win32::UI::Shell::ShellExecuteW;
use windows_sys::Win32::UI::WindowsAndMessaging::{MB_ICONINFORMATION, MessageBoxW, SW_SHOWNORMAL};

pub fn wide(s: impl AsRef<OsStr>) -> Vec<u16> {
    s.as_ref().encode_wide().chain([0]).collect()
}

/// Whatever library is asked for by its bare name comes out of the folder of Windows, also those that Windows' own libraries ask for. By itself the one that lies
/// beside this program would be taken first, and it lies where everything lands that has ever been downloaded. Those that it cannot begin without are loaded
/// before this: for them the linker has written down the same (build.rs).
pub fn libraries_only_from_windows() {
    unsafe { SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) };
}

/// The time as it stands in the name of a folder: "2026-12-25 15.04.05"
#[cfg(not(test))]
pub fn now() -> String {
    let mut t = unsafe { std::mem::zeroed() };
    unsafe { GetLocalTime(&mut t) };
    format!("{}-{:02}-{:02} {:02}.{:02}.{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond)
}

/// In the tests a second passes each time that somebody asks. In one second two copies would get the same name by chance, also on two PCs, and that has
/// hidden mistakes before.
#[cfg(test)]
pub fn now() -> String {
    static SECONDS: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
    let n = SECONDS.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
    format!("2026-12-{:02} {:02}.{:02}.{:02}", 1 + n / 86400 % 28, n / 3600 % 24, n / 60 % 60, n % 60)
}

/// How large he wants letters everywhere, 1.0 to 2.25 ("Text size" in the settings of Windows). It comes on top of the scale of a screen.
pub fn text_size() -> f64 {
    let (mut percent, mut size) = (100u32, 4u32);
    let read = unsafe { RegGetValueW(HKEY_CURRENT_USER, wide(r"Software\Microsoft\Accessibility").as_ptr(), wide("TextScaleFactor").as_ptr(), RRF_RT_REG_DWORD, null_mut(), (&raw mut percent).cast(), &mut size) };
    if read == 0 { f64::from(percent.clamp(100, 225)) / 100.0 } else { 1.0 }
}

/// His languages as they stand in the settings of Windows, the one that he likes best first: "en-US", "tr". Somebody who types Japanese has Japanese among them, also when his menus
/// are English. The other question with nearly this name, GetUserPreferredUILanguages, is about the menus only. Empty: Windows doesn't say it.
pub fn languages() -> Vec<String> {
    GlobalizationPreferences::Languages().map(|all| all.into_iter().map(|tag| tag.to_string()).collect()).unwrap_or_default()
}

/// Whether this code page of Windows has the character itself, and not only one that looks like it.
pub fn is_in_code_page(c: char, page: u32) -> bool {
    let (mut wide, mut bytes, mut another) = ([0; 2], [0u8; 4], 0);
    let wide = c.encode_utf16(&mut wide);
    let written = unsafe { WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, wide.as_ptr(), wide.len() as i32, bytes.as_mut_ptr(), bytes.len() as i32, null(), &mut another) };
    written > 0 && another == 0
}

/// Opens a folder, a file or a page with whatever he has for it.
pub fn open(what: impl AsRef<OsStr>) {
    unsafe { ShellExecuteW(null_mut(), null(), wide(what).as_ptr(), null(), null(), SW_SHOWNORMAL) };
}

/// The folder of Windows. Its programs are started from there by their whole path: of a bare name the one beside this program would be taken first, and that is in
/// the folder where everything lies that has ever been downloaded.
pub fn windows() -> PathBuf {
    std::env::var_os("SystemRoot").unwrap_or(r"C:\Windows".into()).into()
}

/// Opens the folder in which this file lies, with the file chosen in it.
pub fn show_in_folder(file: &Path) {
    let _ = Command::new(windows().join("explorer.exe")).raw_arg(format!("/select,\"{}\"", file.display())).spawn();
}

/// For what has to be said when there is no window.
pub fn message(text: &str) {
    unsafe { MessageBoxW(null_mut(), wide(text).as_ptr(), wide("H3VR2 Co-op").as_ptr(), MB_ICONINFORMATION) };
}

/// A program with a window has no console of its own. From here on this one writes into that of whoever has started it.
pub fn use_the_console() {
    unsafe { AttachConsole(ATTACH_PARENT_PROCESS) };
}
