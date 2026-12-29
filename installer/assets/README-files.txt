H3VR2 co-op {VERSION}

This folder has everything that goes onto a Quest headset:

  com.rustltd.h3vr2-coop.apk    the modded game
  com.rustltd.h3vr2             the game's data
  ModData                       the mod, your name and your settings

LICENSES.txt stays here. It has the licences of all this. The mod may be used and passed on for anything that isn't commercial (PolyForm
Noncommercial 1.0.0). What others have made in it keeps its own licence.

The mod is unofficial. RUST LTD, who make the game, have nothing to do with it and don't support it.


BEFORE YOU BEGIN

- The headset needs developer mode: in the Meta Horizon app on your phone, under Devices, your headset, Developer mode. Before that you
  make a free "organization" at Meta. How it goes: {DEVELOPER_MODE}
- Connect the headset, put it on, and allow USB debugging for this PC when it asks.
- The copy from the store has to be uninstalled first, and YOUR SAVE GOES WITH IT. If you want to keep your save, don't do this
  by hand: open the installer again and choose "Install on this headset". It copies your save and puts it back.


ONTO THE HEADSET

Connect the headset. Hold Shift, right-click an empty spot in this folder, and choose "Open in Terminal" or "Open PowerShell
window here". Then paste these lines, one after the other:

  {ADB} install com.rustltd.h3vr2-coop.apk
  {ADB} push com.rustltd.h3vr2 /sdcard/Android/obb/
  {ADB} push ModData /sdcard/
  {ADB} shell appops set --uid com.rustltd.h3vr2 MANAGE_EXTERNAL_STORAGE allow

SideQuest can do the same, but for the last line: install the APK, copy com.rustltd.h3vr2 into Android/obb, and copy ModData to the top
folder. Then the headset asks for access to all files when the game starts.
{NO_SETTINGS}

IN THE HEADSET

- The game is in your library, in the ordinary list.
- If it asks for access to all files, allow it. Then close the game altogether and open it again: without it the mod is not loaded.
- If the headset offers the original app or an update, choose No or Cancel. A yes deletes the modded game and everything you have saved
  in it.


A NEW VERSION OF THE MOD

Quit the game, get the new installer, connect the headset and create the files again. Then only ModData has to be copied.
Your name and what you have set in the game stay.


The APK and the data are the game itself. Don't pass them on: every player makes them from their own copy of the game.
