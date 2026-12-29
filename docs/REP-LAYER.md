# The replication core: `src/rep`

A replicated data model. It knows entities, owners, reliable state, streamed state and events. It knows nothing about the game. The features in `src/game` read it and make the game look like it ("reconcile"), and they write what the local game does into it.

## Idea in five lines
1. The host orders everything. Every reliable change is an **operation** with a number; all machines apply the same operations in the same order. A registry is the fold of its operations, so two machines at the same number have the same registry, by construction.
2. Every entity has one **owner**, the machine that simulates it. What comes from somebody who is not the owner, or not any more, has no effect.
3. A client acts at once and asks at the same time (**prediction**). The host answers with the ordinary operation, or with a refusal; then the client drops what it had done and shows what the host says.
4. Fast state (poses, moving parts) is **streamed**: unreliable, the newest value wins, but every value that stays is delivered in the end.
5. Features are level-triggered: a callback only says "look at this entity again". Loading, late join, a refused claim and a repair are the same path: make the game match the registry.

## Interface
`replicator.hpp` (`Entity`, `Listener`, `Replicator`), `types.hpp` (words and limits), `interp.hpp` (playback). The comments there are the contract. Below it: `link.hpp`, a small interface for messages to and from peers. `session_link.hpp` puts `net::Session` behind it, the tests have one in memory.

### What a feature author must know
- **One function, not many.** Write `look(entity)`: compare the game with `owner`, `state()`, `stream()` and do the smallest step. Call it from every callback about that entity. After `owner_changed`, `refused`, `spawned`, `resynced` everything about the entity can be different; there are no extra callbacks for its fields.
- **What this machine does causes no callback here.** A granted claim changes nothing but `claiming`. Exception: `open_world()` calls `world_opened()` on the host too.
- **A change of owner brings the stream values with it.** With `give()` everything the giver has written until then arrives on every machine together with the change: state, streams, `args`. After a `claim()` the claimer starts from what he has received last; if the former owner had written something newer, `streamed` brings it with the confirmation, except for fields that the claimer has written himself by then.
- An entity that was created without stream values has none until its owner writes some: give the first pose to `spawn()`.
- **What you have given away you can claim again when the host has answered**, one round trip later. Until then `claim()` returns false.
- **What moves is shown with a `Track`** on the clock of its owner, `track.at(registry.playback(e.owner))` once per frame, and is not smoothed any further. Then a thing stays in the hand that holds it, also when the network stops for a moment. What is found at `spawned` is pushed like any other sample.
- **State is for what must be exact and in order; streams for what moves.** Two fields set in one `set_state` appear together. A stream field and a state field written in the same frame arrive at different times.
- `args` of a claim or gift are seen once, by who is in the world at that moment. What a late joiner must know is state.
- Pointers to entities are stable while the entity lives, and readable until the first `receive()` after its end. Ids are never used twice in a session.
- `approve()` sees every claim that nothing else speaks against, the host's own too. It is the place for rules like "not out of somebody's hand".
- When one operation is about several entities, all of them have changed before the first callback comes. A callback may end the others: for those there is none.
- Events are not stored. Who is not in the world when one is sent never hears of it.

## Words
- `op`: number of an operation, u32, counted through the whole session from 1.
- **Epoch** of an entity: the `op` that made its owner the owner (its creation or the last change of owner).
- **World**: one scene of the host. Entities belong to it and end with it.
- **Peer** 0 is the host.

## The protocol

### One sequence
Everything the host decides gets the next `op`: `Spawn`, `Despawn`, `State`, `Owner` (a granted claim or a gift), `Refused`, `Joined`, `Left`, `Entered` (a snapshot was made for a peer). Everybody in the world gets the same bytes in the same order on the reliable ordered channel. The host applies its own changes the moment they are made; it puts an operation into the outgoing buffers before it runs the callbacks for it, so what a callback does comes after what caused it.
In the same channel, without a number, travel things that belong to a place in the order but change no entity: ordered events (only to their audience), the digest, `World`, `Silent`.

At 1,000 operations a second the numbers last 49 days. Nothing in the protocol wraps around.

### Requests
A client sends its wishes on the reliable ordered channel: `Spawn`, `Despawn`, `State`, `Claim`, `Give`; each is answered by exactly one operation, in the order of asking: its own with the asker's name on it, or `Refused`. Both sides count them from 1 per connection. Before a request, `Seen` says the last `op` the client has applied if that has changed since the last one. (`Event`, `Ready`, `Resync` are not counted and not answered.)
`Spawn` brings its id, and that must be the one after the last that this peer has made; so no id comes twice, and a player who returns goes on where he was.

### Surprises: when a request counts
For every entity and every peer the host keeps the number of the last **surprise**: the last operation about this entity that the peer had not asked for and that contradicts what it may have assumed: its creation or a change of its owner by somebody else, or a refusal of something the peer had done to it.
- **Host:** a request counts only if its sender had seen the last surprise of every entity it names (`seen ≥ surprise`). Otherwise it is refused.
- **Client:** a surprise throws away everything local about that entity: values, claims, a hidden despawn.

Both sides apply the same rule to the same number, so a prediction lives on the client exactly as long as its request will be accepted. Nothing that was built on a wrong belief can slip through later, however many requests were chained on it, and no request has to say which epoch it means.
`Refused` lists the entities for which the request was still alive; for these the refusal is the surprise. If a surprise had killed it before, the list leaves that entity out: the client has dropped it already, and what it has done since is a new story.
A state change of the owner is no surprise to anybody: a claim that was on its way when somebody let go still counts.

After that the host checks: entity exists, asker owns it (`State`, `Despawn`, `Give`), kind may be claimed, receiver of a gift is in the world, sizes and total number, `approve()`.

### The two layers of a client
**Confirmed:** the fold of what came from the host. Local calls never touch it. **Local**, only for entities with something under way: newest own value and number of unanswered changes per state field; the owner we expect; claims under way; "hidden" after `despawn()`; own stream values of a claim that is not granted yet (`ahead`, a copy of the confirmed ones to begin with). Reading looks at the local layer first.
- An own `State` that comes back is written to the confirmed layer; the local value goes when the last change of that field has come back. So a confirmation never brings back an older value.
- An own claim that comes back: `ahead` becomes the confirmed stream set. `give()` is expected in the same way: the owner is the receiver at once.
- What a client streams while it is the confirmed owner is never undone, also when a second claim of the same thing is refused: the host has taken it.
- Our own creations are written into the confirmed layer directly and marked `confirmed = false`.
- A callback comes when what can be read has changed by somebody else's doing.
- `told_owner()` and `told_state()` read the confirmed layer alone. When a world ends, whatever is under way is void ("below S"); so a feature that has to decide whose something is then reads these, and all machines come to the same answer. The same when the host ends the session and everything has arrived that he had said before. When a connection breaks it is not so: the host can have carried out what the other one never hears of. For that he is asked with `seen_by()` which operation a leaver had reported last, while his things are passed on: what became his later he does not know to be his.

### Streams
**Sets.** Per entity one set of fields with value and sample time. The set is part of what the operations say: `Spawn`, `Owner` and the snapshot carry all values the host has at that moment, and every machine puts them in place of its own. Between two operations frames bring the newer ones. So the sets start equal on all machines with every ownership, and the owner sends only what he has written himself; an item that sleeps while it goes through five hands never loses its pose.
The new owner keeps, on top of that, what he has written since his claim. `Give` carries what the giver has written as the owner, because his last frames may be lost or late.

**Frames.** One format in both directions, numbered per connection from 1. A frame holds entries: entity, changed fields with values and times. **Everybody sends one to everybody he plays with in every network tick, 36 a second, an empty one if nothing has changed.** There are more when the values need them, and one at once when a client has applied an operation or the host has heard from another client. In the header: the last `op` the sender has applied (host: made), for a client the number of requests it has sent, and whose time goes on with it. No epochs: the header says what the sender believed, the rules above say whether that was right.
- **Client → host:** an entry counts if the sender owns the entity, had seen its last surprise, and had already sent the request by which it became the owner (if it was by its own request).
- **Host → client:** the host sends an entity's fields only to a client that has reported an `op` at or after the entity's epoch. The client takes an entry if the frame's `op` is not older than the epoch it knows, nor than its last snapshot.
- Per field the newest frame number wins; with another owner, whose frames have numbers of their own, that begins anew. Times never order anything, because clocks are adjusted.

**Time.** A player says his time in the frames of his network tick, and the host passes it on to the others in the first flush after he has heard it. It counts as **known** when everything that was said with it is here. What goes out at once can need several frames; each says which of them it is, and the last one that there are no more, unless values were left over for lack of room. When all of them have arrived, in whatever order, what has no value of that moment was at rest then. (Unless an operation about it is still on its way.) With another player's time the host says whether he has everything of it. If the rest comes later he passes on the values and nothing else: the others could not tell whether they have the first part. A moment that stays unknown does no harm, one that is taken for known too early does.
The host's clock is everybody's. After it has stood still together with her headset the time of the others is far ahead, for half a second, until the session has told them. What they say of a time more than half a second later than hers is from now: values, events, what comes with a creation or a gift. Otherwise it would happen for the others only when that time comes, and who enters later would get it like that too.
Frames between the ticks say no time. It would claim more than is known, because the values of the last tick can still be on their way: something that moves would seem to rest, stand still for a moment and then go twice as fast.

**Delivery.** Every frame acknowledges what has come the other way (last number and the 64 before it), whether or not its entries counted. A frame is lost when one that was sent 25 ms later has arrived, and there is always a later one; its fields are then sent again with their newest value. A field may be sent once too often; that does no harm. So there are no timers, no round trip has to be guessed, and during an outage nothing is sent twice.
Entries that a receiver drops need no resending, with one exception: what a client sends before its creation or claim is granted may have come too early. It remembers the fields it has written and sends them again at the confirmation. Usually they did count, and the others see the first movement one round trip sooner.

**Order.** If everything fits, everything goes. Otherwise by `priority × seconds waiting`. An entity that is only partly sent goes on next time where it stopped.

### Events
An ordered event travels at its place in the sequence. A loose one goes on the unordered channel in one message per flush, which says `op` and requests like a frame; the receiver holds it back until it has caught up (has applied that `op`, has handled that many requests), so it never meets an entity it does not know yet. It is dropped when it is more than a second old or from before the last snapshot. An event about an entity that has ended, or from somebody who has left, is dropped. Ownership is not checked: anybody may say something about anything, `from` says who. `Audience::owner()` is resolved by the host at the event's place in the order, so damage reaches whoever owns the target then.

### Worlds and snapshots
`open_world` empties the registry and sends `World` (id, description, time base) to everybody, also to those who are still loading the last one. Each answers `Ready` with the id of the world it is ready for; an answer for an older world is ignored. When the host is ready too it makes a **snapshot** at the end of the frame: an operation `Entered(p)` with a number of its own, S; `p` gets the whole registry under that number instead. From then on `p` gets every operation.
What `p` had sent before it saw S (`seen` or frame `op` below S) is ignored, counted but not answered: `p` itself drops everything it had under way when the snapshot arrives. This one rule covers the old world, a repair, and a player who comes back under the same peer id.

**Repair.** Every five seconds the host puts a digest of the registry (peers; per kind the number of entities and the sum of their hashes: owner, epoch, info, state) into the sequence. A client that finds a difference logs it per kind and asks for a snapshot. That must never happen; it is there because nobody can watch the first evening of play. A repair keeps the entities that go on, with their `user`, and what the client itself streams.

### Peers
`Joined(p)` when he connects. When he is lost or has said goodbye the host goes through his entities by the kind table and ends or takes them with ordinary operations in his name; then comes `Left(p)`. A client that is loading learns all this from its snapshot; the number of the `Joined` operation tells it that peer 2 is somebody else than before.
**Silent** (nothing heard for 3 s: headset taken off): everybody is told; what he owns stays his and stands still. The host sends him no frames and no loose events; the ordered channel waits below. When he is back he gets the operations he has missed, in order, and then the newest stream values.
A client whose message cannot be read is thrown out by the host; a client that cannot read the host ends the session. Both only happen when the code is wrong.

### Playback
`interp.hpp`. **One clock per sender** says which moment of his is shown: his time minus the quickest transit of the last two seconds, minus a delay so long that the next frame is there in time for 19 of 20 (this covers the tick, jitter and frequent loss in one number), at most 0.3 s. Everything of one owner is shown on his clock: streams with `Track::at(playback(owner))`, events when `playback(from).time` reaches their time.
Every wireless network stops for 50 to 250 ms now and then, some once a second. What is shown must not jump then, and a gun must not leave the hand. So the clock stops, not the things on it:
- When no frame comes the clock goes on for one tick and waits there. Afterwards it catches up with a time constant of a quarter second, at most 2.3 times as fast. It is never more than 0.35 s behind what can be known, so after a real silence it goes straight on.
- Who stands still can do so together with his clock (a headset that is off). Nobody hears that, so here his time has gone on. When he has been heard again for more than a quarter of a second, and all that he says is more than a second older than what is shown, his clock here begins anew where he is. Otherwise everything of his would stand still for as long as he was away: of the host that is every enemy.
- What a missing sample means is certain (see Time). The moment is known, and nothing was said about the thing: it lay still, and starts one interval before its next sample. The moment is not known: it has moved since the last one that is, and goes evenly from there, or from where it was seen, to its next sample.
- A **track** follows the clock with one exception. When a thing that lay still starts and that is heard of too late, up to one tick is made up for at once (at most twice as fast); for the rest it starts later and catches up like the clock.
- A thing that is sampled less often than every tick is shown later by the difference and moves as evenly. Where the `cut` number changes it jumps; for that nothing has to be waited for.
- Between samples there is a curve for positions, which does not leave the range of its samples unless it turns back, and the shortest way for rotations.

## Races
| What happens at the same time | What comes out |
|---|---|
| Two claim the same thing | The first at the host gets it. For the other the change of owner is a surprise: it lets go (`owner_changed`), its request is refused without a list. |
| Claim, and the holder lets go | Letting go is a state change, no surprise. The claim counts; `approve()` sees the newest state. |
| Claim, and the owner gives it away or the host takes it | Refused; `owner_changed` says who has it. |
| Claim, and the entity ends | `despawned`; the claim is refused. If the claim is first, the owner's despawn is refused and the entity comes back to him with `spawned`. |
| Claim, then changes, gifts, more claims before the answer | All counted against the same surprise: all go through, or none after the first refusal. |
| Claim of several things, one of which is lost | Refused as a whole. The lost one was announced by `owner_changed`, the others by `refused`. |
| The host gives me what I am claiming | It is mine by the gift. My claim dies, with it what I had written; `owner_changed` with the giver's `args`. |
| Refused, claimed again before the late frames of the first try arrive | Their header shows fewer requests than the second claim. Dropped. |
| Given away and claimed back | Not before the answer to the gift: `claim()` returns false. A client expects claims and after them one gift, not more, and a thing that goes to and fro within one round trip is not worth more. After the answer: frames of my first ownership show fewer requests than the claim. Dropped. |
| What is mine already claimed again, and older frames of mine are late | The numbers of the frames go on: the older ones lose. |
| Gift to a player who leaves | Not in the world when the host handles it: refused, it stays with the giver. After that: the kind table for things of a leaver. |
| Given away twice within one round trip, or claimed by B before he has a single value of A | Each `Owner` carries the values the host has: nothing is lost. |
| Given away right after the last movement, and the last frames are lost | `Give` carries them. |
| Creation under way, and the host refuses it | `despawned`; everything chained on it is refused. |
| Creation, change, despawn before the first answer | In order; nobody needs to wait. |
| A frame overtakes the creation or claim it needs | Dropped by the receiver, sent again at the confirmation. |
| A frame arrives after the change of owner, the end, or the new world | Epoch, unknown id or S are newer. Dropped. |
| Frames in the wrong order, twice, a second late | Per field the newest frame number wins. |
| One of several frames of a tick is late or lost, and newer ones are here | That moment is not known, and nothing counts as at rest because of it. |
| The host has passed on a player's time and values, this is lost, and an older frame of the player arrives | He passes on its values without a time: what was said once is not said again. |
| A loose event overtakes the creation of its entity, or the claim | Held back until the receiver has caught up. |
| World change, and requests under way | Below S when the new world begins: ignored. |
| "Ready" for the old scene | Names the old world: ignored. |
| The host opens three worlds in a row | Everybody ends with the last; a snapshot exists only for the current one. |
| Snapshot made, and frames of the old registry still under way | Older than S: ignored, also for the clock, because times count from the opening of the world. |
| A loose event is written when a new world opens | It is thrown away. |
| Repair, and predictions under way | Sent before S was seen: ignored. The client drops them with the snapshot: creations end, hidden things come back, then `resynced`. |
| A player leaves with claims under way | Nothing of his arrives after `Left`. |
| Claims of others for things of a leaver | The host taking them is a surprise: refused; try again. |
| He comes back under the same peer id | New connection, new counters, new snapshot. His old things belong to others. Ids go on where the host saw the last one. |
| Nothing is heard of a player for 40 s | Nothing changes. What he does then counts if nobody else has touched it. |
| The host has stood still together with her clock, and somebody says something before he has heard of it | It is from now. Nothing waits for a time that comes once more. |
| A frame arrives so late that newer ones were there before | Its values count where they are the newest; the clock of the sender does not listen to it. |
| A callback opens a new world, or ends the entity of the next callback | Callbacks for entities that have ended are left out. |

## On the wire
All integers are varints unless noted; formats of `base/bytes.hpp`. The channel says what a message is.

**Ordered, host → client:** u32 number of the first operation in it (0: none), then items, each a byte `type | from << 4` and
`Spawn` id, kind u8, info, state, streams · `Despawn` id · `State` id, state · `Owner` to u8, ids, args, streams per id · `Refused` reason u8, ids, args · `Joined`, `Left`, `Entered` (peer in `from`) · `Snapshot` S, peers, id counter, entities (large ones in several `Part`s before it) · `World` id, time base f64, description · `Event` · `Digest` · `Silent`.
**Ordered, client → host:** items `Seen` op · `Spawn` · `Despawn` · `State` · `Claim` ids, args · `Give` to, ids, args, streams per id · `Event` · `Ready` world · `Resync`.
**Frame:** number, `op`, requests sent, last number received, missing ones among the 64 before (bit mask), u32 time of sending; u8 whose time goes on (bits 0 to 3) and of which times the sender has everything (bits 4 to 7), for each of them but the sender the difference to his time, and if there are any `which frame of this flush << 1 | the last one`; then per entity id, number of fields u8, and per field `field << 1 | new time`, [difference to the time before], length u8, bytes.
**Loose:** `op`, requests sent, events.
**Event:** from u8, audience u8, entity, kind, u32 time, bytes.
Times are steps of 0.1 ms since the world's time base.

## Where this differs from the first version of this specification
- **Epoch is an `op` number, not a counter.** With "epoch + 1", a client whose claim was refused and who then got the entity by a gift or a second claim would have used the same number twice, and a late frame of the failed attempt would have counted. An `op` number is unique and equal on all machines without further rules.
- **Requests and frames carry what the sender had seen, not epochs.** One number per message instead of one per entity, and it also covers chains of requests.
- **`Owner` and `Give` carry the stream values.** Emptying the set at every change of owner ("last frames of the old owner are ignored") loses them for good when a thing changes hands twice within a round trip, or when its owner leaves while it sleeps, and every held gun would vanish for a moment at each change. The values cost about as much as the new owner sending them all again.
- **A leaver's things are taken by ordinary operations**, not by a rule that every machine applies itself.
- **What is under way at a repair is dropped, not merged.** The first version wanted confirmations to apply to the replaced registry; dropping is one rule for repair, world change and rejoin.
- **Loose events wait for what they refer to**, otherwise the first shot of a gun that was just taken would be lost.
- **A frame in every tick, also when nothing moves.** The first version sent nothing then. That needed timers for acknowledgements and for the question whether the last values had arrived, and a receiver could not tell a thing that rests from a network that stops: movements after a rest came late, or walking players jumped. A player's head never rests, so in a game the empty frames cost nothing.
- **A time counts when everything that was said with it is here.** The first version took the newest time in any header for what is known. With four players, 30 things of each and 2 % loss, what moved evenly was then shown faster or slower than that in 6 of 100 frames; now it is in 1 of 1,000.
- **Audience `owner`, `peer_silent`, `ended`** are new. The host may `give` and `despawn` what others own.

## Limits
4 peers. 8,192 entities; about 1,500 are expected, 400 of them streaming at once. Kinds are numbered from 1. Per entity 256 state fields of up to 64 KB and 128 different stream fields of up to 255 bytes, 8 KB together; 512 KB of info and state in one operation. What is larger is refused where it is written: the call returns false. No allocation in the steady state.

Measured with four machines, about 430 entities, values as large as the designs of the features say, 25 to 35 ms and 1 % loss; everything that the network puts around the bytes is included:

| KB/s | host to each | each to the host |
|---|---|---|
| nothing moves | 4.3 | 2.4 |
| 4 players | 12.8 | 5.2 |
| 4 guns with magazines | 8.1 | 3.6 |
| all of them shoot | 10.9 | 5.0 |
| 28 enemies with guns | 21.8 | 2.4 |
| 300 things and 60 doors | 12.2 | 3.4 |
| all of it at once | 48 | 9 |

With all of it the host sends 143 KB/s, and `receive` + `flush` take 3 µs per frame on it and 1.4 µs on a client; on the headset that is about 20 µs of the 500 that are allowed. Their snapshot has 80 KB, and is made or read in less than 0.3 ms (headset: 2 ms). The last values of a movement are everywhere after 0.2 s, with 10 % loss after 0.5 s, with 30 % after 1.1 s (half of the cases; one of ten takes half as long again).

What is shown of another player is 70 ms old with two players who are 20 ms apart, 85 ms with four; 120 to 130 ms with 40 ms and an uneven way.

## Checks
- `build-host.ps1 -Suite rep`, 5 s: a story for every row of the table above (`race_tests`), every call of the interface (`basic_tests`), playback over bad ways (`interp_tests`), how even the movements of the others look while everybody plays (`watch_tests`), what is seen after a headset was off, clock and all, over real sessions (`standstill_tests`), traffic, time and memory (`load_tests`), damaged messages (`fuzz_tests`), and 6,000 random games (`model_tests`). Also with `-Checked` and `-Asan`.
- **Random games** (`game.cpp` says what must hold in all of them): two to four machines do anything at any time over a bad network, in memory or through real sessions. `build/host/rep/rep_tests.exe --filter Model_InMemory --seeds 400000 --fast 1` plays 5,000 a second on three cores. A failing one says its seed; `--seed N --small 1` cuts it down to the few actions that are needed and prints what happened.
- `tests/rep/mutants.ps1`: 55 rules of this layer broken one at a time, each with the test that notices it.
- For features: `tests/rep/memory_link.hpp` is a network for tests, with delays, losses and outages from a seed.
