//! Installs the co-op mod for Hot Dogs, Horseshoes & Hand Grenades 2 on a Quest headset, out of the player's own copy of the game, and keeps his save.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
#![cfg_attr(feature = "pretend", allow(dead_code))] // with the pretend headset nobody needs what leads to a real one

mod adb;
mod apk;
mod check;
mod command;
mod copies;
mod create;
mod curl;
mod exchange;
mod files;
mod folder;
mod frame;
mod game;
mod headset;
mod hide;
mod install;
mod job;
mod journal;
mod key;
mod logs;
mod look;
mod mod_files;
mod names;
mod own_log;
mod parts;
mod paths;
mod people;
mod places;
#[cfg(any(test, feature = "pretend"))]
mod pretend;
mod process;
mod question;
mod release;
mod report;
mod restore;
mod save;
mod settings;
mod setup;
mod shapes;
mod source;
mod system;
mod tailscale;
#[cfg(test)]
mod tests;
mod update;
mod version;
#[cfg(feature = "venture")]
mod venture;
mod window;

fn main() {
    system::libraries_only_from_windows();
    let arguments: Vec<_> = std::env::args_os().skip(1).collect();
    match &arguments.iter().map(|a| a.to_string_lossy()).collect::<Vec<_>>()[..] {
        [] => window::open_window(None),
        [a] if a == update::TAKES_OVER => window::open_window(Some(update::handed_over())),
        [a] if a == "--version" => check::version(),
        [a] if a == "--check" => std::process::exit(check::check()),
        [a, _] if a == "--unpack" => std::process::exit(check::unpack(arguments[1].as_ref())),
        #[cfg(feature = "venture")]
        _ if venture::link::answers(&arguments) => {}
        _ => {
            system::use_the_console();
            println!("Without anything behind it the window opens. --version: which version this is. --check: looks at everything that is in it. --unpack <folder>: writes that into the folder.");
            std::process::exit(2);
        }
    }
}
