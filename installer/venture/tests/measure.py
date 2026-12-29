"""What the tool does when something goes wrong at home, measured: python measure.py [words out of the names of stories]
With words only those stories are told anew, and the others stay as they were measured the last time.

Every story has a server, a network (server.Line) and a data folder of its own, and starts the test build of the unchanged tool once or more. Nothing is made
to go faster: the tool waits for minutes, so the stories run side by side, in some 25 minutes. For each start it is written down when which request came, what
the tool has said on its two outputs and in its log, and when, how long nothing of the game came, and how it ended.

out\\ed341cc1\\measured.txt is for reading, measured.json has everything. No story is judged here: that does run.py."""
import argparse, concurrent.futures, ctypes, hashlib, json, pathlib, re, shutil, sys, tempfile, threading, time, traceback
sys.dont_write_bytecode = True; sys.stdout.reconfigure(encoding="utf-8")
import server
from server import GAME, OURS, SECRETS, Line, Meta, refused
from tool import Tool, meaning

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parents[1] / "out/ed341cc1"
ap = argparse.ArgumentParser()
ap.add_argument("--test-tool", default=OUT / "venture-cli-test.exe", type=pathlib.Path)
ap.add_argument("--out", default=OUT / "measured", type=pathlib.Path)
ap.add_argument("only", nargs="*")
args = ap.parse_intermixed_args()
server.TOOL = args.test_tool
Tool.LOOK = 0.5                 # there are many at the same time
room = pathlib.Path(tempfile.mkdtemp(prefix="venture-measure-"))
certs = server.certificates(room / "certs")
APK, DATA = "cdn com.rustltd.h3vr2.apk", "cdn footlong.base.hdog"
FOR_GOOD = None
INSTALL = ("install", GAME, "--build", OURS, "--to")


class Start:
    """One start of the tool, and everything that can be seen of it."""
    def __init__(self, w, *command, json_=True):
        self.w, self.began, self.told, self.sizes = w, time.monotonic(), [], []
        self.first = len(w.meta.asked); self.tries = len(w.line.tries); self.logs_before = set((w.tool.account / "logs").glob("*"))
        self.p = w.tool.start(*command, front=None if json_ else Tool.FRONT[:2])
        self.readers = [threading.Thread(target=self.hears, args=(s, name), daemon=True) for s, name in ((self.p.stdout, "stdout"), (self.p.stderr, "stderr"))]
        for t in self.readers: t.start()
        self.seen = {}; self.watcher = threading.Thread(target=self.watches, daemon=True); self.watcher.start()

    def at(self, t=None): return round((t or time.monotonic()) - self.began, 1)

    def hears(self, stream, name):
        while block := stream.read1(1 << 14): self.told.append((self.at(), name, block.decode("utf-8", "replace")))

    def looks(self):
        for f in sorted(set((self.w.tool.account / "logs").glob("*")) - self.logs_before):
            text = f.read_text("utf-8", "replace"); old = self.seen.get(f, 0)
            whole = text.rfind("\n") + 1
            for line in text[old:whole].splitlines(): self.told.append((self.at(), "log", line))
            self.seen[f] = max(old, whole)
        size = sum(self.w.tool.files(self.w.meta).values())
        if not self.sizes or self.sizes[-1][1] != size: self.sizes.append((self.at(), size))

    def watches(self):
        while self.p.poll() is None: self.looks(); time.sleep(0.25)

    def ends(self, most=1500):
        try: self.p.wait(most); left = False
        except Exception: self.p.kill(); self.p.wait(); left = True
        took = self.at(); time.sleep(0.2); self.watcher.join(3); self.looks()
        for t in self.readers: t.join(5)
        asked = [(self.at(t), k) for t, k in zip(self.w.meta.times[self.first:], self.w.meta.asked[self.first:])]
        said = "".join(x for _, where, x in self.told if where != "log")
        self.w.tool.said += said
        gaps = [(a, b) for (a, x), (b, _) in zip(self.sizes, self.sizes[1:]) if b - a > 1.5 and x]
        return {"took": took, "ended by us": left, "rc": self.p.returncode, "asked": asked, "tries": [self.at(t) for t in self.w.line.tries[self.tries:]], "told": self.told,
                "network": [(self.at(t), how) for t, how in self.w.line.changes if t >= self.began], "gaps": gaps, "meaning": meaning(said) if self.p.returncode else "", "here": sum(self.w.tool.files(self.w.meta).values())}


class World:
    n = 0; count = threading.Lock()
    def __init__(self, sign_in=True):
        with World.count: World.n += 1; folder = room / f"w{World.n}"
        self.meta = Meta(certs); folder.mkdir(); self.line = self.meta.line = Line(self.meta.port, folder / "no-names", certs)
        self.tool = Tool(args.test_tool, folder, COOP_TEST_PORT=str(self.line.port), COOP_TEST_CA=self.meta.root, COOP_TEST_NO_NAMES=str(folder / "no-names"))
        if sign_in:
            rc, _, err = self.tool.sign_in(self.meta)
            if rc: raise AssertionError(err)

    def start(self, *a, **k): return Start(self, *(a or (*INSTALL, str(self.tool.game))), **k)
    def install(self, **k): return self.start(**k).ends()

    def whole(self):
        where = list(self.tool.game.rglob("footlong.base.hdog")); 
        return bool(where) and all(hashlib.sha256((where[0].parent / f.name).read_bytes()).hexdigest() == f.sha256() for f in self.meta.files[:2] if (where[0].parent / f.name).is_file()) and (where[0].parent / self.meta.files[0].name).is_file()

    def close(self):
        slipped = [s for s in SECRETS if s in self.tool.said + self.tool.logs()]; elsewhere = self.tool.seen - {"127.0.0.1"}
        self.line.close(); self.meta.close()
        return {"of the account": slipped, "connected elsewhere": sorted(elsewhere), "unknown": self.meta.unknown}


stories = {}
def story(name, long=True):
    def add(f): stories[name] = (f, long); return f
    return add

def fails(name, faults, long=True, again=False):
    """One start with these faults; `again`: and a second one without any, when it has given up."""
    def f(w):
        w.meta.faults = {k: list(v) for k, v in faults.items()}
        r = [w.install()]
        if again and r[0]["rc"]: w.meta.faults = {}; w.line.how and w.line.comes(); r.append(w.install())
        return r
    stories[name] = (f, long)

# ---- the network of the PC is gone ----
MB = 1_000_000
for what, kind, n in (("data", DATA, 2 * MB), ("apk", APK, MB)):
    for how in ("refused", "names", "silent"):
        for seconds in (5, 60, 240, FOR_GOOD) if how != "names" else (60, FOR_GOOD):
            if what == "apk" and seconds in (5, 240): continue
            fails(f"network gone ({how}) in the {what} {'for good' if seconds is None else f'for {seconds} s'}", {kind: [("gone", n, how, seconds)]}, again=seconds is None)
    fails(f"network gone (every try is cut) in the {what} for good", {kind: [("gone", n, "reset", FOR_GOOD)]})
for kind in ("files-login", f"file {APK[4:]}", APK, f"file {DATA[4:]}", DATA):
    fails(f"network gone (refused) before the first byte, at '{kind}', for 60 s", {kind: [("gone", 0, "refused", 60)]})
fails("network gone (refused) before the first byte, at 'cdn apk', for good", {APK: [("gone", 0, "refused", FOR_GOOD)]})
for how in ("refused", "names", "silent"):
    @story(f"network gone ({how}) before the start")
    def f(w, how=how): w.line.goes(how); return [w.install()]
# ---- one connection only ----
for what, kind, n in (("data", DATA, 2 * MB), ("apk", APK, MB)):
    fails(f"cut once in the {what}", {kind: [("drop", n)]})
    fails(f"silent once in the {what}", {kind: [("silent", n)]})
    fails(f"closed in good order once in the {what}", {kind: [("end", n)]}, again=True)
    fails(f"cut once in the {what}, and at the next try no answer, always", {kind: [("drop", n), *["silent"] * 40]})
    fails(f"cut in the {what} at the same byte every time", {kind: ["always", ("drop", n)]})
    fails(f"silent in the {what} at the same byte every time", {kind: ["always", ("silent", n)]})
    fails(f"closed in good order in the {what} at the same byte every time", {kind: ["always", ("end", n)]})
    fails(f"somebody else answers for 60 s, after a break in the {what} (a router without its line, the page of a hotel)", {kind: [("gone", n, "portal", 60)]}, again=True)
    for times in (12, 13):
        step = (2 if what == "apk" else 8) * MB // 14
        fails(f"cut {times} times in the {what}, with more of it each time", {kind: [("drop", MB // 2 + step * i) for i in range(times)]})
fails("cut 5 times in the apk and once in the data", {APK: [("drop", MB // 2 + 100_000 * i) for i in range(5)], DATA: [("drop", 2 * MB)]})

# ---- the PC is asleep: this process stands still, and time goes on ----
def sleeps(w, start, seconds):
    ctypes.windll.ntdll.NtSuspendProcess(int(start.p._handle)); time.sleep(seconds)
    return lambda: ctypes.windll.ntdll.NtResumeProcess(int(start.p._handle))

def in_the_data(w, start, much=2 * MB):
    while start.p.poll() is None and w.tool.files(w.meta).get(DATA[4:] + ".part", 0) < much: time.sleep(0.05)

@story("asleep for 300 s in the data, the server has cut the connection meanwhile")
def f(w):
    w.meta.speed = 2 * MB; s = w.start(); in_the_data(w, s); wakes = sleeps(w, s, 150); w.line.goes("reset"); w.line.comes(); time.sleep(150); wakes(); w.meta.speed = None
    return [s.ends()]
@story("asleep for 300 s in the data, and the old connection stays silent")
def f(w):
    w.meta.speed = 2 * MB; s = w.start(); in_the_data(w, s); wakes = sleeps(w, s, 1); w.line.goes("old ones"); time.sleep(299); wakes(); w.meta.speed = None
    return [s.ends()]
@story("asleep for 300 s while it waits, network back when it wakes")
def f(w):
    w.meta.faults = {DATA: [("gone", 2 * MB, "refused", 200)]}; s = w.start(); in_the_data(w, s); time.sleep(20); wakes = sleeps(w, s, 300); wakes()
    return [s.ends()]
# ---- ended, and started again ----
@story("killed while it waits, and started again when the network is back")
def f(w):
    w.meta.faults = {DATA: [("gone", 2 * MB, "refused", 30)]}; s = w.start(); in_the_data(w, s); time.sleep(12); s.p.kill(); first = s.ends(); time.sleep(20)
    return [first, w.install()]
@story("killed in the middle of the apk, and started again")
def f(w):
    w.meta.speed = MB; s = w.start()
    while s.p.poll() is None and w.tool.files(w.meta).get(APK[4:] + ".part", 0) < MB: time.sleep(0.05)
    s.p.kill(); first = s.ends(); w.meta.speed = None
    return [first, w.install()]
# ---- what somebody can hear meanwhile ----
@story("without --json, network gone (refused) in the data for 150 s")
def f(w): w.meta.faults = {DATA: [("gone", 2 * MB, "refused", 150)]}; return [w.install(json_=False)]
@story("a second start asks for the downloads while the first one waits")
def f(w):
    w.meta.faults = {DATA: [("gone", 2 * MB, "refused", 40)]}; s = w.start(); in_the_data(w, s); time.sleep(10); r = []
    for command in (("--offline", "downloads", "list"), ("--offline", "status")): r.append(w.start(*command).ends(60))
    w.tool.said = ""        # that names the account, as it should
    return [s.ends(), *r]

# ---- Meta says no ----
NO = {"401": 401, "403": 403, "404": 404, "410": 410, "429": 429, "500": 500, "503": 503, "blocked (403, code 368)": refused(403, 368, 1357031), "too many (400, code 4)": refused(400, 4), "the limit inside a 200": "limit", "a page": "page"}
ASKS = ["library", "who", "trials", "item", "history", "details", "files-login"]
for name, fault in NO.items():
    for kind in ASKS:
        if name == "a page": continue
        fails(f"{name} at '{kind}'", {kind: ["always", fault]}, long=False)
    if fault == "limit": continue
    for what, kind, n in (("apk", APK, MB), ("data", DATA, 2 * MB)):
        fails(f"{name} at the first byte of the {what}", {kind: ["always", fault]}, long=False)
        if fault != "page": fails(f"{name} at the address of the {what}, first", {f"file {kind[4:]}": ["always", fault]}, long=False)
        fails(f"{name} at the resume of the {what}", {kind: [("drop", n), *[fault] * 200]}, long=False)
        if fault != "page": fails(f"{name} at the address of the {what}, at the resume", {kind: [("drop", n)], f"file {kind[4:]}": ["ok", *[fault] * 200]}, long=False)
        if name in ("429", "503", "401"): fails(f"{name} at the resume of the {what}, once", {kind: [("drop", n), fault]}, long=False)
@story("503 at 'details' three times, so only the APK is there, and a new start when Meta is well again", long=False)
def f(w):
    w.meta.faults = {"details": [503] * 4}; r = [w.install(), w.install()]
    for plan in w.tool.game.rglob("plan.json"): plan.unlink()       # and once more without what the first one has written down
    return [*r, w.install()]
# ---- one request is lost before the first byte ----
for kind in ASKS:
    fails(f"cut once at '{kind}'", {kind: ["drop"]}, long=False)
    fails(f"cut every time at '{kind}'", {kind: ["always", "drop"]}, long=kind == "files-login")
fails("no answer at 'history'", {"history": ["always", "silent"]}); fails("no answer at 'library'", {"library": ["always", "silent"]})
# ---- the sign-in ----
for kind in ("link", "answer", "profile", "who", "library", "trials"):
    @story(f"sign-in: cut once at '{kind}'", long=False)
    def f(w, kind=kind):
        w.meta.faults = {kind: ["drop"]}; began = time.monotonic(); w.meta.asked.clear(); rc, out, err = w.tool.sign_in(w.meta)
        return [{"took": round(time.monotonic() - began, 1), "rc": rc, "asked": [(0, a) for a in w.meta.asked], "told": [(0, "stderr", re.sub(r"https://\S+", "https://...", err)), (0, "stdout", "")], "session": len(w.tool.session()), "meaning": meaning(err, False) if rc else ""}]


def tells(name, runs, end):
    lines = [f"== {name}"]
    for n, r in enumerate(runs):
        asked = [k for _, k in r["asked"]]; lists = [i for i, k in enumerate(asked) if k == "history"]
        others = len(asked) - lists[1] + 1 if len(lists) > 1 else 0          # the second list of all the builds, and what comes after it
        lines.append(f"   {'then: ' if n else ''}{'ENDED BY US' if r.get('ended by us') else 'ends with ' + str(r['rc'])} after {r['took']} s; {len(asked)} requests{f', {others} of them for other builds' if others else ''}"
                     + (f"; {r['here']:,} bytes are here" if r.get("here") else "") + (f"; means: {r['meaning']}" if r["meaning"] else "") + (f"; session: {r['session']}" if "session" in r else ""))
        if r.get("network"): lines.append("      network: " + ", ".join(f"{how} at {t}" for t, how in r["network"]))
        if len(r.get("tries", [])) > len(asked) + 2: lines.append("      tries that were cut at once: " + " ".join(map(str, r["tries"])))
        if r.get("gaps"): lines.append("      nothing came: " + ", ".join(f"{a} to {b} ({b - a:.0f} s)" for a, b in r["gaps"]))
        short = [f"{t} {k.replace('com.rustltd.h3vr2.apk', 'apk').replace('footlong.base.hdog', 'data')}" for t, k in r["asked"]]
        lines.append("      asked: " + (", ".join(short) if len(short) < 60 else ", ".join(short[:20]) + f" ... {len(short) - 24} more ... " + ", ".join(short[-4:])))
        for t, where, text in r["told"]:
            for l in text.replace("\r", "\n").splitlines():
                if l.strip() and (where != "log" or not re.search(r"\] (Venture|Started by|Standalone|Steam sync|Interface language|Found \d)", l)): lines.append(f"      {t:>7} {where}: {l.strip()}")
    if any(end.values()): lines.append(f"   !! {end}")
    return "\n".join(lines) + "\n"


def one(name):
    f, _ = stories[name]; w = World(sign_in=not name.startswith("sign-in"))
    try: runs = f(w); whole = w.whole()
    except Exception: return name, {"broken": traceback.format_exc()}
    finally: end = w.close()
    return name, {"runs": runs, "whole": whole, "end": end}

def text_of(name, r):
    if "broken" in r: return f"== {name}\n   BROKEN: {r['broken']}\n"
    return tells(name, r["runs"], r["end"]) + (f"   both files are right: {r['whole']}\n" if not name.startswith("sign-in") else "")


chosen = [n for n in stories if not args.only or any(o in n for o in args.only)]
args.out.parent.mkdir(parents=True, exist_ok=True)
before = args.out.with_suffix(".json")
everything = json.loads(before.read_text("utf-8")) if args.only and before.is_file() else {}
def writes():
    these = {n: everything[n] for n in stories if n in everything}
    args.out.with_suffix(".txt").write_text("\n".join(text_of(n, r) for n, r in these.items()), "utf-8"); before.write_text(json.dumps(these, indent=1), "utf-8")
for long, workers in ((True, 60), (False, 6)):
    these = [n for n in chosen if stories[n][1] == long]
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        running = []
        for n in these:
            running.append(pool.submit(one, n)); time.sleep(1.5 if long else 0)      # not all of them sign in at once
        for r in concurrent.futures.as_completed(running):
            name, everything[name] = r.result(); print(f"{time.strftime('%H:%M:%S')} {name}", flush=True); writes()
shutil.rmtree(room, ignore_errors=True)
broken = [n for n in chosen if "broken" in everything[n] or any(everything[n]["end"].values())]
print(f"{len(chosen)} stories" + (f", broken or slipped: {broken}" if broken else ""))
sys.exit(bool(broken))
