//! How the version of the mod is found in its library, and which of two versions is the later one. build.rs uses this, too.

use std::fmt;

/// It stands alone in it: three numbers with points between them, and a zero byte on each side.
pub fn version_of(library: &[u8]) -> Option<String> {
    let numbers = |s: &&[u8]| s.split(|b| *b == b'.').count() == 3 && s.split(|b| *b == b'.').all(|n| !n.is_empty() && n.iter().all(u8::is_ascii_digit));
    library.split(|b| *b == 0).find(numbers).map(|s| String::from_utf8_lossy(s).into())
}

#[allow(dead_code)] // build.rs does not need it
#[derive(Clone, Copy, PartialEq, PartialOrd, Debug)]
pub struct Version(pub [u32; 3]);

#[allow(dead_code)]
impl Version {
    /// "1.106.7" and nothing else.
    pub fn read(text: &str) -> Option<Self> {
        let number = |n: &str| if !n.is_empty() && n.bytes().all(|b| b.is_ascii_digit()) { n.parse().ok() } else { None };
        let numbers: Vec<u32> = text.split('.').map(number).collect::<Option<_>>()?;
        Some(Version(numbers.try_into().ok()?))
    }
}

impl fmt::Display for Version {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        write!(f, "{}.{}.{}", self.0[0], self.0[1], self.0[2])
    }
}

/// Is the first one a later version than the second? Something that is no version is not.
#[allow(dead_code)]
pub fn is_newer(one: &str, other: &str) -> bool {
    matches!((Version::read(one), Version::read(other)), (Some(a), Some(b)) if a > b)
}
