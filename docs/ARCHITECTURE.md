# Architecture

One native library, loaded by Scotland2 into the game. What players see is in `COOP-RULES.md`; this file says how the code is cut and why.

"Map 05, 7.5" or `maps/07, 4.1`, in these files and in comments, points to private notes about how the game works, and paths below `../local` lead to those notes, to the owner's copy of the game or to the lab. The lab is a program that runs the game's own code on a PC; its tests (`lab/...` in these files and in comments) are private like the program itself. None of that is part of the public repository; what the code makes of it stands here. "The old mod" was a private forerunner of this one, which is not here either.

```
src/mod      entry points, frame, settings, panel glue, crash journal
src/game     features: scene, run, items, bodies, mirror, map, enemies, led, combat, world, sound, ranges, scores, panel
src/rep      registry: entities, owners, state, streams, events          (REP-LAYER.md)
src/net      sessions over UDP                                            (NET-LAYER.md)
src/il2      typed access to the game's code, hooks, guards               (IL2-LAYER.md)
src/base     math, bytes, hash, log, letters
```
A layer knows only the layers below it. Features do not call each other's internals; what they share is in small headers named below.

## The three ideas

**1. The registry is the truth, the scene is a picture of it.** A feature never thinks "player 2 has thrown the gun, so I do X". It asks: what does the registry say about this entity, what stands in my scene, and what is the smallest step from here to there? Late join, a lost packet, a refused grab, a scene that loads slowly and a bug that we have not found all end in the same place: the next look repairs the difference. Callbacks and hooks only say "look again".

**2. One machine simulates a thing, the others show it.** The owner runs the game's own code and physics. Everybody else has a representation without a will: a body whose brain is off, an item on rails, a picture of a gun. Nothing is simulated twice.

**3. Few mechanisms, used everywhere.** One kind of picture for everything that somebody else holds, player or enemy. One kind of passive sosig for remote players and for enemies. One way to show a shot, whoever fired. One way to find, claim and rebuild an item. A mechanism that is used all the time is one that works.

## Observing instead of hooking
What the local player did is read from the game's state once per frame (what do the hands hold, is this door open, does this object still exist), not collected from events. The game's chains of nested calls end within a frame, so the end of a frame is always a consistent state. Hooks are for three things only: to **stop** something that must not happen here, to catch something that leaves **no state** behind (a shot, a hit, a sound), and to **answer** a question of the game differently (difficulty, a flag of the host).

## A frame
| Phase | When | What |
|---|---|---|
| `receive` | before the game's scripts of this frame, or as early as the loop allows | packets → registry → callbacks mark things |
| `update` | same place | reconcile within the time budget, poses of remote things for this frame |
| `fixed` | each physics step | bodies on rails that must push or be pushed |
| `late` | after the last `LateUpdate` (hands are drawn, parts have moved) | read the local player, his hands and items; write streams and state |
| `send` | right after `late` | registry → packets |

Work that creates objects is done one piece at a time, nearest first, at most about 2 ms per frame (more behind a loading screen). The network needs no thread: a peer may be silent for a minute before it is lost.

## Entities
| Kind | Owner | `info` | Shown by |
|---|---|---|---|
| Player | that player | - (his name: the session's list) | bodies |
| Item | who holds it or held it last; the host for the world's | item definition | items |
| Enemy | host | profile, prefab, seed | enemies |
| Drone | host | item definition | enemies |
| Prop | host | stable key of a door, lock, fuse, breakable … | world |
| Run | host | - | run |

The *world* of the registry is one scene visit of the host. Its description is all a client needs to get there: scene, how the player state is carried over, and for a facility run the resolved run (seed, levels with their seeds, loadout, flags, difficulty).

An entity id never leaves its world. References between machines are entity ids, table indices of game content (sorted reference ids of what comes with the game itself, compared by hash when joining; what somebody has out of another pack has no index) or stable keys; never pointers, instance ids or names of runtime objects.

## Items in short (ITEMS.md)
| Where the item is | On the owner's machine | On the others |
|---|---|---|
| in a hand | the game's object, simulated | the real object parked (inactive), a **ghost** follows the stream |
| in a player's slot | the game's object, inactive in its pocket | parked, ghost at the body |
| free | the game's object, simulated, usually asleep | the real object **on rails** (kinematic, follows the stream) |
| in a bag, stash, tube, closet | private: no entity | nothing |
| part of a bigger thing (magazine in a gun, sight on a rail) | part of the game's compound | part of the same representation |

- A **ghost** has transforms and renderers only. It is made from the item's prefab, and the owner streams the difference between his live object and the prefab: moved nodes, switched renderers, changed meshes and materials, visible rounds. No code per weapon.
- The **real object** is made with the game's own save format plus a small block for what the format forgets. It is replaced, never patched.
- Taking something: my game grabs it, at the end of the frame I claim it. The host says yes, or my hand opens and the item goes back to where the registry has it.
- Things a player can take out of another player's hand or holster carry an invisible handle that the game's own hover and grab understand.

## Bodies in short (BODIES.md)
A passive sosig (no brain, no legs, no AI registration, cannot die by itself) with clothes, wounds, cut limbs, blood and ragdoll. Two drivers: a player (head and hands, bent like the game bends the mirror figure) and an enemy (link poses from the host). What it holds are ghosts. Local bullets and blades hit it as they hit any sosig; the hit is caught and sent to the owner instead of being applied here.

## Combat in short (COMBAT.md)
The attacker's machine finds the hit, the target's owner applies it with the game's own damage code, and what it did comes back as state. A shot is an event with the finished numbers of each projectile; the others show it with a projectile that hurts only their own player, and only if an enemy or the world fired it.

## World in short (WORLD.md)
Props exist on every machine because every machine builds the same level. They get a key from room, class and order. A prop becomes an entity when it first differs from its initial state. A player's machine changes its own prop at once and tells the host; the host does the same with his and publishes the state; whoever differs, follows.

## What runs only where it belongs
On a client these are switched off at their source while a session is on: enemy and loot spawning, alarms (forwarded to the host), automatic door closing, scene changes, saving a run in progress (what a player carries is saved for him all the same: SCENES.md, 9). Personal machines (vending, ATM, recycler, loot tube, the scanners of the stores, closet) run on the machine of the player who uses them and touch only items he owns; of the vending machine the open app, lid and tray are the same for all, and what it and its recycler take and give in a level is one stock (WORLD.md, 6), and what the merchants of the hub sell is the host's, for all who have found them (WORLD.md, 7).

## When something goes wrong
- Every managed exception and every missing name becomes an `il2::Error`, caught at the edge of the feature. One entity that fails is set aside and tried again later with growing pauses; a feature that fails again and again switches itself off and the panel says so. The others go on.
- What cannot be caught (a crash in native code) is written down before it happens: the journal knows which feature was doing what. After such a start the feature stays off and the panel offers to switch it on again; after a good evening it stays on once (MOD.md, 7). When one is off, everybody in the game reads what is not shared.
- Host and client compare a digest of the registry and, after generation, of the level. A difference is logged and repaired from the host.
- When a session ends everything borrowed is given back. Without one the hooks let the game do what it wants; what still changes something then is his own body, the mirror and a few repairs, and whoever plays alone can put all of it to sleep.

## Alone
Whoever plays alone and has switched the mod off for that has the plain game, to the last field. No feature has to do anything for it: every hook, delegate, frame and job goes through `guard()`, and there is **one bolt** (`il2/guard.hpp`). While it is shut `Feature::on()` is no for everybody but five: the mod itself, the network, the panel, the local player (he is only read) and the scores (the gate, and what he reads about it). A test holds that list, and the hooks of the five, letter by letter (`lab/mod`).
- **When** is decided in `mod/rest.*`, without the game: asleep only alone; at once where nobody else has been, else from the next scene on; woken first by every session. In the start screen it stays awake while a run waits that its player has hosted (SCENES.md, 9), or nobody would hear that it goes on, and shows him nothing of itself there; and so it does from "Go on" in the panel until he is in that level. What comes behind the start screen begins asleep all the same, unless that run goes on. The same rule knows whether a scene is **clean**: alone and asleep since before it began.
- **Falling asleep** is what a feature knows from being switched off: `scene_leaving()`. Then the bolt is shut. Three calls of `mod::Module` are only for who borrows something beyond a scene, or needs the beginning of one: `can_rest()` (may I stop now?), `rest()` (give back what other times later frames give back: a loaded prefab, a number in the save, the run of a host) and `watch()` (look at a new scene while asleep; reading only). Waking up is `scene_ready()`, as for a feature that is switched on in the middle of a game.
- **A question** to a sleeping feature is answered (`Modules::ask`): it may only read then.
- **What he reads about it** is a feature like others, `game/scores` (MOD.md, 9), but awake always: also somebody who plays without the mod has had days that count no more. Before he goes in it asks the same rule that answers at the gate, and what it has said is kept (`Rest::goes_in()`), so the two never say different things. It decides nothing about a score.
- **Scores** leave the game through one function, and there stands one hook, which belongs to no feature (`mod/score_gate.*`): no, unless the scene is clean. If it cannot be put in, the mod sleeps whenever he is alone, and nobody can host or join; the same in another version of the game than the one the mod is made for (`kGameVersion`), where half of it would do something else. What has to be known beyond that, the days and the clean totals, is in `mod/score_book.*`. Beside the gate stands the hook that lets a further run of a day bring no experience (before `FacilityScoreboard.Start`), because that holds as well for whoever plays such a day alone at home. A feature that lets somebody play today's level once more with others says `app::use_day()` and `app::end_day()` when he goes in; one that would wake the mod or bring somebody in asks `app::attempt()` first.

## Rules between features
- An object of the game is ours to change only when the mod has made it or it is on rails. To write to another one is a bug.
- `game/applying.hpp`: a scope guard "the mod is doing this". Observers and hooks ignore what happens inside; statistics and quests do not count it.
- `game/content.hpp`: reference id ↔ index ↔ definition.
- `game/letters/letters.hpp`: every text with a name in it is written with this.
- `game/local_player.hpp`: the local player, his hands, head and what they hold, read once per frame.
- `game/ghost/ghost.hpp`: make, drive and dispose of ghosts.
- `game/puppet/puppet.hpp`: the passive sosig.

## Whole evenings (`lab/evening`)
Every feature has suites of its own, with made-up friends at the other end. `lab/evening` looks for what is wrong between the features: up to four whole headsets in one program, each with the game's own code, content, scripts and physics and the finished library with everything switched on, and a network of memory between them.

- **Players** (`deeds`, `panel`, `party`): what a player does is done with his hands, where a player would do it: he bends down for what lies on the floor, holds the card into the slot, opens the menu on his wrist and presses what stands there. Only where the lab has no way for a hand the function of the game behind it is called.
- **The watch** (`watch`): after every frame of all machines it compares them. It asks the scene and the game as well as the mod (`machine`, a small library beside the mod in `guest_probe`), so that the mod is not compared with itself. Its rules: the session and who is in it, the same world, each shared thing seen once, live at one and where it is, nothing that only one knows, enemies with the same limbs in the same place, doors, buttons, slots, fuse boxes, ammunition terminals and alarms in the same state, the same meat, metal and mustard in the vending machines of a level, the same rooms and halls open on the map, every player shown where he is with one body and two hands, the same speed of time, no sound that the game has for one's own ears only but from what makes it for one's own player, no line in a log and no exception that nobody can explain. A finding needs a duration, because a message takes its time.
- **What the game does by itself** (`stories_alone`): what is in the list of explained lines and exceptions (`known`) has been seen in a story without the mod, and stands there with that story.
- **What everybody owns** (`owned`) is read from his own save: on him, in his tube, in his stash, his money. The end of a story is judged by it.
- **The game's books** (`stories_events`, `stories_records`): every event that feeds score, statistics, quests and shops has to arrive on the machine of the one who has done the deed, as often as alone, and nowhere else. The same deeds are played without the mod first, in the same story, and are the measure.
- **What one hears** (`ears`, `stories_ears`, `stories_ears_all`): every sound that begins on a machine, where, how far from the ears, how loud by the distance, and who has started it. What a friend's game lets him hear of his deeds is the measure of what I have to hear of them.
- **Births** (`births`, `stories_births`): how a player comes out of a tube, frame by frame, for himself (the colour over his eyes, his fall, sound and spray) and for whoever looks on (the body, its hands and things, sound and spray, what can hit it). `Births::judge` holds each of them against what the game does with an enemy.
- **Mistakes on purpose** (`checks`): every rule is made to fail once. The switches of `base/mutation.hpp` do the same with the mod: `COOP_MUT=name` with a library built for it.
- **By chance** (`chance`): everybody does what the dice say; the seed is printed and gives the same evening again: `SEED=17 MINUTES=5 PLAYERS=3`. The game's own dice begin alike in every play of a story, so what is green is green for one kind of luck; `LUCK=3` from outside gives any story another one. The same program with the same dice takes the same course again, as good as always: a story that is red stays red until it, the mod or the dice change, so play it with other dice before you call it bad luck.
- **One beginning for many** (`start`): stories with the same players begin where those stand in their hubs, in a copy of a program that has come so far once. A story that goes on to the first level, the stock level or a stage before anything else says so to its party, `Party p({"Anna", "Ben"}, {.beginning = in_the_first_level()})`, and begins there. `START=anew` plays it from the very beginning; the result is the same. **Before its players begin a story changes nothing global**, no variable of a file and no `static` in a function: it would be so for every story that begins there. The program looks, says `NOTE` and which, and plays such a story from the very beginning (`start.hpp`).

`lab/run.ps1 -Suite evening [-Filter <part of a name>]`. A story takes some seconds to three minutes, the long ones of the bunkers more, and some 2.5 GB for two headsets. It cannot show what is not in the lab: pictures and sound themselves, the times of the headset, a real Wi-Fi, and hands that shake.
