"""Starts venture-cli for a test: with a data folder of its own, without anything of the surroundings, and watches where it connects to."""
import ctypes, os, pathlib, re, subprocess, threading, time

# The words of the tool, in the order in which they are to be read, and what they mean (the installer has the same list).
# Meta's own numbers come before all of them: they say more than the HTTP number that they stand behind.
NUMBERS = [("blocked", r"\(HTTP \d+[^()]* code 368\b"), ("pause", r"\(HTTP \d+[^()]* code (4|17|32|341|613)\b")]
WORDS = [
    ("pause", ["Meta is limiting requests", "(HTTP 429)"]),
    ("connection", ["Network transfer failed (", "Connection timed out.", "File is incomplete.", "(HTTP 5"]),
    ("not safe", ["The secure connection could not be verified"]),
    ("too old", ["Sign-in expired"]),
    ("not ours", ["That address is from an earlier sign-in"]),
    # Only the file server's 404 is a no for this version. Anywhere else nobody knows what is missing.
    ("not handed out", ["to this account (HTTP 404)", "has no version"]),
    ("refused", ["File server refused the transfer", "(HTTP 401)", "(HTTP 403)", "returned an error page", "Try signing in again."]),
    ("connection", ["could not refresh the Meta library"]),
    ("not owned", ["No game matches", "No signed-in account owns", "did not confirm ownership", "does not own this game"]),
    ("connection", ["stops sending this version at"]),
    ("disk", ["Not enough free space", "Could not access the download folder", "Could not write download"]),
]
# Those that the tool puts together only when it runs stand in its bytes like this.
IN_THE_EXE = {"(HTTP 5": "failed (HTTP ",
              "(HTTP 401)": "File server refused the transfer (HTTP ", "(HTTP 403)": "failed (HTTP "}


def meaning(text, signed_in=True):
    """signed_in: Meta has taken the sign-in just before. Then there is nothing wrong with it, and "sign in again", which the tool says behind nearly every no, would
    not help. During the sign-in itself the same words mean that it was not accepted."""
    what = next((what for what, number in NUMBERS if re.search(number, text)), None) or next((what for what, words in WORDS if any(w in text for w in words)), "unknown")
    return "not accepted" if what == "refused" and not signed_in else what


class _Row4(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ("state", "local", "local_port", "remote", "remote_port", "pid")]
class _Row6(ctypes.Structure):
    _fields_ = [("local", ctypes.c_ubyte * 16), ("ls", ctypes.c_uint32), ("lp", ctypes.c_uint32), ("remote", ctypes.c_ubyte * 16),
                ("rs", ctypes.c_uint32), ("rp", ctypes.c_uint32), ("state", ctypes.c_uint32), ("pid", ctypes.c_uint32)]


def connections(pid):
    """Where this process is connected to at this moment, out of Windows' own table."""
    found = set()
    for family, row in ((2, _Row4), (23, _Row6)):
        size = ctypes.c_uint32(0)
        table = ctypes.windll.iphlpapi.GetExtendedTcpTable
        table(None, ctypes.byref(size), False, family, 5, 0)
        buffer = ctypes.create_string_buffer(size.value + 4096); size.value = len(buffer)
        if table(buffer, ctypes.byref(size), False, family, 5, 0): continue
        count = ctypes.c_uint32.from_buffer(buffer).value
        for r in (row * count).from_buffer(buffer, 4):
            if r.pid == pid and (any(r.remote) if family == 23 else r.remote):
                found.add(":".join(f"{b:02x}" for b in r.remote) if family == 23 else ".".join(str(r.remote >> s & 255) for s in (0, 8, 16, 24)))
    return found


class Tool:
    def __init__(self, exe, folder, **env):
        self.exe, self.folder = str(exe), pathlib.Path(folder)
        self.account, self.game = self.folder / "account", self.folder / "game"
        self.folder.mkdir(parents=True, exist_ok=True)
        self.env = {k: v for k, v in os.environ.items() if not re.match(r"(?i)(VENTURE_|QUESTPORT_|COOP_|.*_PROXY$)", k)}
        # Even what would forget where it is meant to go has no way out.
        self.env.update({"VENTURE_DATA_DIR": str(self.account), "HTTPS_PROXY": "http://127.0.0.1:9", "HTTP_PROXY": "http://127.0.0.1:9", "ALL_PROXY": "http://127.0.0.1:9"})
        self.env.update(env)
        self.seen, self.said = set(), ""

    FRONT = ["--language", "en", "--json"]
    LOOK = 0.02         # seconds between two looks at where it is connected to

    def start(self, *args, front=None):
        p = subprocess.Popen([self.exe, *(front or self.FRONT), *args], env=self.env, cwd=self.folder, stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW)
        def watch():
            while p.poll() is None:
                self.seen |= connections(p.pid); time.sleep(self.LOOK)
        threading.Thread(target=watch, daemon=True).start()
        return p

    def run(self, *args, wait=600):
        p = self.start(*args)
        out, err = p.communicate(timeout=wait)
        out, err = out.decode(), err.decode()
        self.said += out + err
        return p.returncode, out, err

    # What the tool writes into its log when it has given up the APK, before it asks for the other builds: the server
    # hands out what is here already, and three times nothing of the rest. The reason in it is that of the first time.
    GIVEN_UP = re.compile(r"Meta's file server stops .+ at byte \d+ of \d+ every time: .+")

    def run_watched(self, *args, look=0.2):
        """It is ended from outside as soon as its log says that it has given up the APK."""
        folder = self.account / "logs"; before = set(folder.glob("*"))           # each start has a log of its own
        p = self.start(*args); ended = ""
        out, err = [], []
        readers = [threading.Thread(target=lambda s=s, to=to: to.append(s.read()), daemon=True) for s, to in ((p.stdout, out), (p.stderr, err))]
        for t in readers: t.start()
        while p.poll() is None:
            text = "".join(f.read_text("utf-8", "replace") for f in set(folder.glob("*")) - before)
            if m := self.GIVEN_UP.search(text): ended = m[0]; p.kill(); break
            time.sleep(look)
        p.wait()
        for t in readers: t.join(5)
        said = b"".join(out + err).decode() + ended
        self.said += said
        return p.returncode, said, bool(ended)

    def sign_in(self, meta, first=(), scheme="oculus", blob_size=700):
        """As the installer does it: reads the link, brings the answer back. `first`: lines that come before the right one."""
        p = self.start("accounts", "sign-in")
        err = ""
        while line := p.stderr.readline().decode():
            err += line
            if line.startswith("https://"): break
        link = line.strip()
        if link:
            assert link.startswith("https://auth.meta.com/"), link
            for one in (*first, meta.callback(link, scheme, blob_size)):
                p.stdin.write(one.encode() + b"\n"); p.stdin.flush()
                time.sleep(0.2)
        out, rest = p.communicate(timeout=600)
        err += rest.decode()
        self.said += out.decode() + (err.replace(link, "") if link else err)      # the link itself has to be said
        return p.returncode, out.decode(), err

    def logs(self):
        return "".join(f.read_text("utf-8", "replace") for f in (self.account / "logs").glob("*")) if (self.account / "logs").is_dir() else ""

    def files(self, meta):
        """name -> (whole?, bytes)"""
        return {p.name: p.stat().st_size for p in self.game.rglob("*") if p.is_file() and p.name != "plan.json"}

    def session(self):
        return list(self.account.glob("accounts/*/session.dpapi"))
