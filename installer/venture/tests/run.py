"""The tests of venture-cli without Meta: python run.py. What each one is for stands in README.md.

--tool       the exe that goes out, Venture's own. It is only started without a network: with --offline, or with a proxy that leads nowhere.
--test-tool  the same unchanged source with own-server.patch: whatever it asks goes to server.py on this PC."""
import argparse, hashlib, json, pathlib, re, shutil, socket, sys, tempfile, threading, time, traceback, zipfile
sys.dont_write_bytecode = True; sys.stdout.reconfigure(encoding="utf-8")
import server
from server import GAME, OURS, PACKAGE, SECRETS, Line, Meta
from tool import IN_THE_EXE, WORDS, Tool, meaning

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parents[1] / "out/ed341cc1"
ap = argparse.ArgumentParser()
ap.add_argument("--tool", default=OUT / "venture-cli.exe", type=pathlib.Path)
ap.add_argument("--test-tool", default=OUT / "venture-cli-test.exe", type=pathlib.Path)
ap.add_argument("--package", default=OUT / "venture-cli-0.3.3-ed341cc1-source.zip", type=pathlib.Path)
ap.add_argument("--long", action="store_true", help="also the one that takes five minutes")
ap.add_argument("only", nargs="*")
args = ap.parse_intermixed_args()
server.TOOL = args.test_tool

room = pathlib.Path(tempfile.mkdtemp(prefix="venture-tests-"))
certs = server.certificates(room / "certs")
tests, n = [], 0
SIGN_IN = ["link", "answer", "profile", "who", "library", "who", "trials"]
BUILDS = ["library", "who", "trials", "item", "history"]
INSTALL = BUILDS + ["item", "details", "files-login"]


def test(f):
    tests.append(f); return f

def equal(is_, should, what=""):
    if is_ != should: raise AssertionError(f"{what}\n      is:     {is_}\n      should: {should}")

def folder():
    global n; n += 1
    return room / f"t{n}"

def a_tool(meta, exe=None):
    return Tool(exe or args.test_tool, folder(), COOP_TEST_PORT=str(meta.port), COOP_TEST_CA=meta.root)

def signed_in(meta, exe=None):
    t = a_tool(meta, exe)
    rc, _, err = t.sign_in(meta)
    equal((rc, err.count("\n") > 3), (0, True), err)
    meta.asked.clear()
    return t

def install(t):
    return t.run("install", GAME, "--build", OURS, "--to", str(t.game))

def files_are_right(t, meta):
    where = t.game / PACKAGE / f"200522-{OURS}"
    for f in meta.files[:2]:
        equal(hashlib.sha256((where / f.name).read_bytes()).hexdigest(), f.sha256(), f.name)
    equal(sorted(p.name for p in where.iterdir()), sorted([f.name for f in meta.files[:2]] + ["plan.json"]), "what lies in the folder")

def nothing_slipped(t, meta):
    """Only this PC, nothing that the server doesn't know, and no word of the account in what the tool says or writes down."""
    equal(t.seen - {"127.0.0.1"}, set(), "connected to")
    equal(meta.unknown, [], "asked for something unknown")
    equal([s for s in SECRETS if s in t.said + t.logs()], [], "of the account")

def went_wrong(t, meta, what, rc=1):
    code, out, err = install(t)
    equal((code, meaning(out + err)), (rc, what), out + err)
    nothing_slipped(t, meta)
    return out + err


# ---- the exe that goes out ----
@test
def it_is_ventures_own():
    t = Tool(args.tool, folder())
    equal(t.run("--version")[:2], (0, "Venture 0.3.3\r\n"))

@test
def every_sentence_that_the_installer_knows_stands_in_it():
    text = args.tool.read_bytes()
    equal([w for _, words in WORDS for w in words if IN_THE_EXE.get(w, w).encode() not in text], [], "missing")

@test
def the_first_meaning_that_fits_counts():
    for said, signed_in, what in (
        ("GraphQL request failed (HTTP 400: too many calls, code 4). Sign in again.", True, "pause"),
        ("GraphQL request failed (HTTP 403: blocked, code 368). Sign in again.", True, "blocked"),
        ("File server refused the transfer (HTTP 429). Sign in again.", True, "pause"),
        ("File server refused the transfer (HTTP 403). Try signing in again.", True, "refused"),
        ("Sign-in failed (HTTP 401). Try signing in again.", False, "not accepted"),
        ("The file server does not hand this build out to this account (HTTP 404).", True, "not handed out"),
        ("GraphQL request failed (HTTP 404).", True, "unknown"),
        ("could not refresh the Meta library: x. No game matches", True, "connection"),
        ("No game matches", True, "not owned")):
        equal(meaning(said, signed_in), what, said)

@test
def it_needs_nothing_but_windows_and_names_nobody():
    text = args.tool.read_bytes()
    dlls = [l.split()[-1].lower() for l in (OUT / "logs/venture-cli-dlls.txt").read_text().split("\n") if l.strip()]
    windows = pathlib.Path(r"C:\Windows\System32")
    equal([d for d in dlls if not d.startswith("api-ms-win-crt-") and not (windows / d).is_file()], [], "not of Windows")
    import os
    equal([w for w in (os.environ["USERNAME"], os.environ["COMPUTERNAME"], "COOP_TEST_PORT") if w.encode() in text], [], "stands in it")

@test
def without_a_network_it_refuses():
    t = Tool(args.tool, folder())
    rc, out, err = t.run("--offline", "install", GAME, "--build", OURS, "--to", str(t.game))
    equal((rc, "This needs a connection" in err), (1, True), err)
    equal(t.seen, set(), "connected to")

@test
def a_closed_way_out_is_told_as_the_connection():
    t = Tool(args.tool, folder())           # HTTPS_PROXY is a closed port of this PC
    rc, _, err = t.run("accounts", "sign-in")
    equal((rc, meaning(err)), (1, "connection"), err)
    equal(t.seen - {"127.0.0.1"}, set(), "connected to")
    equal(t.session(), [])

@test
def to_sign_in_it_asks_one_host_and_that_is_metas():
    """A proxy of our own writes down where it wants to go, and lets nothing through."""
    hosts = []
    s = socket.create_server(("127.0.0.1", 0))
    def refuse():
        while True:
            try: c, _ = s.accept()
            except OSError: return
            hosts.append(c.recv(4096).split(b"\r\n")[0].decode()); c.sendall(b"HTTP/1.1 403 No\r\nContent-Length: 0\r\n\r\n"); c.close()
    threading.Thread(target=refuse, daemon=True).start()
    t = Tool(args.tool, folder(), HTTPS_PROXY=f"http://127.0.0.1:{s.getsockname()[1]}")
    rc, _, err = t.run("accounts", "sign-in"); s.close()
    equal((rc, meaning(err), hosts), (1, "connection", ["CONNECT meta.graph.meta.com:443 HTTP/1.1"]), err)
    equal(t.seen - {"127.0.0.1"}, set(), "connected to")

@test
def the_source_package_is_whole_and_has_nothing_without_a_licence():
    with zipfile.ZipFile(args.package) as z:
        names = z.namelist(); top = names[0].split("/")[0] + "/"
        equal([x for x in names if "steamworks" in x.lower() or "/hle/steam/" in x or "/codegen/steam/" in x], [], "left out")
        venture = HERE.parent
        ours = [p for p in venture.rglob("*") if p.is_file() and "tests" not in p.parts]
        equal([p.name for p in ours if z.read(top + p.relative_to(venture).as_posix()) != p.read_bytes()], [], "not as in the repository")
        rows = [l.split("\t") for l in (venture / "sources.tsv").read_text("utf-8").splitlines()[1:]]
        libraries = [r for r in rows if r[3] in ("in the exe", "only to configure") and r[0] != "venture"]
        equal(len(libraries), 12)
        since = next(r for r in rows if r[4].endswith(".patch"))
        equal(hashlib.sha256(z.read(top + since[4])).hexdigest(), since[6], "what Venture has changed since")
        equal([r[4] for r in libraries if hashlib.sha256(z.read(f"{top}libraries/{r[4]}")).hexdigest() != r[6]], [], "another archive")
        # Venture's own files are those of its main at that commit, byte for byte, and none is missing but those of the three folders. The archive of 0.3.3 has the three
        # folders and says which file can be started; everything else comes out of the package. All of it together has to give the number that git has for that commit.
        import tarfile
        archive = next((p for up in HERE.parents for p in [up / "tools/_downloads/venture-src-0.3.3/venture-0.3.3-src.tar.gz"] if p.is_file()), None)
        equal(hashlib.sha256(archive.read_bytes()).hexdigest(), rows[0][6], "Venture's archive")
        out_ = ("third_party/steamworks/", "src/runtime/hle/steam/", "tools/codegen/steam/")
        with tarfile.open(archive) as tar:
            theirs = {m.name.split("/", 1)[1]: (b"100755" if m.mode & 0o100 else b"100644", tar.extractfile(m).read()) for m in tar if m.isfile()}
        here = {x[len(top) + 7:]: z.read(x) for x in names if x.startswith(top + "source/")}
        equal(set(here), {k for k in theirs if not k.startswith(out_)}, "the same files as in 0.3.3")
        changed = sorted(k for k in here if here[k] != theirs[k][1])
        equal(changed, sorted(re.findall(r"^diff --git a/(\S+) b/\1$", z.read(top + since[4]).decode(), re.M)), "changed since 0.3.3")
        equal(tree({k: (mode, here.get(k, bytes_)) for k, (mode, bytes_) in theirs.items()}), TREE, "git's number for all of them")
        print(f"      ({len(here)} files of Venture's, {len(theirs) - len(here)} left out; {len(changed)} are not as in 0.3.3, and all of them as in its commit {since[1][:9]})")

TREE = "ca3ee7cc9326b35d24f18e25133a15db8f6275b1"

def tree(files):
    """What git calls a folder with these files: path -> (mode, bytes)."""
    def name(kind, body): return hashlib.sha1(f"{kind} {len(body)}\0".encode() + body).digest()
    folders, entries = {}, []
    for path, (mode, body) in files.items():
        first, _, rest = path.partition("/")
        if rest: folders.setdefault(first, {})[rest] = (mode, body)
        else: entries.append((first.encode(), mode, name("blob", body.replace(b"\r\n", b"\n") if path.endswith(".cmd") else body)))      # git keeps those of Windows with the ends of lines of the others
    entries += [(f.encode(), b"40000", bytes.fromhex(tree(inside))) for f, inside in folders.items()]
    entries.sort(key=lambda e: e[0] + (b"/" if e[1] == b"40000" else b""))
    return name("tree", b"".join(mode + b" " + n + b"\0" + h for n, mode, h in entries)).hex()

@test
def the_notices_hold_every_licence_word_for_word():
    import io, tarfile
    notices = (HERE.parent / "NOTICES.txt").read_text("utf-8")
    where = {"curl-8.14.1": ["COPYING"], "nlohmann_json-3.12.0": ["LICENSE.MIT", "LICENSES/Apache-2.0.txt"], "miniz-3.0.2": ["LICENSE"], "webp-1.5.0": ["COPYING", "PATENTS"], "stb-2c980bb": ["LICENSE"]}
    with zipfile.ZipFile(args.package) as z:
        top = z.namelist()[0].split("/")[0]
        for archive, texts in where.items():
            with tarfile.open(fileobj=io.BytesIO(z.read(f"{top}/libraries/{archive}.tar.gz"))) as tar:
                for name in texts:
                    m = next(m for m in tar.getmembers() if m.name.split("/", 1)[-1] == name)
                    text = tar.extractfile(m).read().decode("utf-8").replace("\r\n", "\n").strip("\n")
                    equal(text in notices, True, f"{archive}: {name}")
    # And whatever the link line names is named in them.
    line = next(l for l in (OUT / "logs/venture-cli-build.ninja").read_text("utf-8").split("\n") if "LINK_LIBRARIES" in l and "libventure_launcher_core.a" in l and "libcurl.a" in l and "imgui" not in l)
    linked = {p.split("/")[-1] for p in line.split() if p.endswith(".a")}
    equal(linked, {"libventure_launcher_core.a", "libventure_ovrplatform.a", "libventure_common.a", "libminiz.a", "libwebpdecoder.a", "libcurl.a", "libventure_i18n.a"}, "linked in")


# ---- against our own server ----
@test
def the_whole_way():
    with Meta(certs) as meta:
        t = a_tool(meta)
        rc, _, err = t.sign_in(meta)
        equal(rc, 0, err); equal(meta.asked, SIGN_IN, "the sign-in asks"); meta.asked.clear()
        equal(len(t.session()), 1)
        plain = t.session()[0].read_bytes()
        equal([k for k in server.KEYS.values() if k.encode() in plain], [], "readable in the file of the session")
        # The list that came with the sign-in is read without asking again.
        rc, out, err = t.run("--offline", "library"); t.said = ""      # it names the account
        equal([g["id"] for g in json.loads(out) if g.get("package") == PACKAGE], [GAME]); equal(meta.asked, [])
        rc, out, err = t.run("builds", GAME)
        equal([b["binaryId"] for b in json.loads(out) if b["versionCode"] == "200522"], [OURS]); equal(meta.asked, BUILDS, "builds asks"); meta.asked.clear()
        rc, out, err = install(t)
        equal((rc, json.loads(out)), (0, {"queued": 1, "failed": []}), err)
        apk, data = (f.name for f in meta.files[:2])
        equal(meta.asked, INSTALL + [f"file {apk}", f"cdn {apk}", f"file {data}", f"cdn {data}"], "the download asks")
        files_are_right(t, meta); nothing_slipped(t, meta); meta.asked.clear()
        equal(t.run("--offline", "accounts", "remove", "1", "--yes")[:2], (0, ""))
        equal(t.session(), [])
        rc, _, err = t.run("--offline", "accounts", "remove", "1", "--yes")
        equal((rc, "No account matches" in err), (1, True), err)
        equal(meta.asked, [], "removing asks")
        nothing_slipped(t, meta)

@test
def what_it_asks_besides_when_the_game_is_here():
    """Not of use to us, and it can't be switched off: with files of the game in a folder it knows, it asks for the store page, and
    for a sign-in of the game itself when Meta has given no name for the account. Never more than this."""
    with Meta(certs) as meta:
        for nameless in (False, True):
            meta.nameless = nameless; most = 0; kinds = set()
            for n in range(4):
                t = signed_in(meta); install(t); time.sleep(0.3); besides = extra(meta.asked, INSTALL)
                meta.asked.clear(); meta.unknown.clear(); t.run("builds", GAME); time.sleep(0.3); again = extra(meta.asked, BUILDS)
                most = max(most, len(besides), len(again)); kinds |= set(besides) | set(again) | set(meta.unknown); meta.asked.clear(); meta.unknown.clear()
            print(f"      ({'no name' if nameless else 'a name'} for the account: at most {most} besides in one start: {sorted(kinds)})")
            equal(most <= 4 and kinds <= {"item", "details", "game-login", "GET graph.oculus.com/me"}, True, str(kinds))

def extra(asked, usual):
    """What was asked besides the usual, without the files themselves."""
    rest = [a for a in asked if not a.startswith(("file ", "cdn "))]
    for u in usual:
        if u in rest: rest.remove(u)
    return rest

@test
def an_answer_of_another_sign_in_does_no_harm():
    with Meta(certs) as meta:
        t = a_tool(meta)
        rc, _, err = t.sign_in(meta, first=["oculus://made-up/?token=0123456789abcdef&blob=x", "nonsense"])
        equal((rc, meaning(err), "That has no oculus:// address" in err), (0, "not ours", True), err)

@test
def a_long_answer():
    with Meta(certs) as meta:
        equal(a_tool(meta).sign_in(meta, blob_size=30000)[0], 0)

@test
def a_short_break_in_the_apk_it_heals_itself():
    with Meta(certs) as meta:
        t = signed_in(meta); apk = meta.files[0].name
        meta.faults = {f"cdn {apk}": [("drop", 1_000_000)]}
        rc, said, ended = t.run_watched("install", GAME, "--build", OURS, "--to", str(t.game))
        equal((rc, ended), (0, False), said); files_are_right(t, meta)
        equal([a for a in meta.asked if " from " in a], [f"cdn {apk} from 1000000"]); equal(meta.asked.count("history"), 1)

@test
def a_break_in_the_data_it_heals_itself_too():
    """And it says nothing of it, neither on its outputs nor in its log."""
    with Meta(certs) as meta:
        t = signed_in(meta); data = meta.files[1].name
        for n, fault in enumerate((("drop", 2_000_000), "drop", ("drop", 1_000_000))):
            t = signed_in(meta); meta.faults = {f"cdn {data}": [fault]}; before = t.logs()
            rc, out, err = install(t); equal((rc, err), (0, ""), out + err); files_are_right(t, meta); nothing_slipped(t, meta)
            equal([a for a in meta.asked if " from " in a], [f"cdn {data} from {fault[1]}"] if n != 1 else []); equal(meta.asked.count("history"), 1)
            equal([l for l in t.logs()[len(before):].splitlines() if re.search(r"retry|lost|interrupt|Network|connection", l)], [], "in the log")

@test
def closed_in_good_order_the_data_is_not_tried_again():
    """That is no lost connection for it. What is here stays, and a new start goes on."""
    with Meta(certs) as meta:
        t = signed_in(meta); data = meta.files[1].name; meta.faults = {f"cdn {data}": [("end", 2_000_000)]}
        went_wrong(t, meta, "connection"); equal(meta.asked.count(f"file {data}"), 1, "tried once"); equal(t.files(meta)[data + ".part"], 2_000_000, "what is here stays")
        meta.asked.clear(); rc, _, err = install(t); equal(rc, 0, err); files_are_right(t, meta)
        equal([a for a in meta.asked if " from " in a], [f"cdn {data} from 2000000"]); nothing_slipped(t, meta)

@test
def before_the_first_byte_it_tries_only_once():
    """The list of the account may be missing, the one from the sign-in is taken then. Every other question to Meta ends it."""
    with Meta(certs) as meta:
        for kind, rc in (("library", 0), ("trials", 0), ("item", 1), ("history", 1), ("details", 1), ("files-login", 0)):
            t = signed_in(meta); meta.faults = {kind: ["drop"]}; is_, out, err = install(t)
            equal((is_, meaning(out + err) if is_ else "", "could not refresh the Meta library" in err), (rc, "connection" if rc else "", kind == "library"), kind + ": " + out + err)
            if rc: equal(meta.asked[-1], kind, "nothing is asked after it")

@test
def it_waits_twelve_times_and_then_it_gives_up():
    """2, 4, 8, 16 and then 30 seconds, four and a half minutes in all: only with --long."""
    if not args.long: return print("      (not looked at: --long)")
    with Meta(certs) as meta:
        meta.line = Line(meta.port); data = meta.files[1].name
        t = Tool(args.test_tool, folder(), COOP_TEST_PORT=str(meta.line.port), COOP_TEST_CA=meta.root)
        equal(t.sign_in(meta)[0], 0); meta.asked.clear(); meta.line.tries.clear(); meta.faults = {f"cdn {data}": [("gone", 2_000_000, "reset", None)]}
        began = time.monotonic(); rc, out, err = install(t); took = time.monotonic() - began; tries = [t_ for t_ in meta.line.tries if t_ > meta.line.changes[0][0]]
        # At the very end it can ask for the page of the game in the store once more (what_it_asks_besides_when_the_game_is_here).
        equal((rc, meaning(out + err), len(tries) in (12, 13)), (1, "connection", True), f"{out}{err}{tries}"); tries = tries[:12]
        between = [b - a for a, b in zip([meta.line.changes[0][0], *tries], tries)]
        equal(all(w <= b < w + 3 for w, b in zip([2, 4, 8, 16] + [30] * 8, between)), True, f"{between}"); equal(270 <= took < 300, True, f"{took}")
        meta.line.close()

@test
def meta_wants_a_pause():
    with Meta(certs) as meta:
        for kind in ("link", "answer", "who"):
            meta.faults = {kind: [429]}
            t = a_tool(meta); rc, _, err = t.sign_in(meta)
            equal((rc, meaning(err), t.session()), (1, "pause", []), err)
        meta.faults = {}; apk, data = (f.name for f in meta.files[:2])
        for kind, fault in (("details", 429), ("item", "limit"), ("history", 429), (f"file {apk}", 429), (f"file {data}", 429)):
            t = signed_in(meta); meta.faults = {kind: [fault]}
            went_wrong(t, meta, "pause")
            asked = list(meta.asked)            # but for the page in the store, which it can ask for at the very end (what_it_asks_besides_when_the_game_is_here)
            while asked[-1] in ("item", "details") and asked[-1] != kind: asked.pop()
            equal(asked[-1], kind, "nothing is asked after the no")

@test
def refused_when_the_apk_goes_on_it_says_so():
    """It tries it three times, after 3 and after 10 seconds, and then it says what Meta has said. No other build is asked for."""
    with Meta(certs) as meta:
        apk = meta.files[0].name; meta.delay = 0.1
        for fault, what in ((429, "pause"), (401, "refused"), (403, "refused"), (404, "not handed out"), (410, "refused"), (503, "connection"), ("page", "refused")):
            t = signed_in(meta); meta.faults = {f"cdn {apk}": [("drop", 1_000_000)] + [fault] * 20}
            _, said, ended = t.run_watched("install", GAME, "--build", OURS, "--to", str(t.game)); equal((ended, meaning(said)), (False, what), said)
            equal((meta.asked.count("history"), [a for a in meta.asked if "another build" in a]), (1, []), f"the list of all builds, and other builds: {meta.asked}")
            equal(sum(a.startswith(f"cdn {apk}") for a in meta.asked) <= 4, True, str(meta.asked)); equal(t.files(meta), {apk + ".part": 1_000_000}, "what is here stays")
            equal([s for s in SECRETS if s in t.said + t.logs()], [], "of the account"); meta.faults = {}
            # Later the same command goes on there.
            meta.asked.clear(); rc, _, err = install(t); equal(rc, 0, err); files_are_right(t, meta); equal([a for a in meta.asked if " from " in a], [f"cdn {apk} from 1000000"])

@test
def the_rest_of_the_apk_never_comes():
    """The server hands out what is here already, and nothing of the rest, three times. Only then it asks for all the other builds, to put the APK together from pieces, and says at
    the end that the rest is missing at Meta. Its log says it before that: whoever reads it there can end it. Counted with 13 builds, as Meta has them."""
    with Meta(certs) as meta:
        apk = meta.files[0].name; meta.delay = 0.1; command = ("install", GAME, "--build", OURS, "--to")
        others = lambda: len(extra(meta.asked, INSTALL)) + sum("another build" in a for a in meta.asked)
        for name, fault in (("cut", ("drop", 1_000_000)), ("closed in good order", ("end", 1_000_000))):
            t = signed_in(meta); meta.faults = {f"cdn {apk}": ["always", fault]}; rc, out, err = install(t); alone = others()
            equal((rc, "stops sending this version at" in out, meaning(out)), (1, True, "connection"), out + err)
            t = signed_in(meta); _, said, ended = t.run_watched(*command, str(t.game)); time.sleep(0.5); first = others(); equal((ended, meaning(said)), (True, "connection"), said)
            meta.asked.clear(); _, said, ended = t.run_watched(*command, str(t.game)); time.sleep(0.5); second = others(); equal((ended, meaning(said)), (True, "connection"), said)
            equal(t.files(meta), {apk + ".part": 1_000_000}, "what is here stays"); equal([s for s in SECRETS if s in t.said + t.logs()], [], "of the account"); meta.faults = {}
            print(f"      ({name}: left alone it asks {alone} times for the other builds; ended from outside {first} times, and {second} in the next start)")
            equal(alone > 20 and max(first, second) <= 6, True)

@test
def refused_at_the_first_byte_of_the_apk_it_ends_at_once():
    with Meta(certs) as meta:
        t = signed_in(meta); meta.faults = {f"cdn {meta.files[0].name}": [429]}
        went_wrong(t, meta, "pause"); equal(meta.asked, INSTALL + [f"file {meta.files[0].name}", f"cdn {meta.files[0].name}"])

@test
def the_library_wants_a_pause_during_the_sign_in():
    """The account is there although the command ends with 1: the installer has to look for the file."""
    with Meta(certs) as meta:
        meta.faults = {"library": [429]}
        t = a_tool(meta); rc, _, err = t.sign_in(meta)
        print(f"      (ends with {rc}, session: {len(t.session())})")
        equal((meaning(err) if rc else "pause", len(t.session())), ("pause", 1), err)

@test
def this_build_is_not_offered_any_more():
    with Meta(certs) as meta:
        t = signed_in(meta); meta.offered = False
        went_wrong(t, meta, "not handed out"); equal(meta.asked, BUILDS); equal(t.files(meta), {})

@test
def it_is_offered_but_its_files_are_gone():
    with Meta(certs) as meta:
        apk = meta.files[0].name
        for kind in (f"file {apk}", f"cdn {apk}"):
            t = signed_in(meta); meta.faults = {kind: ["always", 404]}
            went_wrong(t, meta, "not handed out"); equal(meta.asked.count(f"file {apk}"), 1, "asked once"); equal(t.files(meta), {})
            meta.faults = {}

@test
def the_account_does_not_have_the_game():
    with Meta(certs) as meta:
        meta.owned = False
        t = signed_in(meta); went_wrong(t, meta, "not owned"); equal(meta.asked, BUILDS[:3])
        meta.owned, meta.may_fetch = True, False
        t = signed_in(meta); went_wrong(t, meta, "not owned"); equal(meta.asked, INSTALL[:6]); equal(t.files(meta), {})

@test
def meta_refuses_the_session():
    with Meta(certs) as meta:
        apk = meta.files[0].name
        for kind, fault in ((f"cdn {apk}", 401), (f"file {apk}", 403), (f"cdn {apk}", "page"), ("details", 401), ("files-login", 400)):
            t = signed_in(meta); meta.faults = {kind: [fault]}
            went_wrong(t, meta, "refused"); meta.faults = {}

@test
def the_file_server_is_out_of_order():
    with Meta(certs) as meta:
        apk = meta.files[0].name
        t = signed_in(meta); meta.faults = {f"cdn {apk}": [503]}
        went_wrong(t, meta, "connection")
        t = signed_in(meta); meta.faults = {f"cdn {meta.files[1].name}": [("short", 1000)]}
        text = went_wrong(t, meta, "connection"); equal("File is incomplete." in text, True, text)

@test
def offline_at_the_start_nobody_reads_that_he_does_not_own_it():
    with Meta(certs) as meta:
        t = a_tool(meta); meta.owned = False
        equal(t.sign_in(meta)[0], 0); meta.asked.clear()           # so the list that is kept doesn't have the game
        meta.faults = {k: ["always", "drop"] for k in ("library", "who", "trials")}
        text = went_wrong(t, meta, "connection")
        equal("could not refresh the Meta library" in text and "No game matches" in text, True, text)

@test
def somebody_stands_between_it_and_meta():
    with Meta(certs, stranger=True) as meta:
        t = a_tool(meta); rc, _, err = t.sign_in(meta)
        equal((rc, meaning(err), meta.asked), (1, "not safe", []), err)

@test
def killed_in_the_middle_it_goes_on():
    with Meta(certs) as meta:
        t = signed_in(meta); data = meta.files[1].name; meta.speed = 4_000_000
        p = t.start("install", GAME, "--build", OURS, "--to", str(t.game))
        end = time.time() + 60
        while time.time() < end and t.files(meta).get(data + ".part", 0) < 2_000_000: time.sleep(0.05)
        p.kill(); p.wait(); time.sleep(0.3)
        here = t.files(meta)[data + ".part"]; meta.speed = None; meta.asked.clear()
        rc, _, err = install(t)
        equal(rc, 0, err); files_are_right(t, meta)
        equal([a for a in meta.asked if " from " in a], [f"cdn {data} from {here}"]); equal(any(meta.files[0].name in a for a in meta.asked), False, "the APK isn't fetched again")

@test
def after_a_new_sign_in_it_goes_on_too():
    with Meta(certs) as meta:
        t = signed_in(meta); data = meta.files[1].name
        meta.faults = {f"cdn {data}": [("end", 5_000_000)]}          # one that it doesn't wait for
        went_wrong(t, meta, "connection")
        shutil.rmtree(t.account)
        equal(t.sign_in(meta)[0], 0); meta.asked.clear()
        equal(install(t)[0], 0); files_are_right(t, meta)
        equal([a for a in meta.asked if " from " in a], [f"cdn {data} from 5000000"])

@test
def the_test_tool_goes_nowhere_without_a_server_of_ours():
    t = Tool(args.test_tool, folder())
    rc, _, err = t.run("accounts", "sign-in")
    equal((rc, "only to a server of its own" in err, t.seen), (90, True, set()), err)

bad = 0
for f in tests:
    if args.only and not any(o in f.__name__ for o in args.only): continue
    began = time.time()
    try: f(); print(f"ok      {f.__name__.replace('_', ' ')}  ({time.time() - began:.1f} s)", flush=True)
    except Exception as e:
        bad += 1; print(f"FAILED  {f.__name__.replace('_', ' ')}: {e if isinstance(e, AssertionError) else traceback.format_exc()}", flush=True)
shutil.rmtree(room, ignore_errors=True)
print("all is well" if not bad else f"{bad} failed")
sys.exit(bool(bad))
