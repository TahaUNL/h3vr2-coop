//! Starts a process that is in a job of Windows from its first moment on: whatever is in there ends with this program. The standard library can put it there
//! only after it has been started, and a program that is killed between the two leaves behind a process that nobody ends any more.

use crate::system::wide;
use std::collections::BTreeMap;
use std::ffi::{OsStr, OsString};
use std::io::{self, PipeReader, PipeWriter, pipe};
use std::marker::PhantomData;
use std::os::windows::ffi::OsStrExt;
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle};
use std::path::Path;
use std::ptr::{null, null_mut};
use windows_sys::Win32::Foundation::{CloseHandle, HANDLE, HANDLE_FLAG_INHERIT, SetHandleInformation, WAIT_OBJECT_0};
use windows_sys::Win32::System::Threading::{
    CREATE_NO_WINDOW, CREATE_UNICODE_ENVIRONMENT, CreateProcessW, DeleteProcThreadAttributeList, EXTENDED_STARTUPINFO_PRESENT, GetExitCodeProcess, InitializeProcThreadAttributeList,
    LPPROC_THREAD_ATTRIBUTE_LIST, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, PROC_THREAD_ATTRIBUTE_JOB_LIST, PROCESS_INFORMATION, STARTF_USESTDHANDLES, STARTUPINFOEXW, TerminateProcess,
    UpdateProcThreadAttribute, WaitForSingleObject,
};

pub struct Child(OwnedHandle);

pub struct Started {
    pub child: Child,
    pub input: PipeWriter,
    pub out: PipeReader,
    pub err: PipeReader,
}

/// The variables of this program, by their names in large letters: Windows makes no difference between those and the small ones.
pub type Around = BTreeMap<OsString, (OsString, OsString)>;

pub fn around() -> Around {
    std::env::vars_os().map(|(name, value)| (name.to_ascii_uppercase(), (name, value))).collect()
}

/// Without a window. It gets the three pipes, and no other handle of this program.
pub fn start(exe: &Path, arguments: &[&OsStr], folder: &Path, around: &Around, job: HANDLE) -> io::Result<Started> {
    let ((its_input, input), (out, its_out), (err, its_err)) = (pipe()?, pipe()?, pipe()?);
    let (its, jobs) = ([its_input.as_raw_handle(), its_out.as_raw_handle(), its_err.as_raw_handle()], [job]);
    let mut line = Vec::new();
    [&[exe.as_os_str()], arguments].concat().iter().for_each(|word| adds(&mut line, word));
    line.push(0);
    let mut variables: Vec<u16> = around.values().flat_map(|(name, value)| name.encode_wide().chain([u16::from(b'=')]).chain(value.encode_wide()).chain([0]).collect::<Vec<_>>()).collect();
    variables.extend([0, 0]);
    let more = More::with(&its, &jobs)?;
    unsafe {
        // Something else that this program starts at this very moment gets them too. Then nobody sees the end of what this one says, and `ended` in tool.rs
        // waits for five seconds.
        for handle in its {
            good(SetHandleInformation(handle, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))?;
        }
        let mut how: STARTUPINFOEXW = std::mem::zeroed();
        how.StartupInfo.cb = size_of::<STARTUPINFOEXW>() as u32;
        how.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        [how.StartupInfo.hStdInput, how.StartupInfo.hStdOutput, how.StartupInfo.hStdError] = its;
        how.lpAttributeList = more.list();
        let mut it: PROCESS_INFORMATION = std::mem::zeroed();
        let kind = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT;
        good(CreateProcessW(wide(exe).as_ptr(), line.as_mut_ptr(), null(), null(), 1, kind, variables.as_ptr().cast(), wide(folder).as_ptr(), &how.StartupInfo, &mut it))?;
        CloseHandle(it.hThread);
        Ok(Started { child: Child(OwnedHandle::from_raw_handle(it.hProcess)), input, out, err })
    }
}

fn good(answer: i32) -> io::Result<()> {
    if answer == 0 { Err(io::Error::last_os_error()) } else { Ok(()) }
}

/// One more word of a line, as every program takes it apart again: a quote has a backslash before it, and so has each backslash that stands before a quote.
fn adds(line: &mut Vec<u16>, word: &OsStr) {
    let (quote, backslash) = (u16::from(b'"'), u16::from(b'\\'));
    if !line.is_empty() {
        line.push(u16::from(b' '));
    }
    line.push(quote);
    let mut before = 0;
    for letter in word.encode_wide() {
        if letter == quote {
            line.extend(std::iter::repeat_n(backslash, before + 1));
        }
        before = if letter == backslash { before + 1 } else { 0 };
        line.push(letter);
    }
    line.extend(std::iter::repeat_n(backslash, before));
    line.push(quote);
}

/// What Windows is told besides: which handles it gets, and in which jobs it is. Windows looks at the two lists only when the process is started, so they have
/// to stay where they are until then.
struct More<'a>(Vec<usize>, PhantomData<&'a [HANDLE]>);

impl<'a> More<'a> {
    fn with(handles: &'a [HANDLE], jobs: &'a [HANDLE]) -> io::Result<Self> {
        unsafe {
            let mut size = 0;
            InitializeProcThreadAttributeList(null_mut(), 2, 0, &mut size);
            let mut room = vec![0usize; size.div_ceil(size_of::<usize>())];
            good(InitializeProcThreadAttributeList(room.as_mut_ptr().cast(), 2, 0, &mut size))?;
            let more = More(room, PhantomData);
            for (what, all) in [(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles), (PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs)] {
                good(UpdateProcThreadAttribute(more.list(), 0, what as usize, all.as_ptr().cast(), size_of_val(all), null_mut(), null()))?;
            }
            Ok(more)
        }
    }

    fn list(&self) -> LPPROC_THREAD_ATTRIBUTE_LIST {
        self.0.as_ptr().cast_mut().cast()
    }
}

impl Drop for More<'_> {
    fn drop(&mut self) {
        unsafe { DeleteProcThreadAttributeList(self.list()) };
    }
}

impl Child {
    /// None as long as it runs. Then whether it was content.
    pub fn ended(&self) -> Option<bool> {
        let mut code = 1;
        unsafe { (WaitForSingleObject(self.0.as_raw_handle(), 0) == WAIT_OBJECT_0).then(|| GetExitCodeProcess(self.0.as_raw_handle(), &mut code) != 0 && code == 0) }
    }

    pub fn end(&self) {
        unsafe {
            TerminateProcess(self.0.as_raw_handle(), 1);
            WaitForSingleObject(self.0.as_raw_handle(), 10_000);
        }
    }
}
