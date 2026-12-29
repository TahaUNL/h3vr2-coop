"""A made-up Meta on this PC for src/tests/real_tool.rs. It is that of the tests of Venture's tool (venture/tests/server.py); this only hands on what a story
wants of it: python meta.py <folder of server.py> <folder for certificates> <APK> <data> <number of the game> <number of the build>
One line of JSON comes in, and one goes out."""
import json, os, pathlib, sys
sys.dont_write_bytecode = True
tests, certs, apk, data, game, build = sys.argv[1:]
sys.path.insert(0, tests)
import server
server.GAME, server.OURS = game, build            # that is what this program asks for
certs = pathlib.Path(certs)
if not (certs / "leaf.pem").exists(): server.certificates(certs)


def fault(f):
    """["drop", 1000], ["gone", 1000, "refused", 60], ["refused", 403, 368, 1357031], or as it stands there."""
    if not isinstance(f, list): return f
    return server.refused(*f[1:]) if f[0] == "refused" else tuple(f)


files = [server.Content(f"{server.PACKAGE}.apk", path=apk, kind="apk"), server.Content("footlong.base.hdog", path=data), server.Content("footlong.preorder_meta.hdog", b"x" * 1000, required=False)]
with server.Meta(certs, files) as meta:
    # What lies between the tool and the server: this can be gone for a while (server.Line).
    meta.line = server.Line(meta.port, certs / "no-names", certs)
    (certs / "no-names").unlink(missing_ok=True)
    print(json.dumps({"port": meta.line.port, "root": meta.root, "secrets": server.SECRETS}), flush=True)
    for line in sys.stdin:
        asks = json.loads(line)
        answer = {}
        for name, value in asks.get("set", {}).items():
            setattr(meta, name, {kind: [fault(f) for f in list_] for kind, list_ in value.items()} if name == "faults" else value)
        if "callback" in asks: answer["address"] = meta.callback(asks["callback"], asks["scheme"], asks.get("size", 700))
        if asks.get("comes_back") and meta.line.how: meta.line.comes()
        if asks.get("forget"): meta.asked.clear()
        with meta.lock: answer.update(asked=list(meta.asked), unknown=list(meta.unknown), gone=bool(meta.line.how))
        print(json.dumps(answer), flush=True)
os._exit(0)
