# What the features offer each other

Each feature has one public header. Others include only that. The owner of the header decides names and details, and where the header says more or something else than this page the header is right; the meaning below is fixed. Everything is called on the main thread; "shown" means as drawn on this machine at this moment.

General, in `mod/module.hpp`: `app::role()`, `app::registry()`, `app::pose_of(entity, part)`, `app::identify(collider)`, `app::get<T>()`, `app::asleep()`, `app::attempt()` (what he does here goes to a leaderboard), `app::day_used(day)`, `app::use_day(day)`, `app::day_counts(day)` (he could still play it alone for the leaderboard), `app::end_day(day)` (the makers' server says that he has had his run of it), `app::had_day(day)` (he has had it, so somebody else's run of it brings him no experience), `app::day_again()` (the level here, or whose results stand here, is a further run of a day and brings no experience: whoever gives experience for a level asks it first); `app::toast()` for a message, `app::has_read()` for one that he has to have read before something happens to him (`briefly`: he can do nothing about it, and it has only to have been up once); `mod/work.hpp` for heavy steps; `game/applying.hpp` around every change that comes from the registry; `game/schema.hpp` for all numbers.

## `game/content.hpp`
- `ready()`, `table_hash()`: the sorted table of all item definitions that come with the game (map 04, 9).
- `more_than_the_game()`, `only_here(definition)`: this game has a pack beside it, and this is out of it. `index_of()` is `kNone` for that, and nobody else is told of it: whoever wants to know what it is on this machine asks `asset<ItemDef>(ref_id)`, not `item(index_of())`.
- `stand_in(definition)`: what the others are told of a round out of a pack and of what an enemy carries: that of the game which is most like it; `kNone` for all else that only this game has.
- `number_here(definition)`: a number behind the table for what only this game has. `item()`, `ref_id()` and `Prefab` know it; it is for what my player alone sees (`local::Player::only_here`), and is never sent.
- `index_of(definition)`, `item(index)`, `ref_id(index)`, `kNone`.
- `asset<T>(ref_id)`: any definition of the game by its reference id, cached with a handle; null when this build does not have it.
- `Prefab(index, role)`: keeps a prefab of an item in memory, loaded in the background and shared (gloves, sounds and flashes of a gun).

## `base/letters.hpp`, `game/letters/letters.hpp`
- `letters::alone(name, shapes)`: for the middle of a sentence, and in a list of names for each of them. `shapes`: whose the Chinese signs in it are, as it is said beside the name; `alone(peer->called())` has both, and whoever shows a name without them shows it as if nobody had said anything. In a sentence that is told take that one, or `called(text, shapes)` when the name was cut before: the log knows by them what to take out of it. `as_written(text)` is the way back: for the log and every other file, and to see whether two names look the same. `first_sign`, `last_sign`, `cut`: whole signs, never half of one. `small`: capitals of all scripts. `each_part`: which words of a text have to be shaped as a whole.
- `letters::write(text, words)`: for every text of the game that can hold what people have written, instead of `set_text`. `ready(text, words)`: the same when the game sets it; `ready(words)`: when nobody knows which text it will be; `ready(name, bytes)`: and it has only so much room. What they give back is for this machine's texts only: letters of a word that has been shaped have numbers of its own there. `write_into(text, name, room)`: cut where the room really ends. `get_ready(words)`: for whoever writes in every frame anyway; draws new letters a few at a time, and says when all are there. MOD.md, 5a.

## `game/ghost/ghost.hpp`
- `Ghost`: made for an item index, reads the item's `Look`, `Seats`, `Meta`, `Part`, `Round` fields, placed with a pose and a scale, shown or hidden. `ready()` when its prefab is loaded, `complete()` when it may be shown; until then it builds itself in the background.
- `transform()`: where its sounds come from. `muzzle(barrel)`: a transform that stays at the muzzle and outlives effects; a muzzle device is a ghost of its own with its own `muzzle()`.
- `LookWriter`: for the owner: once per network tick for each thing in my hands and slots; compares the live object with what was sent and writes the fields.
- `fill_from(live object)`: the first picture from the real object that stands here.
- `StaticGhost` for clothes on bodies: hard parts of a wearable as draw-only copies.

## `game/items/items.hpp`
- `is_item(object)`, `entity_of(object)`: any part of an item. `mine(object)`: may this machine let it act? (true without a session and for private things)
- `secure(object)`: mine and nobody can get it any more; asks for it if it is not, ask again next frame. `take_first(objects, then)`: several at once. `wake(object)`: my player pushes it, it moves here from now on.
- `object_of(entity)`: the real object here, if there is one, and whether it is live, on rails or parked. `ghost_of(entity)`. `entity_with_key(key)`.
- `in_hand(hand)`: what my hand holds, as entity, and its pose (for bodies). `carried_by_me(object)`, `settling(object)`. `in_a_friends_hand(object)`: another player has it in his hand, and where one sees it there; what stands here for it does not say so (for whoever asks the game how far away a thing is, or whether somebody holds it).
- `each_seen_on(peer, f)`: everything that is to be seen of what a player holds and of his holsters, my own player included; for the mirror, in `late`.
- For `game/led`, on the host: `lead(entity, in)`, `lead_no_more(entity, drawn)`, `show_led(entity, on)`, `pulled(entity, on, times)`, `each_led(f)`, `moving(entity)` (what the physics moves of it), `whole_of(entity)` (the gun of a magazine). `each_quick(f)`: where what others have flies or is swung, faster than 3 m/s. `stuck_in(entity, link, blade)`: in whom its blade is here, and which item of the group has it. `said_in(entity)`: in whom it is for whoever has it, as he has said it last. `take_out(entity)`: it is in nobody any more, without a word.
- `drop_everything()`: death and leaving. `leave_cards()`: he is out until the next level; every security card on him, in his bags and in what is locked to him, lies where he is. `open_hand(hand)`: whenever somebody else than he opens one hand; what is in it falls and is not thrown (the game's `ForceDrop` throws it). `part_with_everything()`: before my player leaves the session.
- `used_up(entity)`, `keep_shown(entity)`, `thrown_by(grenade)`: for explosions. The last one is whose explosion it is, who need not be its owner. `last_in_hand(entity)`: in whose hand this item has been last; who has only struck it away has not had it there.
- Host, for enemies: `held_by_enemy(object, enemy, hand)`, `on_enemy(object, enemy, link, pose)`, `let_go(object)`; `give(object, peer, hand)`. Class `Handle`: something invisible of the size of an item that my hand can grab.
- Items with a key: `keyed(object, key)`, `find_keyed(key)` (fuses, coils, chips; from world). `announced()`: everything that lay in the host's scene has its entity.
- `each_for_sale(f)`, `for_sale_version()`: the boxes for which nobody has paid, with their store, object and entity, and a number that changes when they do. `unseen(entity)`: a box of a merchant whom my player has not found: nothing of it is to be seen or heard here, also when it is paid for and still stands on the shelf.
- `MadeBy(origin)`: marks what is created while it lives as made by the level, as my player's own, on show, or as no item at all; `release(object)`: a thing belongs to my player from now on, a private one that he has paid for, or one that he has brought along when the scene that is being built opens his hand.

## `game/bodies/bodies.hpp`, `game/local_player.hpp`, `game/puppet/puppet.hpp`
- `local::player()`: read once per frame in `late`: rig alive, eyes, feet, torso yaw, the height set in the game and how far he had nodded for it, whether he stands on something, wrists, fingers, what is worn, health, alive, in a menu; `slot_pose(slot)`.
- `others()`, `other(peer)`: every other player as shown: peer, life, health, powers, whether he plays sitting, silent, eyes, feet, yaw; whether a tube is letting him out (`comes`); `targetable()`.
- `in_tube(peer, hand, moved)`: what becomes of something in his hand while he is in a tube: it is not seen yet, or that far from where it is. The items ask.
- `part_pose(peer, Part, out)`: links, what bullets meet (the same links, and the hands), wrists, slots, also of my own player as the others see him. The same numbers for `app::identify` and `app::pose_of`; of my own links `app::pose_of` says where I see them myself, for what sticks in me.
- `worn(peer, slot)`: what another player wears in that slot, also the belt that nobody sees. The items show the circles of his pockets by it.
- `glass()`: the mirror of the hub, while my player stands before it. `RemotePlayer::in_mirror`, `reflected(peer, Part, out)`: whose image is seen in it, and where the body stands of which that is the reflection.
- `lives()`: who counts as alive right now (for the run). `set_life(Life, deaths)` for my own player (scene and run call it; `RemotePlayer::deaths` is what somebody else has said with it). `lie_down(deaths)`: he comes back into a level in which he is out.
- `painted_here(peer, marks)`, `add_wounds(marks)`, `Wounds` (a scope), `strain(link, integrity, severed)`, `can_be_hit(peer)`: for combat. `body_can_be_hit()`: my own body stands there for bullets and blows; `part_of_me(collider)`; `really_hit(told, link, at)`: where on it the hit was of which the game is about to hear.
- `Puppet`: `make`, `step`, `set_links`, `dress`, `paint`, `bleed`, `explode_link`, `sever`, `limp`, `show`, `growths`, `lose_growth`; `Hits`: what my player has done to puppets since the last `late`.

## `game/map/colours.hpp`
- `tone_of(peer)`: the colour of a player, by his number in the session: `light` of his mark on a map, `ink` of his name.
- `map.hpp`, `explored()`: host; what is open for all in the level that ends. The scenes put it into the description of the next world.

## `game/led/led.hpp`
The hand of a guest in the host's game (COMBAT.md, 14). On a guest's machine and without the feature `blows` everything answers "nobody".
- `whose_hand(weapon)`, `may_strike(weapon, collider)`, `speed_of_the_hand(weapon)`: for the gates of combat. The first and the last also of a `HandCollider`: the bare hand of a guest is a copy of the game's own.
- `stroke(thing, enemy, from, said, waited)`: whether what a guest has told counts, or the host's game has seen to it, or nobody can say yet.

## `game/combat/combat.hpp`
- `attacker(peer)`: the damage source that stands for a player on this machine: AI entity and name (entity from enemies, name from the session).
- `Scope`: tag for projectiles made while it lives.
- `show_shot`, `show_blast` for other features (enemy guns, turrets).
- `touches_me(a, b, radius, box)`: an enemy's weapon strikes by the game's own code: which box of my player is to stand for what it touches, his body or a box itself.
- `who_did(source)`: the player behind a damage, my own too, also behind a fist. `bare_hand(player)`: the source of what somebody else does with his bare hand; for the game that is nobody, and `who_did` knows him.
- `whose_deed()`, on the host: whose deed it is what the game does in this moment, where combat knows it better than the source that is written there: explosions, what goes on pulling and fragments (in whose hand the grenade has been last), a drone that somebody has shot, a claim that is repeated. `kNoPeer`: it does not.
- `credit_kill(enemy, killer, body, definition)`: a death seen on a client; counts when my player did it, once per enemy.

## `game/enemies/enemies.hpp`
- `ai_entity(peer)`: the entity that stands for this player in the game's AI world here (host: seen by enemies; client: only a name for damage sources).
- `host_link(enemy, link)`: the real link on the host; `puppet_of(enemy)` on clients.
- `alert_noise(position, peer, kind)`, `noise_by(heard)`: who of the others has just made such a noise.
- `tell_belongings_again()`: host; the items have forgotten which enemy has what, because they were switched off for a while.
- `hangs_on_a_hand(enemy, link, is, strong)`: host; a blade that a guest pulls at is in this link, so it is as light as what is in a hand. Before every step of the physics.
- `is_person(enemy)`: one can talk to him. `common_person(sosig)`: this one of my own game is a guest's picture of the host's, and what happens to him is not for this machine to write down. `own_person(enemy)`: the one of my own game who is that picture. `unseen(enemy)`: a person of the host's who does not stand here, because my player has not found him or this feature is off. `waits_for_a_piece(hand)`: this hand is at his hat, and the hat itself is to come into it. `only_here(link)`: somebody whom this machine has alone; `mine_alone_near(place, metres)`: on a guest's, one of his own people who is nobody's picture stands so near. `spared_by_guests(enemy)`, on the host: he is a merchant or Canned Meat, and what a guest does to him takes nothing from him (ENEMIES.md, 3b).
- `ready()`: host; everybody whom this level has from its beginning stands there (scene waits for it). `crowd()`: how many, by themselves and added.

## `game/world/world.hpp`
- `level_ready()`: props are keyed, the level equals the host's.
- `prop_of(object)`, `key_of(object)`.
- `propose(key, value)`.
- What a vending machine has open, and where its lid and tray are, is common, and so is what is uploaded in the hub. Nobody else has to know of it. A player who is not to press screens is kept away from them by whoever says so. What is asked about a part of such a machine (`prop_of`) is about that part: a socket, a port, or nothing.
- The common stock of a level (meat, metal and mustard of the vending machines, the metal of ammunition terminals) is looked after here. Nobody else has to know of it: what the game takes out or puts in is noticed, whatever has caused it.

## `game/stores/stores.hpp`
- `common(store)`: this store of the hub sells the host's goods to everybody, and stands open here. The items ask. `number(store)`, `store(number)`: the same number on every machine.
- `shut(number)`: the game has switched this one off here, because my player has not found its merchant; also when this feature is switched off. `shut_at(place)`: inside of such a one. `unknown_merchant_near(guest, place, metres)`: on the host's, the merchant of one stands so near whom this guest has not found, and so does not see.
- `price_here(store, price)`: what my player would pay there, with his own discount. `comes_to_me(box, by_itself)`: said by the items when an unpaid box has become my player's, for the counters.

## `game/scene/scene.hpp`, `game/run/run.hpp`, `game/time.hpp`
- `scene()`: which scene, is it the hub, a facility level, a sandbox, the scoreboard, a start screen; `loading()`, `black()`.
- `blocks_spawns()`: a client in a level that is built or played (not in the hub).
- `set_out(world)`: on with a common run from here, out of its note.
- `about()`: what my player says about himself to his host, as bytes: whom he has found of those who can be locked up in a level, and whom each of the last runs that he has been in has freed (`run/people.hpp`). The mod carries it (`net::Identity::about`). `has_not_found(guest, flag)`: the host, by what that one has said.
- `birth(peer)`: the tube that is letting another player out, and how much of him has come; `hides_body(peer)`: he is not to be seen. The bodies ask.
- `only_passes()`: the level that stands here was over before my player was in it; he has not played it.
- `in_a_machine()`: a tube or a grinder has my player, as the game says. `has_board(ref)`: a range with leaderboards.
- `run()`: phase, exit vote; `my_death()`: how long, which one of this level, whether my player is out until the next one. `watching(peer)`: he is out, and for everybody and everything else he is not there; also of my own player.
- `scene::ghost()`: my player is dead and the mod takes care of it, whether he waits or watches. Whoever looks for my player in the game asks this, not only `_isDead`.
- `run::level_here()`: which level of which run stands here, also when its world is not open yet or the session is gone. `run::last_end()`: the last level that has ended for the host, and what was open in it on the map.
- `run::level_is_for()`: for how many players the level that stands here, or the one that is being made, is. 1: the level of the game.
- `rules()`: what the host has chosen for the game that runs, my own without one, also while the feature "scene" is off; `set_rules(rules)`: my player has chosen (from the mod). `rules().respawns`: how a dead player comes back, from the next level on; `rules().respawns_here`: what counts in the level that stands, on every machine and for who comes late.
- `difficulty()`: the host's three numbers while my player is his guest, also while "scene" is off; else nothing, and the game's own count.

## `game/scores/scores.hpp`
- Nobody needs anything of it. Whoever refuses that somebody goes in (a daily run, a range, a challenge) does so in a hook before the same function with a usual order: the sheet comes last, and not when somebody has said no. That he plays the level of today once more, with others, it asks `run::plays_day_again(day)` (`game/run/daily.hpp`).

## `game/sound/sound.hpp`
- `named(name)`: an event of the game by its path; `play(event, where)` or `play(event, entity, part)`: a sound of the mod's own for everybody.
- `Steps`: the steps of a walking picture; `walk(legs, dt)`, `stop()`. `PlayerSteps`: when another player makes one, by where his head is; `step(where, intensity, pitch)` lets it be heard (bodies).
- `Cries`: when a player who is hurt cries; `cry(entity, part, where, dying)`: all others hear my player cry, he himself does not (bodies).
- `Quiet`: while it lives nothing is passed on (effects that every machine makes for itself).
- `for_others(event)`: what the others hear when a player does this: nearly always the same, for what is made for his own ears only another event or none. Whoever plays what somebody else has done asks it. `is_known(event)`: the table has it; `shot_for_others(kind of gun, suppressed)`: what is heard of a gun whose shot it does not have. `name_of(event)`: its short name for the log, its identifier when the table does not have it.

## `mod/session.hpp`, `game/panel/*`
- `session::state()`, `in_a_game()`, `host()`, `join(address)`, `leave()`, `kick(peer)`, `search(on)`.
- A run that goes on another day: `session::note(run)`, `noted()`, `forget(run)`, `plays(run)`, `joined_for()`, `copy_saves()`, `settle_saves()`; `leave_like(how, why)` for whoever wants to come again or has saved. `lasting_id(peer)`: by what a host knows a headset for good.
- `panel/glue/paper.hpp`: a `View` with buttons as objects of the game, wherever it is to stand (the wrist menu, a sheet at a terminal).
- `session::players()`, `player(peer)`: who is in the session and what he is called. He can change that at any time, so nobody else keeps it.
