//! What is done to the APK. Nothing is taken for granted: whatever is not as expected stops with a sentence, and the finished APK is read
//! again, its signatures are checked, and it is compared with the store's entry by entry.

pub mod archive;
pub mod compare;
pub mod manifest;
pub mod signature;

pub type Result<T> = std::result::Result<T, String>;

fn expect(ok: bool, what: &str) -> Result<()> {
    if ok { Ok(()) } else { Err(what.to_string()) }
}

/// Bytes at a place, or an error when they are not all there.
fn part(d: &[u8], at: usize, length: usize) -> Result<&[u8]> {
    at.checked_add(length).and_then(|end| d.get(at..end)).ok_or_else(|| "the file is cut off".to_string())
}

fn u16_at(d: &[u8], at: usize) -> Result<usize> {
    Ok(u16::from_le_bytes(part(d, at, 2)?.try_into().unwrap()) as usize)
}

fn u32_at(d: &[u8], at: usize) -> Result<usize> {
    Ok(u32::from_le_bytes(part(d, at, 4)?.try_into().unwrap()) as usize)
}

fn u64_at(d: &[u8], at: usize) -> Result<u64> {
    Ok(u64::from_le_bytes(part(d, at, 8)?.try_into().unwrap()))
}
