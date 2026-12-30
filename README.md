<p align="center">
  <img src="logo/logo.svg" width="640" alt="H3VR2 Co-op. Two sausages share one bun, and one line of mustard runs over both and writes co-op.">
</p>

<p align="center">
  <b>Play the whole of <i>Hot Dogs, Horseshoes &amp; Hand Grenades 2</i> together on Quest 3, two to four players.</b><br>
  This mod is unofficial. RUST LTD, who make the game, have nothing to do with it and don't support it.
</p>

<p align="center">
  <a href="../../releases/latest"><b>Download</b></a> ·
  <a href="#install"><b>Install</b></a> ·
  <a href="#play-together"><b>Play together</b></a> ·
  <a href="guide/README.md"><b>Guide</b></a> ·
  <a href="#roadmap"><b>Roadmap</b></a>
</p>

<p align="center">
  <a href="https://www.youtube.com/watch?v=rGKds6HLuEI"><img src="guide/pictures/trailer.png" width="740" alt="The cover of the trailer: Ada holds a smoking pistol, looks away and whistles. Bob has a hole with mustard in it and looks at her. A play mark says that this is a video."></a><br>
  <a href="https://www.youtube.com/watch?v=rGKds6HLuEI"><b>Watch the trailer</b></a> on YouTube, a minute and a half.
</p>

> [!NOTE]
> **We want co-op that you can't tell from the game itself**, as if it had been there from the start. So the mod brings no picture, no sound and no model of its own, and we want to keep it that way as far as we can. Even its menu is made of parts that the game already has.
>
> **The drawings are only in this guide, in the installer and in the trailer.** None of them is in the game. Many of the pictures here will be replaced by ones from the game, above all where you see its menus.
>
> **AI was used a lot to make this**, for the code and for the pictures. No image or sound generator was used, though. We know that not everybody likes AI all the same. There is also more than a month of our work in it. Give it a try anyway, and [tell us](../../issues) what you think.

## Why this mod isn't on the newest version of the game

I started this mod when the game had just come out, and back then everything was fine. I didn't want to move to a newer version before the mod was finished. When I finally looked at the newest one, the game didn't let a changed copy go on any more.

> [!IMPORTANT]
> **The mod stays on version 20261115D of the game [for now](#roadmap).** Not because I don't want to follow the updates.
>
> To load a mod on a Quest, the game's package has to be changed. **The Quest itself allows that:** it runs such a copy, on some headsets after a warning, on others without one. **It is the game that doesn't allow it any more.** The newest versions look whether the package has been changed and take some measures if it has, so this mod doesn't run there. When the game came out it wasn't like that, and in the version this mod is made for it still isn't. As far as I can tell, the same goes for every version up to 20261130D, and the mod is to move there later.
>
> **I don't go round that check, and I never touch the check of the licence.** Everybody who plays with this mod needs their own bought copy.

**If you work on the game: I love it, that's why I made this, and I'd love to follow your updates.** One squeeze of mustard would be enough. Any of these three:

- **Allow a changed copy when the licence is valid.** Your check of the licence stays exactly as it is, and whoever hasn't bought the game still can't play. Only for players who own it, the other measures stay off.
- **Show a warning.** Say at the start that this copy has been changed and that you don't support it, and let the player go on.
- **Give us a way of your own to load mods**, however small it is. Then nobody has to change the package any more.

I will gladly try it out, and change the mod where it gets in your way. You can write to me at **h3vr2coop@gmail.com**.

## Why?

**Double the sosig, double the flavor.** Up to four of you, so do the math.

The game is made for one. We wanted to play it with a friend. So this is the same game, with the same levels, guns and enemies, only now there's another sosig on your side. You see each other, down to the bullet holes and the mustard. Everybody plays with their own save and keeps what they earn. And it's free.

<p align="center">
  <img src="guide/pictures/installer.png" width="900" alt="The window of the installer: a hot dog a foot long lies in its bun over a blue ruler. A bottle squeezes mustard along it, and flags below name the steps, from Save copied to Install Tailscale.">
</p>

**This is the installer, and it is meant to look like this.** The hot dog is the progress bar.

- **Windows warns you at the first start.** It doesn't know who has made this program, and that is normal for a small free one. Press "More info", then "Run anyway".
- **Download it from this page and from nowhere else.** Do you want to be sure that nobody has changed your file? Then [compare it with ours](guide/install.md#check-the-file).
- Its source is here, in [`installer`](installer).

## Install

<p align="center">
  <img src="guide/pictures/install-steps.png" width="820" alt="Three steps: developer mode on in the app on your phone, the cable from the headset to the PC, and Install.">
</p>

You need a Quest 3 with your own bought copy of the game installed on it, a PC with Windows 10 or 11, and a USB cable that carries data. Free space: about 4 GB on the headset and 3 GB on the PC.

> [!IMPORTANT]
> **The mod works only on the headset's main account**, the one that was set up first. That account has to own the game. On a second account the mod doesn't show up.

1. Turn on [developer mode](guide/install.md#developer-mode) for your headset.
2. [Download](../../releases/latest) `H3VR2-Coop-Installer.exe` and open it. Connect the headset to the PC, put it on and allow USB debugging.
3. Type the name that the others will see above your head. Then choose where the installer gets the right version of the game: from Meta, or from a folder on your PC. If you take Meta, read about [your Meta account](guide/install.md#your-meta-account) first: Meta can block it for such a download. Then press **Install**.

**The mod needs version 20261115D of the game, and the store gives everybody a later one.** So the installer downloads the right version from Meta with your own account and puts it on your headset. You sign in on Meta's own page, in your browser. The sign-in and the download are powered by [Venture](https://github.com/Villagers654/Venture), a program made by other people. It is in the installer already.

That is a download of 2.5 GB, some 7 minutes with 50 Mbit/s. The rest takes a few minutes more.

- **Every player does this with their own headset** and their own bought copy. You can't get the game here: no file of it is on this page. The installer first looks at the copy that you have. Only then does it get the right version from Meta, with your account.
- **You keep nearly all of your save** in the older version that the mod needs. Items that only the newer version has are lost. If the older version can't open your save at all, you start from the beginning, and the installer tells you so before it changes anything. A copy of your save, as it is now, stays on the headset and on your PC. [More about that](guide/install.md#your-save-when-the-version-changes)
- **Does somebody else play this game on your headset, with an account of their own?** They lose the game and their saves. [More about that](guide/install.md#exchange-the-game-now)
- **You can go back to the game without the mod**, and take your save with you. Press "Restore original game" in the installer.

Every step of the installer, with pictures: [Installing](guide/install.md).

## Play together

<p align="center">
  <img src="guide/pictures/connect.png" width="820" alt="Two homes, the host in one and a player in the other, both with Tailscale. The host waves and shares the headset, then the player joins.">
</p>

1. **Are all of you in the same Wi-Fi? Then begin with step 3.** From two homes you need Tailscale: open it on every headset and sign in. It is a VPN app that connects headsets in different homes, free for personal use, and the installer brings it.
2. One of you is the host. The host shares the headset with the others, [on Tailscale's website](guide/play-together.md#from-two-homes). Nobody has to hand it over: sharing it only lets the headsets of the others reach it.
3. In the game, open the menu on your wrist and press the button with three people. The host presses **Host**, and the panel shows two addresses: **Tailscale** is for another home, **My address** for the same Wi-Fi. The host tells the others the right one. They press **Join by address** and type it. In the same Wi-Fi they can press **Search** instead and need no address.

<p align="center">
  <img src="guide/pictures/panel-button.png" width="560" alt="The menu on the wrist with Kit, Work and Game. Right of it the chat button, and beside that, in a ring of mustard, the button with three people.">
</p>

There is no password: whoever can reach the host's headset can join. So play in your own Wi-Fi or over Tailscale, and never open a port in your router for this. If you don't know what that is: very good, leave it like that. More: [Playing together](guide/play-together.md).

## What you get

<p>
  <a href="guide/what-is-different.md#bodies-names-and-sounds"><img src="guide/pictures/own-body.png" width="740" alt="You look down at yourself. With the mod there is a sausage in a green vest under you, between your two gloves. Mustard runs out of the hole of a bullet in its belly. A small picture, Before, shows the same place without it: two gloves, the circles of the pockets, and the floor."></a><br>
  <b>You have a body.</b> Look down: it is there, it sways, it wears your clothes and shows your wounds. The others see the same. It is there when you play alone, too.
</p>

<p>
  <a href="guide/what-is-different.md"><img src="guide/pictures/travel.png" width="740" alt="In the hub the host sinks into the grinder in the floor, and another grinder has come up under the other player. In the level both come out of tubes, side by side."></a><br>
  <b>The whole game, together.</b> From the hub to the last level: the same enemies, the same doors, the same loot. Together you get larger levels than alone.
</p>

<p>
  <a href="guide/what-is-different.md#things-and-hands"><img src="guide/pictures/hands.png" width="740" alt="One player holds a pistol by the front and gives it away. The other one has taken it by the grip."></a><br>
  <b>Every gun, down to the safety.</b> Your friend racks the slide, cocks the hammer or changes the magazine, and you see it happen. Take the gun from them, and it's just as they left it, down to the last round.
</p>

<table>
<tr>
<td width="50%" valign="top">
  <a href="guide/what-is-different.md#bodies-names-and-sounds"><img src="guide/pictures/mirror.png" width="400" alt="Two players before the large mirror of the hub. It shows both with the guns in their hands and the circles of their pockets, full and empty."></a><br>
  <b>The others see what you have:</b> what you hold, what you wear and what is in your pockets.
</td>
<td width="50%" valign="top">
  <a href="guide/play-together.md#go-on-another-day"><img src="guide/pictures/another-day.png" width="400" alt="One evening a player presses Save and Quit and the other one waves good night. Both sleep. The next evening both come out of tubes in the next level."></a><br>
  <b>Go on another day.</b> The host saves the run for all of you. Next time all of you just start the game, and the mod brings you together again.
</td>
</tr>
<tr>
<td width="50%" valign="top">
  <a href="guide/what-is-different.md#every-mode"><img src="guide/pictures/modes.png" width="400" alt="Six open doors with signs: Campaign, Free Play, Daily Run, Timed Challenges, Dynamic Shooting, Sandbox. Both players stand in every one of them."></a><br>
  <b>Every mode.</b> Campaign, free play, the daily run, the challenges, the ranges, the sandboxes, without the <a href="guide/what-is-different.md#leaderboards">leaderboards</a>.
</td>
<td width="50%" valign="top">
  <a href="guide/what-is-different.md#dying-and-coming-back"><img src="guide/pictures/dying.png" width="400" alt="A player lies on the floor. Three clocks show 10, 20 and 30 seconds, and a tube that hangs above the head lets the same player out again, feet first."></a><br>
  <b>You come back when you have died.</b> The first time after 10 seconds, then after 20, then after 30. If you die a fourth time in the same level, you watch until the next one. The host can change this in the <a href="guide/options.md#respawns">options</a>.
</td>
</tr>
<tr>
<td width="50%" valign="top">
  <a href="guide/what-is-different.md#the-exit-and-the-money"><img src="guide/pictures/exit.png" width="400" alt="Ada and Bob reach into a capsule in the same place. Ada's is full of loot. Bob's own is still empty, and a moth flies out."></a><br>
  <b>Your loot is yours.</b> At the exit each of you has a capsule for loot, in the same place. What you put into yours, only you find there.
</td>
<td width="50%" valign="top">
  <a href="guide/what-is-different.md#things-and-hands"><img src="guide/pictures/locked.png" width="400" alt="Ada has a pistol in a green holster, and a plate at it says Locked. Bob stretches out an open hand for it, but he can't have it. Ada wags a finger: no."></a><br>
  <b>What you lock is yours alone.</b> Lock a thing to a holster, and nobody else can take it.
</td>
</tr>
</table>

And more: things go from hand to hand, and one map shows all of you. Place by place: [What is different](guide/what-is-different.md).

## What is shared

| The same for everybody | Everybody's own |
|---|---|
| The place: where the host goes, all go | Health, experience, quests, the save |
| Enemies, doors, cards, alarms, power, the map | Your account at the ATM, your talks with merchants |
| Loot and money that lie around: finders keepers | Your stash, your clothes, and what is in your bag. Shut it: the others can reach into an open one |
| Meat, metal and mustard in a level: all of you fill one stock and spend from it | Meat, metal and mustard in the hub: each of you has their own |
| The merchants and their goods, the vending machine, and what one of you unlocks by uploading a CHIP | Your upgrades and work orders |
| Everything that is dropped, thrown or handed over | What you have locked to a holster, and your capsule in the loot tube at the exit |

The host can switch [friendly fire](guide/options.md#friendly-fire) off and choose [how often you come back](guide/options.md#respawns). Scores that you make together aren't sent to any [leaderboard](guide/what-is-different.md#leaderboards).

## How far it is

Two of us have played the campaign a lot, in two homes, up to level 3. We would have gone further, but the enemies were against it. Everything else has only been through our tests on a PC so far, and so has joining with a Quest 3 instead of hosting. Before a version comes out, it goes through more than 4,000 of these tests. In more than 1,500 of them the game's own code runs, with up to four players. If you find a fault, [tell us about it](guide/trouble.md#report-a-fault).

Three and four players have only been tried on a PC, because we have run out of friends with a headset. It may stutter, above all for the host, whose headset thinks for all the enemies. If you have more friends than we do, tell us how it went.

If you still have extra items from a pre-order, please [leave them in your stash](guide/play-together.md#before-the-first-evening) while you play together. We don't have them, so we couldn't try them.

This is **0.3.0**, the first version for everybody. It is made for version 20261115D of the game, build 200522. All players need the same version of the mod and of the game.

## Roadmap

We make this in our spare time. So the order can change, nothing here is a promise, and nothing has a date on it, not even a best-before.

**0.3.0: you are here.** The whole campaign together, the daily run, and names in every language.

**0.3.1: high fives.** Clap your hand against another player's. Press the grip button, too, and your hands hold on. And doors stay where they belong.

**0.4: all of you see the same.** What the host sees happen, the others see, too. And a few things that we wished for while we played.

- **A guest can parry properly.** So far an enemy's club often goes right through the rifle that you hold up, and meets you.
- **The same mess for everybody.** When a friend cuts an enemy, you see the mustard fly, too.
- **Put things into a friend's holster.** So far you can only take them out, which says a lot about us.
- **At most three comebacks in a whole run.** So far you get up to three in every level. When they are used up and you die, you are out until the next level begins.
- **Whoever is out becomes a ghost that the others can see:** a head and two hands. That is enough to point at the guard behind you.
- **And smaller things.** Medals in challenges and courses for everybody, not only for the host. The best recycler upgrade among you counts for all. And you get the same colour on every map. So far you are light blue on your own, and violet or rose, for example, on those of the others.

**0.5: lighter for the headset.** Same sosig, fewer calories. The mod is to ask less of your headset.

**0.6: a newer version of the game**, 20261130D, with its weather and its new guns. That is as far as this mod can follow, unless [somebody passes the mustard](#why-this-mod-isnt-on-the-newest-version-of-the-game). To load a mod, the game's package has to be changed, and as far as we can see this is the last version that still runs after that. The later ones check it, and we don't go round that check.

**0.7: less delay for a guest.** When a guest touches an enemy, the enemy reacts a moment late, because the host's headset has to hear of it first. We want to make that moment shorter.

**Maybe: what you miss most.** Play it, and [tell us](../../issues).

## More

- [The guide](guide/README.md), with pictures
- [What is different](guide/what-is-different.md), a walk through the game
- [When something goes wrong](guide/trouble.md)
- [What is new](guide/changes.md)
- [Building it yourself](docs/BUILDING.md)

## Thanks

Thanks to **[aciatrie](https://github.com/aciatrie)**, who has played this mod with me from the start and finds its faults before you do.

## Licence

**The mod is free, and it stays free.** You may use it, share it and change it. Nobody may sell it or make money with it: not alone, not changed, not as a part of something else. If you pass it on, pass the licence on with it.

That is the licence in short. What counts is its full text, the [PolyForm Noncommercial License 1.0.0](LICENSE). We allow one thing more than it does: **videos and streams of playing with the mod are welcome, also when they earn money.**

The mod and the installer also have parts that other people have made. These parts keep their own licences: [THIRD-PARTY.txt](THIRD-PARTY.txt).

*Hot Dogs, Horseshoes & Hand Grenades 2* and its contents belong to RUST LTD, Quest and Meta to Meta Platforms, Tailscale to Tailscale Inc.
