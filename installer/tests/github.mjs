// A GitHub that exists only on this PC, for tests/window.mjs: with a key of its own, programs that are sealed with it, and whatever can go wrong with it.
import { spawnSync } from 'node:child_process';
import { generateKeyPairSync, sign } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

/** A key that is forgotten afterwards. `seals` puts the proof behind a program, as release.ps1 does it. */
export function a_key() {
  const { publicKey, privateKey } = generateKeyPairSync('ec', { namedCurve: 'P-256' }), { x, y } = publicKey.export({ format: 'jwk' });
  const made = new WeakMap(), one = {
    public: Buffer.concat([x, y].map((n) => Buffer.from(n, 'base64url'))).toString('hex'),
    seals(program, version) {
      const all = Buffer.concat([program, Buffer.from(version.padEnd(16, '\0'), 'latin1')]);
      return Buffer.concat([all, sign('sha256', all, { key: privateKey, dsaEncoding: 'ieee-p1363' }), Buffer.from('H3VR2-CO-OP-SEAL', 'latin1')]);
    },
    /** The same bytes each time: one signature is not like the other. */
    seals_again(program, version) {
      const all = made.get(program) ?? {};
      made.set(program, all);
      return all[version] ??= one.seals(program, version);
    },
  };
  return one;
}

/** Everything as at GitHub: the newest release is an address that leads to another one, and so is each file. `hub.latest`: its version. `hub.files`: the program
 *  of each version. What goes wrong: `hub.asked_is` when it is asked for the newest one, `hub.file_is` when a file is fetched. */
export async function github() {
  const hub = { latest: '', files: {}, asked_is: '', file_is: '', heard: [] }, HERE = '/anybody/anything', STORE = '/release-assets/';
  const server = createServer((q, a) => {
    hub.heard.push(`${q.method} ${q.url} ${JSON.stringify(q.headers)}`);
    const { pathname } = new URL(q.url, 'http://x'), to = (where, code = 302) => a.writeHead(code, { location: where.startsWith('/') ? hub.origin + where : where, 'content-length': 0 }).end();
    const no = () => a.writeHead(404, { 'content-type': 'text/html' }).end('<!doctype html><title>Page not found</title>');
    const page = () => a.writeHead(200, { 'content-type': 'text/html' }).end('<!doctype html><title>Sign in to the network</title>' + '<p>Hello</p>'.repeat(300));
    if (pathname === '/another/name/releases/latest') return to(`/another/name/releases/tag/v${hub.latest}`);
    if (pathname === HERE + '/releases/latest') {
      return ({ missing: no, page, silent: () => {}, none: () => to(HERE + '/releases'), renamed: () => to('/another/name/releases/latest', 301), circle: () => to(HERE + '/releases/latest') }[hub.asked_is] ?? (() => to(`${HERE}/releases/tag/v${hub.latest}`)))();
    }
    const [, version] = /\/releases\/download\/v([^/]+)\/H3VR2-Coop-Installer\.exe$/.exec(pathname) ?? [];
    if (version) return hub.file_is === 'missing' ? no() : to(`${STORE}${version}?sp=r&sig=x%2By`);
    const bytes = pathname.startsWith(STORE) && hub.files[pathname.slice(STORE.length)];
    if (!bytes) return no();
    const type = { 'content-type': 'application/octet-stream' }, whole = { ...type, 'content-length': bytes.length }, half = bytes.subarray(0, bytes.length * .6 | 0);
    if (hub.file_is === 'page') return page();
    if (hub.file_is === 'empty') return a.writeHead(200, { ...type, 'content-length': 0 }).end();
    if (hub.file_is === 'cut') { a.writeHead(200, whole); return a.write(half, () => setTimeout(() => q.socket.destroy(), 100)); }
    if (hub.file_is === 'short') return a.writeHead(200, { ...type, connection: 'close' }).end(half); // nothing says that there should be more
    if (hub.file_is === 'huge') return a.writeHead(200, { ...type, 'content-length': 200e6 }).end(half);
    if (hub.file_is.startsWith('pace ')) { // so many MB a second
      a.writeHead(200, whole);
      const step = Number(hub.file_is.slice(5)) * 1e6 / 20;
      let at = 0;
      const timer = setInterval(() => { if (a.destroyed || at >= bytes.length) { clearInterval(timer); a.end(); } else a.write(bytes.subarray(at, at += step)); }, 50);
      return;
    }
    a.writeHead(200, whole).end(bytes);
  });
  await new Promise((r) => { server.listen(0, '127.0.0.1', r); });
  hub.origin = `http://127.0.0.1:${server.address().port}`; hub.address = hub.origin + HERE;
  hub.ends = () => { server.closeAllConnections(); server.close(); };
  return hub;
}

/** A program that is no good: it says which version it is, and then does as STUB says. "refuses", "wrong-version" when it is asked for that; "ends", "babbles", "hangs" when it
 *  should take over; "late": nothing is wrong with it, but its window takes four seconds. It is made with the compiler that every Windows has. */
export function a_stub() {
  const folder = mkdtempSync(join(tmpdir(), 'stub-')), source = join(folder, 'stub.cs'), exe = join(folder, 'stub.exe');
  writeFileSync(source, `using System; using System.IO; using System.Text; using System.Threading;
static class Stub { static int Main(string[] all) {
  string how = Environment.GetEnvironmentVariable("STUB") ?? "";
  byte[] me = File.ReadAllBytes(System.Reflection.Assembly.GetExecutingAssembly().Location);
  string version = Encoding.ASCII.GetString(me, me.Length - 96, 16).TrimEnd('\\0');
  if (all.Length > 0 && all[0] == "--version") {
    if (how == "refuses") return 5;
    if (how == "mute") Thread.Sleep(120000);
    Console.WriteLine("H3VR2 co-op installer " + (how == "wrong-version" ? "0.0.1" : version) + ", with mod 0.0.0"); return 0; }
  if (how == "hangs") Thread.Sleep(120000);
  if (how == "late") { Thread.Sleep(4000); Console.WriteLine("ready"); Thread.Sleep(8000); return 0; }
  if (how == "babbles") { Console.WriteLine("hello"); Thread.Sleep(120000); }
  return 3; } }`);
  const made = spawnSync(join(process.env.SystemRoot, 'Microsoft.NET', 'Framework64', 'v4.0.30319', 'csc.exe'), ['/nologo', '/target:winexe', `/out:${exe}`, source], { encoding: 'utf8' });
  if (made.status) throw new Error(made.stdout);
  const bytes = readFileSync(exe);
  rmSync(folder, { recursive: true });
  return bytes;
}
