//! APK Signature Scheme v2 and v3, RSA with SHA-256 or SHA-512: https://source.android.com/docs/security/features/apksigning

use super::archive::Archive;
use super::{Result, expect, part, u16_at, u32_at, u64_at};
use crate::key::{Key, has_signed};
use sha2::{Digest, Sha256, Sha512};
use std::cell::OnceCell;

const SCHEME_V2: u32 = 0x7109_871a;
const SCHEME_V3: u32 = 0xf053_68c0;
/// In v2: whoever finds this and no v3 has an APK that somebody has taken it out of.
const SIGNED_BY_V3_TOO: u32 = 0xbeef_f00d;
/// Fills the block up to whole pages, as Google's own tool does it.
const PADDING: u32 = 0x4272_6577;
/// The versions of Android that v3 is for: from 9 on, every later one.
const FIRST_V3: u32 = 28;
const EVERY_LATER: u32 = 0x7fff_ffff;
const MAGIC: &[u8] = b"APK Sig Block 42";

/// Which hash is signed. The makers of the game and this program use the first one, whoever has a longer key the second one.
#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Hash {
    Sha256,
    Sha512,
}

impl Hash {
    /// The number of "RSA with this hash" in an APK.
    fn number(self) -> u32 {
        match self {
            Hash::Sha256 => 0x0103,
            Hash::Sha512 => 0x0104,
        }
    }

    fn with_number(n: u32) -> Option<Self> {
        [Hash::Sha256, Hash::Sha512].into_iter().find(|h| h.number() == n)
    }

    pub fn of(self, data: &[u8]) -> Vec<u8> {
        match self {
            Hash::Sha256 => Sha256::digest(data).to_vec(),
            Hash::Sha512 => Sha512::digest(data).to_vec(),
        }
    }
}

/// The parts one after the other, with their length before them.
fn prefixed(parts: &[&[u8]]) -> Vec<u8> {
    let all = parts.concat();
    [&(all.len() as u32).to_le_bytes(), &all[..]].concat()
}

/// The three parts of a file that a signature stands for: the entries, their list, and its end. Hashing them takes its time, so it is done once.
struct Content<'a> {
    parts: [&'a [u8]; 2],
    end: Vec<u8>,
    digests: [OnceCell<Vec<u8>>; 2],
}

impl<'a> Content<'a> {
    fn new(entries: &'a [u8], list: &'a [u8], end: Vec<u8>) -> Self {
        Content { parts: [entries, list], end, digests: Default::default() }
    }

    fn digest(&self, hash: Hash) -> &[u8] {
        let all = [self.parts[0], self.parts[1], &self.end];
        self.digests[hash as usize].get_or_init(|| match hash {
            Hash::Sha256 => content_digest::<Sha256>(all),
            Hash::Sha512 => content_digest::<Sha512>(all),
        })
    }
}

/// Each part in pieces of 1 MB, a hash of each piece, and one over all of them.
fn content_digest<H: Digest>(parts: [&[u8]; 3]) -> Vec<u8> {
    let (mut pieces, mut count) = (Vec::new(), 0u32);
    for piece in parts.iter().flat_map(|p| p.chunks(1 << 20)) {
        let mut sha = H::new();
        sha.update([0xa5]);
        sha.update((piece.len() as u32).to_le_bytes());
        sha.update(piece);
        pieces.extend(sha.finalize());
        count += 1;
    }
    let mut sha = H::new();
    sha.update([0x5a]);
    sha.update(count.to_le_bytes());
    sha.update(pieces);
    sha.finalize().to_vec()
}

/// Where the content of the element at this place begins, and where it ends.
fn der(d: &[u8], at: usize) -> Result<(usize, usize)> {
    let (mut length, mut begin) = (part(d, at + 1, 1)?[0] as usize, at + 2);
    if length >= 0x80 {
        let n = length & 0x7f;
        expect(n <= 4, "the certificate is damaged")?;
        length = part(d, begin, n)?.iter().fold(0, |x, b| x << 8 | *b as usize);
        begin += n;
    }
    part(d, begin, length)?;
    Ok((begin, begin + length))
}

/// The part of the certificate that holds the public key, as it stands there.
fn public_key_of(certificate: &[u8]) -> Result<&[u8]> {
    let mut at = der(certificate, der(certificate, 0)?.0)?.0;
    if part(certificate, at, 1)?[0] == 0xa0 {
        at = der(certificate, at)?.1; // version
    }
    for _ in 0..5 {
        at = der(certificate, at)?.1; // number, algorithm, issuer, dates, subject
    }
    Ok(&certificate[at..der(certificate, at)?.1])
}

/// The block with the signatures lies between the entries and their list; nothing else of the file moves.
pub fn sign(unsigned: &[u8], key: &Key) -> Result<Vec<u8>> {
    sign_with(unsigned, key, Hash::Sha256)
}

pub fn sign_with(unsigned: &[u8], key: &Key, hash: Hash) -> Result<Vec<u8>> {
    let a = Archive::new(unsigned)?;
    let (entries, list, mut end) = (&unsigned[..a.list], &unsigned[a.list..a.end], unsigned[a.end..].to_vec());
    let certificate = key.certificate();
    let public_key = prefixed(&[public_key_of(certificate)?]);
    let algorithm = hash.number().to_le_bytes();
    let digests = prefixed(&[&prefixed(&[&algorithm, &prefixed(&[Content::new(entries, list, end.clone()).digest(hash)])])]);
    let certificates = prefixed(&[&prefixed(&[certificate])]);
    let versions = [FIRST_V3.to_le_bytes(), EVERY_LATER.to_le_bytes()].concat();
    let signatures = |data: &[u8]| -> Result<Vec<u8>> { Ok(prefixed(&[&prefixed(&[&algorithm, &prefixed(&[&key.sign(data, hash)?])])])) };

    let both = prefixed(&[&prefixed(&[&SIGNED_BY_V3_TOO.to_le_bytes(), &3u32.to_le_bytes()])]);
    let data2 = [&digests[..], &certificates, &both].concat();
    let data3 = [&digests[..], &certificates, &versions, &prefixed(&[])].concat();
    let v2 = prefixed(&[&prefixed(&[&prefixed(&[&data2]), &signatures(&data2)?, &public_key])]);
    let v3 = prefixed(&[&prefixed(&[&prefixed(&[&data3]), &versions, &signatures(&data3)?, &public_key])]);

    let mut pairs = Vec::new();
    let mut pair = |id: u32, value: &[u8]| {
        pairs.extend((value.len() as u64 + 4).to_le_bytes());
        pairs.extend(id.to_le_bytes());
        pairs.extend(value);
        pairs.len()
    };
    pair(SCHEME_V2, &v2);
    let mut spare = 4096 - (pair(SCHEME_V3, &v3) + 32) % 4096;
    if spare < 12 {
        spare += 4096;
    }
    let length = pair(PADDING, &vec![0; spare - 12]);
    let size = (length as u64 + 24).to_le_bytes();
    let block = [&size[..], &pairs, &size, MAGIC].concat();
    end[16..20].copy_from_slice(&((a.list + block.len()) as u32).to_le_bytes());
    Ok([entries, &block, list, &end].concat())
}

/// Reads one value after the other, and never behind the end of its part.
struct Reader<'a>(&'a [u8]);

impl<'a> Reader<'a> {
    fn take(&mut self, n: usize) -> Result<&'a [u8]> {
        let (a, b) = self.0.split_at_checked(n).ok_or("the signature is damaged")?;
        self.0 = b;
        Ok(a)
    }
    fn u32(&mut self) -> Result<u32> {
        Ok(u32_at(self.take(4)?, 0)? as u32)
    }
    fn part(&mut self) -> Result<Reader<'a>> {
        let n = self.u32()? as usize;
        Ok(Reader(self.take(n)?))
    }
}

/// The signature of one scheme: whose certificate is it, and does it fit?
fn signer_in(value: &[u8], v3: bool, content: &Content) -> Result<Vec<u8>> {
    let mut all = Reader(value).part()?;
    let mut signer = all.part()?;
    expect(all.0.is_empty(), "more than one has signed it")?;
    let mut data = signer.part()?;
    let signed = data.0;
    let versions = if v3 { (signer.u32()?, signer.u32()?) } else { (0, 0) };
    let mut signature = signer.part()?.part()?;
    let public_key = signer.part()?.0;
    let hash = Hash::with_number(signature.u32()?).ok_or("another kind of signature")?;

    let mut digests = data.part()?.part()?;
    let mut certificates = data.part()?;
    let certificate = certificates.part()?.0;
    expect(certificates.0.is_empty(), "a signature with several certificates")?;
    expect(has_signed(certificate, signed, signature.part()?.0, hash), "the signature is not that of its certificate")?;
    expect(public_key == public_key_of(certificate)?, "the public key is not that of the certificate")?;
    expect(digests.u32()? == hash.number() && digests.part()?.0 == content.digest(hash), "something else has been signed than what is in it")?;
    if v3 {
        expect((data.u32()?, data.u32()?) == versions, "the signature is for other versions of Android than it says")?;
    }
    Ok(certificate.into())
}

/// The parts of the block between the entries and their list, with their numbers.
type Block<'a> = Vec<(u32, &'a [u8])>;

/// That block, and what the signatures in it have to stand for.
fn block_of(apk: &[u8]) -> Result<(Block<'_>, Content<'_>)> {
    let a = Archive::new(apk)?;
    let foot = a.list.checked_sub(24).ok_or("nobody has signed it")?;
    expect(part(apk, foot + 8, 16)? == MAGIC, "nobody has signed it")?;
    let size = u64_at(apk, foot)?;
    expect(size >= 24 && size < a.list as u64 - 8, "the signature is damaged")?;
    let block = a.list - 8 - size as usize;
    expect(u64_at(apk, block)? == size, "the signature is damaged")?;
    expect(a.entries.iter().all(|e| e.header + 30 + e.packed as usize <= block), "a file runs into the signature")?;

    let mut end = apk[a.end..].to_vec();
    end[16..20].copy_from_slice(&(block as u32).to_le_bytes()); // the list as it lay before the signature came between
    let content = Content::new(&apk[..block], &apk[a.list..a.end], end);
    let (mut found, mut pairs) = (Block::new(), Reader(&apk[block + 8..foot]));
    while !pairs.0.is_empty() {
        let length = u64_at(pairs.take(8)?, 0)?;
        expect(length >= 4 && length <= pairs.0.len() as u64, "the signature is damaged")?;
        let id = pairs.u32()?;
        expect(found.iter().all(|f| f.0 != id), "two signatures of one kind")?;
        found.push((id, pairs.take(length as usize - 4)?));
    }
    Ok((found, content))
}

fn signer_of(block: &[(u32, &[u8])], content: &Content) -> Result<Vec<u8>> {
    let mut who = None;
    for (id, value) in block.iter().filter(|(id, _)| [SCHEME_V2, SCHEME_V3].contains(id)) {
        let certificate = signer_in(value, *id == SCHEME_V3, content)?;
        expect(who.as_ref().is_none_or(|w| *w == certificate), "two different ones have signed it")?;
        who = Some(certificate);
    }
    who.ok_or_else(|| "nobody has signed it".into())
}

/// The certificate of whoever has signed this APK. An error when a signature does not fit, or there is none.
pub fn signer(apk: &[u8]) -> Result<Vec<u8>> {
    let (block, content) = block_of(apk)?;
    signer_of(&block, &content)
}

/// An error unless this key, and nobody else, has signed the file as it is, in both ways, and nothing has been added to it.
pub fn verify(signed: &[u8], key: &Key) -> Result<()> {
    let (block, content) = block_of(signed)?;
    expect(signer_of(&block, &content)? == key.certificate(), "another key has signed it")?;
    let ids: Vec<u32> = block.iter().map(|(id, _)| *id).collect();
    expect(ids == [SCHEME_V2, SCHEME_V3, PADDING] && block[2].1.iter().all(|b| *b == 0), "the signature is not as it was made")?;
    let end = Archive::new(signed)?.end;
    expect(u16_at(signed, end + 20)? == 0, "something has been added at the end")
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::pretend::apk;

    #[test]
    fn who_has_signed_it() {
        let (key, unsigned) = (&apk::maker(), apk::unsigned(200522));
        for hash in [Hash::Sha256, Hash::Sha512] {
            let signed = sign_with(&unsigned, key, hash).unwrap();
            assert_eq!(signer(&signed).unwrap(), key.certificate());
            verify(&signed, key).unwrap();
            assert!(verify(&signed, &apk::stranger()).is_err());
        }
        assert!(signer(&unsigned).is_err());
    }

    #[test]
    fn one_other_byte_anywhere_is_noticed() {
        let key = &apk::maker();
        for hash in [Hash::Sha256, Hash::Sha512] {
            let good = sign_with(&apk::unsigned(200522), key, hash).unwrap();
            for n in (0..good.len()).step_by(37).chain(good.len() - 60..good.len()) {
                let mut other = good.clone();
                other[n] ^= 4;
                assert!(verify(&other, key).is_err(), "byte {n} of {}", good.len());
            }
            assert!(verify(&good[..good.len() - 1], key).is_err());
            assert!(verify(&[&good[..], b"x"].concat(), key).is_err());
        }
    }
}
