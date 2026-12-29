# Building and testing

For everybody who wants to build the mod or the installer themselves. To play you need none of this: [Installing](../guide/install.md).

The repository has everything that we have made. It has nothing of the game: no file, no picture, no sound, no code. What the mod knows of the game are names and identifiers, and a few numbers and formulas. So some of it can only be built by somebody who has the game.

| What | Needs the game? |
|---|---|
| [Tests on the PC](#tests-on-the-pc) | no |
| [The installer](#the-installer) | no, but the built mod |
| [The mod](#the-mod) | yes, your own copy, and two things that are not here |

Clone the repository with git. After "Download ZIP", Windows marks every file as downloaded, and PowerShell refuses the scripts until you have run this in the folder:

```powershell
Get-ChildItem -Recurse | Unblock-File
```

## Tests on the PC

Everything that decides something is written so that it doesn't know the game, and can be tested without it.

You need Windows, PowerShell 7, and the Visual Studio Build Tools with C++ (MSVC 14.50 was used here).

```powershell
.\build-host.ps1                          # all of them
.\build-host.ps1 -Suite net               # one part
.\build-host.ps1 -Suite net -Filter Ack   # only tests with this word in their name
.\build-host.ps1 -Suite net -Checked -Asan
```

The first lines of `build-host.ps1` say what else it can do.

**The lab**, of which the texts in this folder speak (`lab/...`), are tests against the game's own code. They need a program that runs the game's library on a PC. Both are private and not part of this repository.

## The mod

`.\build.ps1` makes `build\android\libh3vr2-coop.so`. It needs

- the Android NDK r30: in `$env:ANDROID_NDK_ROOT`, or with `-Ndk <folder>`;
- Python 3;
- your own copy of the game, its unpacked APK in `..\local\store-200522\extracted`, beside this folder. `tools/bindgen` makes the headers for its classes out of that, some 15,000 files. They stay on your PC.

Two things that it uses are private and not here:

- **The table of the game's sounds.** Without it the mod doesn't build. The first lines of `tools/sounds/__main__.py` say what has to stand in it.
- **The list of what the mod never touches** ([CODE-RULES.md](CODE-RULES.md)). Without it nothing is left out of the headers, and nothing is checked against it.

`.\build.ps1 -Check` only looks whether the code compiles.

## The installer

One program in Rust, with a window made with Tauri. It carries the mod, its loader, Google's adb and Venture's command line tool. How it is built, tested and tried on a headset that exists only in memory stands in [installer/README.md](../installer/README.md).

> A program that is built without the feature `pretend` talks to the real headset on the cable.

**Venture's tool**, `venture-cli.exe`, gets the right version of the game from Meta. It is a part of [Venture](https://github.com/Villagers654/Venture), which other people make, and we have changed nothing in it. It isn't in this repository. There are two ways to it:

- A finished installer has it. `H3VR2-Coop-Installer.exe --unpack installer\assets` writes it there, with everything else that the program carries.
- `installer\venture\build.ps1` builds it. From which state of Venture, and with what, stands in [installer/venture/README.md](../installer/venture/README.md).

It is under the GNU GPL. Whoever passes on an installer with this tool in it passes on the source of the tool, too: `installer\venture\package.ps1` puts it together.

## What is where

| Folder | What is in it |
|---|---|
| `src` | the mod: `base`, `net`, `rep`, `il2`, `mod`, and the features in `game` |
| `docs` | how it is made. Begin with [ARCHITECTURE.md](ARCHITECTURE.md). What players see is in [COOP-RULES.md](COOP-RULES.md) |
| `tests` | the tests on the PC |
| `tools` | what makes the headers for the game's classes and the table of its sounds |
| `installer` | the installer |
| `guide` | the guide for players, with its pictures and their sources |
| `logo` | the logo |

## Sending a change

The mod is free and stays free. Whoever sends a change agrees that it is published under the [licence of this repository](../LICENSE), or later under the GNU GPL version 3, and under no other.

- Read [CODE-RULES.md](CODE-RULES.md) and the text of the feature in this folder.
- Nothing of the game goes into the repository, and nothing that touches its check of the licence.
- A rule with a number gets a test that fails without it.

[Back to the first page](../README.md)
