**This folder is under the GNU General Public License, version 3 or later (`LICENSE`), not under the licence of the rest of the repository.**

# venture-cli.exe, and its source

`venture-cli.exe` is the command line program of [Venture](https://github.com/Villagers654/Venture), an emulator for games of the Quest. The installer uses it for one thing: it fetches the version of the game that the mod needs from Meta, with the player's own account. It is a program of its own. The installer carries it as a file, starts it, and speaks to it only by arguments, input, output and files, as with Google's adb.

**Nothing in it is changed.** Venture's own packages for Windows don't have this program, only its source, so we have built it. Venture is made by other people, who have nothing to do with this project.

It is what lay in Venture's `main` on 27 December 2026: version 0.3.3 and three changes that came after it, before any newer version. All three are about a download that breaks off, and we had asked for them (pull requests [294](https://github.com/Villagers654/Venture/pull/294), [295](https://github.com/Villagers654/Venture/pull/295) and [296](https://github.com/Villagers654/Venture/pull/296)).

| | |
|---|---|
| Source | https://github.com/Villagers654/Venture, branch `main`, commit `ed341cc1ab811fcfbba11ebb6540e8079141d2e4` |
| All its files together, as git counts them | tree `ca3ee7cc9326b35d24f18e25133a15db8f6275b1` |
| Put together from | the archive of `v0.3.3` (commit `c5432a1fc509b2a7de7116a0cfd1b19a0159bf00`), `venture-0.3.3-src.tar.gz`, SHA-256 `906106cc2b591ee84cc44d82aeed6e1ccef489f869618bc2d269b508b0b5dfe9`, fetched on 25 December 2026, and `0.3.3-to-ed341cc1.patch`, everything that Venture has changed from there to that commit. `package.ps1` compares git's number of the result with the one above |
| Built with | llvm-mingw 20260922, cmake 4.4.3, ninja 1.13.2 (those that Venture itself pins), by `build.ps1` |
| The file | 4,073,472 bytes, SHA-256 `c5d1ba3ed6f84016c80cbc93943ce3e476ed7c9a9e097745b0a00d308eb98f0d` |
| It calls itself | `Venture 0.3.3`, as the version before the three changes does. Only the SHA-256 tells them apart |

The build of 25 December 2026 was `v0.3.3` itself: 4,069,888 bytes, SHA-256 `4b9e97a953fab8b03c11e588577cc3a80b7fd7f9ca094ae9ee94c8d48ba60346`, source package `venture-cli-0.3.3-source.zip`, SHA-256 `19e9c4c287a8a594d58ab996f4c3c9cc7ddecd1ae665cc070f61e6505c24db99`. This folder as it was then is the tag `venture-cli-0.3.3` of the repository in which it is made.

## What is left out of the source package

It has every file of Venture at that commit, unchanged, but for three folders: `third_party/steamworks`, `src/runtime/hle/steam` and `tools/codegen/steam`. The first is Valve's Steamworks SDK: its files say "All rights reserved", and no licence lies beside them, so we can't hand it on. The other two are made from it. All three belong to Venture's runtime for games, and nothing of them goes into `venture-cli.exe`.

Two tables of Venture (`tables`: the picture size of games, their pictures for Steam) are empty here. On Windows they would lie beside the program, not in it, and it can do without them.

## How it is built

```
pwsh -NoProfile -File package.ps1    # venture-cli-0.3.3-ed341cc1-source.zip: the source of exactly this program
pwsh -NoProfile -File build.ps1      # venture-cli.exe out of that package, twice from nothing: it has to be the same both times
```

`sources.tsv` names every archive that goes in, with its address and SHA-256. The scripts download nothing. They look for the archives in `tools` of the folder around the repository (`-From`), and for the three tools there too (`-Toolchains`, unpacked, each in the folder that its archive has). git and Python 3 are needed as well.

Whoever has only the source package runs the `build.ps1` that lies in it, with `-Toolchains`.

The libraries of the compiler (LLVM's and mingw-w64's) come with llvm-mingw and are not in the package; it is a compiler that everybody can get, and `sources.tsv` says where.

## What whoever starts it has to know

Seen in the tests, on Windows, second by second, against a server of our own (`tests/measure.py`); where it stands on the source alone it says so. "Asked first" are the eight questions with which every `install` begins, before the first byte: `library`, `who`, `trials`, `item`, `history`, `item`, `details`, `files-login`.

1. **It waits for a lost connection by itself**, from the last of those eight on: a connection that is cut, refused or silent, and names that aren't found. Before each new try it waits: 2, 4, 8, 16 and then 30 seconds, **twelve times for each file, all breaks of that file together**. The count does not begin anew when more of the file has come, so the thirteenth break ends it even if each one was short. What is here stays, and it goes on at that byte.

   | The connection is gone for good | It gives up after |
   |---|---|
   | no name is found | 4.5 minutes |
   | every connection is refused | 5 minutes |
   | nothing gets through, and nobody says so | 8.6 minutes: the first silence counts after 60 seconds, each try after 15 |
   | the server takes the connection and never answers | the data file 17 to 18 minutes, the APK 3.5 to 4.5 |

   When the connection comes back it goes on within 30 seconds, and the length of a try. After it has given up, the same command goes on there; that asks the eight questions again.
2. **It says nothing of that.** While it waits nothing stands on its outputs, nothing in its log, and with `--json` nothing comes before its end anyway, but for the warning of point 3. Without `--json` it repeats its last line once a minute, as if it went on. `downloads list` in a second process shows an empty list. The only sign is that the file `….part` doesn't grow.
3. **Of the first seven questions it asks each only once.** When `item`, `history` or `details` are cut it ends at once with "Network transfer failed"; without an answer after 40 seconds. Only when Meta itself is out of order (HTTP 5xx) it asks for `library` and `details` three times, within two seconds. When `library`, `who` or `trials` fail, whatever the reason, it goes on with the list from the sign-in; for `library` it says `warning: could not refresh the Meta library (<reason>)`, for the other two only its log says it. **That holds for "too many requests" and for a blocked account as well: it goes on asking.** The sign-in tries everything only once, too.
4. **Three things are no lost connection for it.** In the data file each of them ends it at once: a server that closes in good order before the end ("Transferred a partial file"), one that is out of order (HTTP 5xx), and somebody else who answers with a certificate of his own, as a router without its line or the page of a hotel does ("The secure connection could not be verified"). In the APK it tries twice more, after 3 and after 10 seconds.
5. **A refusal** (401, 403, 404, 410, 429, a page instead of the file) at the first byte, or anywhere in the data file, ends it at once with the reason. When the APK goes on after a break it tries it three times in 13 seconds, six requests, also after a 429, and then it says the reason. It asks for no other builds then.
6. **When the server hands out what is here of the APK, and nothing of the rest, three times**, it asks for all the other builds of the game, to put the APK together from pieces: with the 13 builds that Meta lists some 50 requests. Just before, it writes `Meta's file server stops … every time: <reason>` into its log. Whoever doesn't want that ends it when the line comes; 1 to 3 requests were made by then. At the end it says "the rest of it is missing on Meta's side", which is not true when something at home cuts the connection at that place each time.
7. **It can end with 0 and have only the APK.** When `details` is out of order three times (HTTP 5xx), it installs the game without its data file; only its log says so ("asset catalog is unavailable"). Every later start in that folder then finds the game installed and ends with 0 as well. Without the `plan.json` beside the APK it fetches the data file. So look whether both files are there.
8. **With files of the game in a folder that it knows, `install` and `builds` ask for things that nobody needs**: the game's page in the store, and, when Meta has given no name for the account, a sign-in of the game itself. Up to 3 requests more in one start were seen, 4 are possible by its source; it can't be switched off. The page in the store can come at the very end, also when Meta has just refused something.
9. **It doesn't keep the PC awake** (by its source). A sleep does it no harm: after five minutes in which it stood still it went on within two seconds, and within 16 when it had been waiting. A real sleep of a PC was not tried.

It ends with 0 or 1. What has gone wrong with a file stands in `failed` of the JSON on its first output, and everything before that as `error: …` on the second one.

## Tests

`tests/README.md`, in the repository. No test asks Meta for anything.
