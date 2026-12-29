//! A ZIP file: its list of entries, and where the bytes of each lie.

use super::{Result, expect, part, u16_at, u32_at};
use std::collections::HashSet;
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};

#[derive(Clone)]
pub struct Entry {
    pub name: String,
    pub name_bytes: Vec<u8>,
    pub extra: Vec<u8>,
    pub comment: Vec<u8>,
    pub made_by: u16,
    pub needed: u16,
    pub flags: u16,
    pub method: u16,
    pub time: u16,
    pub date: u16,
    pub internal: u16,
    pub external: u32,
    pub crc: u32,
    pub packed: u32,
    pub size: u32,
    pub header: usize,
}

/// The record at the end of the file: where it lies in these bytes, which are the last ones of the file.
fn find_end(tail: &[u8]) -> Result<usize> {
    (0..=tail.len().checked_sub(22).ok_or("no ZIP file")?)
        .rev()
        .find(|&p| tail[p..].starts_with(b"PK\x05\x06") && u16_at(tail, p + 20) == Ok(tail.len() - p - 22))
        .ok_or_else(|| "no ZIP file".to_string())
}

/// From that record: how many entries, and where their list lies.
fn list_of(end: &[u8], end_at: u64) -> Result<(usize, usize, usize)> {
    let (count, size, at) = (u16_at(end, 10)?, u32_at(end, 12)?, u32_at(end, 16)?);
    expect(count < 0xffff && size < 0xffff_ffff && at < 0xffff_ffff && u16_at(end, 8)? == count, "a kind of ZIP file that no APK is")?;
    expect((at + size) as u64 == end_at, "something lies behind the list of files")?;
    Ok((count, at, size))
}

fn read_list(list: &[u8], count: usize) -> Result<Vec<Entry>> {
    let (mut all, mut names, mut p) = (Vec::with_capacity(count), HashSet::new(), 0);
    for _ in 0..count {
        let h = part(list, p, 46).map_err(|_| "the list of files is damaged")?;
        expect(h.starts_with(b"PK\x01\x02"), "the list of files is damaged")?;
        let short = |at: usize| u16::from_le_bytes([h[at], h[at + 1]]);
        let long = |at: usize| u32::from_le_bytes([h[at], h[at + 1], h[at + 2], h[at + 3]]);
        let (name, extra, comment) = (short(28) as usize, short(30) as usize, short(32) as usize);
        let name_bytes = part(list, p + 46, name)?.to_vec();
        let e = Entry {
            name: String::from_utf8_lossy(&name_bytes).into_owned(),
            name_bytes,
            extra: part(list, p + 46 + name, extra)?.to_vec(),
            comment: part(list, p + 46 + name + extra, comment)?.to_vec(),
            made_by: short(4),
            needed: short(6),
            flags: short(8),
            method: short(10),
            time: short(12),
            date: short(14),
            crc: long(16),
            packed: long(20),
            size: long(24),
            internal: short(36),
            external: long(38),
            header: long(42) as usize,
        };
        expect(e.flags & 1 == 0 && (e.method == 0 || e.method == 8), &format!("a file that cannot be read: {}", e.name))?;
        expect(names.insert(e.name.clone()), &format!("two files with one name: {}", e.name))?;
        all.push(e);
        p += 46 + name + extra + comment;
    }
    expect(p == list.len(), "the list of files is damaged")?;
    Ok(all)
}

pub fn unpack(e: &Entry, packed: &[u8]) -> Result<Vec<u8>> {
    let mut plain = Vec::new();
    if e.method == 0 {
        plain.extend(packed);
    } else {
        // One byte more than there may be: then it shows when there is more.
        flate2::read::DeflateDecoder::new(packed).take(e.size as u64 + 1).read_to_end(&mut plain).map_err(|_| format!("a file that cannot be unpacked: {}", e.name))?;
    }
    expect(plain.len() == e.size as usize && crc32fast::hash(&plain) == e.crc, &format!("a damaged file: {}", e.name))?;
    Ok(plain)
}

/// As well as it can be done, like the window before this one: so the two make the same file out of the same game with the same key.
pub fn deflate(plain: &[u8]) -> Vec<u8> {
    let mut z = flate2::write::DeflateEncoder::new(Vec::new(), flate2::Compression::best());
    z.write_all(plain).unwrap(); // into memory
    z.finish().unwrap()
}

/// A whole ZIP file in memory.
pub struct Archive<'a> {
    pub file: &'a [u8],
    pub entries: Vec<Entry>,
    data: Vec<usize>,
    /// The list of entries, and the record behind it.
    pub list: usize,
    pub end: usize,
}

impl<'a> Archive<'a> {
    pub fn new(file: &'a [u8]) -> Result<Self> {
        let end = find_end(file)?;
        let (count, list, size) = list_of(&file[end..], end as u64)?;
        let entries = read_list(part(file, list, size)?, count)?;
        let mut data = Vec::with_capacity(count);
        for e in &entries {
            let h = part(file, e.header, 30)?;
            expect(h.starts_with(b"PK\x03\x04"), &format!("not where the list says: {}", e.name))?;
            let at = e.header + 30 + u16_at(h, 26)? + u16_at(h, 28)?;
            expect(at + e.packed as usize <= list, &format!("a file that runs into the list: {}", e.name))?;
            expect(part(file, e.header + 30, u16_at(h, 26)?)? == e.name_bytes, &format!("a file with two names: {}", e.name))?;
            data.push(at);
        }
        Ok(Archive { file, entries, data, list, end })
    }

    /// The bytes of the n-th entry as they lie in the file.
    pub fn packed(&self, n: usize) -> &'a [u8] {
        &self.file[self.data[n]..self.data[n] + self.entries[n].packed as usize]
    }

    pub fn find(&self, name: &str) -> Option<usize> {
        self.entries.iter().position(|e| e.name == name)
    }

    pub fn unpacked(&self, name: &str) -> Result<Vec<u8>> {
        let n = self.find(name).ok_or_else(|| format!("there is no {name} in it"))?;
        unpack(&self.entries[n], self.packed(n))
    }
}

/// Looks into a ZIP file on the disk without reading all of it.
pub struct Peek {
    file: File,
    pub entries: Vec<Entry>,
}

impl Peek {
    pub fn new(mut file: File) -> Result<Self> {
        let io = |e: std::io::Error| e.to_string();
        let length = file.seek(SeekFrom::End(0)).map_err(io)?;
        let tail_at = length.saturating_sub(22 + 0xffff);
        let mut read = |at: u64, n: u64| -> Result<Vec<u8>> {
            let mut b = vec![0; n as usize];
            file.seek(SeekFrom::Start(at)).map_err(io)?;
            file.read_exact(&mut b).map_err(io)?;
            Ok(b)
        };
        let tail = read(tail_at, length - tail_at)?;
        let end = find_end(&tail)?;
        let (count, list, size) = list_of(&tail[end..], tail_at + end as u64)?;
        let entries = read_list(&read(list as u64, size as u64)?, count)?;
        Ok(Peek { file, entries })
    }

    pub fn unpacked(&mut self, name: &str) -> Option<Vec<u8>> {
        let e = self.entries.iter().find(|e| e.name == name)?;
        let mut h = [0; 30];
        self.file.seek(SeekFrom::Start(e.header as u64)).ok()?;
        self.file.read_exact(&mut h).ok()?;
        self.file.seek(SeekFrom::Current((u16_at(&h, 26).ok()? + u16_at(&h, 28).ok()?) as i64)).ok()?;
        let mut packed = Vec::new();
        (&self.file).take(e.packed as u64).read_to_end(&mut packed).ok()?;
        unpack(e, &packed).ok()
    }
}

/// The files of the oldest kind of signature lie in the APK like others. They are of no use any more after a change.
pub fn is_old_signature(name: &str) -> bool {
    let u = name.to_ascii_uppercase();
    u.strip_prefix("META-INF/").is_some_and(|n| !n.contains('/') && [".MF", ".SF", ".RSA", ".DSA", ".EC"].iter().any(|x| n.ends_with(x)))
}

/// Entries that are not named keep their compressed bytes, checksum, method, time and order. What is stored without compression is aligned:
/// libraries to 16384 bytes, everything else to 4. The signature of the source is not carried over.
pub fn replace(a: &Archive, with: &[(&str, &[u8])]) -> Result<Vec<u8>> {
    for (n, _) in with {
        expect(a.find(n).is_some(), &format!("there is no {n} in it"))?;
    }
    let mut out: Vec<u8> = Vec::with_capacity(a.file.len() + (2 << 20));
    let (mut list, mut count) = (Vec::new(), 0u16);
    for (n, e) in a.entries.iter().enumerate() {
        if is_old_signature(&e.name) {
            continue;
        }
        let (mut crc, mut size, new);
        let data = match with.iter().find(|(name, _)| *name == e.name) {
            Some((_, plain)) => {
                (crc, size) = (crc32fast::hash(plain), plain.len() as u32);
                new = if e.method == 8 { deflate(plain) } else { plain.to_vec() };
                &new[..]
            }
            None => {
                // The store's signature, which would show it if something in here were damaged, goes; so it is looked for now.
                unpack(e, a.packed(n))?;
                (crc, size) = (e.crc, e.size);
                a.packed(n)
            }
        };
        let at = out.len();
        let align = if e.name.ends_with(".so") { 16384 } else { 4 };
        let padding = if e.method == 0 { (align - (at + 30 + e.name_bytes.len()) % align) % align } else { 0 };
        let mut common = Vec::with_capacity(24);
        for x in [e.needed, e.flags & !8, e.method, e.time, e.date] {
            common.extend(x.to_le_bytes()); // flag 8 goes: the sizes are in the header, not behind the data
        }
        for x in [&mut crc, &mut (data.len() as u32), &mut size] {
            common.extend(x.to_le_bytes());
        }
        common.extend((e.name_bytes.len() as u16).to_le_bytes());

        out.extend(b"PK\x03\x04");
        out.extend(&common);
        out.extend((padding as u16).to_le_bytes());
        out.extend(&e.name_bytes);
        out.resize(out.len() + padding, 0);
        out.extend(data);

        list.extend(b"PK\x01\x02");
        list.extend(e.made_by.to_le_bytes());
        list.extend(&common);
        for x in [e.extra.len() as u16, e.comment.len() as u16, 0, e.internal] {
            list.extend(x.to_le_bytes());
        }
        list.extend(e.external.to_le_bytes());
        list.extend((at as u32).to_le_bytes());
        for x in [&e.name_bytes, &e.extra, &e.comment] {
            list.extend(x);
        }
        count += 1;
    }
    let list_at = out.len() as u32;
    out.extend(&list);
    out.extend(b"PK\x05\x06\0\0\0\0");
    out.extend(count.to_le_bytes());
    out.extend(count.to_le_bytes());
    out.extend((list.len() as u32).to_le_bytes());
    out.extend(list_at.to_le_bytes());
    out.extend([0, 0]);
    Ok(out)
}

/// A new ZIP file with these files in it, each under its name. Those that `as_they_are` names are not compressed.
pub fn pack(files: &[(&str, &[u8])], as_they_are: &[&str]) -> Vec<u8> {
    let (mut out, mut list) = (Vec::new(), Vec::new());
    for (name, plain) in files {
        let stored = as_they_are.contains(name);
        let data = if stored { plain.to_vec() } else { deflate(plain) };
        let mut common = Vec::with_capacity(26);
        for x in [20u16, 0x800, if stored { 0 } else { 8 }, 0, 0x21] {
            common.extend(x.to_le_bytes()); // needs version 2.0, names in UTF-8, how it is packed, and the first day that a ZIP file knows
        }
        for x in [crc32fast::hash(plain), data.len() as u32, plain.len() as u32] {
            common.extend(x.to_le_bytes());
        }
        common.extend((name.len() as u16).to_le_bytes());
        common.extend([0, 0]);
        list.extend(b"PK\x01\x02\x14\0");
        list.extend(&common);
        list.extend([0; 10]);
        list.extend((out.len() as u32).to_le_bytes());
        list.extend(name.as_bytes());
        out.extend(b"PK\x03\x04");
        out.extend(&common);
        out.extend(name.as_bytes());
        out.extend(data);
    }
    let (at, count) = (out.len() as u32, files.len() as u16);
    out.extend(&list);
    out.extend(b"PK\x05\x06\0\0\0\0");
    out.extend([count.to_le_bytes(), count.to_le_bytes()].concat());
    out.extend([(list.len() as u32).to_le_bytes(), at.to_le_bytes()].concat());
    out.extend([0, 0]);
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn what_is_packed_comes_out_again() {
        let long = "all kinds of things ".repeat(1000);
        let zip = pack(&[("a.txt", b"one"), ("folder/İş.log", long.as_bytes()), ("empty", b"")], &["a.txt"]);
        let a = Archive::new(&zip).unwrap();
        assert_eq!(a.entries.iter().map(|e| &e.name[..]).collect::<Vec<_>>(), ["a.txt", "folder/İş.log", "empty"]);
        assert_eq!((a.unpacked("a.txt").unwrap(), a.unpacked("folder/İş.log").unwrap(), a.unpacked("empty").unwrap()), (b"one".to_vec(), long.into_bytes(), vec![]));
        assert!(zip.len() < 1000);
    }
}
