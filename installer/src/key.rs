//! The key that this PC signs with, in a PKCS #12 file. The same one for every APK: over an installed game only goes one that the same key
//! has signed. Windows itself makes it and signs with it, and says whether a signature is that of a certificate.

use crate::apk::signature::Hash;
use crate::files;
use crate::system::wide;
use std::ffi::c_void;
use std::fs;
use std::path::Path;
use std::ptr::{null, null_mut};
use windows_sys::Win32::Foundation::{GetLastError, SYSTEMTIME};
use windows_sys::Win32::Security::Cryptography::*;
use windows_sys::Win32::System::SystemInformation::GetSystemTime;

type Result<T> = std::result::Result<T, String>;

const FILE: &str = "h3vr2-coop.p12";
const PASSWORD: &str = "password.txt";

pub struct Key {
    store: HCERTSTORE,
    certificate: *const CERT_CONTEXT,
    private: NCRYPT_KEY_HANDLE, // belongs to the certificate
}

fn failed<T>(what: &str) -> Result<T> {
    Err(format!("{what} (Windows error {:#x})", unsafe { GetLastError() }))
}

fn status(s: i32, what: &str) -> Result<()> {
    if s >= 0 { Ok(()) } else { Err(format!("{what} (Windows error {s:#x})")) }
}

/// PKCS #1 v1.5
fn padding(hash: Hash) -> BCRYPT_PKCS1_PADDING_INFO {
    BCRYPT_PKCS1_PADDING_INFO { pszAlgId: if hash == Hash::Sha256 { BCRYPT_SHA256_ALGORITHM } else { BCRYPT_SHA512_ALGORITHM } }
}

impl Key {
    /// The key in this folder; when there is none yet, a new one. The second value says whether it is new.
    pub fn of(folder: &Path) -> Result<(Key, bool)> {
        let (file, password) = (folder.join(FILE), folder.join(PASSWORD));
        let no = |e: std::io::Error, p: &Path| format!("{}: {e}", p.display());
        if file.exists() {
            let bytes = fs::read(&file).map_err(|e| no(e, &file))?;
            let word = fs::read_to_string(&password).map_err(|e| no(e, &password))?;
            return Ok((Key::open(&bytes, word.trim())?, false));
        }
        let mut random = [0u8; 24];
        status(unsafe { BCryptGenRandom(null_mut(), random.as_mut_ptr(), 24, BCRYPT_USE_SYSTEM_PREFERRED_RNG) }, "Windows gives no random numbers")?;
        let word: String = random.iter().map(|b| format!("{b:02x}")).collect();
        let bytes = create(&word, "H3VR2 co-op (made on this PC)")?;
        let key = Key::open(&bytes, &word)?;
        // The password first: a key without one is of no use to anybody, and there would never be another key.
        files::write(&password, word.as_bytes()).map_err(|e| no(e, &password))?;
        files::write(&file, &bytes).map_err(|e| no(e, &file))?;
        Ok((key, true))
    }

    fn open(file: &[u8], password: &str) -> Result<Key> {
        let blob = CRYPT_INTEGER_BLOB { cbData: file.len() as u32, pbData: file.as_ptr() as *mut u8 };
        let store = unsafe { PFXImportCertStore(&blob, wide(password).as_ptr(), PKCS12_NO_PERSIST_KEY | PKCS12_ALWAYS_CNG_KSP) };
        if store.is_null() {
            return failed("the signing key cannot be opened");
        }
        let mut key = Key { store, certificate: null(), private: 0 };
        loop {
            key.certificate = unsafe { CertEnumCertificatesInStore(store, key.certificate) };
            if key.certificate.is_null() {
                return Err("there is no signing key in its file".into());
            }
            let mut size = size_of::<NCRYPT_KEY_HANDLE>() as u32;
            let handle = &mut key.private as *mut usize as *mut c_void;
            if unsafe { CertGetCertificateContextProperty(key.certificate, CERT_NCRYPT_KEY_HANDLE_PROP_ID, handle, &mut size) } != 0 && key.private != 0 {
                return Ok(key);
            }
        }
    }

    /// The certificate as it stands in the APK.
    pub fn certificate(&self) -> &[u8] {
        unsafe { std::slice::from_raw_parts((*self.certificate).pbCertEncoded, (*self.certificate).cbCertEncoded as usize) }
    }

    pub fn sign(&self, data: &[u8], hash: Hash) -> Result<Vec<u8>> {
        let (sum, padding) = (hash.of(data), padding(hash));
        let (mut out, mut size) = (vec![0u8; 1024], 0);
        let padding = &padding as *const _ as *const c_void;
        status(unsafe { NCryptSignHash(self.private, padding, sum.as_ptr(), sum.len() as u32, out.as_mut_ptr(), out.len() as u32, &mut size, NCRYPT_PAD_PKCS1_FLAG) }, "signing has failed")?;
        out.truncate(size as usize);
        Ok(out)
    }
}

/// Is this the signature of these data by the key that this certificate is for?
pub fn has_signed(certificate: &[u8], data: &[u8], signature: &[u8], hash: Hash) -> bool {
    let (sum, padding) = (hash.of(data), padding(hash));
    let mut public: BCRYPT_KEY_HANDLE = null_mut();
    unsafe {
        let certificate = CertCreateCertificateContext(X509_ASN_ENCODING, certificate.as_ptr(), certificate.len() as u32);
        if certificate.is_null() {
            return false;
        }
        let known = CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, &(*(*certificate).pCertInfo).SubjectPublicKeyInfo, 0, null(), &mut public) != 0;
        CertFreeCertificateContext(certificate);
        if !known {
            return false;
        }
        let padding = &padding as *const _ as *const c_void;
        let s = BCryptVerifySignature(public, padding, sum.as_ptr(), sum.len() as u32, signature.as_ptr(), signature.len() as u32, BCRYPT_PAD_PKCS1);
        BCryptDestroyKey(public);
        s == 0
    }
}

impl Drop for Key {
    fn drop(&mut self) {
        unsafe {
            if !self.certificate.is_null() {
                CertFreeCertificateContext(self.certificate);
            }
            CertCloseStore(self.store, 0);
        }
    }
}

/// A new RSA key of 2048 bits with a certificate for 30 years, as a PKCS #12 file with this password.
fn create(password: &str, name: &str) -> Result<Vec<u8>> {
    unsafe {
        let (mut provider, mut key) = (0, 0);
        status(NCryptOpenStorageProvider(&mut provider, MS_KEY_STORAGE_PROVIDER, 0), "no signing key could be made")?;
        let made = make(provider, &mut key, password, name);
        if key != 0 {
            NCryptFreeObject(key);
        }
        NCryptFreeObject(provider);
        made
    }
}

unsafe fn make(provider: NCRYPT_PROV_HANDLE, key: &mut NCRYPT_KEY_HANDLE, password: &str, name: &str) -> Result<Vec<u8>> {
    const NOT: &str = "no signing key could be made";
    unsafe {
        status(NCryptCreatePersistedKey(provider, key, NCRYPT_RSA_ALGORITHM, null(), 0, 0), NOT)?; // without a name: it is kept nowhere
        for (property, value) in [(NCRYPT_LENGTH_PROPERTY, 2048u32), (NCRYPT_EXPORT_POLICY_PROPERTY, NCRYPT_ALLOW_EXPORT_FLAG | NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG)] {
            status(NCryptSetProperty(*key, property, value.to_le_bytes().as_ptr(), 4, 0), NOT)?;
        }
        status(NCryptFinalizeKey(*key, 0), NOT)?;

        let (mut subject, mut size) = (vec![0u8; 256], 256u32);
        if CertStrToNameW(X509_ASN_ENCODING, wide(&format!("CN={name}")).as_ptr(), CERT_X500_NAME_STR, null(), subject.as_mut_ptr(), &mut size, null_mut()) == 0 {
            return failed(NOT);
        }
        let subject = CRYPT_INTEGER_BLOB { cbData: size, pbData: subject.as_mut_ptr() };
        let algorithm = CRYPT_ALGORITHM_IDENTIFIER { pszObjId: szOID_RSA_SHA256RSA as *mut u8, Parameters: CRYPT_INTEGER_BLOB { cbData: 0, pbData: null_mut() } };
        let mut from: SYSTEMTIME = std::mem::zeroed();
        GetSystemTime(&mut from);
        (from.wDay, from.wHour) = (1, 0); // a clock that is a little slow on the headset does no harm; and the 29th of February neither
        let to = SYSTEMTIME { wYear: from.wYear + 30, ..from };
        let certificate = CertCreateSelfSignCertificate(*key, &subject, CERT_CREATE_SELFSIGN_NO_KEY_INFO, null(), &algorithm, &from, &to, null());
        if certificate.is_null() {
            return failed(NOT);
        }
        let store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, null());
        let mut blob = CRYPT_INTEGER_BLOB { cbData: 0, pbData: null_mut() };
        let (word, flags) = (wide(password), EXPORT_PRIVATE_KEYS | REPORT_NO_PRIVATE_KEY | REPORT_NOT_ABLE_TO_EXPORT_PRIVATE_KEY);
        let mut file = Vec::new();
        let ok = !store.is_null()
            && CertSetCertificateContextProperty(certificate, CERT_NCRYPT_KEY_HANDLE_PROP_ID, CERT_SET_PROPERTY_INHIBIT_PERSIST_FLAG, *key as *const c_void) != 0
            && {
                *key = 0; // it belongs to the certificate now, and goes with it
                true
            }
            && CertAddCertificateLinkToStore(store, certificate, CERT_STORE_ADD_ALWAYS, null_mut()) != 0
            && PFXExportCertStoreEx(store, &mut blob, word.as_ptr(), null(), flags) != 0
            && {
                file.resize(blob.cbData as usize, 0);
                blob.pbData = file.as_mut_ptr();
                PFXExportCertStoreEx(store, &mut blob, word.as_ptr(), null(), flags) != 0
            };
        let result = if ok { Ok(file) } else { failed(NOT) };
        CertFreeCertificateContext(certificate);
        if !store.is_null() {
            CertCloseStore(store, 0);
        }
        result
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_new_key_signs_and_is_found_again() {
        let folder = std::env::temp_dir().join(format!("h3vr2-coop-key-{}", std::process::id()));
        let (key, new) = Key::of(&folder).unwrap();
        assert!(new);
        let (one, other) = (Hash::Sha256, Hash::Sha512);
        let s = key.sign(b"text", one).unwrap();
        assert_eq!(s.len(), 256);
        let (again, new) = Key::of(&folder).unwrap();
        assert!(!new && again.certificate() == key.certificate());
        let fits = |certificate: &[u8], text: &[u8], signature: &[u8], hash: Hash| has_signed(certificate, text, signature, hash);
        assert!(fits(key.certificate(), b"text", &s, one) && fits(key.certificate(), b"text", &key.sign(b"text", other).unwrap(), other));
        assert!(!fits(key.certificate(), b"another", &s, one) && !fits(key.certificate(), b"text", &s[1..], one) && !fits(b"none", b"text", &s, one) && !fits(key.certificate(), b"text", &s, other));
        assert_eq!(again.sign(b"text", one).unwrap(), s);
        fs::write(folder.join(PASSWORD), "wrong").unwrap();
        assert!(Key::of(&folder).is_err());
        fs::remove_dir_all(folder).unwrap();
    }
}
