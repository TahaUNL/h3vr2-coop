# Sound

What a player does is heard by everybody, once, from the place where it is seen, as the game lets it sound when somebody else does it: weaker and duller with distance and walls. What it plays for one's own ears only, nobody else hears (section 4). Facts, tables and calls: maps 10 and 10b. This file decides.

Files: `game/sound/*` (decisions, without the game), `game/sound/glue/*` (the game), table generator `tools/sounds/*`.

## 1. One gate
Every sound of the game goes through `Audio.PlaySound(EventReference, SoundParams)`. One hook there decides for each: **play**, **play and tell the others**, or **swallow** (return null, which the game allows everywhere). Nothing is ever delayed or changed for the player who makes it.

Most sounds must not be told: doors, explosions, impacts, shots, tubes and enemies' guns make theirs on every machine when their state or event is shown there. So the sound itself says what it is, by a table over the 571 events of the content (`tools/sounds` makes it from `10-sounds.tsv` into `src/gen/`, never into the repository). What each field of the content plays is decided in `tools/sounds/roles.txt`; an event has the letters of all fields that use it.

| Letter | What | Told? |
|---|---|---|
| **R** | a player or his thing does something | yes |
| **B** | a weapon meets a body: mine an enemy or a friend, an enemy's me | yes, by the machine whose game makes it; no other game does |
| **C** | two things collide | yes, section 2 |
| **H** | an enemy where his thinking runs: voice, reloading, what drones say, their engines | by the host |
| **M** | something of the level that the game makes only where somebody works it: buttons, a card that is pushed in, and the machines that everybody has for himself (ATM, ammunition terminal, the scanners of the stores, stash, own tube) or works alone although all see what comes of it (the screen of a vending machine). Its lid and tray move on every machine by themselves, and each makes their sound for its own player (`Quiet`). So does the shutter of a stash: what sounds there counts as a thing of the level (`origins::of`), so the shutter, whose event is also that of doors (W), is played and no more, and the page that comes on (M alone) is told | yes, from its place in the world |
| **W** | something of the level | no |
| **E** | an enemy's body, made by his picture too | no |
| **S I X** | shot, impact, blast | no: they belong to the shot, the bullet, the blast (COMBAT.md) |
| **L** | menus, music, lessons | no |

Two sounds of a player are not told although he makes them, his pain and his death (letter L): they are for his own ears, and how he cries is told in another way (section 5b).

Told does not mean that it sounds the same there. For what only its maker was to hear, the machine that is told of it plays something else, or nothing (section 4).

An event with several letters is decided by the thing it comes from. That thing is found by walking up from the `Transform` in the parameters: my own rig, an item, an enemy, the body of another player, a machine that one player works, a thing of the level, something that nobody knows, no object at all. For each of these `gate.cpp` has a short list of letters in the order in which they count. In words:

- My rig: L → play (my menus), R → tell, also inside the `applying` scope: when the mod puts something into my hand or takes it out, it is still my hand that grips.
- An item that is mine, or in my hand, holster or bag: R, H → tell. (H: the host owns what enemies hold.)
- An item of somebody else, which lies here on rails while its scripts run: R → swallow. Its owner tells.
- An item that nobody else sees (my stash): play, but R → ask what is near: what comes out of my bag makes its sound a moment before my hand has it.
- An item that the mod has built or moved less than 0.3 s ago (`items::settling`): R → swallow. Its bolt is only finding its place.
- An enemy on the host: B, H → tell. His picture on a client: B → tell, H → swallow. Somebody one can talk to is a real one on every machine: H, R → play and no more, unless he cries out; then he is like every enemy.
- A machine that one player works: M, R → tell. Another thing of the level: W, L → play, M, R → tell (R: my hand takes something out of a crate or a shelf). A tube that an enemy comes out of and a grinder that he goes into run at the host only, the others are just shown the result: H → tell there. In the hub everybody's own tube works, so there it is played and no more.
- People, goods and scanners that only this machine has: play, and no more.
- No object, or one that nobody knows: S, I, L, E → play, X too when there is an object (explosions always give theirs); B, M → tell; W → play; R → ask what is near. The game gives only a place for parts of grenades, folding stocks and a few others: something of mine within 0.4 m or my hand within 0.6 m → tell; else something of somebody else within 0.4 m → swallow; else play. Mine comes first: nobody may lose the sound of what he does because a friend's thing lies beside it.
- A sound with only a place that comes from a screen, a tube or a grinder: the glue knows which one, because the game makes it inside a function that is hooked for this (section 6a).
- Inside `sound::Quiet`: play, tell nobody.
- Inside the `applying` scope somebody else has done it and tells it: what would be told is swallowed, everything else is played. One exception: what the host's enemies say to a hit of a client is heard from the host only, so it is told.
- An event that is not in the table is told with its full identifier when it comes from my rig or my item.
- A long sound with H from an object that nobody knows, at the host: a drone hums from its first frame, and gets its entity a moment later. It is asked again with every tick for 3 s, and told as soon as it is known.

## 2. Collisions
They reach the gate without their object. Hook `ObjectImpacts.QueueObjectImpactSound`: there both colliders are still known. Not mine, or still settling → do not queue. Mine → queue and remember the place; the gate recognises it by the exact position in the same frame.
**Things without an entity (spent cases, splinters) are not told**: every machine has its own. The case that a ghost throws out is only a picture, which clinks by itself (ITEMS.md, 3): it goes into the game's own list of collisions without a collider, and what has none is heard on its machine alone.
When my thing hits a thing of somebody else both owners can hear a collision. The message names both; the same two within 0.4 s from another machine are the same collision, and whoever has heard it already leaves the second one out.

## 3. On the wire
**Short ones**: one loose event `kSound` for all sounds of a frame, about no entity, because an event about something that has ended would be dropped. Each sound: number of the event in the table, entity and part it comes from, **always the place too** (whole centimetres), the values that the game gives it by name (loudness and pitch in 8 bits, states in 3), whether walls dampen it, the key of a spoken line and whether it is urgent, for collisions intensity, strength, surface and the other thing, of a scanner the number of its store. 11 bytes for a click, 4 for each further one of the same thing in the same frame.
So it does not matter when a thing ends with its sound (box, capsule, grenade): the place is there.

**Long ones** (air horn, scanner, box being torn, speech, engines of drones; table column `held`): ordered event `kLongSound` with a number that the sender counts. He says
- *goes*, with everything about it, when it begins, again every 5 s while it goes on, and to each player who enters the world. What was going on before anybody listened (the host opens his game while a drone flies) is looked up in the game's own lists when the world opens;
- *turned*, when the game changes a value of it (hook on `EventInstance.setParameterByName`; without it a box tears at one loudness and a shelf ends without its last sound);
- *cut*, when the game calls `Stop` on it;
- *over*, when it has ended by itself.

What begins and ends within one frame is not told. The sender ends a sound himself when its thing is no longer his (it was parked by the mod, so its script would never end it), and 1.5 s after its object has gone to sleep or is gone (a horn that is put away while it sounds).

The receiver ends it: at *cut*; 4 s after *over*, if it has not come to its own end by then; when its thing has ended or belongs to somebody else; when the sender leaves, or is silent (the host: everybody's); when the world ends or the scene goes; and after 12 s without a word. After a silence the next *goes* begins it again. A beginning whose end is due as well is left out.
**Switched off in the middle of a session**, while the others play on: the sender says *cut* for all that goes on. On again he looks what runs, like a host who opens his game, and tells it under new numbers. What his game has begun meanwhile for things of others ends then, because their owners tell it: with their next word, five seconds later at most, it is heard again.
Cutting sounds of blades go over as short ones, because the game fades them instead of stopping them (`tools/sounds/short.txt`).

**Limits** of the sender: the same event from the same thing once in 30 ms; collisions 6 a second for one thing, 25 in all; 40 of all in 100 ms, the oldest go first; 60 long ones at once. Four automatic guns stay far below that.

## 4. Playing what others tell
At the playback time of the sender, like everything of him, so that a click is heard when the hand is seen doing it. What is more than 0.3 s late by then is left out; a long one is begun however late it is. The parameters are made as the game makes them, as a new object; distance, walls and echo are worked out here by the game for my own ears.

It comes from a **speaker**: an empty object of ours, one of a pool of 64 per scene, that follows `app::pose_of(entity, part)` for as long as the sound lasts, and turns with it: the game makes a voice, a blade and a dent 3 dB softer for whoever is behind it. When the thing is not shown any more the speaker stays as it was. Collisions, things without an entity, and sounds that find no free speaker: a fixed position. A short sound whose thing is shown more than 2 m from its place (it was just taken, or is not built yet) comes from the place.
Too far away to be heard (collisions 25 m, others 60 m): not played, except long ones: they can come nearer. At most 24 begin in one frame, the rest in the next. An event that this build does not know: `RuntimeManager.TryGetEventDescription` is asked once per event and world: the game writes an error for each such sound otherwise, and what is not loaded yet can be there in the next world. An event at which the game throws all the same is left alone after three times in a row, so that it does not switch the whole feature off.

**What is only for one's own ears.** 57 of the 571 events have neither a place nor a distance in the banks of the game: they are as loud at 100 m as in one's own hand, whatever object they hang on (map 10b). They are the shots of the players' guns, birth, pain, death and high five, the alarm and the music. Played for a friend, each of them sounds as if I had done it. So there is one answer to what the others hear of a sound, `sound::for_others`, and whoever plays something that somebody else has done asks it: the ears for what is told, combat for the shots (COMBAT.md, 3). Nobody asks it for what my own player does. The list is `tools/sounds/others.txt`, by the names of the events: the first line that fits counts, and what it says stands in the generated table (`Row::others`). The tool holds it against the sound banks of the game. Every event that has no place, or that is told and never gets weaker, must have a line; every line must be needed; what stands in must have a place and an end. So a new build of the game with such a sound that nobody has thought of stops the tool, and no player has to find it.

| Only for his own ears | The others hear |
|---|---|
| shot of a pistol or machine pistol, a rifle, a shotgun | that of an enemy's pistol, rifle, shotgun |
| the same with a silencer: 12 gauge, .308, .223 and 7.62x39, all others | that of an enemy's shotgun, heavy rifle, rifle, pistol with a silencer |
| high five on the wall terminal | a small blow on a body, with an intensity of 0.3: without one the game plays it like the blow of a club |
| pain, death | nothing of these: the bullet and the blow are heard already, and how he cries is told by itself (section 5b) |
| birth | nothing: the tube is heard already |
| alarm, music | nothing: every machine makes its own |

What stands in is chosen as the game does it for the guns of its enemies. It has a place and an end, and a shot also walls and up to three recordings, for 0 to 20 m, to 100 m and farther. Of each such event three sound at once, whoever has fired: the next shot always begins, and the oldest is cut for it. So while a friend fires a machine pistol, fifteen times a second, the ends of his shots are cut after a fifth of a second, and so are those of enemies with pistols and machine pistols. No shot is lost, and my own have events of their own.
A gun whose shot the table does not have, of another build of the game or added by somebody, is heard like a gun of its kind (`sound::shot_for_others`), by what the game calls it: a shotgun, a long gun that fires what rifles fire, or a pistol. For the guns of the content this says the same as the list, but for seven with a silencer.

**Safety net.** Nobody can try out before the first evening whether a sound of the level that is told is not made by every machine after all. Therefore: an event that only the level or an enemy can make (M, W, H, never R or B), heard here less than 0.4 s ago within 0.3 m from another machine or from my own game, is not played a second time. The same for a bullet's impact (I) within 1 m: every machine hears it where the picture of the player is hit, and his own game says it again with the sound of his armour. The count is in the log (`twice`); a large one shows a wrong letter in `roles.txt`.

**What the log says.** The line of figures counts everything. Which event it was is named by `diary.cpp`, once for each event in a session: warnings for what is told although it was heard here (but not for the two owners of one collision), for what this game does not have, and for a long one that nobody has ended. The debug log also names each event the first time it is told or swallowed, and what it came from: that is where to look for a sound that somebody misses.
What has become of a sound that was only for his own ears stands in every log: `player 1 has done pc_HighFive, heard here as imp_Meat_Dent_Small`, once for each event, and of shots (combat writes it) `player 1 has done wpn_pis_M1911_Fire, heard here as bwpn_Pistol_Shot_A, 23 m away, walls 0.23, tail class 1`, once for each player, gun and distance: under 5 m, 20 m, 100 m, farther. An event of the left column behind `heard here as` would be the mistake itself. A gun that the table does not have is a warning with the event and the gun: `the mod does not know event 0008342b-4336c168-8e6656b2-cd89521d of extref://footlong.base/NewGun: from the hand of player 1 it is heard here as bwpn_Rifle…`. `player 1 is hurt and cries, heard here 12 m away` and `player 1 cries as in death, heard here 12 m away` come once for each player. In the figures `for others` counts the told ones for which something else was played, `his own` those for which nothing was, `cried` my own cries.

## 5. Enemies
- **Speech** runs at the host. `SosigBrain.IsInRangeForSpeech` is true when any player is within 40 m, not only the host. `SosigBrain.Speak` is told as a long sound with the key of the line as text: which of its many sentences was drawn is part of it. Puppets do not speak by themselves (BODIES.md).
- Reloading, what drones say and their engines: letter H. The pictures of drones start no engine sound of their own.
- Steps, bleeding, bursting heads: made by the pictures themselves (ENEMIES.md). `sound::Steps` has the law of the game's steps (map 10, 3.3) for the speed of the shown legs: whoever moves the picture calls it once per frame while the enemy is on his feet.
- People one can talk to greet, trade, talk and make their remarks on each machine for its own player. What their body makes them say (pain, cuts, death, dazed) is told by the host like the cry of an enemy: it is every line of `SosigBrain.Speak(SosigVoice.Line)` but the four remarks of who keeps watch.
- **He says one thing at a time, on each machine.** In the game whoever is speaking bears a hit in silence, unless the line is urgent (`SosigVoiceLine.highPriority`: death, a broken joint, dazed): then it ends what he is saying. The host cannot know with whom he speaks elsewhere, so whoever hears of the cry decides: his own copy is speaking with my player, and a cry that is not urgent is not played; an urgent one ends what he says; and what he says to my player ends a cry that is still heard. The other way round, when the host's is speaking with the host's player, the others are told all the same what he would have cried, and the host hears nothing of it: for that one call the game finds him silent.
- Of a person who does not stand here because my player has not found him nothing is heard, neither his voice nor a blow on him, nor what knocks against him (`enemies::unseen`). Nor of what is his: a box for which nobody has paid (`items::unseen`), whatever it knocks against and wherever it is, and the scanner of his store with everything that it does, its trigger too (`Ears::may_play`, `Port::of_a_shut_store`). A scanner has no entity: whoever works it says of which store it is (`Sound::store`), and the store is asked whether the game has switched it off here (`stores::shut`). What leaves its store unpaid flies home in a small cloud that is an object of its own; as long as `TeleportHomeIfLeaveVolume.TeleportHome` runs that belongs to the box or the scanner. All of this holds without "stores", "items" and "enemies" on this machine too: then none of the host's goods and people is here.
- **What only this machine has is told to nobody** (`Source::Is::Own`): people without an entity (a guest's own merchant whom the host has not found), and the goods and scanners of a store that is not common. The others do not see them. What a friend does in there with hands, feet or a gun comes from him, and is heard where he is seen.
- Who is stabbed or cut by a guest cries as when the host does it: `SosigLink.StartCut` ends with that, and the host calls it when the blade of a guest goes in.

## 5a. One hears the others walk
The game has one step, that of its sausages (`fs_Sosig`), and none for its player. Another player gets it on every machine that shows him, from where his lowest link is drawn, quieter behind walls, by the same law: faster is quicker and louder. Nothing is told, and my own player has none for himself.
- **His legs count and not his head** (`sound::PlayerSteps`). All that is known of him is where his head is. A point below his neck stands for his feet: it stays where it is as long as his neck is within 0.25 m of it, comes along when that goes further, and is put under him again without a sound when he stands. So who leans out of his cover, nods, ducks, turns on the spot or trembles makes none, and who walks through his real room does.
- **The first foot comes down when he is further away than anybody leans**, 0.47 m from where he stood, as loud as he is quick then; the law begins with it. So he is heard as soon as he sets out, and also when he goes one step of half a metre at a time and waits after each, or pushes the stick for a moment only. What is shorter cannot be told from leaning, and is not heard when he stands still after it. Who goes down or comes up on the way needs half a metre more for each metre of that: he picks something up. Every other step is at least 0.3 m long, and none comes after he has stopped.
- **A friend is no enemy, for the ear.** The banks say what the values of the event do: `Pitch` is semitones (-12 to 12), `Intensity` the loudness from -16 dB to 0, and by chance a step is up to a semitone higher or lower. A friend's is three semitones lower than an enemy's at the same speed, so always the lower one, and has 0.8 of its intensity, some two decibels.
- **When** (`bodies::Cast::walk`): while his figure is seen and he lives, not in a tube and for 0.4 s after it, not in the pause menu, not while nothing is heard of him, and only within 25 m (the event is silent from 20 on). A jump of his place begins anew. At the moment when a step is due, and only then, one ray looks for something below him on which the game's mover can stand: who jumps, falls or climbs makes none.
- **After a pause of the network** he catches up faster than anybody runs. His way counts with 6 m/s at most, so that is no drum roll and not louder than running. In the pause itself his next step waits for him.
- Enemies do not hear them: the game's do not hear steps either.

## 5b. One hears the others cry
The game has a cry for the ears of its own player (`pc_Damage`, `pc_Death`), and another one for everybody whom he hits: its sausages have a voice with 22 lines for pain and 38 for death. A player who is hurt or dies is heard by all others with that voice, from his head, as long as he is seen, and dulled by walls. He himself hears what the game has for him, and not this.
- **His own machine decides** (`bodies::Me`), because it alone knows what a blow has cost him, and tells it as a short sound with a line: so all who listen hear the same words at the same moment. It asks the game's own `SosigVoiceLine` for the next line, as `SosigBrain.Speak` does; so the same one does not come twice in a row. No player has a voice of his own: the game has only this one.
- **As often as one of the game's figures** (`sound::Cries`): these bear three of the hundred of a limb before they say something (`SosigBody.TookDamage`), and then such a line has a rest of 0.6 to 1.5 s, by chance. A player has a hundred too. What he has lost in one frame counts together, however many pellets it was; what has cost him nothing (his armour holds, friendly fire is off, he cannot be hurt) is no loss. In the game that rest counts for all figures together. Here each player has his own: else an enemy who cries would silence a friend.
- **What kills him is one cry**, that of his death, from where he falls. Dead he says nothing, and in his next life he begins anew.
- **Who falls into a pit**, or out of the level, gives the same cry from down there: for the game that is no death (`Facility.LenientRespawn`), but it leaves him one of his hundred and lets him hear his own. Nobody hears him who is more than 30 m away, as with every voice: the ground below the stilts lies deeper than that.
- **One mouth says one thing.** Who is hit again while he is still crying says nothing new, and his death ends what he was saying: the line itself knows that it is urgent (`SosigVoiceLine.highPriority`), and that goes over with it. The listener decides it, because only his FMOD knows how long a line lasts.
- Two who stand side by side and are hurt by one grenade are two: a voice is the same sound only with the same words.
- Enemies do not hear it, as they hear no voice.

## 6. Music
Never told. One thing is missing on clients, because enemies do not think there: the music rises when an enemy goes for the player. The host sends event `kTension` to the player who is meant; there the facility's `MusicController.AddEnvelope` gets the game's own numbers (map 10, 6).

## 6a. How it hangs on the game (`glue`)
| Function of the game | When | What for |
|---|---|---|
| `Audio.PlaySound(EventReference, SoundParams)` | before, after | the gate; both short overloads jump to it. After: the sound that is followed |
| `Audio+PlayingSound.Stop` | before | a long sound of mine is cut |
| `EventInstance.setParameterByName(String, Single, Boolean)` | before | a value of it changes. `PlayingSound.SetParameterByName` jumps there and is too short for a hook |
| `ObjectImpacts.QueueObjectImpactSound` | before | collisions, section 2 |
| `ReactiveButton.OnPointerClick`, `VendOSSlider.OnValueChanged`, `TippyTerminal.LoadRoundInSelectedLoadable`, `SosigExtruder.StartExtrudingSosig`, `SosigGrinder.GrindSosig` | before, after | whose the sounds with only a place are. When one of them throws, its machine is forgotten at the next frame |
| `SosigBrain.IsInRangeForSpeech` | after | section 5, host |
| `Facility.OnEventTracked` | before | section 6, host |

Without a session every one of them lets the game do what it wants. No setting of the game is borrowed.

- **Playing** calls the original of `PlaySound`, past the gate: what others tell is never asked about again, or it would come back to them. The parameters are new objects of the game's classes (`SoundParams`, for collisions `SoundParamsObjectImpact`). FMOD gets the same values as from the game's own call.
- **Following** keeps a handle on the game's `PlayingSound`. It goes on until its `State` is `Finished`: `Audio.Update` sets that one frame after FMOD has ended it, also after `Stop`. A sound that was stopped before it began (`Deferred`: from more than 11 m away it arrives later, at the speed of sound) stays `Deferred` for ever; the hook on `Stop` tells the end of it. A value for one that is still `Deferred` goes into its parameters, because FMOD does not have it yet.
- **The object** that a sound of mine hangs on is kept too: destroyed or asleep, nobody will end the sound (section 3).
- **Speakers** are made when they are first needed and go with the scene. FMODUnity lets go of an object that is destroyed; the sound stays where it was and is ended by us.
- **Between two scenes** there is no `Audio`: nothing is played, and nobody asks for `Audio.I`, which would search the scene.
- **What an object is** (`origins.cpp`) is asked again for every sound that is somebody's: at most a dozen searches upwards, no memory of its own. It leaves nothing for the collector, but for a drone the list of its shapes (78 bytes). A link of somebody's body comes before the items: with the hard parts of his armour it is one body for the physics, so the items would take his head for his helmet, and what he says would be a sound of a thing that nobody else sees.

## 7. What stays as it is
Players make no breath and no rattle in this game, and nobody hears his own steps. Enemies hear shots, impacts and the shrieker, nothing else.

## 8. What others have to keep to
- Whoever shows a deed of somebody else with the game's own functions does it inside `applying` (WORLD.md, COMBAT.md, ITEMS.md do); what follows from it in later frames is W, E, S, I or X and needs no scope.
- Items: a thing that the mod puts into my hand goes there while my rig grips it, so the grip is heard by all. `is_item` is false for drones, enemies and furniture; the shape of every link and of every drone answers `app::identify`.
- World: a door that is opened for somebody else is opened by `Door.Open`, not by its button; a card that lies on rails does not go into a slot, a thing on rails presses no button.
- Combat: the capsule that another player crushes needs no sound of its own here; it is told, and the gate swallows the other one.

## 9. What must hold (tests)
`build-host.ps1 -Suite sound`, `tests/sound/mutants.ps1`.
The decision: 55 deeds, by every player with everybody's things; each machine asks only its own gate, and in the end each has heard it once. A model of up to four machines with the real registry over good and bad networks, where everybody takes, throws, stabs, shoots, opens, crushes at once: nothing is heard twice, nothing is missing but what came too late, everything is heard where it is seen. Long sounds: random starts, stops, turns, thefts, things that vanish, players who leave, join, fall silent or have this feature off for a while, new worlds: at every quiet moment exactly the running ones are heard. Whatever arrives in whatever order while the game throws now and then: nothing sounds for ever, no voice is lost. Steps: the law against the game's own numbers, and a player who walks, runs, creeps, goes step by step, up and down stairs, leans, nods, ducks, picks things up, turns, teleports and catches up. Encoders, limits, four automatic guns, no allocation once it is warm. The real table: every event of the content has a letter (`tools/sounds --content` compares it with the content database).

`lab/run.ps1 -Suite sound`, `lab/sound/mutants.ps1`: the glue in the emulated process of the game, with the game's own `Audio`, FMODUnity and scripts on a silent FMOD that has the content's events, and a made-up friend at the other end. The event arrives whole in all three ways to ask; his thing is silent here; what the mod shows is not told; what others tell gives FMOD the same values as the game's own call, collisions and voice lines too; a real air horn is held, pressed and let go; long ones are turned, cut, ended by themselves, put away, collected over, begun before anybody listened, cut and turned while they are still on their way, and end with the scene; two things that meet are heard once; screens, tubes, speech and music; the steps of enemies and friends. The gate leaves nothing for the collector under automatic fire.
Not to be shown there: how the real FMOD sounds, how long its events last, and what the other features answer in the game.

What is only for one's own ears: each of the 57 events of the real table has its answer, a shot that of a shot, one with a silencer one with a silencer, and all others are their own; `tools/sounds/check.py` lets the tool find each mistake that the list can have. Among the four machines of the model nobody hears what a friend feels himself, everybody but him hears him cry, once, and everybody hears him clap his hand on the wall. The law of the cries: a load of shot is one, a beam makes about one a second. In the lab each of the 57 reaches FMOD from my own player as the game has asked for it, and none from a friend; `lab/combat` has the shots, with every gun of the content. `lab/evening/stories_ears.cpp`, two whole games: a friend fires beside me, ten metres away and thirty behind a wall, is hurt and dies, I take the gun out of his hand while he fires, I catch it when he drops it as he fires, and he gives the wall terminal a high five; once heard by the host and once by a guest. `stories_ears_all.cpp` lets a friend do everything once, beside me and thirty metres away behind a wall, then in a level and in the hub, and holds what is heard here against what his own game lets him hear: the same, at the same place, once, nothing missing that can be heard so far away, nothing as if it were in my hand, and out there only shots and blasts above -40 dB. How far each event carries the lab knows from the banks. How well the ear finds him is not to be shown there either.
