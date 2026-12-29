//! A binary AndroidManifest.xml (AXML): which app it belongs to, and new permissions for it. For each of them the last <uses-permission> element that has
//! only a name is cloned and put behind it; the new names go to the end of the string pool. Nothing else changes.

use super::{Result, expect, part, u16_at, u32_at};

const STRING_POOL: usize = 0x0001;
const XML: usize = 0x0003;
const RESOURCE_MAP: usize = 0x0180;
const START_ELEMENT: usize = 0x0102;
const END_ELEMENT: usize = 0x0103;
const UTF8: usize = 0x100;
const SORTED: usize = 0x1;
/// android:versionCode and android:versionName, as Android itself knows them: the first names in the string pool stand for the numbers of the resource map.
const VERSION_CODE: usize = 0x0101_021b;
const VERSION_NAME: usize = 0x0101_021c;
/// The types of a value: a text of the pool, a number.
const TEXT: u8 = 0x03;
const DECIMAL: u8 = 0x10;

/// All names and texts of a manifest. It is the first thing in it.
struct Pool<'a> {
    at: usize,
    bytes: &'a [u8],
    flags: usize,
    /// Where the first text begins, behind the list of their places.
    start: usize,
    texts: Vec<String>,
}

impl<'a> Pool<'a> {
    fn of(d: &'a [u8]) -> Result<Self> {
        expect(d.len() > 36 && u16_at(d, 0)? == XML && u32_at(d, 4)? == d.len(), "not of the kind that is expected")?;
        let at = u16_at(d, 2)?;
        expect(u16_at(d, at)? == STRING_POOL && u16_at(d, at + 2)? == 28, "the string pool is not where it should be")?;
        let (bytes, count, flags, start) = (part(d, at, u32_at(d, at + 4)?)?, u32_at(d, at + 8)?, u32_at(d, at + 16)?, u32_at(d, at + 20)?);
        expect(bytes.len() >= 28 && start <= bytes.len(), "the string pool is damaged")?;
        let texts = (0..count).map(|i| text(bytes, flags & UTF8 != 0, start + u32_at(bytes, 28 + 4 * i)?)).collect::<Result<_>>()?;
        Ok(Pool { at, bytes, flags, start, texts })
    }

    fn find(&self, text: &str) -> Option<usize> {
        self.texts.iter().position(|t| t == text)
    }
}

fn text(pool: &[u8], utf8: bool, mut p: usize) -> Result<String> {
    if utf8 {
        p += if part(pool, p, 1)?[0] & 0x80 != 0 { 2 } else { 1 }; // how many characters
        let mut n = part(pool, p, 1)?[0] as usize; // how many bytes
        p += 1;
        if n & 0x80 != 0 {
            n = (n & 0x7f) << 8 | part(pool, p, 1)?[0] as usize;
            p += 1;
        }
        return Ok(String::from_utf8_lossy(part(pool, p, n)?).into_owned());
    }
    let mut n = u16_at(pool, p)?;
    p += 2;
    if n & 0x8000 != 0 {
        n = (n & 0x7fff) << 16 | u16_at(pool, p)?;
        p += 2;
    }
    let units: Vec<u16> = part(pool, p, 2 * n)?.chunks_exact(2).map(|c| u16::from_le_bytes([c[0], c[1]])).collect();
    Ok(String::from_utf16_lossy(&units))
}

fn encode(s: &str, flags: usize) -> Result<Vec<u8>> {
    expect(s.len() < 0x80 && s.bytes().all(|b| b > 0 && b < 0x80), "the name of a new permission is too long")?;
    let n = s.len() as u8;
    if flags & UTF8 != 0 {
        return Ok([&[n, n], s.as_bytes(), &[0]].concat());
    }
    Ok([n, 0].into_iter().chain(s.bytes().flat_map(|b| [b, 0])).chain([0, 0]).collect())
}

/// Which app this is, and which one of it, if that can be read.
#[derive(Clone, PartialEq, Debug)]
pub struct App {
    pub package: String,
    /// The number of its build.
    pub build: Option<u32>,
    /// Its version, for people.
    pub version: Option<String>,
}

/// Nothing when it is no manifest.
pub fn identity(d: &[u8]) -> Option<App> {
    let pool = Pool::of(d).ok()?;
    let (mut p, mut numbers) = (pool.at + pool.bytes.len(), Vec::new());
    loop {
        let (kind, header, size) = (u16_at(d, p).ok()?, u16_at(d, p + 2).ok()?, u32_at(d, p + 4).ok()?);
        let chunk = part(d, p, size).ok()?;
        match kind {
            RESOURCE_MAP => numbers = chunk.get(header..)?.chunks_exact(4).filter_map(|id| u32_at(id, 0).ok()).collect(),
            // The first one is <manifest>, with all of it among what it has.
            START_ELEMENT => {
                let (first, length, count) = (header + u16_at(chunk, header + 8).ok()?, u16_at(chunk, header + 10).ok()?, u16_at(chunk, header + 12).ok()?);
                let value = |name: Option<usize>, of: u8| {
                    let its = (0..count).filter_map(|n| part(chunk, first + n * length, 20).ok()).find(|a| name.is_some_and(|i| u32_at(a, 4) == Ok(i)))?;
                    if its[15] == of { u32_at(its, 16).ok() } else { None }
                };
                let known = |number: usize| numbers.iter().position(|n| *n == number);
                let text = |name: Option<usize>| pool.texts.get(value(name, TEXT)?).cloned();
                return Some(App { package: text(pool.find("package"))?, build: value(known(VERSION_CODE), DECIMAL).map(|n| n as u32), version: text(known(VERSION_NAME)) });
            }
            _ => {}
        }
        p += size.max(8);
    }
}

/// The manifest with the permissions, and how many of them it did not have before.
pub fn add_permissions(d: &[u8], wanted: &[&str]) -> Result<(Vec<u8>, usize)> {
    add(d, wanted).map_err(|e| format!("AndroidManifest.xml: {e}"))
}

fn add(d: &[u8], wanted: &[&str]) -> Result<(Vec<u8>, usize)> {
    let pool = Pool::of(d)?;
    expect(u32_at(pool.bytes, 12)? == 0 && u32_at(pool.bytes, 24)? == 0, "the string pool has styles")?;
    let count = pool.texts.len();
    let uses = pool.find("uses-permission").ok_or("there is no permission to take as a pattern")?;

    let rest = &d[pool.at + pool.bytes.len()..];
    let mut existing = Vec::new();
    let mut last = None;
    let mut p = 0;
    while p < rest.len() {
        let size = u32_at(rest, p + 4)?;
        expect(size >= 8 && p + size <= rest.len(), "the size of a part is wrong")?;
        if u16_at(rest, p)? == START_ELEMENT && u32_at(rest, p + 20)? == uses {
            let start = part(rest, p, size)?;
            let name = u32_at(start, 16 + u16_at(start, 24)? + 8)?;
            existing.push(pool.texts.get(name).ok_or("the name of a permission is not in the string pool")?.as_str());
            let next = p + size;
            expect(u16_at(rest, next)? == END_ELEMENT, "there is a permission with something in it")?;
            let end = part(rest, next, u32_at(rest, next + 4)?)?;
            // Some have more than their name (maxSdkVersion); such a one is no pattern.
            if u16_at(start, 28)? == 1 {
                last = Some((start, end, next + end.len()));
            }
        }
        p += size;
    }
    let (start, end, behind) = last.ok_or("there is no permission to take as a pattern")?;
    let name = 16 + u16_at(start, 24)?; // the one attribute: namespace, name, raw value, then size, zero, type and data
    expect(part(start, name, 20)?[15] == TEXT, "the name of a permission is no text")?;

    let add: Vec<&str> = wanted.iter().copied().filter(|x| !existing.contains(x)).collect();
    let data = &pool.bytes[pool.start..];
    let (mut new_texts, mut new_places, mut clones) = (Vec::new(), Vec::new(), Vec::new());
    for x in &add {
        let index = pool.find(x).map_or_else(
            || {
                new_places.extend(((data.len() + new_texts.len()) as u32).to_le_bytes());
                new_texts.extend(encode(x, pool.flags)?);
                Ok::<usize, String>(count + new_places.len() / 4 - 1)
            },
            Ok,
        )?;
        let mut clone = start.to_vec();
        clone[name + 8..name + 12].copy_from_slice(&(index as u32).to_le_bytes());
        clone[name + 16..name + 20].copy_from_slice(&(index as u32).to_le_bytes());
        clones.extend(clone);
        clones.extend(end);
    }
    while (data.len() + new_texts.len()) % 4 != 0 {
        new_texts.push(0);
    }

    let new_count = count + new_places.len() / 4;
    let new_start = 28 + 4 * new_count;
    let mut out = d[..pool.at].to_vec();
    out.extend((STRING_POOL as u16).to_le_bytes());
    out.extend(28u16.to_le_bytes());
    for x in [new_start + data.len() + new_texts.len(), new_count, 0, pool.flags & !SORTED, new_start, 0] {
        out.extend((x as u32).to_le_bytes());
    }
    for piece in [part(pool.bytes, 28, 4 * count)?, &new_places, data, &new_texts, &rest[..behind], &clones, &rest[behind..]] {
        out.extend(piece);
    }
    let length = out.len() as u32;
    out[4..8].copy_from_slice(&length.to_le_bytes());
    Ok((out, add.len()))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::pretend::apk::manifest;

    const NEW: [&str; 2] = ["android.permission.CAMERA", "android.permission.READ_EXTERNAL_STORAGE"];

    #[test]
    fn whose_it_is_and_which_build() {
        for utf8 in [false, true] {
            assert_eq!(identity(&manifest("com.example.game", 200522, "1.2.3", utf8)), Some(App { package: "com.example.game".into(), build: Some(200522), version: Some("1.2.3".into()) }));
        }
        assert_eq!(identity(b""), None);
    }

    #[test]
    fn new_permissions_and_nothing_else() {
        for utf8 in [false, true] {
            let before = manifest("com.example.game", 7, "7", utf8);
            let (after, added) = add_permissions(&before, &NEW).unwrap();
            assert_eq!((added, identity(&after)), (2, identity(&before)));
            assert_eq!(add_permissions(&after, &NEW).unwrap(), (after.clone(), 0));
            assert_eq!(add_permissions(&after, &NEW[..1]).unwrap().1, 0);
        }
    }

    #[test]
    fn whatever_is_in_a_manifest_it_comes_to_an_end() {
        let good = manifest("com.example.game", 200522, "2", true);
        for n in 0..good.len() {
            identity(&good[..n]);
            let _ = add_permissions(&good[..n], &NEW);
            for x in [0, 1, 0x7f, 0xff] {
                let mut other = good.clone();
                other[n] = x;
                identity(&other);
                let _ = add_permissions(&other, &NEW);
            }
        }
    }
}
