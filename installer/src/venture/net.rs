//! Is there a way to the internet? Windows knows that, and nobody is asked for it.

use std::ffi::c_void;
use std::ptr::null_mut;
use windows_sys::Win32::System::Com::{CLSCTX_ALL, COINIT_MULTITHREADED, CoCreateInstance, CoInitializeEx, CoUninitialize};
use windows_sys::core::GUID;

/// INetworkListManager: what is called here is the twelfth of its functions, and the third one lets go of it.
const MANAGER: GUID = GUID::from_u128(0xDCB00C01_570F_4A9B_8D69_199FDBA5723B);
const LIST: GUID = GUID::from_u128(0xDCB00000_570F_4A9B_8D69_199FDBA5723B);
const RELEASE: usize = 2;
const IS_CONNECTED_TO_INTERNET: usize = 11;

/// When Windows can't say, it counts as there: the first request then shows it.
pub fn is_there() -> bool {
    // On a thread of its own: COM belongs to the one that has begun it.
    std::thread::spawn(|| unsafe { asked() }).join().ok().flatten().unwrap_or(true)
}

unsafe fn asked() -> Option<bool> {
    unsafe {
        let begun = CoInitializeEx(null_mut(), COINIT_MULTITHREADED as u32) >= 0;
        let (mut it, mut yes) = (null_mut::<c_void>(), 0i16);
        let mut known = false;
        if CoCreateInstance(&MANAGER, null_mut(), CLSCTX_ALL, &LIST, &mut it) >= 0 && !it.is_null() {
            let functions = *it.cast::<*const *const c_void>();
            let is_connected: unsafe extern "system" fn(*mut c_void, *mut i16) -> i32 = std::mem::transmute(*functions.add(IS_CONNECTED_TO_INTERNET));
            let release: unsafe extern "system" fn(*mut c_void) -> u32 = std::mem::transmute(*functions.add(RELEASE));
            known = is_connected(it, &mut yes) >= 0;
            release(it);
        }
        if begun {
            CoUninitialize();
        }
        known.then_some(yes != 0)
    }
}

#[cfg(test)]
mod tests {
    /// Whatever it is on this PC at this moment: Windows can say it.
    #[test]
    fn windows_knows_it() {
        assert!(std::thread::spawn(|| unsafe { super::asked() }).join().unwrap().is_some());
        super::is_there();
    }
}
