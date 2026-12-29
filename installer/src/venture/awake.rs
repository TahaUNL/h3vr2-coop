//! The PC doesn't fall asleep in the middle of the download: he has been told that he can go on playing meanwhile, so nobody touches it. Its screen may go
//! off. While nothing but a pause goes on, it may sleep.

use std::marker::PhantomData;
use windows_sys::Win32::System::Power::{ES_CONTINUOUS, ES_SYSTEM_REQUIRED, SetThreadExecutionState};

/// As long as this is there. It belongs to the thread that has made it.
pub struct Awake(PhantomData<*const ()>);

impl Awake {
    pub fn from_now_on() -> Self {
        unsafe { SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) };
        Awake(PhantomData)
    }

    /// Whether this thread keeps the PC awake now.
    #[cfg(test)]
    pub fn is_there() -> bool {
        unsafe {
            let now = SetThreadExecutionState(ES_CONTINUOUS);
            SetThreadExecutionState(now | ES_CONTINUOUS);
            now & ES_SYSTEM_REQUIRED != 0
        }
    }
}

impl Drop for Awake {
    fn drop(&mut self) {
        unsafe { SetThreadExecutionState(ES_CONTINUOUS) };
    }
}
