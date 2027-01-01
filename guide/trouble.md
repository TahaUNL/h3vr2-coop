<p align="center"><a href="https://github.com/TahaUNL/sausage-coop"><img src="pictures/tab-front.png" width="20%" alt="Front page"></a><a href="install.md"><img src="pictures/tab-install.png" width="24%" alt="How to install"></a><a href="play-together.md"><img src="pictures/tab-play.png" width="24%" alt="Play together"></a><a href="faq.md"><img src="pictures/tab-faq.png" width="14%" alt="FAQ"></a><a href="trouble.md"><img src="pictures/tab-help-here.png" width="14%" alt="Help, you are here"></a></p>

# Help: when something goes wrong

<p align="center">
  <img src="pictures/trouble.png" width="820" alt="A sausage wonders, a hand at the head. The cable in front of it has come out of the headset.">
</p>

Find what you see, and do what stands beside it. **You can't find it, or you still need support? Write to us:** [h3vr2coop@gmail.com](mailto:h3vr2coop@gmail.com), or [open an issue on GitHub](../../../issues/new). [What helps us most](#report-a-fault)

**On this page:** [The installer](#the-installer) · [The right version of the game](#the-right-version-of-the-game) · [In the headset](#in-the-headset) · [Hosting and joining](#hosting-and-joining) · [Going on with a run](#going-on-with-a-run) · [In the game](#in-the-game) · [Leaderboards](#leaderboards) · [What we know already](#what-we-know-already) · [Save the logs](#save-the-logs) · [Report a fault](#report-a-fault)

## The installer

| What you see | What to do |
|---|---|
| **Windows says that it has protected your PC** | Windows doesn't know who has made this program. Press "More info", then "Run anyway". [Check the file](install-details.md#check-the-file) first if you like |
| **Windows blocks it, and there is no "Run anyway"** | Smart App Control blocks it. That is a part of Windows Security, and you can't allow a single program there. Use another PC |
| "This program needs Microsoft Edge WebView2" | Windows 11 has it, most of Windows 10 too. Get it from [Microsoft's page](https://developer.microsoft.com/microsoft-edge/webview2/) |
| "Connect your headset", and it is connected | Wake the headset. Try another cable: some only charge. Try another port. Is [developer mode](install.md#developer-mode) on? Then restart the headset |
| "Allow this PC in the headset" | Put the headset on. The question about USB debugging waits there. Tick "Always allow from this computer" |
| "The connection to headsets can't be started on this PC" | Close other programs that talk to the headset, such as SideQuest |
| "More than one headset is connected" | Unplug the ones you don't mean |
| "This isn't the store's copy of the game" | The installer works only with the game from the store, so you have to uninstall the one that you have. **That deletes your save, too.** So press **Copy my save** first. Then uninstall the game, get it from your library, open it once and quit it. After that you can [put your save back](install-details.md#an-earlier-save) |
| "Another account on this headset has the game" | There can't be two versions of the game on one headset. So the person with that account has to uninstall it there first, and **loses their save by that**. Ask them before you do anything |
| "The headset needs … of free space" | Delete something on the headset and try again |
| "The last installation was cut off" | Nothing is lost. **Continue** goes on where it was. Don't open the game before it is finished |
| "The game's data isn't on the headset." | You can't play the modded game without its data. Press **Restore original game**, and open the original game once. Then install the mod again |
| "It stopped here" | The sentence below it says why. **Details** has more. If it stays like that, press **Save logs for a report** beside it, and [send us the file](#report-a-fault) |
| Tailscale couldn't be installed | The mod is there and works. Press **Install again** later, or get the app from [Tailscale's own server](https://pkgs.tailscale.com/stable/) |

## The right version of the game

The mod needs version 20261115D. How the installer gets it: [The window, step by step](install-details.md#the-window-step-by-step). Where it says "the files" below, both files of this version are meant, the APK and the data (OBB).

**Until you have answered "Exchange the game now?" nothing on your headset has changed.** If it stops before that, you can close the window and begin again another time. It can also stop after that. If the installer says that the game isn't ready yet, don't open the game: connect the headset and press **Continue**.

### Before it begins

| What you see | What to do |
|---|---|
| "Your game is version … This mod is made for version 20261115D" | Choose where the right version comes from: Meta, or a folder on this PC. Read what that means for [your Meta account](install-details.md#your-meta-account) and for [your save](install.md#your-save-when-the-version-changes). Then press **Install** |
| "The game in this folder is version …", or "The game's APK is there, but not its data …" | For **Create files only** that is enough: the installer can get the right version from Meta. For **Install on this headset** the folder needs both files of version 20261115D, the APK and the data (OBB). Choose another folder, or choose **Meta** |
| "The APK in this folder isn't the copy from the store: somebody else has signed it.", "The APK in this folder is modded already.", or it is damaged | The installer takes only the game as it comes from the store, as its makers have signed it. Choose another folder. For **Create files only** you can also connect the headset that has the game |
| "This needs … of free space on drive …" | Your PC is too full. Make about 3 GB free on that drive. Then press **Continue** |

### The sign-in at Meta

| What you see | What to do |
|---|---|
| The browser doesn't ask whether it may open the installer, or "Nothing has come back from Meta's page" | Allow it to open apps, or take another browser. Close Meta's own PC app. Then press **Open the page again**, or **Continue** if it has stopped |
| "This page has expired. Open it again." | You have nine minutes to sign in. Press **Open the page again** |
| "Meta doesn't list this game for the account that you have used" | It was the wrong account, and your browser can still be signed in with it. Sign out at [meta.com](https://www.meta.com) first. Then press **Continue** and sign in with the account that bought the game. Did somebody else buy it? The mod works only if the main account of this headset has bought the game. If that is the other person's account, that person signs in here, and signs out in the browser afterwards |
| "Another program on this PC takes Meta's answer for itself each time." | Close Meta's own PC app. Then press **Continue** |
| "Windows opens Meta's answer with another program on this PC" | The sign-in can't work on this PC. Use another one, or "a folder on this PC" if you have the files |
| "Meta didn't accept the sign-in" | Leave it alone until tomorrow. What Meta said is under **Details**. If you have the files, "a folder on this PC" works without Meta |
| "Meta has refused this" | Signing in once more doesn't change that, so don't try it again and again. What Meta said is under **Details**. If you have the files, "a folder on this PC" works without Meta |
| "Meta says that this account is blocked for a while" | The installer has stopped, and nothing was installed. Don't sign in here again for now, and look at your Meta account. If you have the files, "a folder on this PC" works without Meta |
| Links of Meta's PC app open nothing any more | Open the installer once, and they work again. It borrows these links while you sign in at Meta, and this time it was cut off before it could give them back |

### The download

| What you see | What to do |
|---|---|
| "No connection. The download goes on by itself when the internet is back." | Leave the window open and wait. You don't have to sign in again. If you see "goes on at" and a time, the installer tries again at that time |
| "This PC can't reach Meta." | Look at your internet connection. Then press **Continue** |
| "The connection to Meta didn't come back." | It has tried several times and has stopped. Press **Continue** when you are online. You sign in once more, and only the rest is downloaded |
| "This PC can't make a safe connection to Meta." | Look whether the date and the time of your PC are right |
| "Meta wants us to wait a while" | Leave the window open. It goes on by itself, and you don't have to sign in again |
| "Meta still wants us to wait" | The installer has stopped, and the only button is **Back**. Leave it alone until tomorrow. Then you sign in once more, and only the rest is downloaded: the installer keeps what it has already |
| The percentage has gone back, and you see "once more" | Just leave the window open. A part of the download wasn't as it should be, so the installer downloads it again |
| "Meta doesn't hand out version 20261115D to this account any more." | It works only with "a folder on this PC" then, if you have the files |
| You have pressed **Stop**, closed the window, or your PC has gone off | Open the installer and press **Install** again. Did you want the files only? Then choose **Create files only** again. The installer keeps what it has already for 14 days, and downloads only the rest. If something is still missing, you sign in again. After 14 days it has to begin from the start |
| "Connect your headset", when the download is through | Plug the cable in and put the headset on. It goes on by itself |
| The installer has left 2 GB on your PC | That is a part of the game from a download that was stopped. The installer deletes it after 14 days. While the installer is closed you can delete `%LOCALAPPDATA%\H3VR2 Co-op\fetch` |

### Your save in the other version

| What you see | What to do |
|---|---|
| "You start from the beginning.", and "This version can't open your save." | A newer version has written it. Your save stays on the headset and on your PC, and you can have it back with the newest version. [More about that](install.md#your-save-when-the-version-changes) |
| "The run that you have saved will be lost." | Only the newer version can go on with it. If you want to keep it, press **Cancel** and finish it first |
| Things are missing from your stash after the change, or they aren't as they were | The older version doesn't know the items that only the newer one has, so they are lost here. Others can look different, because the newer version saves them in another way. The installer has kept your newer save as it was, on the headset and on your PC. If you go back [to the newest version](install-details.md#the-original-game-again), you can have it back, but what you have played with the mod since then isn't in it |
| "You are asked before anything of your save is deleted." | The installer can't copy all of your save. You can press **Install**: it tells you what it can't copy, and asks you before it deletes anything |
| "A part of your save will be deleted.", "Parts of your save will be deleted.", or "Your save will be deleted." | The headset lets no other program open these parts, not even the installer. So the installer can't copy them, and they are deleted together with the game. It names the parts, for example "save slot 3". If it says "Your save", that is all of it. If you can do without it, tick the box and go on. If not, press **Cancel**. Then press **More**, **Save logs**, and [send us the file](#report-a-fault) |
| "The save of the other account will be deleted.", or "The saves of the other accounts will be deleted." | Somebody else has the game on this headset, with an account of their own. They lose the game and their saves, and nothing can copy those. If you don't want that, press **Cancel**. [More about that](install-details.md#exchange-the-game-now) |

## In the headset

| What you see | What to do |
|---|---|
| The game isn't in the library | It can be under **Unknown Sources**. That name is in the filter of the library, or at the end of the list of your apps |
| "This isn't the original app", or the store offers an update | **Choose No or Cancel**, and please [tell us about it](#the-question-about-the-original-app). A yes deletes the modded game and everything that you have saved in it since the installation. To change back, use **Restore original game** in the installer. Has it happened already? Install the mod again. After that [put an earlier save back](install-details.md#an-earlier-save): the copies are on your PC |
| Your save slots are empty after the installation | Was there no save on your headset before? Then that is right, and you start from the beginning. Has the installer told you that this version can't open your save? Then you start from the beginning, too, and [your save is safe](install.md#your-save-when-the-version-changes). In every other case don't save anything. Quit the game and [put an earlier save back](install-details.md#an-earlier-save): your save is on your PC. If that doesn't help, [tell us](#report-a-fault) |
| "Your save could not be put back: …" | Nothing is lost: the copy is still on the headset and on your PC. Don't play yet. Quit the game and open it again, because it tries once more at every start. If it stays like that, [put an earlier save back](install-details.md#an-earlier-save) and [tell us](#report-a-fault) |
| The game doesn't start any more | Connect the headset, open the installer and [save the logs](#save-the-logs) first. Then press **Install again**. If that doesn't help, **Restore original game** at the bottom [brings the game back without the mod](install-details.md#the-original-game-again). You keep your save, and your name and your settings stay for the next time. Then [tell us](#report-a-fault) |
| The game stays at its logo and doesn't go on | Has the main account of this headset bought the game? A copy from another headset doesn't work without that. Every headset needs its own bought copy |
| The button with three people is missing on a second account | The mod works only on the headset's main account, the one that was set up first. Play with that one |
| There is no button with three people | The mod is turned off, or it doesn't fit this build of the game. Connect the headset and open the installer. If it says that the mod is turned off, press **Turn it on** |
| Your body is gone, and the mirror no longer shows what you carry | [Mod when alone](options.md#mod-when-alone) or [Show my body](options.md#show-my-body) is off |

## Hosting and joining

What the panel says stands in quotation marks.

| What you see | What to do |
|---|---|
| "Nobody answers at that address." | Has the host pressed **Host**? Is it the right address: **My address** in the same Wi-Fi, **Tailscale 100.…** from another home? Is Tailscale on in both headsets, and no other VPN? Has the host [shared the headset](play-together-details.md#from-two-homes) with you, and have you opened the link? |
| The list under **Search** is empty | **Search** finds only games in your own Wi-Fi. In different homes press **Join by address** instead, and type the Tailscale address of the host. Are you in the same Wi-Fi? Then look whether the host has pressed **Host**. If it stays empty, press **Join by address** and type the address beside **My address** on the host's panel |
| It still doesn't answer over Tailscale | Look into your own Tailscale app. If another address stands beside the host's headset there, type that one |
| Dots stand in the place of an address | [Streamer mode](options.md#streamer-mode) is on. Press **Show** at the top of the page, and you see the addresses for 10 seconds. Or switch it off under **Options** |
| "There is no network." or "No Wi-Fi" | The headset isn't connected |
| "Use the same mod version. Host: …, you: …" | Whoever has the lower number has to [update](install-details.md#a-new-version) |
| "The host has version … of the game, you have …" | Every headset needs version 20261115D, build 200522. Whoever has another one opens the installer: it [gets the right version](install-details.md#another-version-of-the-game) |
| "The game is full" | Four are the most |
| "Finish the introduction of the game first" | Play it to the end, alone |
| "The host is at the results. You join at the next level." | Wait. You are taken along when the host goes on |
| "The host is away. In the co-op panel you can stop waiting." | The host has taken the headset off or has no network, or the connection between you is broken. You wait [five minutes at most](play-together-details.md#leaving-and-lost-connections), and nothing vanishes meanwhile. **Stop waiting** in the panel ends it sooner. At the results there is no panel: press **Save and Quit to Menu** or **Quit to Menu** there |
| "You have no network. In the co-op panel you can stop waiting." | It is your own network. Look at your Wi-Fi. If it is back within a minute, you go on where you were. If it takes longer, up to five minutes, you come in again by yourself, and the level is loaded once more for you |
| "You have no network. The others wait for you." | You are the host, and it is your network. The others wait five minutes at most |
| "The host is lost. Trying to get back in." | Wait. The mod tries for a minute to get back in, also when the host has opened the game anew |
| "The connection to the host is lost." | The mod has stopped trying. Look at your Wi-Fi, then press **Join** beside the host's name under **Recent**. You come back into the game as it is at that moment. In a run of the campaign you don't even have to press **Join**: the mod [takes you back](play-together-details.md#go-on-another-day) as soon as it can reach the host |
| "The host has ended the game." | The host has left, and with that it is over for all. In the hub and in a run of the campaign you keep what you have on you |
| "The host has removed you from the game." or "… from this game." | The host has kicked you, and you can't come back into this game |
| "This comes from a pack that you do not have." | The host has an extra pack of the game, from a pre-order for example, and has gone to a place that comes from it. Your game doesn't have that place, so you are out of the host's game now. Join again when the host is somewhere else |
| "The other players do not see what you have out of your extra pack of the game." | You have an extra pack of the game, from a pre-order for example. The others don't have these things in their game, so they can't see them. We don't have them either and couldn't try them: better [leave them in your stash](play-together-details.md#before-the-first-evening) while you play together |
| "Your level differs from the host's." or "Your game lacks something.", and then "You both need the same version." | Each of you opens the installer. It says so when your game isn't version 20261115D, build 200522, and can [get the right one](install-details.md#another-version-of-the-game). If all of you have it already, [tell us](#report-a-fault) |
| "The host has another build of mod …, or other game content.", or only "other version" beside a host under **Search** | The number is the same, but the files are not. All of you: get the installer from this page and install again. Does one of you have extra items from a pre-order? They shouldn't be the reason, but we couldn't try it, because we don't have them. If installing again doesn't help, [tell us](#report-a-fault) |
| "This is not an address." | An address is four numbers with dots between them, as on the host's panel: 100.64.0.7, for example |
| "Port … is in use on this headset." | You want to host, and something holds the port. Restart the headset. If it stays like that, take [another port](options.md#the-file-behind-it) |
| "Continue your game first.", "Wait until the scene is loaded." or "The game is still loading." | Press "Continue" in the game's own menu and wait until you stand in the hub |
| "The network of the mod is switched off." | Panel, **Options**, **Turn on** |

## Going on with a run

How it is meant: [Go on another day](play-together-details.md#go-on-another-day).

| What you see | What it means, and what to do |
|---|---|
| "You come along as soon as *host's name* goes on with your run." | The host isn't there yet. Do what you like, and the mod takes you to the host when the time has come. If you don't want that any more, press **Stop waiting** under **Your run** in the panel |
| "*Host's name* is there, but not in your run." | The host plays something else. You stay where you are. To join all the same, press **Join** beside the name under **Recent** |
| "The host has begun something else." | The host went somewhere else at that very moment. The mod takes you along when your run goes on |
| The host has gone on with your run, and the mod doesn't take you along | Is Tailscale on in both headsets? If you are in a run of your own, or in an attempt on a range that counts for a leaderboard, the mod takes you along after it. If you quit by yourself the last time, or if it has failed three times, the mod has stopped trying. Press **Wait for *host's name*** in the panel, or start the game anew |
| You read that the versions don't fit | One of you has [updated](install-details.md#a-new-version) and the other one hasn't |
| "Your run with *guest's name* was cut off. The co-op panel goes on with it." | The host's game has ended before the run was saved. Open the panel, **Your run**, **Go on** |
| "Your game is open. *Guest's name* can come back into your run.", and [Mod when alone](options.md#mod-when-alone) is off | You go on with a run that you have hosted for others. [That opens your game](what-is-different.md#alone). **Leave** in the panel closes it |
| You don't want to come along | Open the panel. Under **Your run** press **Stop waiting**, or **Stop** if the five seconds have begun already. **Forget it** ends it for good. While the host is away in the middle of a game there is another button called **Stop waiting**: with that one you go to your own hub, but the mod still takes you back when the host is there again |

## In the game

| What you see | What to do |
|---|---|
| Something is in the wrong place, or only one of you sees it | The one who sees it wrong leaves and joins again. The world is built anew for them |
| "… is switched off after errors." or "The game has crashed in it." | A part of the mod is off, and the rest goes on. Panel, **Options**, [**Turn on**](options.md#turn-on) |
| "Not shared with …" | A part of the mod is off on one headset. So that player and the others don't see each other's guns, for example. Does the message say "Turn on there"? Then the player whom it names has to do it. "Turn on here" means you. The way is the same for both: in the panel, **Options**, [**Turn on**](options.md#turn-on). If the message says "It cannot run", nobody can turn that part on, because it doesn't work with this build of the game |
| "The host leads the way." | Only the host chooses where you go |
| "The host starts the challenges." | Only the host starts a challenge or a course. You are taken along |
| "Your body is too short" | The game took your height while you were sitting. Stand up and press **Calibrate Height**. You find it on a Vend-O, the game's vending machine: settings, locomotion |
| Your hand finds nothing in another player's holster, or at a CHIP in the Vend-O | Its owner has [locked it to a holster](what-is-different.md#things-and-hands), and that holster is green. Ask them to press the button at the holster |
| "YOU ARE OUT" | You have died too often in this level. You [watch](what-is-different.md#dying-and-coming-back) until the next one, or until the run ends if there is none. If you host, keep your headset on: the game runs on it |
| You watch, and a door doesn't let you through | Press **B or Y**: that takes you to a living player |
| "The host went back to the hub. What you carried is lost." | The host has pressed **Return To Hub** in the game's pause menu, in the middle of the level. In the campaign [everybody loses what they carry](what-is-different.md#the-exit-and-the-money) then, just as when you play alone |
| You were dead, and you are up again before your time | The last living player has left or lost the connection. The run goes on with you |
| Another player reaches into an empty shop | They have found a merchant whom you haven't. [Find that merchant together](what-is-different.md#merchants) in a level of the campaign |
| A thing that you have taken out of another player's bag goes back into it | Somebody was faster, or its owner has just shut the bag. If it happens again and again, the connection between you is bad |
| A box flies out of your hand, back to its shelf | Nobody has paid for it. Scan it before you leave the shop |
| The counter doesn't scan a box | It scans a box only for the player who has brought it there. If the box was lying there already, take it away and bring it once more. While the host is away the counter also doesn't scan what you have just taken off a shelf: wait until the host is back |
| Nobody can buy from a merchant any more | The merchant is dead. Had the host found this merchant, too? Then [the host has killed them](what-is-different.md#merchants) and has to find them again. All the others who have found this merchant can buy there again when the hub is loaded the next time. If only you had found this merchant, you have killed them yourself, and it is you who has to find them again |
| The last level has no map | The game has none for it. It isn't a fault of the mod |
| The page on the vending machine changes by itself | Somebody else has opened another app there. **Back** brings you to where you were |
| "Uploaded", and a number of new things | Another player has uploaded CHIPs in the hub, and you have what was on them, too |
| "What you have sent off by tube is in your stash." | You are out of a level before it has ended, because the host was gone, for example. Your loot isn't lost |
| The kanji or Chinese characters in your name are drawn as in another country | Connect the headset, open the installer, press **JP** or **CN** [beside your name](options.md#name) and then **Install again** |
| There are empty boxes in a name | Your headset has no letters for that language. [Tell us](#report-a-fault) which name it is |
| "Could Not Connect To Server" at the daily run | The host's headset has to reach the server of the game. The others don't need it |
| Nobody gets hurt any more | [Friendly fire](options.md#friendly-fire) is off. Enemies still hurt you |

## Leaderboards

How it works: [Leaderboards](what-is-different.md#leaderboards).

| What you see | What to do |
|---|---|
| "This will not count for the leaderboard" | The sheet says why. Do you want the score to count? Then press **Go in without it**, if that button is there: the mod is off for this one time. If you only want to play, press **Go in anyway**. Careful with the daily run: you have one a day, and that uses it up |
| "The co-op mod was on in this range. Load it again without it and it counts, but what lies here is gone." | **Load without it** loads the range again and begins the same challenge. You keep what you have on you. **Start anyway** begins it as it is, and the score doesn't count |
| "Your score will not count any more" | You are in the middle of an attempt that counts, and want to host, join or switch the mod on. **Back** keeps the attempt |
| "No leaderboard. What is played together is not sent." | That is so for everything that you play together |
| "Coming along uses up this daily run for you, and nothing is sent. Leave now to keep it." | The host has begun [the daily run](what-is-different.md#every-mode), and you haven't had yours today. If you want to play it alone for the leaderboard, open the panel now and press **Leave**. You have six seconds for that. While the panel is open the time stands still, for half a minute at most. Your run is used up only when the tube has let you out into the level |
| "You have had this one already. It brings you no experience." | You have played this daily run before, alone or together. You come along all the same |
| "PLAY AGAIN, NO EXPERIENCE" beside the lever of the daily run | You have had your run of today. As long as somebody else is in your game you can begin it again |
| "No experience for this level: you had played this daily run before." | Whoever plays it for the first time gets all of the experience, everybody else gets none. Your work orders count all the same |
| "Not sent to the leaderboard" | You were not alone, or the mod was on. Experience, money and medals are in your save all the same, with two exceptions. A daily run that you had played before brings no experience. And in a timed challenge or in Dynamic Shooting only the host gets all that when you play together |
| "Played, not sent" at the daily run | You have played today's level together or with the mod on. If the page says that you can play it once more, you can do so, but that score isn't sent either. There is a new one tomorrow |
| The sheet doesn't come any more | Panel, **Options**, [**Leaderboard note**](options.md#leaderboard-note) |

## What we know already

- When a player walks through a door while it opens or closes, the others can see the door slide along with them for a few steps. It goes back into its place by itself. We know why it happens, and we're repairing it for 0.3.1.
- When a guest hits an enemy with something that isn't a weapon, the enemy can be hurt without being pushed back. The same goes for a blow with a gun that the guest has taken out of the bag in the middle of a level, mostly until the next level.
- When a guest holds a rifle in the way of an enemy's club, the club often goes right through and meets the guest. A better parry is [planned](roadmap.md).
- **If you host, press Save and Quit to Menu before your battery is empty.** If your headset turns itself off at the results, before the run is saved, what you carry is lost, just as when you play alone. The others keep their things.
- We have gone back to the original game, with the save, on only one real headset so far. So something can still go wrong there. A copy of your save stays on your PC. [More](install-details.md#the-original-game-again)
- Two of us have played the campaign a lot, up to level 3. Everything else has only been through our tests on a PC so far, and so has joining with a Quest 3 instead of hosting. These tests run the game's own code, but nobody wears a headset in them.
- Three and four players have only been tried on a PC, because we have run out of friends with a headset. It may stutter, above all for the host, whose headset thinks for all the enemies. If you have more friends than we do, [tell us](#report-a-fault) how it went.
- Extra items from a pre-order are untried, because we don't have them. The others can't see them. Leave them in your stash while you play together.

## Save the logs

Has something gone wrong? **Then save the logs before you have played five more times:** the mod keeps only those of the last five starts. Together they never take more than 20 MB on your headset.

1. Open the installer and connect the headset. If you can't connect it, go on without it: then you get only the logs of the installer.
2. At the bottom press **More**, then **Save logs**. The button is always there, also when the mod isn't on your headset or an installation has stopped.
3. A ZIP file lies in your documents, in the folder `H3VR2 Co-op\Logs`: `H3VR2 co-op logs`, with the date. **Open folder** shows it to you.

This one file has everything that we need: what the installer has done in its last five starts, what the mod has done, and what the game has written into its log.

**Does the game stutter?** Then we also need to know how busy your headset is, and that is only in the long log files. Switch them on with [a line in the settings](options.md#the-file-behind-it), start the game again, and save the logs when it has stuttered once more.

**The names and addresses of all players are taken out.** So are the name of your Windows account and everything that belongs to your Meta account. Only a player's name that is very short, or that is also a word of the log, can stay in a few lines. The installer tells you if that is so. It sends the file to nobody: you do that yourself. Have a look into it before you put it where everybody can see it.

## Report a fault

Write it into the [Issues](../../../issues) of this page. You need a GitHub account for that, which is free. Everybody can read what you write. This helps most:

- the **time** at which it happened;
- who was the host, and how many you were;
- what you did;
- what **each** of you saw;
- the file from **Save logs**, from **each** of you: drag it into the text field of the Issue. Everybody can open it there, so have a look into it first. [How you get it](#save-the-logs)

**You don't have a GitHub account?** Then send us the same by mail, with the file attached: [h3vr2coop@gmail.com](mailto:h3vr2coop@gmail.com). Only we can read it then.

Don't ask RUST LTD about faults while this mod is installed. They have nothing to do with it.

### The question about the original app

On some headsets the system asks at the start of the modded game whether you want the original app back. On others it never does. The question comes from the headset, not from the game or the mod, and we want to find out when it comes. If you see it, choose **No** or **Cancel**, and write into the [Issues](../../../issues):

- what it says, word for word, and what its buttons are called. A photo is best;
- the version of your headset's software (in the headset: **Settings**, **About**);
- whether you have seen it once or at every start.

[All pages of this guide](README.md)
