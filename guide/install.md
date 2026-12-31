# Installing

<p align="center">
  <img src="pictures/installer.png" width="900" alt="The window of the installer: a hot dog a foot long lies in its bun over a ruler, and a bottle squeezes mustard along it.">
</p>

One program does all of it: [`H3VR2-Coop-Installer.exe`](../../../releases/latest). It looks like a hot dog on a snack stand. That is on purpose.

Click or tap a picture to see it large.

**On this page:** [Which case is yours](#which-case-is-yours) · [What you need](#what-you-need) · [The file](#the-file) · [Developer mode](#developer-mode) · [The cable](#the-cable) · [The window, step by step](#the-window-step-by-step) · [Another version of the game](#another-version-of-the-game) · [Your Meta account](#your-meta-account) · [Your save, when the version changes](#your-save-when-the-version-changes) · ["Exchange the game now?"](#exchange-the-game-now) · [While it installs](#while-it-installs) · [The first start](#the-first-start) · [Tailscale](#tailscale) · [A new version](#a-new-version) · [The original game again](#the-original-game-again) · [Only the files](#only-the-files) · [What the installer does](#what-the-installer-does-and-what-it-doesnt)

## Which case is yours

The mod needs **version 20261115D** of the game, build 200522. The store gives everybody a later one, so most headsets don't have it. The installer can get the right version and put it in place.

You don't have to know yet which case is yours: as soon as your headset is [connected](#the-cable), the installer tells you. Most people have the first one.

| The installer says | What you have to do |
|---|---|
| **"Your game is version …"**, and that the mod is made for another one | **This is the usual case.** You sign in at Meta in your browser, and the installer downloads the right version: 2.5 GB, about 7 minutes with 50 Mbit/s. Then it asks whether it may exchange the game: it removes your version from the headset and installs the right one with the mod. You say yes, and that takes a few minutes more.<br><br>Know two things before you begin. **Meta can block an account for such a download**: [read that first](#your-meta-account). And **items that only the newer version has are lost**: [what becomes of your save](#your-save-when-the-version-changes) |
| **"H3VR2 isn't on this headset"** | Buy the game in the Meta store and install it on your headset first. When it is there, the installer goes on by itself, and your case is one of the others |
| **"The game is there. The co-op mod isn't installed yet."** | You have the right version. No sign-in and no download: you press **Install** and say yes to one question. It takes a few minutes |
| **"Co-op mod … is installed"** | The mod is there already. If it says "Everything is up to date", there is nothing to do. When there is a newer mod, you press **Update to**. That changes only the mod, and the game stays as it is. More about that: [A new version](#a-new-version) |

Does it say something else? Look under [When something goes wrong](trouble.md#the-installer): the other messages are there, with what to do.

**Does somebody else play this game on your headset, with an account of their own?** When the game is exchanged, they lose it, and their saves too. [More about that](#exchange-the-game-now)

Is the game on your headset, but not the mod? Then just read on. First comes what you need, then [the window, step by step](#the-window-step-by-step).

## What you need

- **A Quest 3.** We don't know whether the mod works on another headset. We have only been able to try it on a Quest 3.
- **Your own bought copy of the game, installed on the headset.** Every player needs their own. Quit the game from its own menu before you begin, so that it saves.
- **A PC** with Windows 10 or 11, and about 3 GB of free space on it.
- **A USB cable that carries data.** Some cables only charge.
- **About 4 GB of free space** on the headset.
- **A main account that owns the game.** The main account is the one that was set up first on your headset. The game and the mod go only there. You sign in with it when the installer has to download the right version.

## The file

On your PC, get `H3VR2-Coop-Installer.exe` from the [releases of this page](../../../releases/latest) and from nowhere else. It is there under **Assets**, one file. Nothing is installed on your PC, and it doesn't ask for administrator rights.

**Windows warns you when you open it for the first time.** The program isn't signed, so Windows doesn't know who has made it. Press **More info**, then **Run anyway**.

### Check the file

You don't have to do this. It shows you whether your file is exactly the one that we have put there.

GitHub shows a kind of fingerprint beside every file, the SHA-256: `sha256:` and 64 letters and digits. Your PC can work out the same from your file. In the folder with the file, hold Shift, right-click an empty spot, choose "Open in Terminal" (on Windows 10 "Open PowerShell window here") and paste:

```powershell
Get-FileHash .\H3VR2-Coop-Installer.exe
```

Now your PC shows 64 letters and digits, too. They have to be the same as those on GitHub. Small or capital letters make no difference. If they are not the same, delete the file.

## Developer mode

The headset lets a PC install something only when developer mode is on. It is free, and you do it once. Meta wants you to be 18 or older for it.

1. Sign in on [developers.meta.com](https://developers.meta.com) with your own Meta account, and make an "organization". That sounds like a company, but Meta wants it from everybody who switches developer mode on. You choose the name yourself.
2. Verify your account there, with a phone number or a payment method.
3. On your phone, open the Meta Horizon app. Tap the headset symbol, your headset, **Headset Settings**, **Developer Mode**. Switch it on.
4. Restart the headset.

"Show me how" in the installer opens [Meta's own page](https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/) about it.

> With developer mode on, a PC that you have allowed has full access to the headset. Only allow your own.

## The cable

1. Open `H3VR2-Coop-Installer.exe` on the PC.
2. Connect the headset to the PC and put it on.
3. In the headset you now see the question whether this PC may use USB debugging. Tick **"Always allow from this computer"** and allow it.

<p align="center">
  <img src="pictures/installer-none.png" width="820" alt="The installer without a headset. The pad says: Connect your headset. Turn on developer mode, plug the headset into this PC, put it on and allow USB debugging. Only the eyes of the sausage look over the bun. The label at the bottom right is pale and says: Install. Connect your headset first.">
</p>

The installer finds the headset by itself. If it doesn't, see [When something goes wrong](trouble.md#the-installer).

## The window, step by step

<p align="center">
  <img src="pictures/installer-start.png" width="820" alt="The installer has found a Quest 3. A green pad says: The game is there. The co-op mod isn't installed yet. Below that are a field for your name, Install on this headset with Install Tailscale too, and Create files only. The red label at the bottom right says Install.">
</p>

This is the window when your headset has the right version of the game. With another version you see a few things more: [Another version of the game](#another-version-of-the-game).

1. **Type your name.** The others see it above your head. If it has letters like é, ñ or ß, type it here: the keys in the game have only the English ones. It can have up to 32 characters. If you leave it empty you are called "Player" and a number. You can change your name in the game at any time. Does it have kanji or Chinese characters in it? Then you can choose here [how they are drawn](options.md#name), as in Japan or as in China.
2. **Leave "Install on this headset" as it is.** The smaller box below it, **Install Tailscale too**, is ticked already. Leave it like that if you want to play from two homes: [Tailscale](#tailscale) is an app that connects your headsets then. If you only play in the same Wi-Fi, you can take the tick away.
3. **Look at the top of the green notepad.** What does it say?
   - **"The game is there. The co-op mod isn't installed yet."** You have the right version. Press **Install**, the red label at the bottom right, and go on with [step 8](#exchange-the-game-now).
   - **"Your game is version …"** Don't press Install yet, and go on with step 4.
   - **"H3VR2 isn't on this headset"** The installer can't go on without it. Buy the game in the Meta store, install it on the headset, and leave this window open: it sees by itself when the game is there.

## Another version of the game

<p align="center">
  <img src="pictures/installer-version.png" width="820" alt="The same window with another version of the game. The pad says: Your game is version 20261221A. This mod is made for version 20261115D, so your headset needs that one. Below Install on this headset it says: Items that only the newer version has will be lost. A copy of your save stays on this PC. Then comes the choice where version 20261115D is taken from, Meta or a folder on this PC. A white slip on the right is about your Meta account.">
</p>

This is the window when your headset has another version of the game.

**In short:** **Meta** is chosen already, and you leave it like that. You read the two parts below, about your account and about your save, and press **Install**. You sign in at Meta with the account that bought the game, and wait for the download. Then the installer asks whether it may exchange the game, and you press **Exchange it**.

**Nothing on your headset changes before you say yes.** The installer first downloads the right version onto your PC. After that it asks whether it may exchange the game. Until then you can stop at any time, and your game and your save are as they were.

4. **Choose where the right version comes from.** The line for it begins with "Take version 20261115D from".
   - **Meta** is chosen already. The installer downloads the game from Meta then, with your own account. That is powered by [Venture](https://github.com/Villagers654/Venture): [more about it](#your-meta-account).
   - **A folder on this PC** is for you if you have the two files of this version already, the APK and the data (OBB). Then you need no sign-in and no download. Press **Choose folder**. The installer looks whether both files are there, and you can press **Install** only if they are. First read [what becomes of your save](#your-save-when-the-version-changes). Then press **Install**, and go on with [step 8](#exchange-the-game-now).
   - Does it say **"Version 20261115D is on this PC already."** instead? Then you have downloaded it before, and there is nothing to choose. Read [what becomes of your save](#your-save-when-the-version-changes), press **Install**, and go on with [step 8](#exchange-the-game-now).

### Your Meta account

Read this before you press Install.

**The installer gets the game from Meta with [Venture](https://github.com/Villagers654/Venture),** a program made by other people. It does the sign-in and the download. It is free, and everybody can read its code. It is in the installer already, so there is nothing more to install. Neither the people who make Venture nor Meta have anything to do with this mod.

- **Meta can block your account for this.** Meta itself doesn't offer older versions like that, and its terms don't allow programs to fetch things without its permission. It is your account, so it is your decision.
- **You type your password only on Meta's own page.** The installer has no field for it and never sees it.
- When you have signed in, Meta gives the installer a key. With that it can download the game without knowing your password. The key stays on this PC until the download is over, encrypted, so that only your own Windows account can read it. Your account's number and the list of your games lie beside it, not encrypted.
- The installer deletes all of that by itself as soon as the download is finished, or stopped for any reason. If the installer crashes, it does that the next time you open it.
- **The account has to own the game.** Meta checks that itself.
- With the key the installer asks Meta only for three things: who you are, which games you have, and this one game, with its page, its versions and its files.
- **Your browser can stay signed in at Meta**, as after every sign-in. If this isn't your PC, sign out in the browser afterwards.
- For Meta the sign-in isn't over when the installer deletes its key. You don't have to do anything about that. If you want to end it there as well, you can do so in the security settings of your Meta account.

### Your save, when the version changes

**The installer copies your save first.** The copy stays on your headset and on your PC. Then you go on with your save in the older version of the game that the mod needs. An older game doesn't understand everything in a newer save.

| In your save | In the older version |
|---|---|
| Money, level, stash, merchants and statistics | Still there |
| Items that only the newer version has, such as new guns | Lost. Your copy still has them, for the newest version |
| Extra items from a pre-order | Lost, too |
| A run of the campaign that you have saved | You can't go on with it. Finish it before you press Install, and you keep what you bring home from it |
| Things that the newer version saves in a new way | They can look different or be missing |
| A save that the older version can't open at all | You start from the beginning. The copy of your save stays |

The installer tells you which of these apply to your save, at the latest when it asks you ["Exchange the game now?"](#exchange-the-game-now).

**Do you want to go back to the newest version later?** Press [Restore original game](#the-original-game-again). The installer asks which save you want to keep playing:

- **The earlier save** is the one from before the mod, with everything that was in it. What you have played with the mod isn't in it.
- **The save in the game now** is the one that you have played with the mod.

You can't put the two together. The one that you don't take stays on your PC.

**Do you want a save only for co-op?** The game has three save slots. Begin a new save in an empty one, and use it when you play together. What you do there doesn't change the money, level and stash in your other slot. Before you can host or join, you have to play the introduction there once more.

The installer always takes all three slots together. So the table above is for each of them. And if you take **The earlier save** when you go back, your co-op save isn't in the game any more. It stays on your PC.

**Have you used this installer on this PC before?** Then this PC can still have your save from the older version of the game. If that version can open both saves, the installer asks which one you want to go on with: that one, or the save in the game now. Both stay on your PC.

### The sign-in and the download

5. **Press Install**, the red label at the bottom right. It flies onto the mustard bottle, and the installer begins.

   Before it downloads anything, the installer may stop and ask you. It does that only when something would be lost, for example a run that you have saved, a save that the older version can't open, or **the game and the saves of other accounts on this headset**. What you would lose stands there in large red capital letters. If you don't want to lose it, press **Cancel**. If you can do without it, press **Go on**. That only starts the download: the installer asks you once more before it changes anything on your headset.

<details>
<summary><b>Show what it says when this version can't open your save</b></summary>

<p align="center">
  <img src="pictures/installer-save.png" width="820" alt="A flag in the window: Before you download. If you go on, version 20261115D of the game is downloaded first. You are asked once more before your headset is changed. In large red capital letters it says: You start from the beginning. Below that: This version can't open your save. A copy stays on the headset and on this PC. If you don't want that, press Cancel. Cancel stands on the red label at the bottom right, and Go on lies beside it.">
</p>

</details>

6. **Sign in at Meta.** The page opens in your browser.
   - **Before you type anything, look at the address.** It has to begin with `https://auth.meta.com/`, with the slash at the end. If it doesn't, the page isn't Meta's: close it. If you sign in with Facebook or Instagram, it goes on at facebook.com or instagram.com. Type your password nowhere else.
   - **Use the account that bought the game.** If the page shows another one, sign out at [meta.com](https://www.meta.com). Then press **Open the page again** in the installer. If you have gone on with the wrong one already, the installer stops and says that Meta doesn't list this game for that account: [what to do then](trouble.md#the-sign-in-at-meta).
   - At the end press **Continue** on Meta's page. If the browser asks whether it may open H3VR2 Co-op Installer, allow it. That brings you back to the window.
   - You have nine minutes to sign in. If the page has expired, or if you have closed it, press **Open the page again**.

<p align="center">
  <img src="pictures/installer-sign-in.png" width="820" alt="A flag in the window: Sign in at Meta in your browser. It says how the address of the page begins, that you press Continue there at the end, and that you allow the browser to open H3VR2 Co-op Installer. Below it is the button Open the page again. The label at the bottom right is pale and says: Sign in at Meta, in your browser. Under the ruler nine small flags name the steps, from Sign in at Meta to Install Tailscale.">
</p>

7. **Wait for the download.** It is 2.5 GB: about 7 minutes with 50 Mbit/s, about 22 minutes with 16 Mbit/s. The installer shows how much it has already, in GB and in percent.
   - Leave the window open. You can take the cable out and go on playing meanwhile. If the headset isn't connected at the end, the installer waits for it.
   - If the connection is lost, the installer says "No connection. The download goes on by itself when the internet is back." Leave the window open. You don't have to sign in again. If the internet is gone for a long time, the installer stops: [what to do then](trouble.md#the-download).
   - You can also press **Stop** or close the window, and go on another day. The installer keeps what it has already for 14 days, and next time it downloads only the rest. You only have to sign in again, because it has deleted the key.
   - At the end the files are checked. They have to be exactly those of the game's makers.

<p align="center">
  <img src="pictures/installer-download.png" width="820" alt="The download is under way. The mustard has begun to run along the hot dog, the first small flag says Signed in, and the second one, Download version 20261115D from Meta, is in bold. The two lines at the bottom say how much of it is here, in GB and in percent, and that Venture does this part.">
</p>

Something else happens? [When something goes wrong](trouble.md#the-right-version-of-the-game).

## "Exchange the game now?"

8. **The installer copies your save to your PC and checks the copy.** If the game is still open, it asks you to quit it first, from the game's own menu, so that the game saves. When you have done that, the installer goes on by itself. There is also a button that closes the game for you, but then you lose what the game hasn't saved yet.
9. **Now comes the question: *Exchange the game now?*** Nothing on your headset has been changed until now.

<p align="center">
  <img src="pictures/installer-ask.png" width="820" alt="The question: Exchange the game now? Version 20261221A of the game is removed, and version 20261115D with the mod is installed. This takes a few minutes. In large red capital letters it says: Items that only the newer version has will be lost. Below that: If you don't want to lose them, press Cancel. Your save comes along: money, level, stash, merchants and statistics. Your save of the newer version is kept whole, on the headset and on this PC. Exchange it stands on the red label at the bottom right, and Cancel lies beside it.">
</p>

This is the question when your headset had another version than the mod needs.

**What you would lose stands there in large red capital letters.** If it is a whole save, they are larger still. If you don't want to lose it, press **Cancel**. When a whole save would be lost, **Cancel** stands on the red label, and the button that goes on lies beside it. If you lose nothing, there are no red letters.

What else it says depends on your case:

- **Another version:** which version goes, which one comes, and what becomes of your save. [More about that](#your-save-when-the-version-changes)
- **The right version:** the copy from the store is removed, and a modded copy of it is installed. Your save is safe, and it is back in the game when you first open it.

**Do other accounts on this headset have the game, too? They lose the game and their saves.** The installer brings the game back for your account only, and nothing can copy what belongs to another account. The question tells you if there are such accounts. If you still want to go on, tick the box "The saves of the other accounts will be deleted" and press **Exchange it**.

The question also says how many files of your save the installer has copied, and in which folder on your PC they are.

Press **Exchange it** if you want it. If you press **Cancel**, everything stays as it was.

## While it installs

10. **Now it takes a few minutes.** Leave the cable in and don't open the game yet. The mustard shows how far it is, and the small flags below say what is done.

    If the cable comes out, plug it in again and press **Continue**. It goes on where it was. That also works after you have closed the window, and on another PC.

11. **Ready.** The installer tells you what to do in the headset.

<p align="center">
  <img src="pictures/installer-done.png" width="820" alt="Ready, written in mustard. Below it the next steps for the headset, from opening the game in your library to Tailscale. The red label at the bottom right says Done.">
</p>

## The first start

- **Open the game from your library in the headset.** It is there like your other games. If you don't see it, look under **Unknown Sources**: that name is in the filter of the library, or at the end of the list of your apps.
- **Look at your save slots before you play.** If you had a save, it comes back when you open the game for the first time, and the game says "Your save is back." Are the slots empty? That is right in two cases: there was no save on your headset before, or the installer has told you that the older version can't open it. Then you start from the beginning. In every other case don't save anything: [what to do](trouble.md#in-the-headset).
- **If the headset says that this isn't the original app, or offers an update, choose No or Cancel.** A yes deletes the modded game and everything that you have saved in it since the installation. Not everybody sees this question, and we don't know yet when it comes: [if you see it, please tell us](trouble.md#the-question-about-the-original-app). To change back to the original game, open the installer and choose **Restore original game**.
- **Copy your save to your PC now and then.** If the game is ever removed from the headset, the save there is deleted with it. At the bottom of the installer press **Your save**, then **Copy it to this PC**.

Next: [Playing together](play-together.md).

## Tailscale

[Tailscale](https://tailscale.com) connects headsets in different homes, as if they were in the same Wi-Fi. If all of you really are in the same Wi-Fi, you don't need it. It is a VPN app, and free for personal use. It isn't in the headset's store, so the installer brings it. The installer always gets the newest version from Tailscale's own server, and installs it only when it carries Tailscale's own signature. When there is a newer one later, the installer offers you the update, and you stay signed in to Tailscale.

If the installer can't download Tailscale, it still installs the mod.

How to use it: [Playing together](play-together.md#from-two-homes).

## A new version

The installer has the mod inside, and both have the same version number. So first you get the new installer on your PC, and then it puts the new mod on your headset:

1. **The installer.** When you open it, it looks once whether there is a newer one. If so, press **Update** at the top of the window: it gets the new installer, closes and opens again. **What's new** shows you the page about it. You can also get the new installer from [this page](../../../releases/latest) by hand.
2. **The mod on the headset.** Quit the game and connect the headset. The red label at the bottom right now says **Update to** and the new number. Press it. Only the mod changes: your game, your save, your name and what you have set in the [co-op panel](options.md) stay as they are.

All of you have to update: different versions of the mod don't play together.

## The original game again

Do you only want to play without the mod for an evening? Then you don't need any of this: in the game there is [Mod when alone](options.md#mod-when-alone).

Connect the headset, and press **Restore original game** at the bottom of the window. The button is there only when the headset has the mod. The installer copies your save to your PC first and asks you once. Then it removes the modded game and the mod, and you get the original game back, in most cases out of your library. Your name and what you have set in the co-op panel stay on the headset. If you install the mod again one day, you have them back.

**Look at your save slots afterwards.** If your save isn't there, don't save anything in the game. Quit it and [put an earlier save back](#an-earlier-save). If that doesn't help, [tell us](trouble.md#report-a-fault).

<p align="center">
  <img src="pictures/installer-your-save.png" width="820" alt="The window with the mod installed. At the bottom, from left to right: Your save, which is open and has Copy it to this PC, Put an earlier one back and Open the folder; More; Restore original game; and the label, which says Install again.">
</p>

- **Has the installer [changed the version of your game](#another-version-of-the-game)?** Then it first asks which save you want. **The earlier save** is the one from before the mod, just as it was. What you have played with the mod isn't in it. **The save in the game now** is the one that you have played with the mod. What was lost in the older version isn't in it. Both stay on your PC. After that you download the newest version of the game yourself, from your library in the headset.
- **Did your headset have the right version from the start?** Then the installer puts the original game back by itself, and nothing is downloaded. It can do that only on the PC with which you have installed the mod. On another one you get the game from your library, too.
- **To get your save back, open the original game once and quit it again.** The installer can't put the save in before that. It tells you when: open the game, wait for its menu, and quit it from there. **Taking the headset off doesn't quit it**, the game goes on in the background. After that the installer does the rest by itself.
- Have you closed the window before that? Then open the installer again and press **Put my save back**.

### An earlier save

The installer copies your save before each exchange, and whenever you want it to. All these copies stay on your PC, in `Documents\H3VR2 Co-op\Saves`. To see them, press **Your save** in the installer, then **Open the folder**.

To put one back, quit the game and connect the headset. At the bottom of the installer press **Your save**, then **Put an earlier one back**. You see your copies, the newest first:

- when each was made, from which version of the game it is, and how many files it has;
- whether the game on your headset can open it;
- which one is **from before the last exchange**. That is mostly the one you look for;
- which one was **in the original game before your save came back**. You mostly don't want that one. The original game made it by itself when you opened it once.

Press the one you want. Nothing changes before you have said yes, and what is in the game now is copied first. Is your copy in another folder? Press **Another folder ...** and choose it.

## Only the files

<p align="center">
  <img src="pictures/installer-files.png" width="820" alt="Create files only is chosen. Below it: take the game from the headset or from a folder on this PC, and the folder where the files go. The red label at the bottom right says Create files.">
</p>

This is for installing in another way, with SideQuest for example. **Create files only** makes the files and installs nothing.

> **Installing by hand deletes your save if the game on your headset is the one from the store.** You have to uninstall that one first, and the headset deletes the save together with it. Nobody makes a copy for you then. If you want to keep your save, use **Install on this headset**.

1. **Take the game from**: here you show the installer the game that you have bought. Any version will do.
   - **The headset**, if the game is on it. Connect it, and the installer finds the game by itself. A modded copy is fine, too.
   - **A folder on this PC**, if you have the game there. Then you don't need the headset. Press **Choose folder**. The APK is enough, but it has to be the one from the store, as the game's makers have signed it.
   - Do you also see **the download**? Then a part of the right version is on your PC already, from another time. You can go on with that and don't have to show the game again.

   If the installer can't use what you have shown it, it says why, and downloads nothing: [what to do then](trouble.md#before-it-begins).
2. **Which version is it?** If it is version 20261115D with its data (OBB), nothing has to be downloaded. If it is another one, or if the data is missing, the installer can get the right version from Meta. Then the red label says **Download and create files**, and you sign in at Meta. Read [Your Meta account](#your-meta-account) first. The [sign-in and the download](#the-sign-in-and-the-download) are the same as above.
3. **Save to**: a folder `H3VR2 Co-op` beside the installer. If nothing can be written there, or if you have opened the installer out of a ZIP file, it is in your Downloads. **Change** puts it somewhere else. The files need about 3 GB.
4. **Press the red label** at the bottom right.

This is in the folder then:

- `com.rustltd.h3vr2-coop.apk` is the modded game. It has to be installed.
- `com.rustltd.h3vr2` is the game's data (OBB). It goes into `Android/obb` on the headset.
- `ModData` is the mod, with your name and your settings. It goes directly into the headset's storage, not into one of the folders there.
- `README.txt` says how to get them there, with the lines to paste.
- `LICENSES.txt` has the licence of the mod, and the licences of the parts that other people have made.

**Is the mod on your headset already? Then don't copy the whole `ModData` folder**, or your name and your settings are gone. `README.txt` says what to copy instead. You can copy all of it only if you have shown the installer the game on the headset: then your name and your settings are in the files.

**Don't pass these files on.** They are the game itself.

## What the installer does, and what it doesn't

- It changes two things in the game's package: the game gets three permissions, so that it can use the headset's storage, and a loader, a small part that starts the mod. Everything else stays the same, and the installer checks that every time.
- It never touches the game's own check of the licence. That runs at every start as before.
- It works only with the real game, as its makers have signed it. If somebody has changed the game, the installer leaves it alone.
- Before it gets the right version from Meta, it wants to see the game that you have, on the headset or in a folder on your PC. The signature of the game's makers shows that it is the real one, whichever version it is. A modded copy on your headset counts, too. If you have nothing to show, it downloads nothing.
- **Why does your game have to be removed at all?** The modded copy can't have the signature of the game's makers any more, so the installer signs it with a key that it makes on your PC. The headset doesn't install a game over one with another signature. So the old one has to go first.
- Before it removes your game, it puts everything that it needs afterwards on the headset, and checks that all of it has arrived whole. So it can go on even if the cable comes out.
- It uses the internet for three things: to look for a newer version on GitHub, to get Tailscale if you want it, and to get the right version of the game from Meta. It talks to Meta only when the right version has to come from there, and only after you have pressed the button. Nothing about you, your headset or your game is sent to anybody else.
- While you sign in, Meta's page sends its answer through a kind of link that otherwise opens Meta's own PC app. The installer borrows these links for that time and gives them back afterwards. If you don't have that app, you don't notice anything.
- On your PC it keeps two folders. In `Documents\H3VR2 Co-op` are the copies of your save and the logs that you save. In `%LOCALAPPDATA%\H3VR2 Co-op` are the installer's own logs and the key that signs your copy of the game. Don't delete that folder: without the key the installer can't put another copy over the game on your headset, and has to remove the game once more first.

[Back to the guide](README.md)
