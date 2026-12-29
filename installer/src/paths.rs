//! Where things lie on the headset.

macro_rules! game {
    () => {
        "com.rustltd.h3vr2"
    };
}
macro_rules! mod_folder {
    () => {
        concat!("/sdcard/ModData/", game!())
    };
}
macro_rules! work_folder {
    () => {
        "/data/local/tmp/h3vr2-coop"
    };
}

/// The game's own folder. Android deletes it when the game is uninstalled.
pub const FILES: &str = concat!("/sdcard/Android/data/", game!(), "/files");
/// The data of the game (OBB). These go with the game as well.
pub const DATA: &str = concat!("/sdcard/Android/obb/", game!());

/// What this program needs while it exchanges the game. An uninstall does not touch it. Without the journal in it nothing in here counts.
pub const WORK: &str = work_folder!();
pub const JOURNAL: &str = concat!(work_folder!(), "/journal");
/// The modded APK, that of the store, and Tailscale's.
pub const MODDED_APK: &str = concat!(work_folder!(), "/modded.apk");
pub const STORE_APK: &str = concat!(work_folder!(), "/store.apk");
pub const TAILSCALE_APK: &str = concat!(work_folder!(), "/tailscale.apk");
pub const DATA_COPY: &str = concat!(work_folder!(), "/obb");
/// The same while they are sent from the PC. They get the other name in the moment in which the journal is written: what lies under this one belongs to nobody.
pub const DATA_BEING_SENT: &str = concat!(work_folder!(), "/obb.new");
/// The journal, before it has its name.
pub const JOURNAL_BEING_SENT: &str = concat!(work_folder!(), "/journal.new");

/// The mod, with everything that belongs to it. An uninstall of the game does not touch it.
pub const MOD: &str = mod_folder!();
pub const LOADER: &str = concat!(mod_folder!(), "/Modloader/libsl2.so");
pub const MODS: &str = concat!(mod_folder!(), "/Modloader/mods");
pub const LIBRARY: &str = concat!(mod_folder!(), "/Modloader/mods/libh3vr2-coop.so");
pub const SETTINGS: &str = concat!(mod_folder!(), "/coop.cfg");
/// As long as this file is there the mod does nothing.
pub const OFF: &str = concat!(mod_folder!(), "/coop-disabled");
pub const LOGS: &str = concat!(mod_folder!(), "/coop-logs");

/// A save that waits for the next start of the game: the mod puts it in its place from inside the game (src/mod/save_back.* of the mod), because what is
/// written over a cable into the folder of a freshly installed game the game may not touch. In it: SaveData, Vault, and `ready`, whose first line is the
/// name of this copy and whose second one says how many files it has.
pub const WAITING_SAVE: &str = concat!(mod_folder!(), "/coop-restore");
/// The same while the game is being exchanged. It gets the other name when everything else is in its place: from one moment to the next, and whole.
/// Its `ready` has two more lines, for this program: see `save::Laid`.
pub const SAVE_ON_ITS_WAY: &str = concat!(mod_folder!(), "/coop-restore.new");
/// It goes first when the rest goes: what lies there without it is of no use to anybody.
pub const READY: &str = concat!(mod_folder!(), "/coop-restore.new/ready");
/// Here it is put together, and here it is compared. What lies under the other name is whole.
pub const SAVE_BEING_LAID: &str = concat!(mod_folder!(), "/coop-restore.part");
/// The save that a later version of the game has written, while an older one is there: the older one loses some of it, or can't open it at all. It has a
/// `ready` as well, with four lines: see `save::Laid`. The mod doesn't know this name, and an uninstall doesn't touch it.
pub const SAVE_NEWER: &str = concat!(mod_folder!(), "/coop-save-newer");
/// The mod writes here which copy it has put back last.
pub const PUT_BACK: &str = concat!("/sdcard/Android/data/", game!(), "/files/coop-restored");
