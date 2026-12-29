"""A made-up Meta on this PC, for the tests of venture-cli. It answers the requests of the tool as far as the tests need
them, writes down what was asked, and can fail in every place. Every name, number and key in here is made up."""
import hashlib, json, os, pathlib, re, shutil, socket, ssl, struct, subprocess, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

GAME, OTHER_GAME = "90000000000000001", "90000000000000002"
OURS, NEWEST = "80000000000000001", "80000000000000002"
PACKAGE, CODE, VERSION = "com.rustltd.h3vr2", "200522", "20261115D"
# The other builds, as many as Meta lists for this game (13 with ours and the newest).
OTHERS = [(str(80000000000000010 + n), v, str(200700 - 10 * n)) for n, v in enumerate(["20261215C", "20261210B", "20261204F", "20261203O", "20261203K", "20261203J", "20261130D", "20261124C", "20261119E", "20261119D"])] + [("80000000000000003", "20261029D", "200100")]
# Whatever of these stands in an output, a log or a result later has got there by mistake.
ACCOUNT = {"id": "700000000000000007", "alias": "MadeUpAlias", "display_name": "Made Up Name"}
KEYS = {"first": "MADEUPFIRSTKEY", "session": "MADEUPSESSIONKEY", "files": "MADEUPFILEKEY"}
SECRETS = [*ACCOUNT.values(), *KEYS.values(), "MADEUPBLOB", "MADEUPCHALLENGE", "MADEUPETOKEN"]
HOSTS = ["meta.graph.meta.com", "graph.oculus.com", "securecdn.oculus.com", "scontent.oculuscdn.com", "auth.meta.com",
         "www.meta.com", "graph.facebook-hardware.com", "*.oculus.com", "*.meta.com"]


def openssl():
    git = shutil.which("git")
    beside = [pathlib.Path(git).parents[n] / "mingw64/bin/openssl.exe" for n in (1, 2)] if git else []
    for one in [shutil.which("openssl"), *beside]:
        if one and pathlib.Path(one).is_file():
            return str(one)
    raise SystemExit("openssl is missing (it comes with git)")


def certificates(folder):
    """A root of our own and a certificate for all of Meta's hosts. Both live only in the folder of this one run."""
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    def ssl_(*args):
        subprocess.run([openssl(), *args], cwd=folder, check=True, capture_output=True, env={**os.environ, "MSYS_NO_PATHCONV": "1"})
    for name in ("root", "stranger"):
        ssl_("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", f"{name}.key", "-out", f"{name}.pem", "-days", "2",
             "-subj", f"/CN=H3VR2 Co-op tests {name}", "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign")
    (folder / "leaf.ext").write_text("subjectAltName=" + ",".join("DNS:" + h for h in HOSTS) + "\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n")
    ssl_("req", "-newkey", "rsa:2048", "-nodes", "-keyout", "leaf.key", "-out", "leaf.csr", "-subj", "/CN=made-up.test")
    ssl_("x509", "-req", "-in", "leaf.csr", "-CA", "root.pem", "-CAkey", "root.key", "-CAcreateserial", "-days", "2", "-extfile", "leaf.ext", "-out", "leaf.pem")
    return folder


class Content:
    """The bytes of one file of the game: made up, or a file of this PC."""
    def __init__(self, name, data=None, path=None, required=True, kind="asset"):
        self.name, self.data, self.path, self.required, self.kind = name, data, path, required, kind
        self.size = len(data) if path is None else os.path.getsize(path)
        self.id = str(60000000000000000 + int(hashlib.sha256(name.encode()).hexdigest()[:12], 16) % 10**12)

    def read(self, start, piece=1 << 20):
        if self.path is None:
            for at in range(start, self.size, piece):
                yield self.data[at:at + piece]
        else:
            with open(self.path, "rb") as f:
                f.seek(start)
                while block := f.read(piece):
                    yield block

    def sha256(self):
        h = hashlib.sha256()
        for block in self.read(0, 1 << 22):
            h.update(block)
        return h.hexdigest()


def small_files(apk=3_000_000, data=9_000_000):
    def some(seed, size):
        out, n = bytearray(), 0
        while len(out) < size:
            out += hashlib.sha512(f"{seed}{n}".encode()).digest(); n += 1
        return bytes(out[:size])
    return [Content(f"{PACKAGE}.apk", b"PK\x03\x04" + some("apk", apk - 4), kind="apk"),
            Content("footlong.base.hdog", some("data", data)),
            Content("footlong.preorder_meta.hdog", some("pre", 200_000), required=False)]


# The test build of the tool. run.py says which one; otherwise the one of VENTURE_CLI_TEST, or the one that build.ps1 has made.
TOOL = os.environ.get("VENTURE_CLI_TEST") or pathlib.Path(__file__).resolve().parents[2] / "out/ed341cc1/venture-cli-test.exe"


def fields():
    """What the tool looks for in an answer to know whether the game is his: these names are read out of the tool itself, so the server answers in its words.
    Returns: the one beside each game, and those of the two lists, the outer one of the second list last."""
    text = pathlib.Path(TOOL).read_bytes()
    def only(pattern):
        found = {m[1].decode() for m in re.finditer(rb"\0(" + pattern + rb")\0", text)}
        if len(found) != 1: raise SystemExit(f"{TOOL} is another version of the tool: {pattern} is {sorted(found)} in it")
        return found.pop()
    android = only(rb"active_android_\w+")
    outer = android.removeprefix("active_android_")
    return only(rb"is_viewer_\w+"), "active_" + outer, android, outer


def refused(status, code=None, subcode=None):
    """A refusal with one of Meta's own numbers in it. Without a number: nothing but the HTTP status."""
    error = {"message": "Made up", "type": "OAuthException", "code": code, **({"error_subcode": subcode} if subcode else {})}
    return {"status": status, "body": code and {"error": error}}


class Meta:
    """One made-up Meta. `faults` holds, for each kind of request, what happens to the next ones, in their order:
    "ok", a number (that HTTP status), "drop" (the connection breaks at once), ("drop", n) (it breaks after n bytes of the
    file), ("short", n) (it says that the file has only n bytes, and sends them), "page" (an HTML page instead of a file), "limit" (Meta's limit inside a 200), refused(...), "always" + one of them.
    ("silent", n): after n bytes nothing more comes on this connection, and it stays open; "silent": not even an answer. ("end", n): after n bytes it is closed in good order.
    ("gone", n, how, seconds): after n bytes the network is gone for so long (Line), or for good without a number. For anything but a file n is 0, and there is no answer.
    A file counts its bytes from its own beginning, wherever the tool goes on."""
    def __init__(self, certs, files=None, stranger=False):
        self.files = files or small_files()
        self.newest_has_files = False       # the newest build of the list can be fetched too, with the same files
        self.owned, self.may_fetch, self.offered = True, True, True      # owned: it is in his library; may_fetch: the page of the game says so, too
        self.is_his, self.library, self.android, self.outer = fields()
        self.package_in_library, self.nameless = True, False
        self.faults, self.asked, self.unknown = {}, [], []
        self.times, self.line = [], None      # when each request came, by the clock that never goes back; the Line in front of it, if there is one
        self.callbacks, self.speed, self.delay = {}, None, 0      # delay: seconds before each answer
        self.lock = threading.Lock()
        meta = self

        class Handler(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"
            def log_message(self, *a): pass
            def do_GET(self): meta.answer(self)
            def do_POST(self): meta.answer(self)

        class Server(ThreadingHTTPServer):
            daemon_threads = True
            def handle_error(self, request, address): pass
            def finish_request(self, request, address):
                request.settimeout(60)
                request.do_handshake()
                super().finish_request(request, address)

        self.server = Server(("127.0.0.1", 0), Handler)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(pathlib.Path(certs) / "leaf.pem", pathlib.Path(certs) / "leaf.key")
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True, do_handshake_on_connect=False)
        self.port = self.server.server_address[1]
        self.root = str(pathlib.Path(certs) / ("stranger.pem" if stranger else "root.pem"))
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self):
        self.server.shutdown(); self.server.server_close()

    def __enter__(self): return self
    def __exit__(self, *a): self.close()

    # -- what the browser of the player would bring back --
    def callback(self, link, scheme="oculus", blob_size=700):
        etoken = parse_qs(urlsplit(link).query)["native_sso_etoken"][0]
        token = hashlib.sha256(self.callbacks[etoken].encode()).hexdigest()[:16]
        blob = "MADEUPBLOB" + "Ab-_9%2B%2F" * (blob_size // 11)
        return f"{scheme}://made-up/native_sso/?token={token}&blob={blob}"

    # -- the requests --
    def kind(self, host, path, query, form):
        variables = json.loads(form.get("variables", "{}") or "{}")
        if host == "meta.graph.meta.com":
            return {"/webview_tokens_query": "link", "/webview_blobs_decrypt": "answer", "/graphql": "profile"}.get(path)
        if host == "graph.oculus.com":
            if path == "/me": return "who"
            if path == "/authenticate_application": return "files-login" if "access_token" in query else "game-login"
            if path == "/graphql":
                if "client_doc_id" in form: return "trials"
                if "applicationID" in variables: return "history"
                if "binaryID" in variables: return "details"
                if "binary_id" in variables: return "details without the files"      # what it asks when "details" is out of order three times
                if "itemId" in variables: return "item"
                if not variables: return "library"
        if host == "securecdn.oculus.com" and path == "/binaries/download/":
            for f in self.files:
                if f.id == query.get("id"): return f"file {f.name}"
            if query.get("id") in self.builds(): return "file of another build"
        if path == "/v/another": return "cdn of another build"
        if host == "scontent.oculuscdn.com" and path.startswith("/v/"):
            return "cdn " + path[3:]
        return None

    def next_fault(self, kind):
        with self.lock:
            planned = self.faults.get(kind)
            if not planned: return "ok"
            if planned[0] == "always": return planned[1]
            return planned.pop(0)

    def builds(self):
        """number -> (version, code), without ours: the newest first."""
        return {NEWEST: ("20261221A", "200777"), **{n: (v, c) for n, v, c in OTHERS}}

    def binary(self, number, version, code):
        return {"__typename": "AndroidBinary", "id": number, "version": version, "version_code": int(code), "platform": "ANDROID_6DOF",
                "package_name": PACKAGE, "size": str(self.files[0].size)}

    def item(self):
        latest = self.binary(NEWEST, "20261221A", "200777")
        if not self.package_in_library: latest.pop("package_name")
        return {"__typename": "Application", "id": GAME, "display_name": "Hot Dogs, Horseshoes & Hand Grenades 2", "platform": "ANDROID_6DOF",
                self.is_his: self.may_fetch, "latest_supported_binary": latest}

    def body(self, kind, query, form):
        if kind == "link":
            n = len(self.callbacks) + 1
            self.callbacks[f"MADEUPETOKEN{n}"] = f"MADEUPCHALLENGE{n}"
            return {"native_sso_token": f"MADEUPCHALLENGE{n}", "native_sso_etoken": f"MADEUPETOKEN{n}"}
        if kind == "answer": return {"access_token": KEYS["first"]}
        if kind == "profile": return {"data": {"xfr_create_profile_token": {"profile_tokens": [{"access_token": KEYS["session"], "profile_id": "700000000000000008"}]}}}
        account = {"id": ACCOUNT["id"]} if self.nameless else ACCOUNT
        if kind == "who": return dict(account)
        other = {"id": OTHER_GAME, "display_name": "Another Game", "platform": "ANDROID_6DOF",
                 "latest_supported_binary": {"__typename": "AndroidBinary", "id": "80000000000000009", "package_name": "com.made.up", "version_code": 5}}
        items = [{"item": other}] + ([{"item": self.item()}] if self.owned else [])
        if kind == "library":
            return {"data": {"viewer": {"user": {**account, self.library: {"nodes": items, "page_info": {"has_next_page": False}}}}}}
        if kind == "trials":
            return {"data": {self.outer: {self.android: {"edges": [{"node": i} for i in items], "page_info": {"has_next_page": False}}}}}
        if kind == "item": return {"data": {"item": self.item()}}
        if kind == "history":
            builds = [self.binary(n, *b) for n, b in self.builds().items()]
            if self.offered: builds.insert(-1, self.binary(OURS, VERSION, CODE))
            return {"data": {"node": {"id": GAME, "primary_binaries": {"nodes": [{**b, "binary_release_channels": {"nodes": [{"channel_name": "LIVE"}]}} for b in builds]}}}}
        if kind == "details":
            asked = json.loads(form["variables"])["binaryID"]
            if asked == NEWEST and self.newest_has_files:
                version, code = self.builds()[NEWEST]; self.files[0].id = NEWEST
                nodes = [{"id": f.id, "file_name": f.name, "size": str(f.size), "is_required": f.required, "asset_file_type": "DEFAULT"} for f in self.files if f.kind == "asset"]
                return {"data": {"node": {**self.binary(NEWEST, version, code), "binary_application": {"id": GAME}, "asset_files": {"count": len(nodes), "nodes": nodes}}}}
            if asked != OURS:
                return {"data": {"node": {**self.binary(asked, *self.builds()[asked]), "binary_application": {"id": GAME}, "asset_files": {"count": 0, "nodes": []}}}}
            assets = [{"id": f.id, "file_name": f.name, "size": str(f.size), "is_required": f.required, "asset_file_type": "DEFAULT"} for f in self.files if f.kind == "asset"]
            # The APK is asked for by the number of its build.
            self.files[0].id = OURS
            return {"data": {"node": {**self.binary(OURS, VERSION, CODE), "binary_application": {"id": GAME}, "asset_files": {"count": len(assets), "nodes": assets}}}}
        if kind == "details without the files":
            self.files[0].id = OURS
            return {"data": {"metadata": {**self.binary(OURS, VERSION, CODE), "binary_application": {"id": GAME}}}}
        if kind == "files-login": return {"access_token": KEYS["files"]}

    def answer(self, h):
        url = urlsplit(h.path)
        host = h.headers.get("Host", "").split(":")[0]
        query = {k: v[0] for k, v in parse_qs(url.query).items()}
        length = int(h.headers.get("Content-Length") or 0)
        form = {k: v[0] for k, v in parse_qs(h.rfile.read(length).decode()).items()} if length else {}
        kind = self.kind(host, url.path, query, form)
        with self.lock:
            (self.asked if kind else self.unknown).append(kind or f"{h.command} {host}{url.path}")
            self.times.append(time.monotonic())
        if self.delay: time.sleep(self.delay)
        fault = self.next_fault(kind) if kind else 404
        if fault == "drop": return self.cut(h)
        if fault == "silent" or isinstance(fault, tuple) and fault[0] in ("silent", "gone") and not kind.startswith("cdn "): return self.ends(h, (fault,) if fault == "silent" else fault)
        if fault == "limit": return self.send(h, 200, {"errors": [{"message": "MADEUP", "code": 1675004}]})
        if isinstance(fault, dict): return self.send(h, fault["status"], fault["body"])
        if isinstance(fault, int):
            return self.send(h, fault, {"error": {"message": "Made up", "type": "OAuthException", "code": 4 if fault == 429 else 190}})
        if kind == "cdn of another build":          # a piece of an APK in which no signature is to be found
            first, last = map(int, re.match(r"bytes=(\d+)-(\d+)$", h.headers["Range"]).groups())
            h.send_response(206); h.send_header("Content-Range", f"bytes {first}-{last}/{self.files[0].size}")
            h.send_header("Content-Type", "application/octet-stream"); h.send_header("Content-Length", str(last - first + 1)); h.end_headers()
            return h.wfile.write(b"x" * (last - first + 1))
        if kind.startswith("file "):
            h.send_response(302)
            h.send_header("Location", "https://scontent.oculuscdn.com/v/" + ("another" if kind == "file of another build" else kind[5:]))
            h.send_header("Content-Length", "0"); h.end_headers()
            return
        if kind.startswith("cdn "): return self.file(h, next(f for f in self.files if f.name == kind[4:]), fault)
        self.send(h, 200, self.body(kind, query, form))

    def send(self, h, status, body):
        data = b"" if body is None else json.dumps(body).encode()
        h.send_response(status)
        h.send_header("Content-Type", "application/json; charset=utf-8"); h.send_header("Content-Length", str(len(data))); h.end_headers()
        h.wfile.write(data)

    def cut(self, h):
        h.close_connection = True
        h.connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("hh", 1, 0))
        socket.socket.close(h.connection)

    def ends(self, h, fault):
        """What comes after the last byte."""
        if fault[0] == "drop": return self.cut(h)
        h.close_connection = True
        if fault[0] == "end":
            h.connection.settimeout(5)
            try: h.connection.unwrap().close()       # it says that this is the end, as a server does that has no more
            except OSError: pass
            return
        if fault[0] == "gone": self.line.goes(*fault[2:])
        h.connection.settimeout(None)
        try: h.connection.recv(1)                    # until the tool goes, or the line is cut
        except OSError: pass

    def file(self, h, f, fault):
        if fault == "page":
            page = b"<html>made up</html>"
            h.send_response(200); h.send_header("Content-Type", "text/html"); h.send_header("Content-Length", str(len(page))); h.end_headers()
            return h.wfile.write(page)
        start = 0
        if m := re.match(r"bytes=(\d+)-(\d+)$", h.headers.get("Range", "")):      # a piece out of the middle: that is there
            first, last = int(m[1]), int(m[2])
            with self.lock: self.asked[-1] += f" piece {first}"
            h.send_response(206); h.send_header("Content-Range", f"bytes {first}-{last}/{f.size}"); h.send_header("Content-Type", "application/octet-stream")
            h.send_header("Content-Length", str(last - first + 1)); h.end_headers()
            return h.wfile.write(next(f.read(first))[:last - first + 1])
        if m := re.match(r"bytes=(\d+)-$", h.headers.get("Range", "")): start = int(m[1])
        if start:
            with self.lock: self.asked[-1] += f" from {start}"
            h.send_response(206); h.send_header("Content-Range", f"bytes {start}-{f.size - 1}/{f.size}")
        else: h.send_response(200)
        whole = fault[1] if isinstance(fault, tuple) and fault[0] == "short" else f.size - start
        h.send_header("Content-Type", "application/octet-stream"); h.send_header("Content-Length", str(whole)); h.end_headers()
        if whole != f.size - start: return h.wfile.write(next(f.read(start))[:whole])
        left = fault[1] - start if isinstance(fault, tuple) else None
        sent, began = 0, time.monotonic()
        for block in f.read(start, 1 << 16 if self.speed or left is not None else 1 << 20):
            if left is not None and sent + len(block) >= left:
                h.wfile.write(block[:max(0, left - sent)]); h.wfile.flush(); time.sleep(0.3)
                if fault[0] != "gone" or fault[2] not in ("silent", "old ones"): return self.ends(h, fault)
                self.line.goes(*fault[2:]); block, left = block[max(0, left - sent):], None      # the server knows nothing of it and sends on: the line keeps it
            h.wfile.write(block); sent += len(block)
            if self.speed: time.sleep(max(0, sent / self.speed - (time.monotonic() - began)))


class Line:
    """What lies between the tool and the server: the network. It hands on every byte until it is gone, and then
    "refused": every connection is cut, and nobody takes a new one, as when Windows knows that it has no network;
    "names": the same, and no name is found any more (the file `no_names` is there; only the test build of the tool looks for it);
    "reset": every connection is taken and cut at once, so the tries can be counted (`tries`);
    "silent": nothing is cut, and nothing gets through, as behind a router that has lost its line: new connections get no answer either;
    "old ones": only those that are open fall silent, as after a sleep of the PC; new ones are fine;
    "portal": every connection is cut, and somebody else answers new ones, whom nobody trusts: a router that has lost its line, or the page of a hotel (needs `certs`)."""
    def __init__(self, server, no_names=None, certs=None):
        self.server, self.no_names, self.how, self.tries, self.pairs, self.over = server, no_names and pathlib.Path(no_names), None, [], [], False
        self.certs, self.portal = certs, None
        self.changes, self.lock = [], threading.Lock()        # when it went and came
        self.ear = socket.socket(); self.ear.bind(("127.0.0.1", 0)); self.ear.listen(64); self.ear.settimeout(0.1); self.port = self.ear.getsockname()[1]
        threading.Thread(target=self.listens, daemon=True).start()

    def goes(self, how, seconds=None):
        with self.lock:
            self.how = how; self.changes.append((time.monotonic(), how))
            if how in ("refused", "names"):
                self.ear.close(); self.ear = socket.socket(); self.ear.bind(("127.0.0.1", self.port)); self.ear.settimeout(0.1)       # nobody listens, and nobody else gets the port
            if how == "names": self.no_names.write_text("")
            if how == "portal" and not self.portal:
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); context.load_cert_chain(pathlib.Path(self.certs) / "stranger.pem", pathlib.Path(self.certs) / "stranger.key")
                self.portal = socket.create_server(("127.0.0.1", 0)); threading.Thread(target=self.is_somebody_else, args=(context,), daemon=True).start()
            if how in ("refused", "names", "reset", "portal"): self.cuts()
            if how == "old ones": [p.__setitem__("silent", True) for p in self.pairs]; self.how = None
        if seconds is not None and self.how: threading.Timer(seconds, self.comes).start()

    def comes(self):
        with self.lock:
            if self.how in ("refused", "names"): self.ear.listen(64)
            if self.how == "names": self.no_names.unlink()
            self.how = None; self.changes.append((time.monotonic(), "back"))

    def cuts(self):
        for p in self.pairs:
            for s in p["two"]: self.cut(s)
        self.pairs.clear()

    @staticmethod
    def cut(s):
        try: s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("hh", 1, 0)); s.close()
        except OSError: pass

    def listens(self):
        while not self.over:
            if self.how in ("refused", "names", "silent"): time.sleep(0.02); continue
            try: c, _ = self.ear.accept()
            except OSError: continue
            self.tries.append(time.monotonic())
            if self.how == "reset": self.cut(c); continue
            s = socket.create_connection(("127.0.0.1", self.portal.getsockname()[1] if self.how == "portal" else self.server)); pair = {"two": (c, s), "silent": False}
            with self.lock: self.pairs.append(pair)
            for a, b in ((c, s), (s, c)):
                a.settimeout(0.2); threading.Thread(target=self.hands_on, args=(a, b, pair), daemon=True).start()

    def is_somebody_else(self, context):
        while not self.over:
            try: c, _ = self.portal.accept()
            except OSError: return
            try: c.settimeout(5); context.wrap_socket(c, server_side=True).close()
            except OSError: self.cut(c)

    def hands_on(self, a, b, pair):
        while not self.over:
            if self.how == "silent" or pair["silent"]: time.sleep(0.05); continue
            try: block = a.recv(1 << 16)
            except TimeoutError: continue
            except OSError: self.cut(a); return self.cut(b)
            while (self.how == "silent" or pair["silent"]) and not self.over: time.sleep(0.05)       # what was on its way comes later
            try:
                if not block: return b.shutdown(socket.SHUT_WR)
                b.settimeout(60); b.sendall(block); b.settimeout(0.2)
            except OSError: self.cut(a); return self.cut(b)

    def close(self):
        self.over = True; self.ear.close()
        if self.portal: self.portal.close()
        with self.lock: self.cuts()
