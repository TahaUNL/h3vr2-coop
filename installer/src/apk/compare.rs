//! The store's APK against the finished one, entry by entry.

use super::Result;
use super::archive::{Archive, Entry, is_old_signature};

pub struct Difference {
    pub as_meant: bool,
    pub lines: Vec<String>,
    pub same: usize,
}

/// Meant are other contents of the entries named, exactly those given, and no old signature. Everything else has to be the same down to
/// the compressed bytes.
pub fn compare(store: &[u8], finished: &[u8], with: &[(&str, &[u8])]) -> Result<Difference> {
    let (a, b) = (Archive::new(store)?, Archive::new(finished)?);
    let mut r = Difference { as_meant: true, lines: Vec::new(), same: 0 };
    let mut tell = |sign: char, e: &Entry, meant: bool| {
        r.lines.push(format!("{sign} {:08x} {:>10} {} {}{}", e.crc, e.size, e.method, e.name, if meant { "" } else { "      <-- NOT MEANT" }));
        r.as_meant &= meant;
    };
    for (n, e) in a.entries.iter().enumerate() {
        let meant = with.iter().find(|(name, _)| *name == e.name);
        let Some(m) = b.find(&e.name) else {
            tell('<', e, is_old_signature(&e.name));
            continue;
        };
        let f = &b.entries[m];
        let look = |e: &Entry| (e.method, e.time, e.date, e.made_by, e.needed, e.flags | 8, e.internal, e.external);
        let alike = look(e) == look(f);
        if alike && e.crc == f.crc && e.size == f.size && a.packed(n) == b.packed(m) {
            r.same += 1;
            if meant.is_some() {
                tell('=', e, false);
            }
            continue;
        }
        let ok = alike && meant.is_some_and(|(_, plain)| b.unpacked(&e.name).is_ok_and(|x| x == *plain));
        tell('<', e, ok);
        tell('>', f, ok);
    }
    for f in b.entries.iter().filter(|f| a.find(&f.name).is_none()) {
        tell('>', f, false);
    }
    let order = |x: &Archive| x.entries.iter().filter(|e| !is_old_signature(&e.name)).map(|e| e.name.clone()).collect::<Vec<_>>();
    if order(&a) != b.entries.iter().map(|e| e.name.clone()).collect::<Vec<_>>() {
        r.as_meant = false;
        r.lines.push("the order of the files is another one      <-- NOT MEANT".into());
    }
    r.lines.push(format!("files in the store's APK: {}, in the modded one: {}, unchanged: {}", a.entries.len(), b.entries.len(), r.same));
    Ok(r)
}
