# The network layer: `src/net`, and `bytes`, `hash`, `mutation` in `src/base`

One host and up to three others, each connected to the host only, over UDP. The layers above use `net::Session` (`session.hpp`), `net::LanSearch` (`discovery.hpp`) and the types in `types.hpp`; everything else is inside. The time is an argument; there are no threads, no globals and no waiting.

| File | Job |
|---|---|
| `base/bytes` | writing and reading messages; packed numbers, positions, rotations |
| `base/hash` | 64-bit hash (XXH64) and digests, the same on every machine |
| `base/mutation.hpp` | switch for deliberately broken variants (tests only) |
| `session` | who is in: joining, numbers, coming back, kicking, silence, the host's clock |
| `discovery` | finding hosts |
| `handshake.hpp` | the messages outside of a connection |
| `transport` | connections: deliveries, acknowledgements, resends, signs of life, repair of the socket |
| `reliable`, `packet_log.hpp` | queues of the reliable deliveries; which datagram carried what and arrived |
| `rate_control` | how fast, and who may send how much |
| `host_clock.hpp`, `names`, `endpoint`, `random.hpp` | small helpers |
| `udp_socket` | the only file that talks to the system |
| `sim_network` | a bad network in memory, for the tests of every layer |

## Use

```cpp
auto session = net::Session::host(net::UdpSocket::open(net::kDefaultPort), config, listener);   // or join(socket, address, …)
every frame:   session->receive(now);   // callbacks come from here only
               … session->send(peer, bytes, net::Delivery::ReliableOrdered) …
               session->flush(now);
```
- `now` is any clock in seconds. A frame may be late by any amount.
- A callback may call everything of the session, `leave()` included, but not destroy it.
- After the end the session goes on listening and saying goodbye: call `receive` and `flush` until `finished()` (0.1 s on a good network, 4 s at most), then destroy it. Until then the port is taken.
- A goodbye waits for the reliable messages before it, 3 s at most. A program that is about to end has no time for that: it calls `leave()` and then `hurry_goodbye()` a few times, some milliseconds apart. Each call sends one datagram to everybody.
- Whoever was silent then, or was given up before, hears of the end when he writes or knocks again, also after `finished()`, as long as somebody calls `receive`.
- `leave(true)`: a host who has saved the run says so in his goodbye; the others end with `HostSaved` instead of `HostLeft`.
- `lasting_id(peer)`: on the host, the number by which that headset is known for good. Never sent on, never in the log.
- `rename(name, shapes)`: this player is called something else from now on. At any time, also while joining. The others hear it in `on_peer_renamed`; whoever comes later or searches finds the new name. The list of peers is the only place where a name stands.
- **Whose shapes the Chinese signs of a name have** (`letters::Shapes`, one word for the whole name: `Identity::shapes`, `Peer::shapes`, `FoundHost::shapes`, `TurnedAway::shapes`) is one byte beside the name wherever a name is sent: in the knock, the answer to a search, the list of the welcome, `Joined`, `Ready` and `Renamed`. 0: nobody has said it; so is a number that means nothing. It is never a sign in the name: `clean_name` would take it out.
- `Identity::about`: at most 32 bytes that the layers above say about this player, for the host alone. Nobody here reads them. The host has them in `Peer::about`, from the first callback about that player on, for they are in the knock. `tell_host(about)`: they have changed; at any time, also while joining. Nobody else hears of them.
- Joining again is a new `Session` with the same `install_id`. `may_rejoin(end_reason())` says whether it makes sense.

## The four deliveries

| | Lost | Twice | Order | Largest message |
|---|---|---|---|---|
| `Unreliable` | possible | never | any | 1160 bytes |
| `Sequenced` | possible | never | never after one that was sent later | 1160 bytes |
| `ReliableOrdered` | never | never | as sent | 1 MB |
| `ReliableUnordered` | never | never | as they arrive | 1 MB |

"Never" holds from joining until the connection ends; whoever joins again starts with nothing. Ordered and unordered messages do not wait for each other, so a shot is not held up by a snapshot. Several small messages of one flush share a datagram; each costs 2 or 3 bytes, a reliable one 4 or 5.

## Budget and speed

The rate control of each connection finds out how much the path carries. It doubles the rate every round trip at first; later the rate goes up by 5 to 25 % per round trip while it is used up. It goes down to 85 % of what arrives when datagrams begin to queue somewhere (the round trip grows by more than the usual jitter), or when more than 15 % get lost (on a path that always loses some: 10 % more than usual). There is a least speed, 64 KB/s when the round trip grows and 32 KB/s when datagrams get lost; all connections of a machine share it, or three of them could never empty the queue in front of a narrow uplink.

- **Unreliable:** `send_budget(peer)` is what the peer can take in the next flush; it grows with the time since the last one, up to 60 ms worth. More is sent as well, but waits in queues on the way and comes off the next budgets. 64 KB per flush is the end (`QueueFull`). What a flush could not send is dropped, not kept.
- **Reliable:** is sent as fast as the path allows, at most 150 KB in flight. While both want to send, each gets half. Live data counts as in flight too, but 7 KB of reliable messages may always be under way beside it: a grab or a shot does not wait until a path that has got longer is understood.
- A peer who has not been heard for a second has a budget of 0 and gets a few small datagrams per second until he is back.
- Each connection has its own queue, rate and budget. Live data of everybody goes out before anybody's bulk data, and who comes first changes with every flush.

Measured in the simulation, machines at 72 frames per second, 40 KB/s of live data beside it:

| Path | 300 KB snapshot | Notes |
|---|---|---|
| LAN | 0.18 s | 0.09 s without live data |
| good Wi-Fi, 24 ms | 0.22 s | |
| bad Wi-Fi, 70 ± 50 ms, 4 % loss | 0.5 s | |
| 5 Mbit/s uplink, 80 ms | 0.64 s | 0.58 s would be the whole uplink; datagrams wait 45 ms in front of it on average, 120 ms at worst |
| 180 ms, clean | 0.9 s | |
| phone hotspot, 2 Mbit/s, 140 ms | 1.9 s | |
| 512 kbit/s, 400 ms, 30 % loss | 23 s | everything still arrives |

Three friends behind an uplink of 1 Mbit/s, for each of whom the game wants 45 KB/s (108 % of what the line carries): live data takes 0.16 s instead of 0.04, nothing is lost, 114 KB/s arrive.

A path that gets longer for good (a relay, somebody else's upload) looks like a queue of our own for 10 to 20 s, and the rate stays at its minimum for so long. Small reliable messages do not suffer: from 40 to 500 ms, with 60 KB/s of live data, the longest gap between two of them is 0.3 s. A snapshot does: 300 KB take 7 to 16 s in that time.

## Too much waiting

`queued(peer)` is what has been accepted and has not arrived. One message over 4 MB (`max_queued`, with 48 bytes extra per message, or per 1160 bytes of a large one) and `send` answers `QueueFull`: the message is not taken, and in the next `receive()` that peer is gone (`FellBehind`). He has to join again. `send_to_all` returns the peers who did not get the message, as bits.

## Silence

| After | What |
|---|---|
| 0.5 s | a keep-alive is sent if nothing else was |
| 1 s | nothing live is sent to him any more |
| 3 s | `on_peer_silent`, on every machine; again when he is back |
| 60 s | he is lost: `on_peer_left(Lost)`; for a client whose host is silent `on_ended(Lost)`. A guest of the mod waits for 300 s (`TransportConfig::lost_after`; MOD.md, 4). Not counted is the time in which this machine could not send to him for want of a network: that says nothing about him |
| 300 s | he is lost all the same (`own_outage`) |

- `announce_silence(seconds)` makes the others wait longer than 60 s if needed; 0 takes it back. It goes out at once in three datagrams, and then with every one until it is confirmed. Call it as early as possible and let a few frames pass (`silence_confirmed()`).
- **Standing still.** Time between two calls counts at most 0.25 s, so whoever stood still (headset taken off, level loaded) does not blame the others, and none of his timers runs out. What waited comes as fast as the path allows, beginning with his first frame. For the connection it makes no difference whether his clock went on or stood still too; for the time of the session it does, see below.
- A host who stood still for more than a minute gives everybody 5 s to speak up.
- **Another address** (another access point, a new lease, a router that forgot): the connection goes on with the first datagram from there. `host_address()` tells a client where it has heard the host last, also after the end: that is where to look for him first, and not where he was once asked. While the host is silent a client can ask in more places: every datagram goes to one of `look_also_at()` too, in turn. He can have got another address, or his first one back, while nobody could tell; if he knows the client still the connection goes on from there, else he says so. But not to know a client is easy for a stranger, too, who has that address now: that answer ends the connection only when nothing was heard for a minute, unless it comes from where the host was heard last.
- **Dead sockets.** When sending fails, the socket is opened again every second. When nothing at all is heard for 4 s, then 8, 16, 30, it is opened again as well, for sockets that die without saying so. The port stays.
- Whoever gets a datagram of a connection that he does not know (any more) says so. A client whom the host has given up, or whose host has started anew, ends with `Forgotten` within a round trip.

## Joining

1. The client sends a **knock** every 0.3 s, outside of any connection, with name and its `shapes`, version, `compat`, install id, a random token and what is to be said about him (`about`). After `join_timeout` (10 s) without an answer: `NoAnswer`.
2. The host answers with a **refusal** (`OtherVersion`, `Full`, `Closed`, `Kicked`; with his version and game build, `explain()` makes a sentence of it), or opens the connection with that token and sends the **welcome** through it: number, everybody who is there, his clock.
3. The client is `Active` and says so, and what he is called and what there is to be said about him by now, for both can have changed since he knocked. Only then, or with whatever else of his comes through first, he is a player for the host and the others. Knocks that arrive late, twice, or in a heap after the host stood still never become players. A token is good for one connection.

- **`compat` alone decides** who may play together. Version text and game build are for the sentence; the content hash is passed on for a warning.
- **Another version** is a matter for both, so the host hears of it too: `on_turned_away` with name, version and game build, `explain()` makes a sentence of that as well, with no more of the name than eleven letters: what he has to do stands behind it, and a message is cut at its end. Each one is mentioned once, again after half a minute at the earliest, and no more than six of them in that time.
- **Numbers.** 0 is the host. A new player gets the lowest number that is not kept for somebody; the number of a player who left is kept for 5 minutes. With the same install id he gets it back (`Peer::returned`), also when new players are not let in at the moment (`set_open(false)`).
- **The same install id again** while the old connection still exists (crash, new port): the old player leaves (`Lost`), then the new one joins. Not while the old one is still heard: then the knock is an old one, or two machines have the same id (a warning in the log). The second of two such machines never gets in, so the id must not be in a file that people hand on.
- **Kick:** he is told, and his install id is refused for the rest of this session. `drop()` ends the connection only.
- Names are cleaned on both sides, also when somebody changes his (he tells the host, the host everybody else, and those who are just coming in): valid UTF-8, no control, invisible or direction characters, 32 characters. Angle brackets stay: a text field with rich text must not interpret them. A backslash becomes a slash, because the game's texts take it for the beginning of a command ("\n", "\u003C") and cannot be told to leave all of them alone.
- **Where else the host is.** With the welcome he tells the addresses that he has besides (`set_addresses`: Wi-Fi, a VPN; at most four), as they are at that moment. `addresses()` keeps them for the guest, also after the end: for finding him another day.
- `HostLeft`, `HostSaved`, `Kicked` and `Refused` are final. After `NoAnswer`, `Lost`, `Forgotten`, `FellBehind` and `BadData` it is worth trying again.

## The host's clock

`host_time(now)` is good from the first callback on (within half a round trip), and within about 15 ms soon after. Corrections are spread (2 % faster or slower), so it runs neither backwards nor in jumps. After a clock has stood still it is wrong until the next answer, about half a second, and then jumps. If it was the host's it jumps back: what the layer above makes of that is in REP-LAYER.md (Time, Playback).

While somebody uploads beside one of the two, one direction takes longer, and every answer is wrong by half of that. So the quickest answer counts for a long time: its trip is taken as 0.2 ms longer for every second of its age. 300 ms more on one way do no harm for 25 minutes. Then the time moves over slowly by those 150 ms, and back when the upload ends.

## Finding hosts

`LanSearch` asks in four ways, at each port in `SearchConfig::ports` (47777):

- 255.255.255.255 every second. A VPN on the headset can swallow it without a word.
- The broadcast address of each network the headset is in, every second. It gets past such a VPN if that lets the local network alone.
- One by one, for hosts that hear no broadcasts: the own /24 from the nearest address outwards, spread over 2 s, every 5 s. Up to a /22 (1022 addresses) the whole network, the own /24 first and then the nearest: a round takes 5 s, then it rests for 5 s. Of a larger network only the own /24. Every address where nobody is costs the Wi-Fi a few broadcasts of the system (ARP), so it never asks more than 200 addresses a second. Some Android devices throw broadcasts away unless an app holds a certain lock; whether headsets do has not been tried.
- Every host it has found, and `SearchConfig::also` (typed addresses, with their own port), directly, every second.

The second and third way need to know the networks. `set_networks(local_networks())` once a second keeps that up to date while the list is open: the Wi-Fi can come late, or be another one. A new network is asked at once.

**Asking for a run.** With `SearchConfig::run` every question names one run by its number, and every answer says whether this host plays it now (`Session::set_run`) or something else. A host never says by himself what he plays: whoever does not know the number hears nothing of it.

A host leaves the list 3.5 s after his last answer. One that answers from two addresses is listed once.

## Limits for the layers above

- 4 players; a client reaches the host only.
- Unreliable messages up to 1160 bytes, reliable ones up to 1 MB. A message is handed over in one piece: a large one costs its receiver the time in one frame.
- 1024 reliable units per queue under way at once, so about 1000 small messages per round trip. Many tiny operations belong in one message.
- After a standstill, what was sent in its first second arrives in one heap: look at the time in it.
- Nothing is encrypted or signed. Datagrams are checked for damage, not for bad will.
- IPv4 only.

## Format

Little-endian; lengths are varints. **The header, the messages outside and the "over" answer never change** (new fields go to the end): that is how two versions tell each other that they do not fit. Everything else belongs to `compat`.

```
datagram    u16 magic 0x4348 | u32 check | u8 kind | body              at most 1200 bytes, 28 more for IP and UDP
            check: low half of XXH64 of all that follows, seed = magic
kind 1      u32 token | u16 packet number | chunks                     a connection
kind 2      message                                                    outside of any connection
kind 3      u32 token | u8 code                                        this connection is over; 0: I do not know it

chunk       u8 kind + flags (0x10 of the session itself, 0x20 fragment)
 1 ack          u16 newest | varint ms it waited | u8 runs | varint got { varint missing | varint got }
 2 unreliable   length | bytes
 3 sequenced    length | bytes                                         order: the packet number
 4 ordered      u16 sequence [ u16 index | u16 count ] length | bytes
 5 unordered    the same, with its own sequence
 6 notice       u16 number | varint seconds                            announced silence
 7 close        u8 code

message     1 question  u32 mark | u64 run asked for, 0: none
            2 answer    u32 mark | version | u8 players | u8 max | u8 has room | u64 host | name | u8 that run: 0 not asked, 1 played here, 2 not | u8 shapes
            3 knock     u32 token | version | u64 install id | u64 content hash | f64 time | name | u8 length | about | u8 shapes
            4 refusal   u32 token | u8 reason | version | u8 players | u8 max
            version     u64 compat | u32 game build | text
            shapes      of the Chinese signs in the name: 0 nobody has said it, 1 Japan, 2 Korea, 3 China, 4 Taiwan, 5 Hong Kong
```
The number of the run, the word about it, what stands about somebody in his knock and the shapes have come later: whoever does not know them leaves them out, and a missing one is 0, or empty. Nothing that is wrong with the last two makes a knock unreadable: whoever comes with another version has to be told so.
Why a connection is over: 1 left, 2 kicked, 3 the session has ended, 4 replaced by a newer one of the same player, 5 dropped, 6 the session has ended and the run is saved.
Every packet has a number and is acknowledged as a whole. It counts as lost when a later one has arrived and its answer is overdue (round trip + 4 deviations); what was reliable in it goes into a new packet. An acknowledgement travels with the next data, or alone after 20 ms or four packets. Large messages are cut into fragments of 1160 bytes. What the session says inside a connection is described at the top of `session.cpp`.

## Tests

```powershell
.\build-host.ps1 -Suite net                  # everything, about 5 s; with -Checked -Asan 3 min
.\tests\net\mutants.ps1                      # 60 broken variants, each must be caught by its test; about 15 s
.\build-host.ps1 -Suite net -Asan            # with the address sanitizer, about 40 s
.\build.ps1 -Only src\net,src\base           # compiles for the headset, warnings are errors
# long fuzzing, about 10 ms per seed; a failure prints its seed and how to repeat it
.\build-host.ps1 -Suite net -Filter Fuzz_Sessions  -TestArgs '--start','1000','--seeds','5000'
.\build-host.ps1 -Suite net -Filter Fuzz_Datagrams -TestArgs '--start','1000','--seeds','5000'
```
- `Soak`: ten minutes of four players at 150 ± 30 ms with 10 % loss, duplicates and stragglers; outages of 3 s, headsets taken off for 40 s (the host's too), a new address, a dead socket, a loading level, one who leaves and comes back. Every reliable message must be there. Then all kinds of networks from a LAN to 512 kbit/s with 30 % loss.
- `Fuzz_Sessions`: random evenings (joining, leaving, crashing, standing still, outages, kicks, new names, host restarts) with a ledger of every message. `--loud 1` tells the story of a seed.
- `Fuzz_Datagrams`: datagrams changed on their way but right on the outside: nobody may crash, hang or take memory without end.
- A new rule gets a `COOP_MUT("name")` that breaks it and a line in `tests/net/mutants.txt`.
- For the tests of the layers above: `SimNetwork` has loss, jitter, bursts, limited uplinks, outages, address changes, sockets that die and VPNs that swallow broadcasts; `Session` takes any `DatagramSocket`. Give every session another `seed`.

## Not tried

Real headsets, real Wi-Fi, a real broadcast between two machines. The sockets have been used on this PC over loopback only; the Android side of `udp_socket.cpp` has been compiled, not run.
