# H3VR2-Coop-Installer

One program for Windows that puts the co-op mod onto a Quest headset. It takes the player's own copy of the game from their headset, makes a modded copy of
it, exchanges the two, and keeps their save. The same button brings a newer mod, and goes on after a cable has come out. The program also goes back to the
original game, and can put everything into a folder instead of installing it. Nothing is installed on the PC, and no other file is needed beside it.

The store's APK is changed in two places: its manifest gets three permissions for the storage, and `libmain.so` is replaced by LibMainLoader. Everything
else stays the same down to the compressed bytes, and that is checked each time. The game's own check of the licence is not touched. Only a copy with the
signature of the game's makers is taken.

It uses the network for three things. It asks GitHub whether there is a newer version of itself, and fetches that when somebody presses Update (below). It asks
Tailscale's own server for the newest version of Tailscale's app, and fetches that when it is missing on the headset or older there, and only when it is wanted.
It is installed only with Tailscale's own signature, whose certificate stands in `src/tailscale.rs`. And it fetches the game from Meta, with the player's own account,
when what the player has of the store's isn't the version that the mod needs, and he has chosen that (below). adb would look for headsets in the home network by itself;
it is told not to (`src/process.rs`).

## How it works

Android does not install a modded copy over the one from the store, because somebody else has signed it. That one has to be uninstalled first, and with it
go the save and 2.4 GB of data. So **everything that is needed afterwards lies on the headset, compared by SHA-256, before anything is taken away**: the
modded APK, a copy of the data, the save, the mod. The save lies on the PC as well. From the uninstall on, only commands inside the headset are left.

What is being done stands in a journal on the headset (`src/journal.rs`). When the cable comes out, the same button goes on, on any PC. Every step looks
first whether it has been done already, so the first run and the second one go through the same code (`src/exchange.rs`). When the journal is gone or damaged,
what lies there says what was being done (`guess` in `src/look.rs`). A save that lies ready says itself in which installation of the game it was: as long as
that one is there, the game still has it, and what lies there may go. Otherwise nobody throws it away, and to look at a headset never does.

There can be two saves then, one from before and the one in the game. Which one goes on the player says, every time, and the other one stays on the PC. Until the game has gone he can still stop: so
what he has not taken loses its place on the headset only after that (`the_other_is_settled` in the journal), and is offered again as long as nothing has changed.

The mod is made for one version of the game (`BUILD` and `VERSION` in `src/game.rs`), and the store has a later one by now. When the headset has another
version, the right one comes from this PC (`src/source.rs`): exactly two files, the APK and the data, compared with the SHA-256 that stands in `src/game.rs`. They come out of a
folder, or from whoever can fetch them (`Fetches`): that is Meta (below). To get them can take an hour. So what counts is a second look at the headset, when they are here: which game,
which save, how much room. From the journal on nothing is different from any other exchange. An exchange that was cut off goes on with what lies ready on the headset, also when the store has brought a later
version in between; it never ends with the mod on that one.

What a later version has written stays the player's. What of it the version that the mod needs can open is read in the save itself (`judge` in `src/save.rs`). Each file has a number that says in which
way it is saved, and the older version opens only 0. A save of 20261221A has 0 everywhere but in one file, `FacilityRunInProgress`: that is written at the beginning of every level, mostly without a run
in it, and with it the older game doesn't get past its first screen. So this file stays behind, and so do kinds of files that the older version has never heard of, such as the presents that have been opened;
the rest goes along. When there is a run in it that could still go on, the player reads so before anything is exchanged, and before a download. Things that only the later version has are not shown in the
older one, and it forgets them as soon as somebody changes that page of the stash. If any other file has a higher number, nothing of
the save gets into that game. Either way all of it stays on the headset, in `coop-save-newer`, which is
neither the game's nor the mod's, and on the PC. When this PC also has a save of the older version, both are offered, the newer one first. That can be the one from before the update or the one of the last time that he has gone down, so nothing is said about that. When the player goes back to the original game, the newest version comes, and that save is offered. Every save that the mod puts back goes through one
place (`hand_over` in `src/save.rs`), and there it is looked at once more, whoever has laid it ready: one that this version can't open lies aside from then on.

What a cable writes into the folder of a freshly installed game the game may not touch. That is why the mod puts the save back from inside the game, at its
first start. In the original game there is no mod: there the game has to be opened once and quit again, and then the save is written into the folder that it has made. A headset that is taken off
leaves the game open, so whoever waits reads then that it is. What is written there everybody may use, and the folders hand their group on to what the game makes in them later, as its own folders do
(`chmod 2777`): without that adb can never read those files again. When some of a save can't be read for that reason, or for another one, the rest is copied, and what is missing is named before anything goes, and has to be ticked. When another save takes the place of such a one it is
moved aside in the folder of the game (`SaveData.before-…`), and named again before the game goes, because then that goes as well. No sentence says of such a save that it is kept whole. The
same two ways bring back any of the copies on the PC (`from_this_pc` in `src/restore.rs`). Before the first file of the old save goes, the journal says which files it had (`gives_way`). So when the cable
comes out in the middle of that, half of the one and half of the other is not taken for a save: the next time it goes on, without a question, unless somebody has played with it.

The way back takes the mod, its loader and its logs from the headset. `coop.cfg` stays, with the player's name, what they have set and with whom they have played: the original game never looks there, and the next
installation takes every line of it over (`settings::joined`). A pretend headset takes it for a fault when anybody removes that file.

A name that somebody types comes out as the mod itself would take it (`src/names.rs`): joiners stay where letters or pictures look different with them, and a name is counted in characters, up to 32.
A longer one is not taken: the page says so, and nothing begins. Only one that stands in `coop.cfg` already, or in `name.txt`, is cut as the mod cuts it, between whole signs. The rules are those of the
mod's own `clean_name`, and what that has said to some four hundred names, and to every character between others, stands in `src/tests/names.txt`. Nobody writes an answer into that file: `MOD_READS` asks the mod whether it still says the same.

China, Japan and Korea share many signs and draw some of them in different ways, and a name of such signs does not say from where it is. So `coop.cfg` says it beside the name, `name_shapes=japan`, `korea`, `china`, `taiwan` or
`hongkong`, and `src/shapes.rs` decides which. It goes by the languages that somebody has on this PC, in the order in which they stand in the settings of Windows (`GlobalizationPreferences.Languages`; `GetUserPreferredUILanguages` sounds alike
and is about the menus only, which can be English). The first of Chinese, Japanese and Korean counts, unless the name has a sign that is not written there and another one of the list has them all; and kana, hangul and bopomofo say something
only when their language is in the list. Without any of these languages nothing is written, and the mod decides as it always has. It is decided when a name is typed here, or when nobody has said anything yet about the one on the headset. What is said
about that name already stays, so whoever brings the mod up to date for a friend changes nothing; and when somebody has typed another name on this PC, it says nothing about that of the headset either. (Two who share a PC look
the same from here: the name that was not typed last gets its shapes when it is typed once more. A wrong word would stay, also at the PC of whoever has that name.) A new name never keeps what was said about the old one. (A version
of this program from before 0.3.0 does not know the line and leaves it where it is, also behind a new name.) For Hong Kong Windows has no set of signs, so that of Taiwan counts: with Japanese or Korean behind it in the list a sign
that only Hong Kong has can go there.
What somebody chooses by hand goes before all that (`chosen` in the job), until the name has no such sign any more, also when the program was closed meanwhile, or letters were put behind the name in the panel of the mod: the last such
choice is kept with its name in `%LOCALAPPDATA%\H3VR2 Co-op\name-shapes.txt`. The switch for it stands at the end of the field, and only while the name has such a sign: JP and CN side by side, that which is shown ringed with the pen. In the
place of CN it is TW or HK where the PC has that Chinese, and KR is a third where it has Korean, or the name is Korean by itself. When the name has been said to be of another Chinese than that of the PC, both are there, so that he can always go back.
What is ringed is what the field shows, and what is written; also into files that are made without having read the headset. A click takes the one that is pressed, Enter and the space bar go on to the next one.
A long name gets smaller there, down to 12 px, so that all of it stands before the switch. Windows' font of mainland China is much bolder than those of the others: the field takes its light cut, and in a name of nothing but such
signs makes it as large as they are, so that only the shapes change (`#name.pure` in `ui/style.css`).

Nothing has been taken away as long as the copy of the game that has to go is still there, and then everything begins anew. But that copy can be one that was never finished itself, without its data or its
save. The journal says that, too (`was_unfinished`), so that nobody is told that the mod is ready.

| | |
|---|---|
| `src/install.rs`, `src/restore.rs`, `src/exchange.rs`, `src/question.rs` | onto the headset, back to the original game, what both need, and the one question |
| `src/source.rs` | the version of the game that the mod needs, when it comes from this PC |
| `src/look.rs`, `src/journal.rs`, `src/save.rs`, `src/mod_files.rs`, `src/settings.rs`, `src/names.rs`, `src/shapes.rs` | what is on the headset, what was being done, the save, the mod, its settings, a name as it takes it, and how its Chinese signs are drawn |
| `src/copies.rs` | the copies of the save on this PC: which there are, of which version of the game, and which one is meant with a folder |
| `src/create.rs`, `src/folder.rs`, `src/tailscale.rs` | create files only, the game in a folder, Tailscale |
| `src/own_log.rs`, `src/logs.rs` | what the program writes down about itself, and save logs |
| `src/hide.rs`, `src/people.rs` | what is taken out of all of them: accounts; names of players, addresses, who sits at a PC. The mod itself has written none of these since 0.3.0, but the logs of an older one are on the headset for five more starts. A name that is a word of the logs as well (a word in the library of the mod, or what stands before a line of the headset's log) is only taken out of the sentences that say it, and `about.txt` and the page say so |
| `src/release.rs`, `src/update.rs`, `src/curl.rs` | which version is the newest and whether it is ours, how it takes the place of this one, and how files come over the network |
| `src/headset.rs`, `src/adb.rs`, `src/paths.rs`, `src/command.rs` | how the headset is asked and told, Google's adb, where things lie there, and how a command stands under Details |
| `src/apk/`, `src/game.rs`, `src/key.rs` | the APK: manifest, ZIP file, signature, comparison; whose copy it is; the key of this PC |
| `src/job.rs`, `src/report.rs` | the jobs, and what they tell |
| `src/venture/` | that version from Meta, with the account of the player |
| `src/window.rs`, `src/frame.rs`, `ui/` | what the page asks for, the window that has no frame, and the page |
| `src/pretend/`, `src/tests/`, `tests/window.mjs` | a headset that exists only in memory, and what is tried on it |

The window is see-through around the things that lie in it, and a click there goes to what is behind it. The page says where its things are (`outline`), and
as long as the pointer is over the window the program looks thirty times a second whether it is on one of them. The page is always 1000 px wide: `fit` in
`src/frame.rs` makes it as large as the scale of the screen and Windows' text size want it, but never wider than the screen. No picture is in the page:
`ui/main.js` paints everything when it opens. The window always moves, also with Windows' animations switched off, until somebody presses "Stop the animations" under "More". That is kept, in
`animations-stopped.txt`, for later starts and later versions.

**What can be pressed next lies at the lower right**, on every page: a red label on its paper, and the word on it says what it does (`red` in `ui/main.js`). There is one label, and where it is says whose turn it is. Pressed, it
flies to the bottle and sticks there; the work has begun with the press, and only the mustard waits until the label is on. As long as it is on the bottle there is nothing to do here. When somebody is needed again it comes back: with
the answer that goes on, which says what is done ("Exchange it"), and the other answer directly beside it in the place of "Stop"; or with "Done". When a whole save would be lost by it the two change places: "Cancel" stands on the label, and what goes on lies beside it. Only when both answers go on (which save?) they stand on the flag, each beside what it means.
When he has to do something in the headset or in his browser the label is there as well, pale, and says that ("Quit the game", in your headset): it is his turn, but not here. A way round it ("Close it for me") is a plain button on the flag,
because it is not what he should press. As long as nothing can be pressed the label is pale and flat and says why, also while the list of the copies lies over the page; when everything is up to date it is cream.

A press counts once, and never for a word that has only just come there: people go on pressing when nothing seems to happen, and the next question would be answered before anybody has read it. So a new word lies flat for 1.2 seconds, and takes
a press when its corner comes up. Each press before that makes it longer: up to 2.5 seconds where what is begun can be stopped again, and in a question until he has let go for so long (`comesNew` in `ui/main.js`). "Stop" lies where the label was,
so it takes no press for its first two seconds either, and neither does an answer that goes on, wherever it lies. With the keys there is no such pause, because nobody is on a new button without having gone there. Pulled over to the bottle the label is pressed, too. A press on the bottle begins
nothing: then the label hops, so that it is found. It hangs over the end of the sheet, so the page is 728 px long and not 700 (`FLOOR`, and `SHEET` in
`src/frame.rs`). On a low screen it lies as much higher as it takes to be in sight, but never on something that should be read before it is pressed, and "Choose one" stays at the end of the page (`low`). A question hangs slimmer there when all of it can be read like that, so that both of its buttons lie beside it and not on the names of the steps (`leavesRoom`).

The lowest line of the first page has three things more: "Your save" and "More", the yellow ends of two slips that lie under the ruler, and "Restore original game", a flag on a toothpick (as long as there is something to
go back from). Pressed, a slip comes out at the upper edge of the ruler, and it goes back there; that takes 0.2 seconds, and so it does for the list of the copies. As long as one
of these is out, whatever of the pad lies on the ruler goes under it, too. While the bun is exchanged there is no ruler, and so long only the small print of this line is there (`bare`). The slip
about the save always has the same three things on it, and says why one of them can't be done now. "Put an earlier one back" shows the copies on this PC, and one press takes one; nobody has to know a
folder. The mod is not turned off here: "Mod when alone" in its own panel lets it rest while nobody else is there (`alone` in `coop.cfg`). When the file `coop-disabled` turns all of it off, the first page says so, and "Turn it on" stands on the label; "Install again" is a link then. For a game that doesn't start with the mod there is "Restore original game".

What changes on the first page changes softly (`softly` in `ui/main.js`): it looks where everything was, lets the page be drawn, and moves each piece from there to its new place. Everything on the pad has room in
every state, so nothing on it goes by itself while somebody reads; only an answer to what he has pressed can make small words give way. What becomes of somebody without a name stands in the empty field.
"Done" brings the first page back after every work, with what the program knows already (`known`), and a look at the headset then only corrects it. The X closes the window.

"Details" lets two slips come out below the sheet: on the left the order, with every step, what came of it and how long it took; on the right a receipt with
every command that is run, and what adb answers. After a failure they come by themselves, once in each run. The window is 1000 px high from the beginning, and
the lowest 300 of them are see-through until then, because a window that changes its size flickers. On a lower screen it is as high as the free part of that, and the page
finds the room: first the air above the sheet goes out of sight, then the empty part above the bun, then the slips get shorter.

What adb is given goes through one place, `Cable::run` in `src/headset.rs`, and is said there before it is run: without the number of the headset, and of a
file on this PC only its name. A question about many files names the first two; what changes something is always shown as a whole. What is asked again and again
while something goes on is said once. Its answers are read there as the headset has said them: adb.exe ends every line as Windows does, and the made-up headsets do the same.

What stands under Details the program writes down as well, line by line and at once, in `%LOCALAPPDATA%\H3VR2 Co-op\logs`: a file for each start, the last five, up to 1 MB each (then its middle goes). When the disk doesn't take a line the next one tries again, and the file says that some are missing. "Save logs" puts these into one ZIP file with the
mod's own logs and what the headset's log says about the game. It is always there, under "More", and when something has stopped as a link beside "Details". It takes what there is, asks for no headset, and says in `about.txt` and on the last page what is
missing and why. No number of an account or a headset, no key, no address, no name of a player and none of Windows is in any of it: a line of the program's own log is looked through before it is written, everything else before it is packed, and "Copy all"
goes the same way (`invoke("clean")`). Only on the page itself he reads his own name.

On the PC it uses `%LOCALAPPDATA%\H3VR2 Co-op` (adb, the key for signing, the store's APK for the way back, the player's name, how somebody has chosen that it is drawn, what the browser in the window keeps, its own log, and in `known.json` which APK
is what, so that the one on the headset is read only once)
and `Documents\H3VR2 Co-op\Saves`. There each copy of a save has a folder with the time and the version of the game, `2026-12-26 15.43.06 (20261115D)`; those of earlier programs have only the time. `game-version.txt` in it
says the same in words, whether the game was exchanged after that, and what of the save is not in the copy. On a headset the same copy is called `2026-12-26_15.43.06_20261115D`.
Every work begins with a copy. When the newest one here has the same files, each with the same sum, and is of the same version of the game, that one is used and no other one is made (`newest_like` in `src/save.rs`): else the
list would be full of the same save. What the original game has made when it was opened once on the way back is copied, too, because it can be one from Meta's cloud. It says so in `game-version.txt` and in the list, and is
never offered as the player's own. A folder counts as a copy only when it has a file in it that this game writes, `SaveData/Profile<n>/footlong.base/*.json.gz` or one in `Vault/Objects`, `Loadouts` or `Scenes`
(`is_one`): other games have folders called SaveData, too.

The game is installed for the player's own account only. Without a word about that every account of the headset would get it (seen on a real one). An uninstall takes it from all of them, and that is said when another account has played it. The key has to stay: over an installed copy goes only one with the same signature. The program mostly lies in the downloads, where anybody
can lay something beside it. So every library that it loads, and every program of Windows that it starts, comes out of the folder of Windows (`build.rs`, `src/system.rs`).

## A newer version of itself

The program, the mod in it and the release have one version number. When the window opens, GitHub is asked once where the newest release is. In the address that it
answers with stands the version, and that is all that is read of it; the question says nothing about who asks. If that version is higher, one line beside the
program's own version says so: "0.3.0 is out", "What's new", "Update". No internet, no answer, no release, or something unexpected: nothing is to be seen of it,
and one line in the next receipt under Details says why.

Update fetches the program of that release. It counts only with our seal, and only when that names the version that was announced. It is laid beside the old one and
run once with `--version`, so that an antivirus in the way shows before anything has been changed. Then it takes the name of the old one, which goes on as
`….exe.old` until the window of the new one stands, at the same place and with everything that somebody has entered by then. When it does not come up within a minute, or
somebody stops it, the old one puts itself back. On NTFS there is hardly a moment in which nothing has the name of the program. Whatever is cut off, a whole program
starts there, and at its next start it puts away what is left. Where the program lies nothing can be written, or the program itself may not be touched because somebody else has put it there, or it was opened inside a ZIP file: then the new one goes to the downloads,
opens from there, and says so. The headset hears nothing of all this, and it never happens while something else is being done. Afterwards the new program finds the older
mod on the headset, and offers to update that.

### A release

    pwsh -NoProfile -File release.ps1 -Key my.pem

It takes the version from `Cargo.toml`, which has to be that of the mod, builds the program, and puts behind its last byte the version, a signature over everything up to there, and
a mark. The program itself (`--check`) and an implementation that knows nothing of it then look whether that holds. It uploads nothing. **A release has this one
file**, under the tag `v<version>`, and has to be published with "Set as the latest release" and never as a pre-release: every window asks for that one and for no other. So look afterwards
whether `…/releases/latest` leads to it. Where the repository is stands in one place, `repository` in `Cargo.toml`. When it is renamed later, GitHub sends the programs that are out there on to
the new name, as long as nobody takes the old one.

**The key** (ECDSA, P-256) lies on the PC of its owner only, and in no repository. The programs that are out there believe this key and nothing else: when it is lost, nobody who
has one can ever be updated again, and whoever else has it can give them any program. So its owner should keep a copy in a safe place, away from that PC.

### With a key of your own

Whoever builds a version of their own needs their own repository in `Cargo.toml` and their own key: `pwsh -NoProfile -File release.ps1 -NewKey my.pem` makes one, and says the
line that then has to stand in `src/release.rs`. After that `release.ps1 -Key my.pem`. The program goes to `dist\releases\<version>`, or into the folder that `-Out` names. Whoever does
that often can say it with variables: the head of the script names them.

### What every later version has to keep to

Every program that has ever been released looks for the newest release, judges it, and lets it take over. So these stay as they are:

- the address `<repository>/releases/latest`, which leads to `…/releases/tag/v<three numbers>`, and the file `H3VR2-Coop-Installer.exe` there, up to 100 MB;
- behind its last byte: 16 bytes with the version in ASCII, filled up with zeros; 64 bytes with the signature over the SHA-256 of everything before them, r and s; the 16 bytes `H3VR2-CO-OP-SEAL`;
- `--version` answers within a minute with a line that begins with "H3VR2 co-op installer <version>,";
- `--take-over` is the start in the place of an older one. What that hands over comes as JSON through the input: `from`, its version; `at`, where its window was;
  `in_the_downloads`; and `entered`, what stood in the page (`tellEntered` in `ui/main.js`). Each of them can be missing. Within a minute, when the window stands,
  the new one writes the line `ready` to its output. The old one ends when it has heard that, and not before. Until then it is the only one that may be open: it holds the file
  `lock` in `%LOCALAPPDATA%\H3VR2 Co-op`. So the new one does not give up because of that, but waits for the lock from its first moment on, and gets it before anybody else.

## Another version of the game

The mod is made for one build of the game, and the store hands out a later one. As long as the headset needs the right one, the page asks where it comes from: "Meta" or "a folder on
this PC". With Meta it says there what will happen, and on a slip below the bottle what that means for the account; "More about this" has the rest.
Nothing is asked of Meta before the button is pressed. While the player signs in and the game comes nobody needs the headset.
When everything is here the headset is waited for, and looked at once more, and only then comes the question (`with_files_of_this_pc` in `src/install.rs`).

**Nobody gets the game from Meta who hasn't shown the store's copy of it.** For an installation it is on the headset, or was, when one goes on that was cut off. "Create files only" asks for it first: on the headset or in a folder, with
the makers' own signature, whole, and of whatever version (`find` in `src/folder.rs`, `src/create.rs`). When it is the right version and its data are there, the files are made of it. When it is another
one, or its data are missing (the APK alone is enough), the page says so and offers to get the right one from Meta. When somebody else has signed it, when it is damaged, modded or another app, the page says that, and
nothing is fetched. A modded copy on the headset counts for the store's: that was there when it was made. And what an earlier time has begun to fetch goes on without a headset and without a folder,
as "the download": it was shown then. So it does with "Continue" when it breaks off, also before the first byte: the program knows until it is closed that he has shown the game, and what stood in his coop.cfg
(`shown` in `src/setup.rs`). What is in his folder the page looks at again whenever its window comes to the front, and after every work. The signature says that the copy is the original one. That the account owns the game Meta looks at itself.

What has come stays when somebody stops it, or when it breaks off: the page says how much is here, and the next time only the rest comes. When all of it is here nobody has to sign in.
It goes as soon as the game is on the headset, or in the folder.

`src/venture` does the fetching, with the account of the player.
The work itself does `venture-cli.exe`, the command line tool of [Venture](https://github.com/Villagers654/Venture). That is a program of its own under the
GPL, unchanged. It lies in this one as a file, as adb does, and the two share nothing but arguments, input, output and files.

- **Signing in** happens on Meta's own page, in the player's browser. Its last button opens an address that begins with `oculus:`, and that link belongs to
  Meta's app for the PC. So for as long as the page is open this program stands there in its place, and Windows starts it a second time with `--meta-link` and
  the address: that one lays the answer down for the first, and ends. Whatever happens the other app gets its link back (`src/venture/link.rs` says how). What
  stood there is noted in the registry, and remembered by the one that waits; the link lies on the disk again before the note goes; and any link of that kind
  that comes after a crash brings it back.
- **When the connection is lost** the tool waits by itself, up to nine minutes, and goes on at the byte that is here. It says nothing of that, so the program sees
  on the files that nothing comes, and tells the player.
- **How often Meta is asked** has an end in each place: one page every eight minutes at the most and only when the player wants it, for half an hour; five new
  starts of the tool, after 1, 5, 10, 15 and 15 minutes, when the connection was gone for longer than it waits, when it broke in the seconds before the first
  byte, or when Meta is out of order, and after 15 and 30 when Meta wants a pause. A start in which the tool has made all its tries counts for three, but only when
  somebody was there each time: a connection that is gone for a long time, several times in one evening, costs one of the five each time. Without internet nothing is
  started, and when it is back it goes on a minute later. Windows can be wrong about that, so after a quarter of an hour more it is tried all the same; a start that
  has reached nobody does not count. A no is asked once; only when a part of a file has come and the rest is refused one new start gets another key for the files.
  The tool is ended when it wants to ask for all the other builds, and when its log says that Meta has blocked the account or wants a pause, because it would go on
  asking.
- **Nothing of the account stays.** What the tool keeps lies in a folder of its own, and goes before anything is done with the files; after a crash at the next
  start of the program. When another program holds it, the player reads that it is still there. Under Details stands what the tool has said, without names,
  numbers, keys and what an address carries. Between two works only the files of the game stay, for two weeks (`%LOCALAPPDATA%\H3VR2 Co-op\fetch`). Whoever
  has too little room can put a junction to another drive in the place of that folder. The program makes a folder of its own there, `h3vr2-coop-fetch`, and touches nothing else. When somebody holds a file
  of the account it is emptied. A file of the game never is: on one drive the player's folder has the same file under a second name. It goes at the next start then.
- **The PC does not fall asleep** while a file is on its way.

`Venture::get` in `src/venture/mod.rs` does all of it, with the two steps `sign-in` and `fetch`, and speaks to the page like every other work: the page in the
browser and a pause that Meta wants are a `wait`. What is going on in a step comes as the text of a `part`, "1.1 of 2.5 GB, goes on at 21:45" or ", waiting for the internet", and no bar
goes back. With it comes `percent`, how much of the game is here, counted from the same bytes as that text; the page puts it into the line below the title. It goes back only when a file that has come is not the right one: then the text says "0.1 of 2.5 GB, once more". A step that is told once more while it goes on has only got another name: "Checking the files on this PC", and it turns out that somebody has to sign in after all. When an answer has come, the window comes to the front. In a program with the pretend headset Meta is pretended, too: `invoke("pretend", { what: "meta pause" })`
and the others of `STATES` in `src/pretend/meta.rs` say what will be the matter, and "came 0.55" that so much of the game has come at an earlier time. All of it stands behind the feature `venture`: `--no-default-features` builds a program without the tool, and
without a word of it: the page then offers the folder only.

## Building

Windows, Rust (1.100 was used here), and these files in `assets`. `build.rs` compares each of them and says what is missing. A finished program has all of
them in it, and writes them there: `H3VR2-Coop-Installer.exe --unpack assets`.

| Files | From |
|---|---|
| `adb.exe`, `AdbWinApi.dll`, `AdbWinUsbApi.dll`, `NOTICE.txt` | Android SDK Platform-Tools 37.0.3, from Google (`winget install Google.PlatformTools` has them, too) |
| `libmain.so` | [LibMainLoader](https://github.com/sc2ad/LibMainLoader), release v0.2.0 |
| `libsl2.so` | [scotland2](https://github.com/sc2ad/scotland2), release v0.1.7 |
| `venture-cli.exe` | Venture's `main` at `ed341cc1`, after 0.3.3, built by `venture/build.ps1`. `build.rs` takes it only together with the `venture/README.md` that names it, and for a program that goes out only when `THIRD-PARTY.txt` says where the source of exactly this one is. **Whoever hands on a program with this in it has to hand on the source of the tool as well** (GPL 3, section 6): `venture/README.md` |

The licences come out of the repository of the mod, around this folder, and so does the mod itself, as its `build.ps1` has made it. That needs lists out of the game that are not in the repository.
Without them take the library out of a finished program: `--unpack` writes it into `assets` as well, and `build.rs` takes it there when it is there. If the
repository of the mod is somewhere else, the variable `H3VR2_COOP` says where. It can name several folders, with `;` between them: of each file the first one that has it counts.
The folder `venture` is looked for there as well when it is not in this one.

    cargo build --release                 target\release\H3VR2-Coop-Installer.exe
    pwsh -NoProfile -File build.ps1       the same as it goes out, in dist

The version is that of the mod in it. `--version` says both, and `--check` looks at everything that the program carries, and at its seal when it has one. None of these
looks for a headset or asks anybody.

## Testing

    cargo test

No headset, no adb, no internet and nothing of the game is needed. Whole installations run on a headset in memory (`src/pretend`), which answers as a real one
does and writes down whatever should never happen. Its cable is pulled at every single call of every flow: before it, in the middle of it, after it, without a
word. Then the same button is pressed again, also after the game has been opened, or at another PC. It takes about a quarter of an hour.

Twelve tests need something that is not in this repository and are left out. With `-- --include-ignored` they run, too:

- `STORE_APK`: the game's own APK of build 200522. With `MODDED_APK` the modded copy goes there, so that Google's `apksigner` can look at it, too.
- `MOD_READS`: the mod's own reader of names and settings, compiled for the PC. Both of ours have to say the same as it, `name_shapes` too, and the mod has to draw a name as the field has shown it. When the mod has other rules by now, `MOD_SPEAKS=1` with it writes its answers into
  `src/tests/names.txt` anew.
- `TAILSCALE_APK` and `TAILSCALE_VERSION`: a real app of Tailscale, which is only read. Another test asks Tailscale's server which one is the newest.
- `REAL_LOGS`: a folder with logs of a headset, in which no number of an account may be left, or with the mod's own files (`real_logs_of_the_mod`), in which no name of a player may be. Only counts are printed.
- `STORE_FILES` and `LATER_FILES`: a folder with the store's own files of the version that the mod needs, and one with those of a later version.
- `SAVES`: a folder with copies of real saves, as the program makes them. They are only read.
- `SH`: a real shell, such as `C:\Program Files\Git\bin\sh.exe`. A whole installation and the way back go through it, with a folder for a headset.
- A real headset on the cable, for `real_headset`. It is only read, with the program's own code: `cargo test real_headset -- --ignored --nocapture` says what it understands, and prints the answers
  that nobody has compared yet.

**What the made-up headset knows, and from where.** Seen on a Quest 3: that adb.exe ends its lines as Windows does; that adb breaks off in the middle of a folder at a file that it may not read, and leaves an
empty one; whose the game's folders are, and what becomes of files in a folder without the bit for the group; that an installation without `--user` is one for every account; and that the program has gone through
an installation, an older version and the way back on it, so the words with which `pm`, `find`, `ls`, `stat`, `sha256sum`, `df`, `cp`, `mv`, `rm`, `pidof`, `dumpsys` and `appops` answer are understood. **Not compared with a real one:** `pm install --user 0`;
`find … -exec chmod 2777 {} +`, and whether the bit stays; the words of `find` and `sha256sum` for what they may not read; the line of an account in `dumpsys package` as a whole; what
`pm install` says to an older APK over a newer game (one of the two answers that are expected has come, nobody has written down which); names with blanks and letters such as ş in the vault, through adb.exe and back; the rights
that things outside of `Android/data` have; and "Save logs". `src/tests/after_his_try.rs` tells what has been seen.

The part that fetches the game from Meta has a made-up Meta in memory as well (`src/pretend/meta.rs`), in which half an hour takes no time. `src/tests/from_meta.rs` tells
what can go wrong there, and `src/tests/older_version_meta.rs` the whole way, from the button until the game is on the headset. What only Windows can
show runs outside of that: a real link in the registry, with a made-up name, and the tool itself against a server on this PC. **Nobody asks Meta for a test:** the
build of the tool for that finds no other server, and the one in this program is only told to stay offline.

    cargo test --no-run
    pwsh -NoProfile -File tests\unpackaged.ps1 the_link::
    pwsh -NoProfile -File tests\unpackaged.ps1 real_tool::the_ -Set "VENTURE_CLI_TEST=...\venture-cli-test.exe,VENTURE_TESTS=...\venture\tests"

One after the other, and none of them while somebody tries the real thing on this PC: they refuse it then. All of `real_tool` takes more than an hour, so it goes
in parts: `real_tool::the_`, `real_tool::meta_` and so on (`-Minutes` says how long one may take, nine if nothing is said). In `real_tool::long_` the tool waits as long as it does for a player: that part takes about 50 minutes and needs `-Minutes 90`. `venture/tests` says how that build is made. With `INSTALLER=<a program with the feature "pretend">` Windows starts that one when the link is opened, and with
`GAME_FILES=<the game's own two files>` they go the whole way once.

The window can be tried by hand on the same headset. A list above the sheet pulls its cable, opens the game, and brings it into any state. The second line
clicks and types its way through fifty stories, beside the screen, and takes a picture of every state. It needs Node 22 and PowerShell 7. Two stories are only told
when they are named: `cost` measures what the window costs the processor, and `last-version` is about whoever has the last version. `LAST_MOD` is the library of the mod of
that version, which `--unpack` writes out of its program, and `LAST_PROGRAM` that program itself, built with `--features pretend`: it finds the new one, and hands over to it. In most of them the animations are stopped, because that is quicker; `H3VR2_COOP_STILL` and `H3VR2_COOP_AGAIN`
(`src/pretend/window.rs`) say that he has stopped them earlier, and that he opens the program once more at the same PC.

In the stories `update…` the program really exchanges itself, over and over: copies of it with the seal of a key that is made for that, and a GitHub that exists only on this PC
(`tests/github.mjs`). For that a program with the pretend headset can be told where GitHub is and which key counts, and takes the version of its seal for its own
(`src/pretend/window.rs`). It never asks the real GitHub. `TIMES=50` cuts an update off so many times, and with `PATIENCE=1` two programs come along that never say a word.

    cargo run --features pretend
    node tests/window.mjs target/debug/H3VR2-Coop-Installer.exe <folder for pictures>

**A program that is built without `--features pretend` talks to the real headset on the cable.**

## Between the page and the program

    invoke("start")                         -> { version, name, target, before, needs, venture, moves }. name: what was typed the last time, or "". before: null, or what an earlier
                                               version has handed over to this one: { from, at, entered, in_the_downloads }. needs: the version of the game that the mod
                                               needs, "20261115D". venture: null when this program can't fetch it from Meta, or the version of the tool with which it does.
                                               moves: false when he has stopped the animations of the window
    invoke("moves", { on })                 he has stopped them, or wants to see them again: that is kept
    invoke("look")                          -> Seen. The page asks every 2 seconds while nothing runs; the first look at a headset takes some seconds
    listen("reading")                       { part, text }: how far that first look is ("Reading the game, 40 of 106 MB"). Over a slow cable it takes a minute
    invoke("known")                         -> Seen or null, at once and without asking the headset: what the last look has seen, or what the last work has left there. It is there before the
                                               work says that it has ended, whatever has come of it; so the first page can stand at once, and "look" after it corrects it. null: nobody
                                               knows it, and only "look" can say it
    invoke("clean", { text })               -> the same text without his name and what else belongs to him: for what he copies out of the window
    invoke("copies")                        -> [Copy, ...]: the copies of the save on this PC, the newest first
    invoke("copy_in", { folder })           -> { copy: Copy | null, says }: which copy is meant with a folder that somebody has shown. It can be the copy, SaveData or Vault in it, a profile, or a
                                               folder above that has only one. says: one sentence when it is none of these
    invoke("judge_name", { name, typed, chosen }) -> { is: "none" | "fits" | "long", shapes, lang, chosen, chosen_before, sides, next }. shapes: how the Chinese signs in it are drawn for the others,
                                               "japan" | "korea" | "china" | "taiwan" | "hongkong", and lang the same as a language for the page, "ja". chosen: what somebody has chosen by
                                               hand, one of these words or null; it comes back as null when it holds no longer. chosen_before: what is shown has been chosen for this name an
                                               earlier time; it is the choice as soon as somebody types on. sides: between what can be chosen on this PC, with what is shown, and what the name has without him, among them;
                                               and next: what comes after that. Without such a sign all of these are null, and sides is empty. The page asks for each letter, and as often as for "look": the
                                               languages of the PC and the headset can be other ones meanwhile
    invoke("look_in", { folder, target, exact }) -> { fits, is_shown, says }: is the game in this folder? It can also be a file in it, or stand in quotes. exact: true asks for the
                                               version that the mod needs and no other one, for what goes onto the headset. is_shown, for the files only: it doesn't fit, but it is the store's copy
    invoke("pick", { title, into, saves })  -> a folder or null; into: true gives a folder of the program's own inside it; saves: true begins where the copies
                                               of the save are
    invoke("begin", { job })                -> null, or what is wrong
    invoke("answer", { yes }), invoke("stop")
    invoke("entered", { all })              what stands in the page while the program gets a newer version of itself: said again whenever it changes. The new one gets it
    invoke("open", { what })                "saves", "result", "licences", "developer-mode", "releases", "venture", "news": the page of the newest release, or of this one
    invoke("window", { what })              "ready": the page has painted itself, and the window is shown (without a word after 2 seconds); "minimise"; "close";
                                            "whole": something has come out at the lower end of the page. If that is not on the screen, the window goes up
    invoke("outline", { boxes })            [[x, y, width, height], ...] in px of what is seen of the page: only there a click arrives
    listen("closing"), invoke("leave")      somebody closes the window while something runs: the page asks, with the text that comes along (what becomes of the game, of the save, and of
                                            what has been fetched: `if_he_leaves` in src/job.rs), and leave stops the work and closes it

    Seen = { headset: "none" | "asks" | "silent" | "several" | "there", says, model, game: "missing" | "store" | "modded" | "unfinished" | "foreign",
             build, known, mod: null | { version, current, newer, off }, name, shapes, tailscale: null | { title, text, version }, save_waits, save_to_come,
             older: null | { text, loses, save }, closed, no_data, fetched: null | { text, all } }
    Copy = { folder, when: "26 Dec 2026, 15:43", from: "from version 20261221A" | "version not known", files, fit: "fits" | "loses" | "later" | "", says, before, of_a_new_game,
             missing }
    job  = { what: "install" | "files" | "restore" | "save-back" | "save-from-pc" | "copy-save" | "logs" | "off" | "on" | "update",
             name, typed, chosen, tailscale, folder, meta, goes_on, target }

`Copy`: `folder` is what the job `"save-from-pc"` wants. `when` is the name of the folder when that doesn't begin with a time. `says` is `fit` in words: "Fits your game.", "From a newer version: things that only that one has are
not shown here.", "Goes with the newest version: go back to the original game for it."; both are empty as long as nobody knows the game on the headset. `before`: the save as it was before the last exchange of the
game. `of_a_new_game`: what the original game had when it had been opened once, before the save of the player went back into it. `missing`: names of what is not in it, for people, or "".

`typed` in the job: the name was written into the field since the window opened, and an empty one means that nobody wants a name any more. Otherwise the one in the game stays, or if
there is none, the one of the last time counts. `chosen` in the job is that of `judge_name`, and `shapes` in Seen what `coop.cfg` on the headset says, or null. `tailscale` in Seen is the box for it, with its words; null: there is nothing to offer. It belongs to `"install"` only. `target` is a folder beside the
program, or in the downloads when nothing can be written there or OneDrive keeps that folder.

`save_to_come` in Seen: the mod puts the save into the game at the first start after an installation, and until then there is none in it. "Copy it to this PC" says that then.
`closed`: the game is the store's, and something of the save in it can't be copied, so an exchange deletes that. Then the page doesn't say that the save stays, but that he is asked before. It is looked at once for each installation, and again after a work.

`older` in Seen: the headset needs the version that the mod is made for, and that does not lie ready there. `text` says so, in the place of what the page says when nobody has tried a version. It can be there with "store", "modded" and "unfinished".
When the game is "missing" there is nothing to press: he has to buy it and to install it first (or another account has it, which `says` says). Only what was begun here goes on without a game, and then it is "unfinished". As long as it is there the page asks where that version comes from, and the job `"install"` has the answer: `folder`,
a folder with it, or `meta: true`, somebody fetches it. `loses` says what of the save is certainly lost, without reading it, and `save` what stays, in the place of "Your save and settings stay."; both are empty when there is none, or when nothing has to be said. Without either the store's copy is modded as it is, after a question; but not when something was cut off. Without `older` both are ignored. The steps before all others are `find` for a
folder, and `sign-in` and `fetch` for Meta. For `"files"` they mean something else: `folder` is where the game is shown, and without it that is the headset. `meta: true`: the player has read that the right version comes
from Meta when what is shown is only the store's copy of another one, or has no data; without it the work ends with a sentence then. `goes_on: true`, with `meta`: nothing is shown, and what an earlier time has begun to fetch,
or was about to, goes on; `folder` says nothing then.
`no_data` in Seen: the headset has the right version without its data, so no files can be made of it.

`fetched` in Seen: how much of that version an earlier time has brought onto this PC, "1.4 of 2.5 GB are on this PC already.", or "". `all`: it is whole, and whatever the job `"install"` says about where
it comes from, that is taken. It has nothing to do with the headset, so it is there without one as well. null: this program can't fetch anything.

`"install"` is the button for all of it: install, update, install again, and continue whatever was cut off, also a way back. With `mod.newer` it would put an
older mod on the headset: `says` says so, and the work asks. The only other thing that `says` says of a "modded" game is that its data are gone: then the mod alone is of no use, and there is nothing to press but "Restore original game". `"copy-save"` copies the save to this PC, also in the state `"foreign"`, in which nothing else is
done. `"logs"` needs no headset, and takes what there is. `"save-from-pc"` puts a copy back; `folder` is that copy, or any folder for which `copy_in` finds one. `"off"` turns the mod off; the page has no button for that. What the work tells comes as the event `said`; its kinds are the enum `Event` in
`src/report.rs`. A `line` is for the receipt: its mark is "plain", "good", "careful", or "run" for a command that is run next; what adb answers is a plain one that
begins with "adb: ". `news` says that a newer version of the program is out; it comes at any time, once. The job `"update"` has no plan: the page shows its two steps, `get` and
`opens`, in that line, and from `opens` on nothing can be entered. When it goes well it never ends: the window goes. The page itself writes there when a step begins and ends, what is asked, and how it has ended. In `ask` the text has a line for each paragraph, and `losses` says which of them say what he loses, `{ line, whole }`: the page
writes these in red capitals, and one about a whole save as the largest thing in the window (`findsRoom` in `ui/main.js`: as large as there is room, so that nothing of a question needs a bar). All of them stand in one block, and once below it how he keeps
it; what he does not lose stands below that (`Losses` in `src/question.rs`). Without a loss `losses` is not there, and nothing is large. The tick counts for `yes`, and with `both` for `no` as well, because then both go on. When it asks which
save somebody wants, `saves` has the two of them, that of `yes` first: { when: "26 Dec 2026, 15:43" | "In the game now", from, files, says }; else it is not there. A `wait` can come again with other words, without `on` between the two: he has done
the first thing, and this is what is next. `again` in `failed`: the same button once more
can help. In `stopped`: the game is away or not ready, and the same button finishes that. Both times "Continue" stands on the label, and where the program says "try again" a flag says
"press Continue". What `look` says has no button: there the program says that it goes on by itself.

## Licence

What is ours is under the [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0): the file `LICENSE` of the repository
around this folder. What others have made keeps its own licence. The program carries all of them; "Licences" at the bottom of the window opens the list.
