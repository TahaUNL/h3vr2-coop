//! The user's own part of the registry, value by value: what is there comes back with its type and all its bytes, also when it is no proper text.

use crate::system::wide;
use serde::{Deserialize, Serialize};
use std::io;
use std::ptr::{null, null_mut};
use windows_sys::Win32::Foundation::{ERROR_ACCESS_DENIED, ERROR_FILE_NOT_FOUND, ERROR_KEY_DELETED, ERROR_PATH_NOT_FOUND, ERROR_SUCCESS};
use windows_sys::Win32::System::Environment::ExpandEnvironmentStringsW;
use windows_sys::Win32::System::Registry::{
    HKEY, HKEY_CLASSES_ROOT, HKEY_CURRENT_USER, KEY_READ, REG_EXPAND_SZ, REG_SZ, RegCloseKey, RegDeleteKeyValueW, RegDeleteKeyW, RegFlushKey, RegOpenKeyExW, RegQueryInfoKeyW, RegQueryValueExW,
    RegSetKeyValueW,
};
use windows_sys::Win32::UI::Shell::{ASSOCF_IS_PROTOCOL, ASSOCSTR, AssocQueryStringW};

/// For the tests: is told what is read or changed next, and where. An error of it is one of the registry.
#[cfg(test)]
pub type Before = Box<dyn FnMut(&str, &str) -> io::Result<()>>;

#[cfg(test)]
thread_local! {
    pub static BEFORE: std::cell::RefCell<Option<Before>> = const { std::cell::RefCell::new(None) };
    /// The disk is left alone: for whoever goes through this a thousand times.
    pub static NO_DISK: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}

#[cfg(test)]
fn before(what: &str, key: &str) -> io::Result<()> {
    // It can look at the registry itself, and is not told of that.
    let Some(mut tell) = BEFORE.take() else { return Ok(()) };
    let come = tell(what, key);
    BEFORE.set(Some(tell));
    come
}

#[cfg(not(test))]
fn before(_: &str, _: &str) -> io::Result<()> {
    Ok(())
}

#[derive(Clone, PartialEq, Debug, Serialize, Deserialize)]
pub struct Value {
    pub kind: u32,
    pub bytes: Vec<u8>,
}

impl Value {
    pub fn text(text: &str) -> Self {
        Value { kind: REG_SZ, bytes: wide(text).into_iter().flat_map(u16::to_le_bytes).collect() }
    }

    #[cfg(test)]
    pub fn of_bytes(bytes: &[u8]) -> Self {
        Value { kind: windows_sys::Win32::System::Registry::REG_BINARY, bytes: bytes.into() }
    }

    /// Nothing when it is no text at all. Names of variables stay in it as they stand there.
    pub fn as_text(&self) -> Option<String> {
        [REG_SZ, REG_EXPAND_SZ].contains(&self.kind).then_some(())?;
        let letters: Vec<u16> = self.bytes.chunks_exact(2).map(|b| u16::from_le_bytes([b[0], b[1]])).take_while(|c| *c != 0).collect();
        Some(String::from_utf16_lossy(&letters))
    }

    /// As Windows reads it: "%ProgramFiles%" is a folder.
    pub fn as_windows_reads_it(&self) -> Option<String> {
        let text = self.as_text()?;
        if self.kind != REG_EXPAND_SZ {
            return Some(text);
        }
        let mut whole = vec![0; 1 << 15];
        let n = unsafe { ExpandEnvironmentStringsW(wide(&text).as_ptr(), whole.as_mut_ptr(), whole.len() as u32) } as usize;
        (1..=whole.len()).contains(&n).then(|| String::from_utf16_lossy(&whole[..n - 1]))
    }
}

struct Key(HKEY);

impl Drop for Key {
    fn drop(&mut self) {
        unsafe { RegCloseKey(self.0) };
    }
}

fn good(answer: u32) -> io::Result<()> {
    if answer == ERROR_SUCCESS { Ok(()) } else { Err(io::Error::from_raw_os_error(answer as i32)) }
}

/// What is not there is no error, also when somebody has taken it away just now, between opening and asking; what may not be read is one.
fn there<T>(come: io::Result<T>) -> io::Result<Option<T>> {
    match come {
        Err(e) if [ERROR_FILE_NOT_FOUND, ERROR_PATH_NOT_FOUND, ERROR_KEY_DELETED].contains(&(e.raw_os_error().unwrap_or(0) as u32)) => Ok(None),
        come => come.map(Some),
    }
}

fn open(root: HKEY, key: &str) -> io::Result<Option<Key>> {
    let mut k = null_mut();
    there(good(unsafe { RegOpenKeyExW(root, wide(key).as_ptr(), 0, KEY_READ, &mut k) }).map(|_| Key(k)))
}

fn read_below(root: HKEY, key: &str, name: &str) -> io::Result<Option<Value>> {
    let Some(k) = open(root, key)? else { return Ok(None) };
    let (name, mut kind, mut size) = (wide(name), 0, 0);
    if there(good(unsafe { RegQueryValueExW(k.0, name.as_ptr(), null(), &mut kind, null_mut(), &mut size) }))?.is_none() {
        return Ok(None);
    }
    let mut bytes = vec![0; size as usize];
    let come = there(good(unsafe { RegQueryValueExW(k.0, name.as_ptr(), null(), &mut kind, bytes.as_mut_ptr(), &mut size) }))?;
    bytes.truncate(size as usize);
    Ok(come.map(|_| Value { kind, bytes }))
}

/// `name` "": what the key itself says.
pub fn read(key: &str, name: &str) -> io::Result<Option<Value>> {
    before("read", key)?;
    read_below(HKEY_CURRENT_USER, key, name)
}

/// What counts for whoever opens a link or a file: the user's own, and behind it that of the whole PC.
pub fn read_in_force(key: &str, name: &str) -> io::Result<Option<Value>> {
    read_below(HKEY_CLASSES_ROOT, key, name)
}

/// What Windows itself says that it would do with such an address: `what` of it. None: nothing, or it can't say.
pub fn opens_with(scheme: &str, what: ASSOCSTR) -> Option<String> {
    let (scheme, verb, mut text) = (wide(scheme), wide("open"), vec![0; 1 << 15]);
    let mut n = text.len() as u32;
    let come = unsafe { AssocQueryStringW(ASSOCF_IS_PROTOCOL, what, scheme.as_ptr(), verb.as_ptr(), text.as_mut_ptr(), &mut n) };
    (come == 0).then(|| String::from_utf16_lossy(text.split(|c| *c == 0).next().unwrap_or_default()))
}

/// The key is made if it is not there.
pub fn write(key: &str, name: &str, value: &Value) -> io::Result<()> {
    // Behind a text without an end Windows looks further, and takes a zero that happens to be there along with it. So something else stands there.
    let bytes = [&value.bytes[..], &[0xff; 2]].concat();
    before("write", key)?;
    good(unsafe { RegSetKeyValueW(HKEY_CURRENT_USER, wide(key).as_ptr(), wide(name).as_ptr(), value.kind, bytes.as_ptr().cast(), value.bytes.len() as u32) })
}

pub fn delete(key: &str, name: &str) -> io::Result<()> {
    before("delete", key)?;
    there(good(unsafe { RegDeleteKeyValueW(HKEY_CURRENT_USER, wide(key).as_ptr(), wide(name).as_ptr()) })).map(|_| ())
}

pub fn exists(key: &str) -> io::Result<bool> {
    open(HKEY_CURRENT_USER, key).map(|k| k.is_some())
}

/// With all its values. One that has others below it stays.
pub fn delete_key(key: &str) -> io::Result<()> {
    before("delete key", key)?;
    there(good(unsafe { RegDeleteKeyW(HKEY_CURRENT_USER, wide(key).as_ptr()) })).map(|_| ())
}

/// Only when nothing is in it.
pub fn delete_empty(key: &str) -> io::Result<()> {
    if !is_empty(key)? {
        return Ok(());
    }
    match delete_key(key) {
        // Somebody has made one below it just now, and with that Windows does not let it go. So it stays.
        Err(e) if e.raw_os_error() == Some(ERROR_ACCESS_DENIED as i32) && !is_empty(key)? => Ok(()),
        come => come,
    }
}

/// Is there nothing in it? So it is, too, when it is not there.
fn is_empty(key: &str) -> io::Result<bool> {
    let Some(k) = open(HKEY_CURRENT_USER, key)? else { return Ok(true) };
    let (mut keys, mut values) = (1, 1);
    let come = there(good(unsafe { RegQueryInfoKeyW(k.0, null_mut(), null_mut(), null(), &mut keys, null_mut(), null_mut(), &mut values, null_mut(), null_mut(), null_mut(), null_mut()) }))?;
    Ok(come.is_none() || keys + values == 0)
}

/// It lies on the disk after this, and not only in the memory of Windows.
pub fn keep(key: &str) -> io::Result<()> {
    before("keep", key)?;
    #[cfg(test)]
    if NO_DISK.get() {
        return Ok(());
    }
    match open(HKEY_CURRENT_USER, key)? {
        Some(k) => good(unsafe { RegFlushKey(k.0) }),
        None => Err(io::ErrorKind::NotFound.into()),
    }
}
