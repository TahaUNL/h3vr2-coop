<p align="center"><a href="https://github.com/TahaUNL/sausage-coop"><img src="pictures/tab-front.png" width="20%" alt="Front page"></a><a href="install.md"><img src="pictures/tab-install.png" width="24%" alt="How to install"></a><a href="play-together.md"><img src="pictures/tab-play.png" width="24%" alt="Play together"></a><a href="faq.md"><img src="pictures/tab-faq.png" width="14%" alt="FAQ"></a><a href="trouble.md"><img src="pictures/tab-help.png" width="14%" alt="Help"></a></p>

# The panel and its options

<p align="center">
  <img src="pictures/panel-main.png" width="560" alt="The first page of the co-op panel: Not connected. Below it the buttons Host, Join by address and Search, a list Recent, and Options at the bottom.">
</p>

Open the menu on your wrist and press **the button with three people**, right of the chat button. The same button closes the panel again. The panel and the game's messages can't be open at the same time: when you open one, the other one closes.

<p align="center">
  <img src="pictures/panel-button.png" width="560" alt="The menu on the wrist with Kit, Work and Game. Right of it the chat button, and beside that, in a ring of mustard, the button with three people.">
</p>

If you close the wrist menu and open it again within a minute, the panel is just as you left it. So you don't have to type an address twice.

**On this page:** [The first page](#the-first-page) · [Your run](#your-run) · [In a game](#in-a-game) · [Join by address](#join-by-address) · [Search](#search) · [Options](#options) · [Name](#name) · [The file behind it](#the-file-behind-it)

**What you can set, at a glance:**

| Option | Who decides | If nobody changes it |
|---|---|---|
| [Name](#name) | you | from the installer |
| [Show my body](#show-my-body) | you | On |
| [Friendly fire](#friendly-fire) | the host | On |
| [Respawns](#respawns) | the host | Relaxed |
| [Mod when alone](#mod-when-alone) | you | On |
| [Leaderboard note](#leaderboard-note) | you | On |
| [Streamer mode](#streamer-mode) | you | Off |

## The first page

| What stands there | What it does |
|---|---|
| **Host** | lets the others join the game that you are in |
| **Join by address** | you type the address of the host |
| **Search** | lists the games in your own Wi-Fi |
| **Recent** | hosts who have let you in before, the last one first, up to four of them. Press **Join** beside a name, and you don't have to type the address |
| **Your run** | a run that you have begun together and can go on with. See [below](#your-run) |
| My address | yours in your Wi-Fi. Players in the same Wi-Fi type this one |
| Tailscale 100.… | yours for everybody else. It is there while Tailscale is on |
| dots in the place of an address | [Streamer mode](#streamer-mode) is on. Press **Show** at the top of the page, and you see the addresses for 10 seconds |
| Off: … | parts of the mod that are switched off. More under **Options** |
| **Options** | see [below](#options) |

At the top it says how things are, or why the last try has not worked: "Nobody answers at that address.", for example. Most of these sentences are in [When something goes wrong](trouble.md#hosting-and-joining).

## Your run

It is there as long as you have a run that was [begun together](play-together-details.md#go-on-another-day) and isn't over.

| What stands there | What it does |
|---|---|
| **Stop** | you stay where you are. The button is large, and it is there during the five seconds before the mod takes you to the host |
| **Stop waiting** | the mod doesn't take you to the host any more, until you start the game again |
| **Wait for *host's name*** | the mod takes you to the host again as soon as the run goes on |
| **Go on alone** | you go on with the run without its host. It is your own from then on. The panel asks first |
| **Go on** | for the host, when the run was cut off: its level begins anew, and the others come along |
| **Forget it** | your panel forgets this run for good. You can't go on with it there, and the mod doesn't take you along into it any more. The panel asks first |

At the results and in the main menu there is no wrist menu, so there is no panel either. If you don't want to wait for the host at the results, press **Save and Quit to Menu** or **Quit to Menu** there. You come into your own hub.

## In a game

<p align="center">
  <img src="pictures/panel-players.png" width="560" alt="The panel while others are there: Leave, and the list of players with their connection in milliseconds.">
</p>

| What stands there | What it means |
|---|---|
| **Leave** | you leave. If others are there it asks first. For the host it reads "End the game for everybody?" |
| **Stop waiting** | you leave the game and go to your own hub. While the host is away this button is there instead of **Leave**. Above it stands how long you still wait, [five minutes at most](play-together-details.md#leaving-and-lost-connections). If it was a run of the campaign, the mod still takes you back when the host is there again |
| Players, 3 of 4 | who is there |
| host, you | who is the host, and which one is you |
| 38 ms | how long a message takes there and back. Small is good |
| away | this player has taken the headset off, or nothing is heard of them |
| watching | this player is [out until the next level](what-is-different.md#dying-and-coming-back) |
| **Kick** | only for the host. It asks first. A kicked player can't come back into this game |

## Join by address

<p align="center">
  <img src="pictures/panel-address.png" width="560" alt="Keys for the digits, a dot and Del, and above them the address as it is typed.">
</p>

Type the numbers with the dots, and press **Join**. The last address stands there already. Does the host's panel show a colon and one more number behind the address? Then press the key with the dot once more when the address is finished, and it writes the colon. Hardly anybody needs that.

## Search

<p align="center">
  <img src="pictures/panel-search.png" width="560" alt="Games near you: a list of three hosts. Ada has 1 of 4 players and Cem's game is full, both with Join beside them. Beside Dee stands: mod 0.2.1, you 0.3.0, and there is no Join.">
</p>

"Games near you" lists the hosts in your Wi-Fi, with the number of players.

- "full": four are in it. **Join** is there all the same, because a player who was in it and has crashed gets their place back.
- "mod 0.2.1, you 0.3.0": the host has one version of the mod, and you have another. Whoever has the lower number has to [update](install-details.md#a-new-version). With "other game version" one of you needs [the right version of the game](install-details.md#another-version-of-the-game). Until then there is no **Join**.

## Options

<p align="center">
  <img src="pictures/panel-options.png" width="560" alt="The page Options with the rows Name, Show my body, Friendly fire, Respawns, Mod when alone, Leaderboard note and Streamer mode.">
</p>

### Show my body

**On** or **Off**: whether you see [your own body](what-is-different.md#bodies-names-and-sounds) when you look down. It is on unless you switch it off. When you are alone it works as long as [Mod when alone](#mod-when-alone) is on. The others see your body in any case.

The same switch is among the game's own settings on every Vend-O, the game's vending machine: "Show my body". It is the last one on the page with the setting for gore. When you are alone and **Mod when alone** is off, it isn't there.

### Friendly fire

**On** or **Off**: whether players can hurt each other. It is on unless the host switches it off.

- **Only the host decides**, at any time, also in the middle of a level. Everybody reads "Friendly fire is off." or "Friendly fire is on."
- It stays like that for the next games that the same player hosts.
- A guest reads "on, by the host" or "off, by the host" and can't change it.
- **While it is off** no player can hurt another one, whether with a bullet, a blow, a blade, a thrown thing or an explosion. A bullet still stops at the body and leaves a little dust.
- **On or off, some things always hurt:** your own grenade hurts you, and enemies, pits, lasers and turrets hurt everybody.
- **Merchants have nothing to do with it.** On or off, [of all of you only the host can kill one](what-is-different.md#merchants).

### Respawns

What happens to a player who dies in a level. **Only the host decides.** A guest reads here what the host has chosen.

| | You come back after | You are out at | Points a death costs |
|---|---|---|---|
| **None** | not in this level | the first death | 500 |
| **Strict** | 10 seconds, once | the second death | 500, 1000 |
| **Relaxed**, if nobody changes it | 10, 20 and 30 seconds | the fourth death | 500, 1000, 1500, 2000 |

- Whoever is out [watches](what-is-different.md#dying-and-coming-back) and is up again in the next level.
- The points are taken from your own score of that level. It never goes below zero.
- **A change works from the next level on.** So nobody who is dead just then is suddenly out because of it.
- It is the same for the campaign, free play and the daily run.
- In the hub, in sandboxes and on ranges you always come back after ten seconds, whatever is chosen here. The same goes for a level of your own, while you wait for a host who is still at the results.

### Mod when alone

**On** or **Off**: whether the mod does anything while you play alone. It is on unless you switch it off.

- **On:** you have your body, the mirror shows what you carry, your hand hurts somebody only when you really strike, and some faults of the game are gone. [All of it](what-is-different.md#alone)
- **Off:** this is for you if you want your scores on the [leaderboards](what-is-different.md#leaderboards). The game is then exactly the one from the store. Only the button in your wrist menu and this panel are still there.
- **With others everything is on**, whatever you have chosen here. That begins when you press **Host**, even if nobody has come yet.
- **You can go on with a run that you have [begun together](play-together-details.md#go-on-another-day), even if this is off.** The mod then switches everything on for it. If you have hosted the run, "Continue" opens your game for the others. If you were a guest, the mod takes you to the host.
- When you switch it on or off, that works at once. There is one exception: if others have been with you in the place where you are now, it goes off only when you go to another place. The panel says so then.
- If you are in the middle of an attempt that counts for a leaderboard, the panel asks before you host, join or switch the mod on: "Your score will not count any more".

### Leaderboard note

**On** or **Off**: whether the game [tells you before you go in](what-is-different.md#leaderboards) that your score will not count: at a challenge, a course or the daily run. It does that on a sheet with the box "Do not show this again". If you tick that box, this option is off. Here you switch it on again.

### Streamer mode

**On** or **Off**: whether the mod hides addresses. This is for you if others can see what you see, in a stream or a video for example. It is off until you switch it on, and it works at once. **Switch it on before you begin to stream:** the panel shows your addresses as soon as you open it.

<p align="center">
  <img src="pictures/panel-streamer.png" width="560" alt="The panel of a host with Streamer mode on, twice. On the left, dots stand in the place of both addresses, with Show beside each. On the right, after Show, both addresses can be read, with Hide beside each.">
</p>

- **You see dots in the place of every address**, in the panel and in the messages of the mod: your own addresses and those of others. It is always the same number of dots, so nobody can count the digits. Names are still there.
- **Wi-Fi** is the address that is called **My address** without Streamer mode. **VPN** is your Tailscale address, when there is no room for the whole word.
- **Do you have to read an address yourself?** Press **Show** at the top of the page. All addresses on that page are there for 10 seconds, and then they hide again by themselves. **Hide** does it sooner. Cover your stream for that time.
- **Join by address:** the last address stands there as dots. If you want to correct it, press **Show** first. **Del** takes the hidden address away as a whole. Cover your stream while you type, because everybody can see which keys you press.
- Hosting and joining work as before.
- It hides only what the mod shows. If you open the Tailscale app, for example, the addresses there can be seen.

### Turn on

When a part of the mod fails again and again, it switches itself off and says so. You can play on without it. Then you find this part here, with its name and the reason. Press **Turn on** beside it to try it again.

| Reason | What it means |
|---|---|
| errors | it has failed too often in a short time |
| crash | the game has crashed while this part was at work. If that was in the first minutes of the game, the part is off for now, and it is back when you start the game the next time. If it crashes the game once more then, it stays off until you press **Turn on** |
| not possible | it can't work with this build of the game. There is no button then |
| by you | it is switched off in the [file](#the-file-behind-it) |

If it says "crashed, still on", the part has crashed the game once, but only after it had worked well for a while. It goes on, and you don't have to do anything.

## Name

<p align="center">
  <img src="pictures/panel-name.png" width="560" alt="The page Your name with keys for the English letters and the digits, a dash, an underscore and a dot, and Shift, Space and Del.">
</p>

The others see it above your head. Press **Options**, **Name**, **Change**, and you get the keys. A name can have up to 20 characters. Each word gets a capital at the beginning by itself. If you want it the other way round for one letter, press **Shift** first. When you press **Save**, the others see the new name at once, also in a running game.

The keys have the English letters, the digits, `-`, `_` and `.`. **A name with letters of another language can be typed in the [installer](install-details.md#the-window-step-by-step)**, and it can be longer there, up to 32 characters. Everybody reads it as you have typed it. If you change such a name here in the game, you only have these keys for it. For the other letters you need the installer again.

**Does your name have kanji or Chinese characters in it?** Some of them are drawn differently from country to country. The installer then shows small buttons beside your name, such as **JP** for Japan and **CN** for China. Press yours.

Your Windows languages decide which buttons you see. Taiwan (**TW**), Hong Kong (**HK**) and Korea (**KR**) are there, too.

<p align="center">
  <img src="pictures/installer-name.png" width="560" alt="The field for your name in the installer, twice, with the same name in it: Ada and a kanji. JP and CN stand at the end of the field. Above, JP has a ring of blue pen around it, and below, CN. Beside each field the character stands by itself and large. With JP a stroke comes down on its left and turns the corner; with CN it stands on one long bar.">
</p>

## The file behind it

Everything that you change here goes into `coop.cfg` on the headset, in `ModData/com.rustltd.h3vr2`. It stays when you update the mod. Few people ever need to open it. These four are not in the panel:

| Line | What it does |
|---|---|
| `name_shapes=japan` | how the kanji or Chinese characters in your name are drawn: as in `japan`, `korea`, `china`, `taiwan` or `hongkong`. The [installer](install-details.md#the-window-step-by-step) writes it |
| `port=47777` | the port of a game that you host. Change it only when this one is taken |
| `off=sound,enemies` | parts of the mod that stay off, with commas between them |
| `log=debug` | longer log files, with more details and with how busy the headset is. Good to have when you are looking for a fault. The file has the line `log=info` at its end: change that one. With `info` the log files are short |

The mod reads the file when the game starts.

Back to [Details for nerds](details.md)
