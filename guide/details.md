<p align="center"><a href="https://github.com/TahaUNL/sausage-coop"><img src="pictures/tab-front.png" width="20%" alt="Front page"></a><a href="install.md"><img src="pictures/tab-install.png" width="24%" alt="How to install"></a><a href="play-together.md"><img src="pictures/tab-play.png" width="24%" alt="Play together"></a><a href="faq.md"><img src="pictures/tab-faq.png" width="14%" alt="FAQ"></a><a href="trouble.md"><img src="pictures/tab-help.png" width="14%" alt="Help"></a></p>

# Details for nerds

You don't need any of this to play. It is here for everybody who wants to know more. Thick glasses are optional.

<table>
<tr>
<td width="50%" valign="top">
  <a href="changes.md"><img src="pictures/card-new.png" width="400" alt="Open the page: What is new. Ada and Bob stand beside a hot dog with a flag in it that says New."></a><br>
  <b>Now: 0.3.0.</b> Every mode together, the same shops for all of you, and you can stop and go on another day.
</td>
<td width="50%" valign="top">
  <a href="roadmap.md"><img src="pictures/card-roadmap.png" width="400" alt="Open the page: Roadmap. Bob, in thick glasses, looks into a map, and Ada points ahead, along a road of mustard."></a><br>
  <b>Next: 0.3.1.</b> High fives, a colour for each player, and a hologram for whoever has lost the connection.
</td>
</tr>
</table>

## How it all works

<p align="center">
  <a href="what-is-different.md"><img src="pictures/button-different.png" width="49%" alt="Open the page: What is different, a walk through the game: what the mod adds, what it changes, what it leaves alone"></a><a href="options.md"><img src="pictures/button-options.png" width="49%" alt="Open the page: The panel and its options, every button explained"></a>
  <a href="install-details.md"><img src="pictures/button-install-more.png" width="49%" alt="Open the page: Install, all the details: your account, your save, the way back to the normal game"></a><a href="play-together-details.md"><img src="pictures/button-play-more.png" width="49%" alt="Open the page: Play together, all the details: who hosts, lost connections, going on another day"></a>
</p>

## Behind the counter

<p align="center">
  <a href="about.md"><img src="pictures/button-about.png" width="49%" alt="Open the page: About this mod: why it needs an older version of the game, how we made it, your safety, the licence"></a><a href="../docs/BUILDING.md"><img src="pictures/button-building.png" width="49%" alt="Open the page: Building it yourself, for programmers"></a>
</p>

<details>
<summary><b>The manuals</b>: how each part of the mod is made, for whoever wants to read the code or change it</summary>

| Manual | What is in it |
|---|---|
| [Architecture](../docs/ARCHITECTURE.md) | **Begin here.** How the code is cut into parts, and why |
| [Code rules](../docs/CODE-RULES.md) | What every change has to keep to. Half a page |
| [How the game plays](../docs/COOP-RULES.md) | What players see in every situation, and who decides it |
| [The mod itself](../docs/MOD.md) | Start, frame, session, panel, settings, log |
| [Network](../docs/NET-LAYER.md) | One host, up to three others, over UDP |
| [Shared state](../docs/REP-LAYER.md) | Who owns what, and how all headsets agree on it |
| [Calling the game](../docs/IL2-LAYER.md) | How our C++ uses the game's own C# classes |
| [Between the parts](../docs/INTERFACES.md) | What each part of the mod offers the others |
| [Scenes](../docs/SCENES.md) | Tubes, grinders, runs, death, saves, another day |
| [Bodies](../docs/BODIES.md) | The others, your own body, the mirror |
| [Items](../docs/ITEMS.md) | How a gun is the same gun for all of you, down to the last round |
| [Combat](../docs/COMBAT.md) | Shots, hits, blasts, and whose word counts |
| [Enemies](../docs/ENEMIES.md) | They live on the host. What the others see of them |
| [World](../docs/WORLD.md) | Doors, alarms, machines, crates |
| [Map](../docs/MAP.md) | What is explored, and where the others are |
| [Sound](../docs/SOUND.md) | What you hear of the others, and what is only for you |
| [Installer](../installer/README.md) | How the installer is built, tested and tried without a headset |

</details>

Back to the [front page](https://github.com/TahaUNL/sausage-coop)
