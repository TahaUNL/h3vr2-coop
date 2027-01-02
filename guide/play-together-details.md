<p align="center"><a href="https://github.com/TahaUNL/sausage-coop"><img src="pictures/tab-front.png" width="20%" alt="Front page"></a><a href="install.md"><img src="pictures/tab-install.png" width="24%" alt="How to install"></a><a href="play-together.md"><img src="pictures/tab-play.png" width="24%" alt="Play together"></a><a href="faq.md"><img src="pictures/tab-faq.png" width="14%" alt="FAQ"></a><a href="trouble.md"><img src="pictures/tab-help.png" width="14%" alt="Help"></a></p>

# Play together: all the details

Do you just want to play? Then [the short page](play-together.md) is enough. This one has everything.

<p align="center">
  <img src="pictures/connect.png" width="820" alt="Two homes, the host in one and a player in the other, both with Tailscale. First the host shares the headset, then the player joins.">
</p>

Two to four players. One is the **host**: it is the host's game, and the others, the **guests**, come into it. There is no server.

**On this page:** [Before the first evening](#before-the-first-evening) · [Who hosts](#who-hosts) · [In the same Wi-Fi](#in-the-same-wi-fi) · [From two homes](#from-two-homes) · [Host](#host) · [Join](#join) · [Go on another day](#go-on-another-day) · [Your name](#your-name) · [Joining in the middle](#joining-in-the-middle) · [Leaving, and lost connections](#leaving-and-lost-connections) · [No password](#no-password)

## Before the first evening

- **All of you need the same version** of the mod and of the game. If yours are different, the mod tells you when you try to join.
- All of you have to finish the introduction of the game first. Before that nobody can host or join. If you have started from the beginning after installing the mod, because the older version couldn't open your save, you have to play it once more.
- **Do you want a save only for co-op?** The game has three save slots. Begin a new save in an empty one, and use it when you play together. What you do there doesn't change the money, level and stash in your other slot. In the new one you have to play the introduction once more.
- Open the game once alone. Is your save there? Then go on. If not: [what to do](trouble.md#in-the-headset).
- **The mod has no voice chat.** From each other you hear steps, shots and cries of pain. For everything else call each other first, on the phone or with whatever you use.
- **Do you still have extra items from a pre-order?** Leave them in your stash while you play together. We don't have them, so we have never tried them, and the others can't see them.

## Who hosts

Anybody can. It matters for six things:

- The place, the level and the difficulty are the host's. **Where the host goes, everybody goes.**
- The host starts every run, every challenge and every course, and chooses [friendly fire](options.md#friendly-fire) and [respawns](options.md#respawns). **In the levels everybody gets their own experience, money and loot, host or not.** Only the timed challenges and the courses of Dynamic Shooting are different: there the host alone gets the score, the medal and the experience.
- In the hub all of you buy in the host's shops. The shelves have what the host's game has put there, and in your own hub you can find other things.
- When the host leaves, the game ends for all. You can [go on another day](#go-on-another-day).
- With Tailscale, the one who shares the headset has to be the host.
- The host's headset thinks for all the enemies. So if the game stutters, then most likely for the host.

All your other progress is in your own save, whoever hosts.

## In the same Wi-Fi

You don't need Tailscale or an address. One player presses **Host**, the others press **Search** and then **Join** beside the host's name.

## From two homes

Two headsets in two homes can't see each other by themselves. [Tailscale](https://tailscale.com) connects them. It is a VPN app, and free for personal use. The installer puts it onto the headset if you leave **Install Tailscale too** ticked. [More about that](install-details.md#tailscale)

**Everybody, once:** open Tailscale in the headset. It is in your library under Unknown Sources. Sign in with an account of your own and allow the VPN connection.

**The host, once for each player:**

1. On a PC or a phone, open the page [Machines](https://login.tailscale.com/admin/machines) of Tailscale's website. Sign in with the same account as in the headset.
2. Open the menu beside your headset, choose **Share** and copy the link.
3. Send it to the other player. They open it with their own Tailscale account. A link is good for one player.

<p align="center">
  <img src="pictures/shared-headset.png" width="560" alt="Share is pressed beside the headset, and the other player holds that headset. The PC below it has a lock.">
</p>

They can reach this one headset now and nothing else of yours. That is why sharing is better than an invitation into your Tailscale network, which opens all your devices to them.

**The one who shares has to host.** The others can reach the shared headset, but that headset can't reach theirs. So its owner can't join them as a guest.

**Every time you play:** switch Tailscale on in every headset, and every other VPN off.

## Host

<p align="center">
  <img src="pictures/panel-main.png" width="560" alt="The co-op panel. Not connected, your two addresses, the buttons Host, Join by address and Search, and under Recent two hosts from before.">
</p>

**Can others see what you see, in a stream for example?** The first page of the panel shows your addresses. So switch on [Streamer mode](options.md#streamer-mode) before you begin to stream.

1. Open the menu on your wrist and press **the button with three people**, right of the chat button. The co-op panel opens.

   <img src="pictures/panel-button.png" width="560" alt="The menu on the wrist with Kit, Work and Game. Right of it the chat button, and beside that, in a ring of mustard, the button with three people.">
2. Press **Host**. The panel says "Your game is open". You can do that in the hub, in a sandbox, or in the middle of a level.
3. Tell the others your address. It stands on the panel:
   - **My address** for players in the same Wi-Fi;
   - **Tailscale 100.…** for everybody else.

<p align="center">
  <img src="pictures/panel-players.png" width="560" alt="The panel of a host: Your game, Leave, and the list of players with a Kick button beside each of the others.">
</p>

The panel lists who is there. **Kick** beside a name removes that player. They can't come back into this game; after you have ended it and host again, they can.

## Join

<p align="center">
  <img src="pictures/panel-address.png" width="560" alt="The page Address of the host, with keys for the digits, a dot and Del.">
</p>

1. Press **Join by address** and type the address of the host.
2. Press **Join**. You come out of a tube at the place where the host started. In the middle of a level the host can be far from there by then.

Next time you don't have to type the address: the first page of the panel has a list, **"Recent"**, with the hosts who have let you in, the newest first and up to four of them. Press **Join** beside the name. And if you have saved a run together you don't even need that: the mod [takes you to the host by itself](#go-on-another-day).

If you are in the middle of a run of your own, the panel asks first: "Give up your own run?" That run ends when you join. You also lose what you carry if the host has just gone home with Return To Hub.

## Go on another day

<p align="center">
  <img src="pictures/another-day.png" width="820" alt="An evening, a night and the next evening. On the left Ada presses Save and Quit on the scoreboard of level 2, and Bob waves good night. In the middle both sleep under the moon, each in their own bed. On the right both come out of tubes side by side in level 3, with the same guns as the evening before.">
</p>

In the campaign the host can save the run on the scoreboard after a level, as long as there is a next one.

1. **Stop for today.** The host presses **Save and Quit to Menu** on the scoreboard. The others read "The host has saved the run. Your things are saved too." They are in their own hubs now, with everything that they carry.
2. **Another day, the host** starts the game and presses **Continue**. That leads right into the next level, just as when you play alone. The host doesn't have to press **Host**: the game is open for the others by itself. And the level is already as large as if all of you were there.
3. **The others** start the game and press **Continue**. They are in their own hubs, with their things. As soon as the host is there they read "*Host's name* goes on with your run. You come along in 5 seconds." Then a grinder takes them along, and they come out of a tube beside the host.

**It doesn't matter who comes first.** While you wait you can do what you like. The mod takes you to the host out of the hub, a sandbox or a range. What you have built up in a sandbox is gone then, as with every change of place. It never takes you out of a run of your own, or out of an attempt on a range that counts for a leaderboard. If you don't want to come along, open the panel and press **Stop**. As long as the panel is open the five seconds don't run on, for half a minute at most, so you have time to think.

All of this also works if you have switched the mod off for playing alone, with [Mod when alone](options.md#mod-when-alone).

**When are my things safe?** For a guest: as soon as you see the results of a level that you have left alive. You can take the headset off right there. For the host: only when you have pressed **Save and Quit to Menu**. Before that your run isn't saved, just as when you play alone.

**What if something breaks off?**

- **The host doesn't come back.** The mod waits for [five minutes](#leaving-and-lost-connections), or until you press **Stop waiting**. Then you are in your own hub, with your things. If the host is there again later and goes on with the run, the mod takes you back.
- **Your game has crashed, or you have closed it in the middle of a level.** What you carried is lost, just as when you play alone. If you are a guest, start the game again, and the mod takes you back to the host. If you are the host, you read "Your run with *guest's name* was cut off. The co-op panel goes on with it." Press **Go on** in the panel: that level begins anew, and the others come along by themselves.
- **You have quit by yourself**, on the scoreboard or with **Leave**. Then the mod doesn't take you back right away. It does that only after you have started the game again, or when you press **Wait for *host's name*** in the panel.

**Without the host:** open **Your run** in the panel and press **Go on alone**. You begin the next level, or the one in which you were cut off, with your things. The run is yours from then on, and your game saves it. If somebody else wants to come along, press **Host** when you are in the level.

The panel shows all of this under [**Your run**](options.md#your-run). It remembers one run for each save slot. If you begin a new one with others, that takes the place of the old one. When a run is over, because you have made it home or have all died, the panel forgets it.

## Your name

The others see it above your head, with your health below it. Change it at any time: **Options**, **Name**, **Change**. Everybody has the new one at once. Without a name you are "Player" and a number. Your Meta account name is never used.

The keys in the game have the English letters. If your name needs others, type it in the [installer](install-details.md#the-window-step-by-step). Everybody reads it as you have typed it, in whatever language it is, and with emoji.

## Joining in the middle

Join whenever you like, also in the middle of a level. You see the world as it is at that moment, and your map shows everything that the others have explored. The clock doesn't start again for you: the time of the level counts from its beginning, as for the others. This level stays as large as it was, and [the next one is made for as many as you are then](what-is-different.md#the-level). If the host is looking at the results of a level when you join, you have to wait a moment, and come along into the next one.

## Leaving, and lost connections

In the hub and in a run of the campaign the things on you are your own. In free play, in the daily run, in sandboxes and on ranges the game only lends you things, just as when you play alone. They stay there, however you leave, and your own things wait for you in your hub. So where this list says what you keep, it means the hub and the campaign.

- **You press Leave in the panel.** In a level you lose what you have in your hands and holsters, because it stays there. What is in your bag goes with you, all but the card for the exits of level 3. In the hub you keep everything, but not a box that you haven't paid for.
- **The host leaves:** the others read it and keep what they have on them. If they were in a run, each goes to their own hub.
- **The host presses Return To Hub in the game's pause menu, in the middle of a level:** you stay together, and all of you come to the hub. But [everybody loses what they carry](what-is-different.md#the-exit-and-the-money), just as when you play alone.
- **The host takes the headset off or has no network:** you wait, five minutes at most. If you don't want to wait, press **Stop waiting** in the panel. You read "The host is away", and the panel says how long you still wait. Meanwhile everything of the host's stands still where it is, and nothing vanishes. With three or four players the other guests stand still for you, too, because your headset gets them through the host's. As soon as the host is there again it goes on. If the host doesn't come back, or you have stopped waiting, you go to your own hub and keep what you have on you. At the results there is no panel: there you press **Save and Quit to Menu** or **Quit to Menu**.
- **You are a guest and take the headset off, or lose the connection.** Come back within five minutes, and you lose nothing. Within the first minute you just go on where you were. After that the mod brings you in again by itself: it loads the level once more for you, and you still have your things, your points and what you have sent off in the loot tube. Until you are back in, everything stands still for you. If it is your own network, you read "You have no network". The others see you stand there pale, with "away" above your head, and nobody can hurt you. After a minute you are gone for them, and they play on. If you are away for longer than five minutes, you can find yourself in your own hub. You keep what you have on you there, too, and what you have sent off in the loot tube is in your stash. In a run of the campaign the mod takes you back as soon as it can reach the host.
- **You are a guest and come out of a level of the campaign before its end**, because the host has left, for example. What you have sent off in the loot tube is in your stash then, and your points count for your experience. **Just don't leave by the main menu:** then you lose both, as after a crash, and just as when you play alone.

## No password

There is no password: whoever can reach the host's headset can join, strangers too. The mod uses UDP port 47777, and it encrypts nothing. So:

- Play in your own Wi-Fi or over a VPN such as Tailscale. Tailscale encrypts what goes through it.
- **Never open that port in your router.**
- Don't play in the Wi-Fi of a café or a hotel.

Back to [Details for nerds](details.md)
