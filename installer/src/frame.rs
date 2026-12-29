//! The window has no frame, and around the things that lie in it one sees what is behind it. Here stands how large it is on the screen where it is, and that a
//! click beside those things goes through it.

use crate::system;
use std::ptr::null;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, Instant};
use tauri::{AppHandle, PhysicalPosition, PhysicalSize, Webview, WebviewWindow};
use webview2_com::Microsoft::Web::WebView2::Win32::ICoreWebView2Controller3;
use windows_core::Interface;
use windows_sys::Win32::Foundation::{HWND, POINT, RECT};
use windows_sys::Win32::System::LibraryLoader::GetModuleHandleW;
use windows_sys::Win32::UI::HiDpi::{GetDpiForWindow, GetSystemMetricsForDpi};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetAsyncKeyState, VK_LBUTTON, VK_RBUTTON};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    GetCursorPos, GetWindowRect, ICON_BIG, ICON_SMALL, IMAGE_ICON, IsIconic, IsWindow, IsWindowVisible, LR_DEFAULTCOLOR, LoadImageW, SM_CXICON, SM_CXSMICON, SendMessageW, WM_SETICON,
};

/// So large is the page, in its own px. In its lowest part there is only something when Details is open; the window has room for that from the beginning,
/// because one that changes its size flickers.
pub const PAGE: (f64, f64) = (1000.0, 1000.0);
/// So far down reaches what is always there: the sheet, and the label that hangs over its end (FLOOR in ui/main.js).
const SHEET: f64 = 728.0;

/// The part of a screen that no taskbar takes, in points of that screen.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Screen {
    pub left: i32,
    pub top: i32,
    pub width: u32,
    pub height: u32,
    /// How large he wants things on it: 1.5 is 150 %. Larger text counts as well.
    pub scale: f64,
}

impl Screen {
    fn of(m: &tauri::Monitor) -> Self {
        let free = m.work_area();
        Screen { left: free.position.x, top: free.position.y, width: free.size.width, height: free.size.height, scale: m.scale_factor() * system::text_size() }
    }

    /// So many points are one px of the page: as he has it set, but never so many that not all of its width is in sight.
    fn points(&self) -> f64 {
        self.scale.min(f64::from(self.width) / PAGE.0)
    }

    /// Of the page. When the screen is lower the page scrolls.
    fn size(&self) -> (u32, u32) {
        let long = |px: f64| (px * self.points()).round() as u32;
        (long(PAGE.0), long(PAGE.1).min(self.height))
    }

    /// What is always there is in the middle, unless the rest would not be on the screen then.
    fn place(&self) -> (i32, i32) {
        let above = (f64::from(self.height) - SHEET * self.points()) / 2.0;
        (self.left + (self.width - self.size().0) as i32 / 2, (self.top + above.max(0.0) as i32).min(self.lowest()))
    }

    /// Where the window has to begin so that it ends with the screen.
    fn lowest(&self) -> i32 {
        self.top + (self.height - self.size().1) as i32
    }
}

/// The most points that one px of the page can get on any of his screens: the page paints its things as fine as that once, because it can be drawn over to it.
pub fn finest(app: &AppHandle) -> f64 {
    #[cfg(feature = "pretend")]
    if let Some(screen) = crate::pretend::window::screen() {
        return screen.points().max(1.0);
    }
    app.available_monitors().unwrap_or_default().iter().map(|m| Screen::of(m).points()).fold(1.0, f64::max)
}

fn screen_of(window: &WebviewWindow) -> Option<Screen> {
    #[cfg(feature = "pretend")]
    if let Some(screen) = crate::pretend::window::screen() {
        return Some(screen);
    }
    window.current_monitor().ok()?.as_ref().map(Screen::of)
}

/// Makes the window as large as it should be on the screen where it is, and its page as large as the window.
pub fn fit(window: &WebviewWindow) {
    let Some(screen) = screen_of(window) else { return };
    let (width, height) = screen.size();
    let points = screen.points();
    // By itself the browser only follows the scale of the screen.
    let _ = window.with_webview(move |view| unsafe {
        if let Ok(browser) = view.controller().cast::<ICoreWebView2Controller3>() {
            let _ = browser.SetShouldDetectMonitorScaleChanges(false);
            let _ = browser.SetRasterizationScale(points);
        }
    });
    let _ = window.set_size(PhysicalSize::new(width, height));
}

/// The two sizes in which Windows shows its icon, as they have been drawn for that: out of this program itself. Tauri only knows the largest one.
pub fn icons(window: &WebviewWindow) {
    let Ok(id) = window.hwnd().map(|h| h.0) else { return };
    for (which, size) in [(ICON_SMALL, SM_CXSMICON), (ICON_BIG, SM_CXICON)] {
        unsafe {
            let size = GetSystemMetricsForDpi(size, GetDpiForWindow(id));
            let icon = LoadImageW(GetModuleHandleW(null()), ICON as *const u16, IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
            if !icon.is_null() {
                SendMessageW(id, WM_SETICON, which as usize, icon as isize);
            }
        }
    }
}

/// Its number in the program: the one that tauri-build gives it.
const ICON: usize = 32512;

/// On the screen where it has been made.
pub fn settle(window: &WebviewWindow) {
    if let Some((x, y)) = screen_of(window).map(|s| s.place()) {
        let _ = window.set_position(PhysicalPosition::new(x, y));
    }
}

/// So long it takes until what comes out at the lower end of the page is there.
const COMES_OUT: Duration = Duration::from_millis(300);

/// Something has come out at the lower end of the page. If that is not on the screen, because he has moved the window, it goes up as far as it has to.
/// `moves`: he has not stopped the animations.
pub fn whole(window: &WebviewWindow, moves: bool) {
    let (Some(screen), Ok(size), Ok(at)) = (screen_of(window), window.outer_size(), window.outer_position()) else { return };
    if (size.width, size.height) != screen.size() {
        fit(window); // he has moved it to a lower screen that has the same scale
    }
    let far = at.y - screen.lowest();
    if far <= 0 {
        return;
    }
    let window = window.clone();
    thread::spawn(move || {
        let began = Instant::now();
        // When he takes hold of it, it is his.
        while !button_is_down() {
            let part = if moves { (began.elapsed().as_secs_f64() / COMES_OUT.as_secs_f64()).min(1.0) } else { 1.0 };
            let so_far = f64::from(far) * (1.0 - (1.0 - part).powi(3));
            if window.set_position(PhysicalPosition::new(at.x, at.y - so_far.round() as i32)).is_err() || part == 1.0 {
                return;
            }
            thread::sleep(Duration::from_millis(12));
        }
    });
}

// ---------------------------------------------------------------------------- when it is seen, and where it takes a click

#[derive(Default)]
pub struct Frame {
    /// Where the things of the page are: x, y, width and height, in px of what is seen of it.
    boxes: Mutex<Vec<[f64; 4]>>,
    shown: AtomicBool,
    minimised: AtomicBool,
}

impl Frame {
    pub fn outline(&self, boxes: Vec<[f64; 4]>) {
        *self.boxes.lock().unwrap() = boxes;
    }

    /// Is something of the page here? As long as nobody has said where its things are, everything counts.
    fn is_there(&self, x: f64, y: f64) -> bool {
        let boxes = self.boxes.lock().unwrap();
        boxes.is_empty() || boxes.iter().any(|b| x >= b[0] && y >= b[1] && x < b[0] + b[2] && y < b[1] + b[3])
    }

    /// The page has painted itself, or it takes too long for that.
    pub fn show(&self, window: &WebviewWindow) {
        if !self.shown.swap(true, Ordering::Relaxed) {
            let _ = window.show();
        }
    }

    /// It has another size: perhaps it is minimised, or there again. The browser does not notice that by itself, and would go on painting.
    pub fn rests(&self, window: &WebviewWindow) {
        let (page, now): (&Webview, _) = (window.as_ref(), window.is_minimized().unwrap_or(false));
        if self.minimised.swap(now, Ordering::Relaxed) == now {
            return;
        }
        let _ = if now { page.hide() } else { page.show() };
        if !now && window.is_focused().unwrap_or(false) {
            let _ = page.set_focus(); // it may have got the keyboard while it was hidden, and that is lost
        }
    }
}

/// The longest that he waits for the window.
const PATIENCE: Duration = Duration::from_secs(2);

/// Beside everything else: shows the window when the page does not, and lets clicks through where nothing of it is.
pub fn watch(window: &WebviewWindow, frame: &Arc<Frame>) {
    let (w, f) = (window.clone(), frame.clone());
    thread::spawn(move || {
        thread::sleep(PATIENCE);
        f.show(&w);
    });
    let Ok(id) = window.hwnd().map(|h| h.0 as usize) else { return };
    let (w, f) = (window.clone(), frame.clone());
    thread::spawn(move || let_clicks_through(id as HWND, &w, &f));
}

/// Windows asks a window that is drawn by another process for nothing but its style. So the style changes while the pointer goes over it, some thirty times a
/// second; as long as the pointer is elsewhere there is almost nothing to do, and with a pressed button nothing changes: something is being drawn along then.
fn let_clicks_through(id: HWND, window: &WebviewWindow, frame: &Frame) {
    let mut through = false;
    while unsafe { IsWindow(id) } != 0 {
        let at = pointer_over(id);
        let passes = at.is_some_and(|(x, y)| !frame.is_there(x, y));
        if passes != through && !button_is_down() && window.set_ignore_cursor_events(passes).is_ok() {
            through = passes;
        }
        thread::sleep(Duration::from_millis(if at.is_some() { 30 } else { 100 }));
    }
}

fn button_is_down() -> bool {
    [VK_LBUTTON, VK_RBUTTON].iter().any(|&b| unsafe { GetAsyncKeyState(i32::from(b)) } < 0)
}

/// Where the pointer is in the page. None: elsewhere, or there is nothing to be seen of the window.
fn pointer_over(id: HWND) -> Option<(f64, f64)> {
    if unsafe { IsWindowVisible(id) == 0 || IsIconic(id) != 0 } {
        return None;
    }
    let (mut at, mut r) = (POINT { x: 0, y: 0 }, RECT { left: 0, top: 0, right: 0, bottom: 0 });
    if unsafe { GetWindowRect(id, &mut r) == 0 || GetCursorPos(&mut at) == 0 } {
        return None;
    }
    let points = f64::from(r.right - r.left) / PAGE.0;
    #[cfg(feature = "pretend")]
    if let Some(place) = crate::pretend::window::pointer() {
        return place;
    }
    let is_over = at.x >= r.left && at.x < r.right && at.y >= r.top && at.y < r.bottom;
    is_over.then(|| (f64::from(at.x - r.left) / points, f64::from(at.y - r.top) / points))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn as_large_as_the_screen_allows() {
        let on = |width, height, scale| {
            let s = Screen { left: 0, top: 0, width, height, scale };
            (s.size(), (s.points() * 1000.0).round() / 1000.0)
        };
        assert_eq!(on(1920, 1032, 1.0), ((1000, 1000), 1.0));
        assert_eq!(on(3840, 2064, 2.0), ((2000, 2000), 2.0));
        // Lower than the page: the window ends with the screen, and the page does the rest.
        assert_eq!(on(1920, 1032, 1.25), ((1250, 1032), 1.25));
        assert_eq!(on(1366, 728, 1.0), ((1000, 728), 1.0));
        assert_eq!(on(1366, 728, 1.25), ((1250, 728), 1.25));
        // Too narrow for as much as he has set: all of its width stays in sight.
        assert_eq!(on(1366, 728, 1.5), ((1366, 728), 1.366));
        assert_eq!(on(1920, 1032, 2.0), ((1920, 1032), 1.92));
        assert_eq!(on(1920, 1032, 1.5 * 1.5), ((1920, 1032), 1.92));
        assert_eq!(on(800, 560, 1.0), ((800, 560), 0.8));
    }

    #[test]
    fn in_the_middle_of_the_screen() {
        let on = |left, top, width, height, scale| {
            let s = Screen { left, top, width, height, scale };
            (s.place(), s.lowest())
        };
        // There is room for all of it below the middle.
        assert_eq!(on(0, 0, 3840, 2112, 1.0), ((1420, 692), 1112));
        // There is not: it ends with the screen.
        assert_eq!(on(0, 0, 1920, 1032, 1.0), ((460, 32), 32));
        // The second one, to the left of the first, with a taskbar at its top.
        assert_eq!(on(-2560, 48, 2560, 1392, 1.0), ((-2560 + 780, 48 + 332), 48 + 392));
        assert_eq!(on(-2560, 48, 2560, 1392, 1.5), ((-2560 + 530, 48), 48));
        assert_eq!(on(0, 0, 1366, 728, 1.5), ((0, 0), 0));
    }

    #[test]
    fn where_it_takes_a_click() {
        let f = Frame::default();
        assert!(f.is_there(1.0, 1.0), "nobody has said anything yet");
        f.outline(vec![[56.0, 92.0, 888.0, 600.0], [36.0, 400.0, 20.0, 90.0]]);
        for (x, y, there) in [(56.0, 92.0, true), (943.9, 691.9, true), (944.0, 300.0, false), (500.0, 91.0, false), (40.0, 450.0, true), (40.0, 490.0, false)] {
            assert_eq!(f.is_there(x, y), there, "{x} {y}");
        }
    }
}
