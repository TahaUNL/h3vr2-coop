<p align="center"><a href="https://github.com/TahaUNL/sausage-coop"><img src="pictures/tab-front.png" width="20%" alt="Front page"></a><a href="install.md"><img src="pictures/tab-install.png" width="24%" alt="How to install"></a><a href="play-together.md"><img src="pictures/tab-play-here.png" width="24%" alt="Play together, you are here"></a><a href="faq.md"><img src="pictures/tab-faq.png" width="14%" alt="FAQ"></a><a href="trouble.md"><img src="pictures/tab-help.png" width="14%" alt="Help"></a></p>

# How to play together

<p align="center">
  <img src="pictures/connect.png" width="820" alt="Two homes, the host in one and a player in the other, both with Tailscale. First the host shares the headset, then the player joins.">
</p>

Two to four players. One of you is the **host**, and the others come into the host's game.

## Before you play

- All of you need the same version of the mod.
- Everybody opens the game once alone and finishes the introduction. Before that you can't host or join.
- There is no voice chat. Call each other, on the phone or with whatever you use.
- Do you want a save only for co-op? Begin a new one in an empty save slot. You have to play the introduction there, too.

<a name="play-safely"></a>

> [!IMPORTANT]
> **There is no password, and the mod encrypts nothing.** Whoever can reach the host's headset can join, strangers too.
>
> - Play only in your own Wi-Fi or over Tailscale, not in the Wi-Fi of a café or a hotel. Tailscale encrypts what goes through it.
> - Never open a port in your router for this.
> - Do you stream? Switch on [Streamer mode](options.md#streamer-mode) first. It hides your addresses.
> - Is somebody there whom you don't know? The host presses **Kick** beside the name in the panel.

## In the same Wi-Fi

<p align="center">
  <img src="pictures/panel-button.png" width="560" alt="The menu on the wrist with Kit, Work and Game. Right of it the chat button, and beside that, in a ring of mustard, the button with three people.">
</p>

1. **All of you:** start the game and press **Continue**. When you stand in the hub, open the menu on your wrist and press **the button with three people**.
2. **The host** presses **Host**.
3. **The others** press **Search**, then **Join** beside the host's name.

## From two homes

You need [Tailscale](https://tailscale.com). It connects headsets in different homes, as if they were in the same Wi-Fi. It is free for personal use, and the installer puts it on your headset.

### Set it up once

**Decide first who will be the host.** Only a player who has shared their headset can host. Do you want to take turns? Then each of you shares.

1. **Everybody:** open Tailscale in the headset. It is in your library under **Unknown Sources**.
2. **Everybody:** sign in. You need a Tailscale account of your own, and you can make it with a Google, Microsoft or Apple account. It is not your Meta account.
3. **Everybody:** the headset asks about a VPN connection. Allow it. That is the private line between your headsets.
4. **The host:** on a PC or a phone, open [this page of Tailscale](https://login.tailscale.com/admin/machines). Sign in with the same Tailscale account as in your headset.
5. **The host:** open the menu beside your headset and choose **Share**. Copy the link and send it to your friend. Each friend needs a new link.
6. **Your friend:** open the link and accept. Sign in with the same Tailscale account as in your headset.

### Every time you play

1. **All of you:** open Tailscale in the headset and switch it on.
2. **All of you:** start the game and press **Continue**. When you stand in the hub, open the menu on your wrist and press **the button with three people**.
3. **The host** presses **Host** and tells the others the address beside **Tailscale**. It begins with 100. There is no such line? Then Tailscale is off.
4. **The others** press **Join by address**, type it and press **Join**. Next time the host is in the list **Recent**, and you don't have to type anything.

## Go on another day

This works in the campaign, after a level. If you stop in the middle of one, you can lose what you carry.

1. **After a level, the host** presses **Save and Quit to Menu** on the scoreboard. That saves the run for all of you.
2. **Another day, all of you** start the game and press **Continue**. From two homes, switch Tailscale on first. You don't need **Host** or **Join**: the mod brings you together again. **Continue** opens the host's game by itself, so [play safely](#play-safely) here, too.

## More

**Something doesn't work?** Open the help page: [Hosting and joining](trouble.md#hosting-and-joining)

[Play together: all the details](play-together-details.md) has the rest:

- [What is different for the host](play-together-details.md#who-hosts)
- [Joining in the middle of a level](play-together-details.md#joining-in-the-middle)
- [Leaving](play-together-details.md#leaving-and-lost-connections): what you lose when you press **Leave** in a level, and what happens when the connection is lost

Back to the [start of the guide](README.md)
