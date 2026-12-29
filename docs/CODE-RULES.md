# Code rules

- C++20, compiled by NDK r30 clang for `aarch64-linux-android32` (the mod) and by MSVC 14.50 `/std:c++20` for x64 (host tests). Code outside `src/mod` and the hook backend must compile with both.
- Exceptions are on, RTTI is off. Our own failures and every managed exception surface as `il2::Error`; they are caught at the feature boundary (`coop::guard`), never in the middle. Nothing we write may be `noexcept` between a hook and the game function it calls.
- Everything runs on the game's main thread. No locks, no threads of our own, but for the one that takes the log to the disk (`mod/log_file.*`): it knows nothing of the game and of the mod.
- Never write to a managed reference without the write barrier, never keep a managed pointer in our own heap memory without a GC handle, never touch a Unity object without checking that it is alive.
- A new feature, hook or part sleeps by itself when somebody plays alone without the mod (ARCHITECTURE.md, "Alone"). Use a `Feature` of your own or your module's, and nothing else is to be done. Three things are: what you give back in a *later frame*, and not in `session_ended()` or `scene_leaving()`, goes back in `rest()` too, and so does what you still hold of a scene that stands: nobody tells you when it goes; if stopping in the middle would leave him stuck, say no in `can_rest()`; what can only be seen at the beginning of a scene is looked at in `watch()`. "Is it switched off?" is `state`, "does it act now?" is `on()`. `always_awake()` changes the game of those who do not want the mod: who needs it says why in the test (`lab/mod`), and every hook of such a one stands there too.
- No allocation per frame in the steady state (network, streams, puppets).
- Names say what a thing is. Comments only where the code cannot say why. No history, no version notes, no ticket numbers in comments.
- One module, one job, one owner of each piece of state. Headers explain the contract in a few lines.
- Tests can fail: for every rule there is a test that breaks when the rule is broken.
- No file of the game, no address and no generated header is committed; `src/gen/` is ignored by git. What a file needs in order to work with the game is fine: names and identifiers, and the few numbers and formulas that the mod has to have in common with it.
- Never touch the game's platform layer, nor the few members of the game that this project leaves alone: not called, not hooked, not read, not generated. Which ones these are stands in a private list, and nothing that is written here says it (`tools/bindgen/off_limits.py`).
- Log lines never contain anything of a person: no name, no address, no account id, no token, no platform name (MOD.md, 7).
