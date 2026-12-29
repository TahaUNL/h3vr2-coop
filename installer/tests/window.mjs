// The real window on the pretend headset, driven from outside as somebody would who sits at it: it is clicked where he would click, and read as he reads it.
//
//   cargo build --features pretend
//   node tests/window.mjs target/debug/H3VR2-Coop-Installer.exe <folder for pictures> [story ...]
//
// The window opens beside the screen and takes neither the keyboard nor the pointer from anybody. In the folder comes a picture for each state, once as the
// page has painted it, and in "window" once as Windows has it. Two stories are only told when they are named: "cost" takes some minutes, and the PC has to be quiet; and
// "last-version" needs what people have who come from the last one. LAST_MOD: the library of the mod of that version. LAST_PROGRAM: the program of that version, built with
// the feature "pretend"; without it only the headset is of the last version.
import { spawn, spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { tmpdir } from 'node:os';
import { basename, dirname, join, resolve } from 'node:path';
import { createInterface } from 'node:readline';
import { fileURLToPath } from 'node:url';
import { a_key, a_stub, github } from './github.mjs';

const [exe, pictures, ...chosen] = process.argv.slice(2);
if (!pictures) { console.log('node tests/window.mjs <program> <folder for pictures> [story ...]'); process.exit(2); }
mkdirSync(join(pictures, 'window'), { recursive: true });

/** The version of the program, and of the mod in it. */
const VERSION = /^version = "(.+)"$/m.exec(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', 'Cargo.toml'), 'utf8'))[1];
/** The one that comes after this one, whichever this is, and the one after that. */
const [NEXT, AFTER_NEXT] = [0, 1].map((n) => `${VERSION.split('.')[0]}.${+VERSION.split('.')[1] + 1}.${n}`);
/** These words, wherever they stand: a point is a point. */
const exactly = (text) => new RegExp(text.replaceAll('.', '\\.'));
const AN_OLDER_ONE = 'Items that only the newer version has will be lost. A copy of your save stays on this PC.';
/** "Create files only", when he has shown the store's copy and the right version has to come from Meta: what stands on the label, and what he reads about it. */
const GETS = 'Download and create files', OFFER = 'The installer can get version 20261115D from Meta.', HOW = `Press "${GETS}" and sign in at Meta in your browser, with the account that bought the game.`;
const NO_CONNECTION = 'No connection. The download goes on by itself when the internet is back. Powered by Venture .';
/** Joiners between letters of Persian and of Sri Lanka and between pictures, the sign for "in colour", and the letters that nobody sees behind the flag of England; and two in which something
 *  stands at the end that has no direction of its own. */
const NAMES = ['\u{645}\u{6cc}\u{200c}\u{62e}\u{648}\u{627}\u{647}\u{645}!', '\u{dc1}\u{dca}\u{200d}\u{dbb}\u{dd3} \u{915}\u{94d}\u{200d}\u{937} #1', '\u{1f469}\u{1f3fd}\u{200d}\u{1f680} \u{2764}\u{fe0f} \u{1f3f4}\u{e0067}\u{e0062}\u{e0065}\u{e006e}\u{e0067}\u{e007f}',
  '\u{5e9}\u{5dc}\u{5de}\u{5d4} Ada (2)', '\u{e17}\u{e35}\u{e48}\u{e19}\u{e49}\u{e33} \u{1101}\u{1161} \u{5f20}\u{4f1f} \u{305f}\u{308d}\u{3046}'];
/** Of signs that China, Japan and Korea share: a Japanese name, in which one is not written in China, and a name that all of them can write. */
const TANAKA = '\u{7530}\u{4e2d}\u{76f4}\u{6a39}', WANG = '\u{738b}\u{5c0f}\u{660e}', NAOKI = TANAKA.slice(2);
/** 31 characters, and wider than so many letters would be. */
const LONG_NAME = '\u{d09}\u{d23}\u{d4d}\u{d23}\u{d3f}\u{d15}\u{d43}\u{d37}\u{d4d}\u{d23}\u{d7b} \u{d28}\u{d2e}\u{d4d}\u{d2a}\u{d42}\u{d24}\u{d3f}\u{d30}\u{d3f} \u{d36}\u{d4d}\u{d30}\u{d40}\u{d2e}\u{d02}\u{d17}\u{d32}\u{d02}';
/** "48% downloaded" and "1.2 of 2.4 GB" are the same number, and behind the one stands who does it. */
const fits_together = ({ much, cable }) => {
  const [, percent] = /^(\d+)% downloaded\. Powered by Venture \.$/.exec(cable) ?? [], gb = parseFloat(much);
  return Math.abs(gb - 2.39 * percent / 100) < .08 && percent <= 100; // as large as they are with the pretend headset
};
const IN_SIGHT = '(({ scrollHeight, clientHeight }) => scrollHeight <= clientHeight + 1)(document.getElementById("next"))'; // of the last page
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let wrong = 0;
const open_ones = new Set();
function check(ok, what) {
  if (!ok) wrong++;
  console.log(`  ${ok ? 'ok   ' : 'WRONG'} ${what}`);
}

// ---------------------------------------------------------------------------- what Windows says about it
const windows = spawn('pwsh', ['-NoProfile', '-File', join(dirname(fileURLToPath(import.meta.url)), 'outside.ps1')], { stdio: ['pipe', 'pipe', 'inherit'] });
const answers = createInterface({ input: windows.stdout })[Symbol.asyncIterator]();
let before = Promise.resolve(); // one after the other: each answer belongs to one question
const outside = (...question) => before = before.then(async () => {
  windows.stdin.write(question.join(' ') + '\n');
  const { come } = JSON.parse((await answers.next()).value);
  if (come?.error) throw new Error(come.error);
  return come;
});

// ---------------------------------------------------------------------------- what is laid into the page before a story begins: eyes
const EYES = `(() => {
  const seen = (e) => !e.closest('.gone') && e.checkVisibility({ visibilityProperty: true, opacityProperty: true }); // "gone": it is still seen while it fades
  const words = (e) => { const all = [], walk = document.createTreeWalker(e, NodeFilter.SHOW_TEXT); while (walk.nextNode()) all.push(walk.currentNode.data); return all.join(' ').trim().replace(/\\s+/g, ' '); };
  const all = (selector) => [...document.querySelectorAll(selector)].filter(seen), text = (selector) => all(selector).map(words).join(' '), $ = (id) => document.getElementById(id);
  window.heard = []; window.menus = [];
  addEventListener('contextmenu', (e) => menus.push(e.defaultPrevented ? 'none' : 'that of the browser')); // it hears of it after the page
  // The label: does it lie on its paper, at rest; what is printed on it, and why it can't be pressed; and what stands on the bottle, when one is there.
  // The page of 0.2.1, which the story last-version opens, has none: there the bottle is the button.
  const has_one = typeof red !== 'undefined', rests = () => !has_one || tag.className !== 'flies' && !saysNext, label = () => has_one && rests() && !red.on ? { word: red.word, why: red.why, off: go.disabled, look: red.off ? 'pale' : red.still ? 'cream' : 'red' } : null;
  window.eye = {
    label,
    // Where the thing is that is called so, or that the selector means, and whether a click there would come to it. early: a press there would still be meant for what lay there before.
    where(what) {
      const e = /^[#.[]/.test(what) ? document.querySelector(what) : all('button, label').find((e) => words(e).startsWith(what));
      if (!e || !seen(e)) return { missing: true };
      e.scrollIntoView({ block: 'nearest' });
      const b = e.getBoundingClientRect(), x = b.x + b.width / 2, y = b.y + b.height / 2, top = document.elementFromPoint(x, y);
      return { x, y, off: e.matches(':disabled'), early: e.classList.contains('early'), covered: !(top && e.contains(top)) && (top?.outerHTML.slice(0, 90) ?? 'nothing'), let_in: JSON.parse(traced).some(([l, t, w, h]) => x >= l && y >= t && x < l + w && y < t + h) };
    },
    pad: () => showing !== 'start' ? null : { title: text('#title'), says: text('#says'), how: seen($('how')), name: seen($('name')), note: seen($('name')) ? text('#name-note') + ($('name').value ? '' : ' [' + $('name').placeholder + ']') : '', stays: text('#stays'), extra: text('#extra .tied'), word: !has_one ? seen(go) ? words(go.lastElementChild) : '' : stand.classList.contains('away') ? '' : red.word, why: has_one ? red.why : '', look: label()?.look,
      off: go.disabled, small: all('#foot :is(.end, .does)').map(words), message: text('#message'), anyway: text('#anyway'), account: text('#account'), more: seen($('account')) && !$('account').inert,
      // Where the game comes from, and what is said about that.
      from: text('.below.open .ruled[role] > *'), picked: all('.below.open .ruled[role] .pick:has(:checked)').map(words).join() },
    // The switch in the field for his name: what stands on it, which of these is ringed with the pen, what is read out; and how much of the field is left for the name, which never lies under it.
    ways: () => {
      const turn = $('turn'), field = $('name'), b = field.getBoundingClientRect(), t = turn.getBoundingClientRect(), s = getComputedStyle(field);
      if (!seen(turn)) return null;
      const ringed = [...turn.children].filter((half) => { const pen = getComputedStyle(half.querySelector('.pen')); return parseFloat(pen.strokeDashoffset) === 0 && pen.opacity === '1'; });
      return { all: [...turn.children].map(words).join(), ringed: ringed.map(words).join(), says: turn.ariaLabel, off: turn.disabled, air: t.left - (b.right - parseFloat(s.paddingRight)) };
    },
    // The slip that is open above the lowest line: what can be pressed there, and what stands below each. "-": it can't be now.
    card: () => !card ? null : [...card.querySelectorAll('button')].filter(seen).map((b) => (b.disabled ? '- ' : '') + words(b.querySelector('b')) + ': ' + words(b.querySelector('small'))),
    copies: () => !seen($('copies')) ? null : { text: text('#copies-text'), says: text('#copies-says'), all: all('#copies li button').map((b) => (b.disabled ? '- ' : '') + words(b)), elsewhere: !$('elsewhere').disabled },
    news: () => !seen($('news')) ? null : { what: text('#news b'), much: text('#news span'), links: all('#news button').map(words), off: all('#news button:disabled').map(words) },
    // buttons: what goes on stands on the label, the other answer beside it; only when both go on they are on the flag. As soon as he can press one.
    flag: () => flag.hidden || !rests() ? null : { title: text('#flag-title'), text: all('#flag-text p').map(words).join('\\n'), losses: all('#flag-text .loses').map((p) => (p.matches('.whole') ? '## ' : '# ') + words(p)), tick: text('.tick'), buttons: [...onLabel ? [label().word] : [], ...all('#along > .no, #flag button').map(words)],
      off: [...onLabel && go.disabled ? [red.word] : [], ...all('#along > .no:disabled, #flag button:disabled').map(words)], saves: all('#flag .saves p').map(words) },
    work: () => showing !== 'work' ? null : { now: text('#now b'), much: text('#now span'), cable: text('#cable > span').trim(), steps: all('#steps li').map((li) => (li.className.includes('over') ? '+' : li.className === 'now' ? '>' : ' ') + words(li)), inches: flow.at },
    // The two slips below the sheet: how the link is called now, the order, and what is written on the receipt.
    slips: () => !out ? null : { link: words(showing === 'done' ? detailsAgain : $('details')), head: words(bill.querySelector('b')), total: words(bill.querySelector('p span')),
      steps: all('#bill li').map((li) => ({ how: li.className, text: words(li.querySelector('b')), more: words(li.querySelector('small')), time: words(li.lastElementChild) })),
      lines: [...lines.children].map((l) => [l.className, l.textContent]), newest: seen($('newest')), end: atTheEnd(), below },
    done: () => showing !== 'done' ? null : { title: text('#next h2'), next: all('#next li').map(words), buttons: [...all('#next button').map(words), ...label() ? [label().word] : []], written: inked > 0 && inked === line(lastWord).length, word: lastWord },
    // Does the title below the flags end with dots? The browser puts them there for a tenth of a px, and the widths in whole numbers don't show that.
    dots() { const e = document.querySelector('#now b'), range = document.createRange(); range.selectNodeContents(e); return range.getBoundingClientRect().width > e.getBoundingClientRect().width + .01; },
    // Is there a text that is cut off, or that has left the thing on which it stands?
    trouble() {
      const found = [], walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT), range = document.createRange();
      const within = (a, b) => a.left >= b.left - 1 && a.right <= b.right + 1 && a.top >= b.top - 1 && a.bottom <= b.bottom + 1;
      for (let n; n = walk.nextNode();) {
        const e = n.parentElement;
        if (!n.data.trim() || !seen(e) || e.closest('.unseen, svg, #hand')) continue;
        range.selectNodeContents(n);
        const b = range.getBoundingClientRect(), home = e.closest('.no, .asks > #stop, .slip, #copies, #order, #account, #flag, #along, #foot, #steps li, #stand, #go, #next, #bill, #tape, header'), low = home?.closest('#slips') ? 700 + below : 692;
        if (!home) { found.push('homeless: ' + n.data); continue; }
        const scrolls = e.closest('#flag-text, #next, #message, #lines, #bill ol, #copies ol'), clamp = e.closest('#steps p, #now b, .tight .over b'); // that one ends with dots
        if (clamp?.closest('#steps') && clamp.scrollWidth > clamp.clientWidth) { found.push('a word is wider than its flag: ' + n.data); continue; }
        if (clamp && (clamp.scrollHeight > clamp.clientHeight + 4 || clamp.scrollWidth > clamp.clientWidth)) continue;
        if (scrolls && scrolls.scrollHeight > scrolls.clientHeight + 1 && getComputedStyle(scrolls).overflowY === 'auto') {
          if (b.right > scrolls.getBoundingClientRect().right + 1) found.push('wider than its place: ' + n.data);
          continue;
        }
        if (!within(b, home.getBoundingClientRect())) found.push('outside of ' + (home.id || home.tagName) + ': ' + n.data);
        if (!within({ left: b.left, right: b.right, top: b.top + scrollY, bottom: b.bottom + scrollY }, { left: 14, right: 986, top: 40, bottom: low })) found.push('beyond the paper: ' + n.data);
        for (let p = e; p !== home; p = p.parentElement) if (getComputedStyle(p).overflowX !== 'visible' && !within(b, p.getBoundingClientRect())) { found.push('cut off: ' + n.data); break; }
      }
      for (const b of document.querySelectorAll('#flag button')) if (seen(b) && !within(b.getBoundingClientRect(), flag.getBoundingClientRect())) found.push('a button is wider than the flag: ' + words(b));
      // The label on its paper: all of it is in sight, what is printed on it can be read, and no text and no button lies under it. It is a little turned, so each of these is seen from its middle;
      // and a line of letters has some air above and below.
      if (label() && !tag.inert) {
        const b = go.getBoundingClientRect(), x = b.x + b.width / 2, y = b.y + b.height / 2, a = RESTS.turn * Math.PI / 180, { size, small } = sets(RESTS.w, RESTS.h, red.word, red.why, red.off, 0);
        if (b.left < 0 || b.right > 1000 || b.bottom + 3 > innerHeight && !asked?.[0].both) found.push('the label is out of sight: it ends at ' + b.right + ', ' + b.bottom + ' of ' + innerHeight);
        if (size < 17 || small?.size < 11.5) found.push('the letters of the label are small: ' + size.toFixed(1) + ' ' + (small?.size.toFixed(1) ?? '') + ' ' + red.word + ' ' + red.why);
        const under = (r) => [0, .25, .5, .75, 1].some((i) => [0, .5, 1].some((j) => { const dx = r.left + i * r.width - x, dy = r.top + 3 + j * (r.height - 6) - y; return Math.abs(dx * Math.cos(a) + dy * Math.sin(a)) < RESTS.w / 2 + 4 && Math.abs(dy * Math.cos(a) - dx * Math.sin(a)) < RESTS.h / 2 + 4; }));
        const others = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
        for (let n; n = others.nextNode();) { const e = n.parentElement; if (!n.data.trim() || !seen(e) || e.closest('.unseen, svg, #tag, #stand, #hand, #slips')) continue; range.selectNodeContents(n); const ends = e.closest('#steps p')?.getBoundingClientRect().bottom ?? 1e9; /* the fifth line of a flag is there, but not seen */ if ([...range.getClientRects()].some((r) => r.bottom < ends + 3 && under(r))) found.push('under the label: ' + n.data); }
        for (const e of all('button')) if (!e.closest('#tag') && under(e.getBoundingClientRect())) found.push('a button is under the label: ' + words(e));
      }
      // The title below the flags stands at the same place at every step, in one line, and there is air between it and the longest flag with its stick.
      if (showing === 'work' && dog.dataset.at === 'work' && seen($('now'))) {
        const top = (e) => e.getBoundingClientRect().top + scrollY, flags = Math.max(...[...$('steps').children].map((li) => WORK_AT + li.offsetTop + li.offsetHeight + 6)), air = top($('now')) - flags;
        if (Math.abs(top($('now')) - 637) > 1 || air < 7) found.push('the title stands at ' + top($('now')) + ', ' + air + ' px below the flags');
        if (seen($('cable')) && Math.abs(top($('cable')) - 661) > 1) found.push('what stands below the title begins at ' + top($('cable')));
        for (const line of [$('now'), $('cable')]) if (line.offsetHeight > 25) found.push('two lines: ' + words(line));
        // It has ended: the links stand on the line of the title.
        if ($('stop').hidden) for (const b of all('#along > .link')) if (Math.abs(top(b) - top($('now'))) > 2) found.push(words(b) + ' stands ' + (top(b) - top($('now'))) + ' px beside the line of the title');
      }
      if (seen($('foot')) && $('order').getBoundingClientRect().bottom > $('foot').getBoundingClientRect().top) found.push('the pad covers what lies below it');
      if (innerWidth < 1000 || innerWidth > 1001) found.push('the window is ' + innerWidth + ' wide');
      return found;
    },
  };
  const { listen } = window.__TAURI__.event;
  return Promise.all([listen('said', (e) => heard.push(e.payload)), listen('reading', (e) => heard.push({ kind: 'reading', ...e.payload }))]).then(() => true);
})()`;

/** A window with the headset in this state. `pace`: how many times faster than a real one. `moves`: false: he has stopped the animations. `windows`: false: the
 *  animations of Windows are off, and that changes nothing. `languages`: those of the PC. `again`: he opens it once more, at the same PC. `screen`: its free width and height, and its scale. */
async function open(state, { program = exe, pace = 20, moves = false, windows = moves, again = false, screen = '', languages = '', more = '--disable-features=CalculateNativeWinOcclusion --disable-gpu', player = null } = {}) {
  // The window of a player who gets a newer version: there are two then, and each has to find a way for itself.
  const port = player ? 0 : await new Promise((r) => { const s = createServer().listen(0, '127.0.0.1', () => { const { port } = s.address(); s.close(() => r(port)); }); });
  const app = spawn(resolve(player?.program ?? program), [], {
    stdio: ['ignore', 'ignore', 'pipe'],
    env: {
      ...process.env, ...player?.env, H3VR2_COOP_PRETEND: state, H3VR2_COOP_PACE: String(pace), H3VR2_COOP_ASIDE: '1', H3VR2_COOP_SCREEN: screen, H3VR2_COOP_LANGUAGES: languages,
      // Without the graphics card the page draws by its own clock. Else it waits for the screen, and when that is off no click arrives.
      H3VR2_COOP_STILL: moves ? '' : '1', H3VR2_COOP_AGAIN: again ? '1' : '',
      WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${port} --force-prefers-${windows ? 'no-' : ''}reduced-motion ${more}`,
    },
  });
  return sits_at(app, () => port || player.port());
}
/** Somebody sits at the window of this process. `port`: where its browser listens. */
async function sits_at(app, port) {
  const w = { app, ended: null, errors: [] };
  open_ones.add(app);
  app.on('exit', (code) => { w.ended = code; open_ones.delete(app); });
  let says = ''; // why it does not open, if that is so
  app.stderr?.on('data', (d) => { says = `${says}${d}`.slice(-500); });
  w.outside = (what, ...given) => outside(what, app.pid, ...given);
  /** Until `what` gives something. */
  w.until = async (what, name, seconds = 60) => {
    for (const end = Date.now() + seconds * 1000; Date.now() < end; await sleep(40)) {
      const come = await what();
      if (come) return come;
      if (w.ended !== null && name !== 'the end') break;
    }
    check(false, `waited in vain for ${name}${w.ended === null ? '' : `, and it has ended: ${says.trim()}`}`);
    if (w.js && w.ended === null) {
      const has_eyes = await w.js('!!window.eye');
      for (const e of has_eyes ? await w.js('heard.filter((e) => !["part", "all"].includes(e.kind)).slice(-6)') : []) console.log('        ' + JSON.stringify(e).slice(0, 300));
      console.log('        ' + JSON.stringify(await w.js(has_eyes ? '({ showing, busy, pad: eye.pad(), flag: eye.flag(), work: eye.work() })' : '({ address: location.href, is: document.readyState, hidden: document.hidden, tauri: !!window.__TAURI__, showing: typeof showing, version: document.getElementById("version")?.textContent })')).slice(0, 900));
      await w.shot(`wrong-${wrong}`);
    }
    throw new Error(`no ${name}`);
  };
  const page = await w.until(async () => {
    try { return (await (await fetch(`http://127.0.0.1:${port()}/json`)).json()).find((t) => t.type === 'page' && /tauri/.test(t.url)); } catch { return null; }
  }, 'the window');
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((r) => { ws.onopen = r; });
  let id = 0;
  const waiting = new Map();
  ws.onmessage = (m) => {
    const d = JSON.parse(m.data);
    if (d.id) { waiting.get(d.id)?.(d.result ?? d.error); waiting.delete(d.id); }
    else if (d.method === 'Fetch.requestPaused') w.paused(d.params);
    else if (d.method === 'Runtime.exceptionThrown') w.errors.push(d.params.exceptionDetails.exception?.description ?? d.params.exceptionDetails.text);
    else if (d.method === 'Log.entryAdded' && d.params.entry.level === 'error') w.errors.push(d.params.entry.text);
  };
  ws.onclose = () => { for (const r of waiting.values()) r({}); }; // the window is gone, and nobody answers any more
  w.send = (method, params = {}) => new Promise((r) => { if (ws.readyState !== 1) return r({}); waiting.set(++id, r); ws.send(JSON.stringify({ id, method, params })); });
  await w.send('Runtime.enable'); await w.send('Log.enable'); await w.send('Page.enable');
  /** The page thinks that its window is in front, and then also that it can be seen, whatever is true. */
  w.in_front = (enabled) => w.send('Emulation.setFocusEmulationEnabled', { enabled });
  await w.in_front(true);
  await w.send('Emulation.setDefaultBackgroundColorOverride', { color: { r: 0, g: 0, b: 0, a: 0 } });
  w.js = async (expression) => {
    const r = await w.send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description ?? r.exceptionDetails.text);
    return r.result?.value;
  };

  // ------------------------------------------------------------------------ what the stories do with it
  w.invoke = (command, given = {}) => w.js(`window.__TAURI__.core.invoke(${JSON.stringify(command)}, ${JSON.stringify(given)})`);
  w.pretend = (what) => w.invoke('pretend', { what });
  /** The folder for what comes from Meta. */
  w.fetched = async () => join(dirname(dirname((await w.invoke('start')).target)), 'AppData', 'H3VR2 Co-op', 'fetch');
  w.noted = async () => (await w.pretend('noted')).split('\n').filter(Boolean);
  /** Where that is, as soon as it stands still. It has to be there, uncovered, and where the program lets clicks arrive. */
  w.reach = async (what) => {
    for (let at, last, n = 0; ; n++, last = at) {
      at = await w.js(`eye.where(${JSON.stringify(what)})`);
      if (!at.missing && !at.off && !at.early && !at.covered && at.let_in && at.x === last?.x && at.y === last.y) return at;
      if (n > 60) throw new Error(`"${what}" can't be clicked: ${JSON.stringify(at)}`);
      await sleep(50);
    }
  };
  /** He clicks on the thing with these words, or that this selector means. */
  w.click = async (what) => {
    const at = await w.reach(what);
    const mouse = (type, more = {}) => w.send('Input.dispatchMouseEvent', { type, x: at.x, y: at.y, ...more });
    await mouse('mouseMoved');
    for (const type of ['mousePressed', 'mouseReleased']) await mouse(type, { button: 'left', clickCount: 1 });
    await sleep(80);
  };
  /** Twice, as many people press everything. */
  w.clicks_twice = async (what) => {
    const { x, y } = await w.reach(what);
    for (const clickCount of [1, 2]) { for (const type of ['mousePressed', 'mouseReleased']) await w.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount }); await sleep(120); }
  };
  /** He presses at this point again and again, so many ms apart, whatever lies there, until `stops` says so. Windows counts what comes quickly after one another as one press. How often it was. */
  w.presses_on = async (x, y, every, times, stops) => {
    const began = Date.now();
    let n = 0;
    await w.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y });
    for (; n < times && !(await stops?.()); n++) {
      for (const type of ['mousePressed', 'mouseReleased']) await w.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', clickCount: every < 500 ? Math.min(n + 1, 3) : 1 });
      await sleep(Math.max(0, began + (n + 1) * every - Date.now()));
    }
    return n;
  };
  /** With the right button, on this thing or at this point. Which menu comes? */
  w.menu_of = async (selector) => {
    const { x, y } = selector.x ? selector : await w.js(`(() => { const b = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect(); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; })()`);
    await w.js('menus = []; true');
    for (const type of ['mousePressed', 'mouseReleased']) await w.send('Input.dispatchMouseEvent', { type, x, y, button: 'right', clickCount: 1 });
    return w.until(() => w.js('menus.at(-1)'), 'the right button', 5);
  };
  const KEYS = { ' ': 32, Backspace: 8, Tab: 9, Enter: 13, Escape: 27, PageUp: 33, End: 35, Delete: 46, ArrowUp: 38, ArrowDown: 40 };
  w.key = async (key) => {
    const given = { key, code: key === ' ' ? 'Space' : key, windowsVirtualKeyCode: KEYS[key] }, text = { Enter: '\r', ' ': ' ' }[key];
    await w.send('Input.dispatchKeyEvent', { type: text ? 'keyDown' : 'rawKeyDown', ...given, ...text ? { text } : {} });
    await w.send('Input.dispatchKeyEvent', { type: 'keyUp', ...given });
    await sleep(60);
  };
  w.type = async (text) => {
    await w.click('#name'); await w.js('document.activeElement.select()');
    if (text) await w.send('Input.insertText', { text }); else await w.key('Delete');
  };
  /** A part of the page (pad, flag, work, done) once it is as `fits` wants it. */
  w.sees = (part, fits = () => true, name = part, seconds = 120) => w.until(async () => { const s = await w.js(`eye.${part}()`); return s && fits(s) && s; }, name, seconds);
  w.pad = (name, fits) => w.sees('pad', fits, name, 30);
  w.asks = (title) => w.sees('flag', (f) => title.test(f.title), `the question ${title}`);
  w.ends = async (title) => {
    const end = await w.until(() => w.js('eye.done()?.title && eye.done() || eye.flag()?.title === "It stopped here" && eye.flag()'), 'the end', 180);
    check(!!end.next && title.test(end.title), `${end.title}: ${end.next?.length ?? end.text}`);
    return w.sees('done', (d) => d.written, 'the last word', 30);
  };
  /** The page as it is right now, also in the middle of a movement. */
  w.shot = async (name) => { const { data } = await w.send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false }); if (data) writeFileSync(join(pictures, `${name}.png`), Buffer.from(data, 'base64')); };
  /** When nothing moves any more, once from inside and once from outside; and every text has to be in its place. */
  w.picture = async (name) => {
    await w.until(() => w.js('!underWay.size && !later.length && !document.querySelector(".early") && document.getAnimations().every((a) => a.effect.getComputedTiming().endTime === Infinity)'), 'everything to stand still', 20);
    const trouble = await w.js('eye.trouble()');
    if (trouble.length) check(false, `${name}: ${trouble.join(' | ')}`);
    await w.shot(name);
    const come = await w.outside('picture', join(resolve(pictures), 'window', `${name}.png`));
    if (come) check(false, `${name}: ${come}`);
  };
  /** The same while it works, when something always moves. */
  w.moving_picture = async (name) => {
    await sleep(450); // what has just begun to come out is there
    const trouble = await w.js('eye.trouble()');
    if (trouble.length) check(false, `${name}: ${trouble.join(' | ')}`);
    await w.shot(name);
    await w.outside('picture', join(resolve(pictures), 'window', `${name}.png`));
  };
  /** Would a click at this point of the window come to it? */
  w.takes = async (x, y) => { await w.pretend(`pointer ${x} ${y}`); await sleep(150); return !(await w.outside('window')).through && await w.outside('hit', x, y); };
  /** Moves the pointer along these points with the button down. */
  w.draws = async (...points) => {
    const mouse = (type, [x, y], more) => w.send('Input.dispatchMouseEvent', { type, x, y, button: 'left', ...more });
    await mouse('mouseMoved', points[0], { button: 'none' });
    await mouse('mousePressed', points[0], { buttons: 1, clickCount: 1 });
    for (const p of points.slice(1)) { await mouse('mouseMoved', p, { buttons: 1 }); await sleep(30); }
    return () => mouse('mouseReleased', points.at(-1), { clickCount: 1 });
  };
  w.wheel = async (selector, deltaY) => {
    const { x, y } = await w.js(`(() => { const b = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect(); return { x: b.x + b.width / 2, y: b.y + b.height / 2 }; })()`);
    await w.send('Input.dispatchMouseEvent', { type: 'mouseWheel', x, y, deltaX: 0, deltaY });
    await sleep(500);
  };
  /** The window is on a screen with so many free points and this scale, or comes to it from another one. */
  w.on_a_screen = async (name, width, height, scale, comes = 'screen') => {
    await w.pretend(`${comes} ${width} ${height} ${scale}`);
    const points = Math.min(scale, width / 1000), wide = Math.round(1000 * points), high = Math.min(Math.round(1000 * points), height);
    await w.until(async () => { const at = await w.outside('window'); return at.width === wide && at.height === high && await w.js(`[1000, 1001].includes(innerWidth) && Math.abs(devicePixelRatio - ${points}) < .01`); }, `the size for ${name}`, 10);
    await sleep(250);
    return `${wide} x ${high}, one px is ${points} points, ${await w.js('innerHeight')} px are in sight`;
  };
  /** Nothing has happened that should never happen, and nothing has gone wrong in the page. */
  w.clean = async () => {
    const report = await w.pretend('report');
    check(/What should not have happened: \[\]\. Written into the game's folder: \[/.test(report), report);
    check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
  };
  w.gone = async () => { await w.until(() => w.ended !== null, 'the end', 30); check(w.ended === 0, 'the window is gone'); };
  /** He closes it when nothing is being done. */
  w.end = async () => { await w.clean(); await w.click('[data-window="close"]'); await w.gone(); };
  /** "Done" at the end brings the first page back, after every work. Then he closes it. */
  w.leaves = async () => { await w.clean(); await w.click('Done'); await w.pad('the first page', (p) => p.title !== 'Looking for your headset'); await w.click('[data-window="close"]'); await w.gone(); };
  /** Something on one of the slips above the lowest line. */
  w.under = async (what, thing) => { await w.click({ 'Your save': '[data-slip="save-slip"]', More: '[data-slip="more-slip"]' }[what]); await w.click(thing); };
  w.plays = async (what = 'the game starts with his save', files = 28) => { check((await w.pretend('game-opens')).includes(`Plays { save: Some(${files})`), what); await w.pretend('game-quits'); };

  await w.until(() => w.js('!!window.__TAURI__ && document.readyState === "complete" && typeof greeted === "boolean" && greeted'), 'the page');
  await w.js(EYES);
  return w;
}

// ---------------------------------------------------------------------------- a player with a program of his own, and a GitHub that has the next version of it
const key = a_key();
let stub; // is made when somebody needs it
const forms = { name: 'document.getElementById("name").value', what: 'picked("what")', folder: 'folder', says: 'eye.pad()?.message' };
function a_player({ file = 'H3VR2-Coop-Installer.exe', version = VERSION, in_a_zip = false, begins_with = exe } = {}) {
  const home = mkdtempSync(join(tmpdir(), 'h3vr2 update Çağrı ')), temp = join(home, 'Temp'), pc = join(temp, 'h3vr2-coop-pretend', 'PC');
  const place = in_a_zip ? join(pc, 'Temp', 'Temp1_installer.zip') : join(home, 'My programs'), program = join(place, file), bytes = readFileSync(resolve(exe)), his = begins_with === exe ? bytes : readFileSync(resolve(begins_with));
  const p = { home, place, program, env: {}, downloads: join(pc, 'Downloads'), version, seen: '' };
  for (const folder of [temp, place]) mkdirSync(folder, { recursive: true });
  /** As it was before all this. */
  p.begins = () => { for (const f of readdirSync(place)) rmSync(join(place, f), { recursive: true, force: true, maxRetries: 20, retryDelay: 200 }); writeFileSync(program, key.seals_again(his, version)); p.seen = version; };
  p.begins();
  p.is = () => [version, VERSION, NEXT, AFTER_NEXT].find((v) => readFileSync(program).equals(key.seals_again(v === version ? his : bytes, v))) ?? 'something else';
  p.beside = () => readdirSync(place).filter((f) => f !== file).join(' | ');
  p.as_before = (what = 'the program is the one of before, and nothing is left beside it') => check(p.is() === version && p.beside() === '', `${what} [${p.is()}] [${p.beside()}]`);
  /** GitHub has this version as its newest one. `program`: what it is, if not the right one. */
  p.release = (v, bytes_of_it = key.seals_again(bytes, v)) => { p.hub.latest = v; p.hub.files[v] = bytes_of_it; };
  p.bytes = bytes;
  /** The browser of a version says where it listens. */
  p.port = () => readFileSync(join(pc, 'AppData', 'H3VR2 Co-op', 'window', p.seen, 'EBWebView', 'DevToolsActivePort'), 'utf8').split('\n')[0];
  p.browsers = () => { try { return readdirSync(join(pc, 'AppData', 'H3VR2 Co-op', 'window')).join(' '); } catch { return ''; } };
  p.open = async (state = 'store', more = {}) => { p.seen = p.is(); return open(state, { pace: 100, player: p, ...more }); };
  /** Somebody opens the program once more, while it is open. What it says, when it has ended by itself. */
  p.again = () => new Promise((r) => {
    const env = { ...process.env, ...p.env, H3VR2_COOP_PRETEND: 'store', H3VR2_COOP_ASIDE: '1', WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: '' }, app = spawn(p.program, [], { env, stdio: ['ignore', 'ignore', 'pipe'] });
    let said = '';
    app.stderr.on('data', (d) => { said += d; });
    app.on('error', (e) => r(e.code)); // in this moment it has no name
    app.on('exit', () => r(said.trim() || 'not a word'));
    setTimeout(() => { if (app.exitCode === null) { r('it has a window'); app.kill(); } }, 15000);
  });
  /** The window that has taken the place of this one, and this one has gone. */
  p.next = async (w, v) => {
    const pid = await w.until(async () => await w.outside('next') || null, 'the new version to be started', 30);
    p.seen = v;
    const app = { pid, kill: () => { try { process.kill(pid); } catch { /* it has gone already */ } }, on: (_, tell) => { const t = setInterval(() => { try { process.kill(pid, 0); } catch { clearInterval(t); tell(0); } }, 50); } };
    const next = await sits_at(app, p.port);
    await w.gone();
    return next;
  };
  p.ends = () => { p.hub.ends(); rmSync(home, { recursive: true, force: true, maxRetries: 20, retryDelay: 300 }); };
  return github().then((hub) => {
    p.hub = hub;
    Object.assign(p.env, { TEMP: temp, TMP: temp, H3VR2_COOP_GITHUB: hub.address, H3VR2_COOP_KEY: key.public, STUB: '' });
    p.release(NEXT);
    return p;
  });
}

const stories = {
  /** From the first look to the end, with everything that can be seen on the way. */
  async install() {
    const w = await open('store', { pace: 6, moves: true });
    const pad = await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    check(pad.title === 'Quest 3 connected' && pad.says === "The game is there. The co-op mod isn't installed yet." && pad.word === 'Install', `${pad.title}. ${pad.says} [${pad.word}]`);
    check(pad.extra === 'Install Tailscale too To play from two homes. 1.106.7 from tailscale.com.', pad.extra);
    check(pad.small.join() === 'Your save,More', pad.small.join());
    check(pad.note === ', shown above your head [Without one you are called Player and a number.]', `about his name: ${pad.note}`);
    await w.picture('install-1-start');
    await w.type('Ada #1');
    await w.pad('his name', (p) => p.note === ', shown above your head');
    await w.click('#go');
    await sleep(500); await w.shot('install-2-leap');
    const question = await w.asks(/Exchange the game now/);
    check(/28 files/.test(question.text) && question.tick === '' && question.buttons.join() === 'Exchange it,Cancel', `${question.title} ${question.buttons}`);
    check(await w.invoke('begin', { job: { what: 'logs' } }) === 'Something else is still being done.', 'only one thing at a time');
    await w.picture('install-3-question');
    // He changes his mind, and then again.
    await w.click('Cancel');
    const no = await w.asks(/^Stopped$/);
    check(no.text === 'Your game and your save are as they were.' && no.buttons.join() === 'Back', no.text);
    await w.picture('install-4-stopped');
    await w.click('Back');
    await w.pad('the beginning', (p) => p.word === 'Install' && !p.off);
    check(await w.js('document.getElementById("name").value') === 'Ada #1', 'what he has typed is still there');
    await w.click('#go');
    await w.asks(/Exchange the game now/);
    await w.click('Exchange it');
    const half = await w.sees('work', (s) => / of 2\.4 GB/.test(s.much) && parseFloat(s.much) > 1, 'a half copied game');
    check(half.steps.length === 7 && half.steps.filter((s) => s[0] === '+').length === 3 && half.inches > 3 && half.inches < 8, `${half.now} ${half.much}, ${half.inches.toFixed(1)} in, ${half.steps.join(' | ')}`);
    check(/Leave the cable in/.test(half.cable), half.cable);
    await w.shot('install-5-under-way');
    await w.click('Details');
    const details = await w.sees('slips');
    check(details.lines[0][1] === '  > adb devices' && details.lines.some((l) => l[0] === 'good') && details.head === 'Step 4 of 7', `the details, ${details.head}, ${details.lines.length} lines`);
    await sleep(400); await w.shot('install-6-details');
    await w.click('Hide details');
    check(await w.js('eye.slips() === null'), 'and they are put away again');
    const end = await w.ends(/^Ready to play$/);
    check(end.next.length === 5 && /Tailscale/.test(end.next.at(-1)) && end.word === 'Ready' && end.buttons.join() === 'Details,Done', `${end.next.length} things to do, "${end.word}", ${end.buttons}`);
    check(await w.js(IN_SIGHT), 'all of it is in sight, without a bar');
    await w.picture('install-7-done');
    const said = await w.js('heard.map((e) => e.kind).filter((k, n, all) => k !== all[n - 1] && !["line", "part", "all", "reading"].includes(k)).join(" ")');
    check(/ask on step end (step end )+done$/.test(said), said);
    await w.plays();
    const seen = await w.invoke('look'), start = await w.invoke('start');
    check(seen.game === 'modded' && seen.mod.current && seen.name === 'Ada #1' && seen.tailscale === null && start.name === 'Ada #1', JSON.stringify(seen));
    // Done: the first page is there at once, with what the installation has left, and nothing is read for it. The next look says the same.
    await w.js(`window.pads = []; window.heard = []; setInterval(() => { const p = eye.pad(); if (p?.title && pads.at(-1) !== p.title + ' ' + p.says) pads.push(p.title + ' ' + p.says); }, 5); go.addEventListener('click', () => { window.pressed_at = performance.now(); new MutationObserver((_, all) => { if (showing === 'start') { window.took = performance.now() - pressed_at; all.disconnect(); } }).observe(document.body, { attributes: true, attributeFilter: ['data-view'] }); }, { once: true, capture: true }); true`);
    await w.click('Done');
    await sleep(170); await w.shot('install-8-bite');
    const first = await w.pad('the first page', (p) => p.word === 'Install again' && !p.off && p.small.length === 3);
    check(first.title === 'Quest 3 connected' && first.says === `Co-op mod ${VERSION} is installed. Everything is up to date.` && first.small.join() === 'Your save,More,Restore original game', `${first.title}. ${first.says} ${first.small}`);
    const took = await w.js('took');
    check(took < 900, `it is there after ${Math.round(took)} ms, of which he sees the bite`);
    await w.picture('install-9-first-page');
    await sleep(2500);
    const pads = await w.js('pads'), read = await w.js('heard.filter((e) => e.kind === "reading").length');
    check(pads.length === 1 && read === 0, `the page has never said anything else: ${pads.join(' | ')}, and the game is not read again`);
    await w.end();
  },
  /** The label: what can be pressed lies at the lower right, on every page, and pressed it flies to the bottle and the work has begun. Everything that somebody can do with it. */
  async label() {
    const w = await open('store', { pace: 6, moves: true, windows: false });
    await w.pad('the game', (p) => p.word === 'Install' && !p.off && /1\.106\.7/.test(p.extra));
    // Where it lies a click arrives, also where it hangs over the end of the sheet; beside it, it goes through.
    const PLACES = [[858, 670, true, 'on it'], [800, 708, true, 'on its lower end, below the sheet'], [980, 706, false, 'beside it'], [700, 712, false, 'left of it, below the sheet'], [858, 745, false, 'below it']];
    for (const [x, y, there, what] of PLACES) check(await w.takes(x, y) === there, `${there ? 'a click arrives' : 'a click goes through'}: ${what}`);
    // Whoever comes near it sees where it goes; and whoever presses the bottle sees where its label is, and nothing begins.
    const lit = () => w.js('stand.classList.contains("meant")'), over_it = (type, x = 858, y = 684, more = {}) => w.send('Input.dispatchMouseEvent', { type, x, y, ...more });
    check(!await lit(), 'nobody is near it');
    await over_it('mouseMoved'); await w.until(() => w.js('red.lift === 1'), 'its corner to come up', 5);
    check(await lit() && await w.js('getComputedStyle(go).cursor') === 'pointer', 'somebody is on it: its corner is up, and its place on the bottle is lit');
    await w.shot('label-1-near');
    await over_it('mouseMoved', 640, 560); await w.until(() => w.js('red.lift === .5'), 'it to lie down again', 5);
    check(!await lit(), 'and he has gone again');
    await w.js(`window.hops = []; { const f = () => { hops.push(red.hop); if (hops.length < 400) requestAnimationFrame(f); }; f(); } true`);
    await w.click('#stand'); await sleep(900);
    check(await w.js('Math.max(...hops) > 12 && red.hop < .01 && !busy && showing === "start"'), 'he presses the bottle: the label hops, and nothing begins');
    // Pulled away from the bottle and let go it is not pressed, as with every button.
    await (await w.draws([858, 684], [880, 700], [930, 720]))(); await sleep(300);
    check(await w.js('!busy && !!eye.label()'), 'pulled away from the bottle: nothing begins');
    // Pressed. In each frame: where the leaf is, whether the program has been told, and whether the bottle is at work.
    const flight = (deed) => w.js(`new Promise((r) => { const all = [], began = performance.now(); 
      const frame = () => { const m = new DOMMatrix(getComputedStyle(leaf).transform); all.push({ t: performance.now() - began, x: m.e + BOX / 2, y: m.f + BOX / 2, is: tag.className, busy, flows: flow.on, runs: heard.some((e) => e.kind === 'plan') }); if (performance.now() - began < 1400) requestAnimationFrame(frame); else r(all); };
      ${deed}; frame(); })`);
    await w.js('heard = []; true');
    const way = await flight('go.click(); go.click(); order.requestSubmit(); go.click()'), flies = way.filter((f) => f.is === 'flies'), there = way.find((f) => f.is === 'empty');
    check(way[0].busy && flies.length > 12 && there?.t > 500 && there.t < 900, `pressed four times: it is begun at once, and the label is on the bottle after ${Math.round(there?.t)} ms, in ${flies.length} frames`);
    check(Math.abs(flies[0].x - 858) < 12 && Math.abs(flies.at(-1).x - 606) < 12 && Math.min(...flies.map((f) => f.y)) < 480 && flies.every((f, n) => !n || Math.hypot(f.x - flies[n - 1].x, f.y - flies[n - 1].y) < 30 + 2.5 * (f.t - flies[n - 1].t)), `it goes in one bow from ${Math.round(flies[0].x)} ${Math.round(flies[0].y)} to ${Math.round(flies.at(-1).x)} ${Math.round(flies.at(-1).y)}`);
    check(way.every((f) => !f.flows || f.is === 'empty') && way.some((f) => f.runs && f.is === 'flies'), 'no mustard comes before it is on, and the program has not waited for it');
    check(await w.js('eye.label() === null && stand.lastElementChild.textContent') === 'Install', 'on the bottle it says what is being done');
    // It comes back with the question. The other answer lies beside it, and what has been answered is not answered twice.
    const q = await w.asks(/Exchange/);
    check(q.buttons.join() === 'Exchange it,Cancel' && (await w.js('heard.filter((e) => e.kind === "plan").length')) === 1, `it has begun once, and the label is there again: ${q.buttons}`);
    check(await w.js(`(() => { const [a, b] = [one('#along > .no'), one('#tag > i')].map((e) => e.getBoundingClientRect()); return b.left - a.right >= 0 && b.left - a.right < 40 && one('#stop').checkVisibility() === false; })()`), '"Cancel" lies directly beside it, in the place of "Stop"');
    await w.picture('label-2-question');
    await w.noted(); await w.js(`one('#along > .no').click(); go.click(); order.requestSubmit(); true`);
    const no = await w.asks(/^Stopped$/);
    check(no.buttons.join() === 'Back' && await w.js('heard.filter((e) => e.kind === "on").length') === 1, `after "Cancel" the label answers nothing any more: ${no.text}`);
    // Where "Back" was lies "Install" now: whoever goes on pressing has not meant that.
    await w.click('Back');
    await w.presses_on(858, 684, 150, 12);
    check(await w.js('showing === "start" && !busy && eye.label().word') === 'Install', 'he goes on pressing for two seconds: nothing begins');
    // Pulled over to the bottle it is pressed as well.
    await w.reach('#go');
    const lets_go = await w.draws([858, 684], [840, 670], [800, 630], [760, 590]);
    check(await w.js('busy && red.on'), 'pulled towards the bottle it is off, before he lets go');
    await lets_go(); await w.asks(/Exchange/); await w.click('Exchange it');
    await w.sees('work', (s) => s.steps[1]?.startsWith('+'), 'the work');
    await w.until(() => w.js('tag.className === "empty"'), 'the label on the bottle', 5); await sleep(300); // the program hears of it a moment later
    for (const [x, y, there, what] of [[858, 660, true, 'on "Stop"'], [800, 708, false, 'where the label hung below the sheet']]) check(await w.takes(x, y) === there, `while it works ${there ? 'a click arrives' : 'a click goes through'}: ${what}`);
    // Whatever is said to it while it is on its way, at the end it says the newest.
    await w.js(`comesOff('One', { does() {} }); setTimeout(() => comesOff('Two', { does() {} }), 200); true`); await sleep(900);
    check((await w.js('eye.label()'))?.word === 'Two', 'another word comes while it flies back: it lies there with that one');
    await w.js(`sticks(); setTimeout(() => { comesOff('Three', { does() {} }); comesOff('Four', { off: true, why: 'Not now' }); }, 200); true`); await sleep(1700);
    const four = await w.js('eye.label()');
    check(four?.word === 'Four' && four.why === 'Not now' && four.look === 'pale' && four.off, `and when it is still on its way to the bottle it gets there first: ${JSON.stringify(four)}`);
    await w.js('sticks().then(() => true)');
    await w.ends(/^Ready to play$/);
    // "Done", and he goes on pressing: he bites once, and "Install again" at the same place is not begun.
    await w.js('window.bites = 0; new MutationObserver(() => { if (dog.classList.contains("bitten")) bites++; }).observe(dog, { attributes: true, attributeFilter: ["class"] }); true');
    await w.reach('#go'); await w.presses_on(858, 684, 120, 20);
    const first = await w.pad('the first page', (p) => p.word === 'Install again' && !p.off && p.small.length === 3);
    check(await w.js('!busy && bites') === 1 && first.look === 'cream', `"Done" pressed twenty times: one bite, and the first page; "${first.word}" is ${first.look}, because nothing needs it`);
    // What is pressed elsewhere goes to the bottle with a word of its own, and that is not the one that lay there.
    await w.pretend('copies');
    for (const [press, word, title] of [[() => w.click('Restore original game'), 'Restore', /Go back/], [async () => { await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length >= 7); await w.click('26 Dec 2026, 18:20'); }, 'Put it back', /^Put this save back\?$/]]) {
      await press();
      await w.until(() => w.js('tag.className === "empty"'), 'the label on the bottle', 5);
      const on_it = await w.js('stand.lastElementChild.textContent');
      check(on_it === word, `the bottle says "${on_it}"`);
      await w.asks(title); await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back'); await w.pad('the first page', (p) => p.word === 'Install again' && !p.off);
    }
    // A short thing, which has no page of its own: it goes there and comes back.
    await w.pretend('turned-off'); await w.pad('that it is off', (p) => /turned off\.$/.test(p.says));
    await w.click('#go');
    const on = await w.pad('that it is on', (p) => /^The mod is on/.test(p.message) && !p.off);
    check(on.word === 'Install again' && !!await w.js('eye.label()'), `and it lies there again: ${on.message}`);
    await w.pretend('nothing');
    const none = await w.pad('nothing', (p) => p.how && p.off);
    await over_it('mouseMoved'); await sleep(300);
    check(none.look === 'pale' && none.why === 'Connect your headset first' && await w.js('red.lift === 0 && getComputedStyle(go).cursor === "default" && go.textContent.trim().replace(/\\s+/g, " ")') === 'Install Connect your headset first', `without a headset it is pale and flat, and says why: ${none.why}`);
    await w.end();
    // Whoever has stopped the animations: it is on the bottle at once, and there again at once.
    const calm = await open('store', { pace: 100 });
    await calm.pad('the game', (p) => p.word === 'Install' && !p.off);
    check(await calm.js('(async () => { go.click(); await null; await null; await null; return tag.className === "empty" && stand.lastElementChild.textContent === "Install"; })()'), 'with the animations stopped there is no flight');
    await calm.asks(/Exchange/); await calm.click('Cancel'); await calm.asks(/^Stopped$/); await calm.click('Back');
    await calm.end();
  },
  /** He goes on pressing where he has pressed before, because it is not quick enough for him. Nobody takes that for the answer to something that he has not read; but what can be begun again at any time
   *  is begun at last. */
  async 'presses-on'() {
    const w = await open('store', { pace: 1, moves: true }), HERE = [858, 684], count = (kind) => w.js(`heard.filter((e) => e.kind === '${kind}').length`), starts = () => w.pad('the game', (p) => p.word === 'Install' && !p.off);
    const until_asked = async (every) => {
      let since = 0;
      await starts(); await w.reach('#go'); await w.js('heard = []; true');
      await w.presses_on(...HERE, every, 99, async () => { if (!since && await w.js('!!asked')) since = Date.now(); return since && Date.now() - since > 5000; });
    };
    for (const every of [300, 600, 1000]) {
      await until_asked(every);
      check(await w.js('asked?.[0].title') === 'Exchange the game now?' && await count('on') === 0 && await count('plan') === 1, `he presses every ${every} ms, and still when he is asked, for five seconds: that is no answer`);
      check(await w.js('go.matches(".early") && red.lift === 0 && !go.matches(":disabled") && getComputedStyle(go).cursor === "default"'), 'and the label lies flat, because it takes nothing');
      if (every === 600) await w.shot('presses-1-too-early');
      await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    }
    // He stops for a moment: then its corner comes up, and one press is enough.
    await until_asked(600);
    await w.until(() => w.js('red.lift >= .5'), 'its corner to come up', 3); await w.presses_on(...HERE, 0, 1);
    await w.until(() => count('on'), 'his answer', 2); check(true, 'he has let go, its corner has come up, and one press is enough');
    await w.click('Stop'); await w.asks(/^Stopped$/); await w.click('Back');
    // With the keys nobody is on it by accident.
    await starts(); await w.reach('#go'); await w.js('heard = []; go.focus(); true'); await w.key('Enter');
    await w.asks(/^Exchange/); await w.js('go.focus(); true'); await w.key('Enter');
    await w.until(() => count('on'), 'his answer', 1); check(true, 'and with the keys there is no pause');
    await w.click('Stop'); await w.asks(/^Stopped$/);
    // Back on the first page the same is no question any more, and then it can't go on for ever.
    for (const every of [300, 600]) {
      await w.click('Back');
      const began = Date.now(), times = await w.presses_on(...HERE, every, 30, () => w.js('busy')), took = Date.now() - began;
      check(took > 1100 && took < 3800, `Back, and then he presses every ${every} ms: at first nothing begins, and then it does, after ${took} ms and ${times} presses`);
      await w.asks(/^Exchange/); await w.click('Cancel'); await w.asks(/^Stopped$/);
    }
    await w.click('Back'); await starts();
    await w.end();
  },
  /** Where the label lay "Stop" lies a moment later. Who is not sure that his press has counted presses once more, and that stops nothing. */
  async 'stop-there'() {
    for (const moves of [true, false]) {
      const w = await open('store', { pace: 1, moves }), HERE = [885, 666], how = moves ? '' : ', with the animations stopped'; // both of them lie there
      const again = async (what, ...after) => {
        await w.reach('#go'); await w.js('heard = []; true');
        const began = Date.now();
        for (const ms of [0, ...after]) { await sleep(Math.max(0, began + ms - Date.now())); await w.presses_on(...HERE, 0, 1); }
        await sleep(700);
        check(!(await w.js('heard.some((e) => e.kind === "stopped") || $("stop").disabled')), `${what}, and again after ${after.join(', ')} ms${how}: it goes on`);
      };
      await w.pad('the game', (p) => p.word === 'Install' && !p.off);
      await again('Install', 600, 1700, 2500);
      await w.asks(/^Exchange/);
      await again('Exchange it', 750, 1300, 2000);
      check((await w.js('document.elementFromPoint(885, 666).id')) === 'stop', 'and it is "Stop" that lies there');
      await w.click('Stop');
      const stopped = await w.asks(/^Stopped$/);
      check(stopped.text === 'Your game and your save are as they were.', 'when it has lain there for a moment it stops the work');
      await w.click('Back'); await w.pad('the game', (p) => p.word === 'Install' && !p.off);
      await w.end();
    }
  },
  /** When a whole save goes the answer that goes on lies beside the label, where "Stop" lay a moment before: whoever goes on pressing that has not said yes by it. */
  async 'presses-beside'() {
    const w = await open('store', { pace: 60, moves: true });
    await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.pretend('copies'); await w.pretend('game-plays');
    const asked = async () => { await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length > 6); await w.click('26 Dec 2026, 16:05'); return w.asks(/^Put this save back\?$/); };
    const { x, y } = (await asked(), await w.reach('Put it back')), answered = () => w.js('heard.some((e) => e.kind === "on")');
    check(await w.js('eye.label().word') === 'Cancel', 'the label says "Cancel"');
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back'); await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    for (const every of [300, 700]) {
      await w.js('heard = []; true');
      let since = 0;
      await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length > 6); await w.click('26 Dec 2026, 16:05');
      // "Stop" is taken out of his way here: this is about whoever presses it a moment too late.
      await w.js('$("stop").addEventListener("click", (e) => e.stopImmediatePropagation(), true); true');
      await w.presses_on(x, y, every, 60, async () => { if (!since && await w.js('!!asked')) since = Date.now(); return since && Date.now() - since > 3500; });
      check(await w.js('asked?.[0].title') === 'Put this save back?' && !(await answered()), `he presses every ${every} ms where "Stop" was, and still when he is asked: that is no yes`);
      check(await w.js('one("#along > .no").matches(".early")'), 'and it is pale, because it takes nothing');
      await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back'); await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    }
    await asked(); await w.click('Put it back');
    await w.ends(/^Your save is back in the game$/); check(true, 'he has let go: one press is enough');
    await w.leaves();
  },
  /** What is to be done in the headset or in the browser stands on the label, pale: it is not pressed here. The way round it is a plain button on the flag. */
  async 'his-turn'() {
    const w = await open('open', { pace: 20, moves: true }), label = () => w.js('eye.label()'), says = (l) => `${l?.word} | ${l?.why} | ${l?.look}`;
    await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.click('#go');
    const wait = await w.asks(/^Quit the game in your headset$/), there = await label();
    check(says(there) === 'Quit the game | in your headset | pale' && wait.buttons.join() === "Close it for me. What isn't saved is lost", `the label says what he does: ${says(there)}`);
    check(await w.js('(() => { const b = one("#flag button"); return !!b && !b.classList.contains("main") && $("stop").checkVisibility(); })()'), 'what costs him his run is a plain button on the flag, and "Stop" is still there');
    await w.picture('his-turn-1-quit-the-game');
    await w.presses_on(858, 684, 600, 5);
    check(await w.js('asked?.[0].title') === 'Quit the game in your headset' && !(await w.js('heard.some((e) => e.kind === "on")')), 'he presses the label all the same: nobody closes his game');
    await w.pretend('game-quits');
    await w.asks(/^Exchange the game now\?$/);
    check(says(await label()) === 'Exchange it |  | red', `he has quit it, and it goes on by itself: ${says(await label())}`);
    // It has to come to an end first, and he can't change his mind any more: the label doesn't look as if he could.
    await w.click('Exchange it');
    await w.sees('work', (s) => s.steps[3]?.startsWith('>'), 'the copying'); await w.sees('work', (s) => s.steps[4]?.startsWith('>'), 'the exchange');
    await w.pretend('pace .5');
    await w.click('[data-window="close"]'); await w.asks(/^Stop and close\?$/); await w.click('Stop and close');
    await w.until(async () => says(await label()) === 'Stopping | Then the window closes | pale', 'the label to say that it stops', 3); check(true, '"Stop and close": the label is pale and says that it stops');
    await w.shot('his-turn-2-stops');
    await w.pretend('pace 20'); await w.gone();
    // The list of the copies lies over the page, or the rest about his account: so long nothing on the page can be pressed.
    const m = await open('later-version', { pace: 100, moves: true });
    await m.pretend('copies'); await m.pad('the later version', (p) => p.word === 'Install' && !p.off);
    const over = async (what, closes) => {
      const at = await m.js('({ word: red.word, why: red.why, off: go.disabled })');
      check(at.why === 'Press Close first' && at.off, `${what}: "${at.word}" is pale, ${at.why}`);
      await m.picture(`his-turn-3-${what.replaceAll(' ', '-')}`);
      await m.click(closes); const p = await m.pad('the page', (p) => p.word === 'Install' && !p.off);
      check(p.look === 'red', 'and red again when that is put away');
    };
    await m.under('Your save', 'Put an earlier one back'); await m.sees('copies'); await over('the list', '#no-copy');
    await m.click('More about this'); await m.asks(/^Your Meta account$/); await over('more about this', 'Close');
    await m.end();
  },
  /** A short work is over before the label has landed: there is still only one bottle. */
  async 'one-bottle'() {
    for (const [slip, what] of [['More', 'Save logs'], ['Your save', 'Copy it to this PC']]) for (const pace of [1, 6]) {
      const w = await open('modded', { pace, moves: true });
      await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);
      await w.js(`window.frames_with = { one: 0, two: 0 }; { const f = () => { const stands = getComputedStyle(stand).visibility === 'visible' && !stand.classList.contains('away'); frames_with[stands && !hand.hidden ? 'two' : 'one']++; requestAnimationFrame(f); }; f(); } true`);
      await w.under(slip, what);
      await w.sees('done', (d) => d.written, 'the last word', 60);
      const { one, two } = await w.js('frames_with');
      check(!two && one > 100, `${what}, ${pace} times as fast as a real one: two bottles in ${two} of ${one + two} frames`);
      await w.leaves();
    }
  },
  /** The cable comes out in the middle of the exchange, and Continue finishes it: at once, and after he has gone back. */
  async cable() {
    for (const goes_back of [false, true]) {
      const w = await open('store', { moves: true });
      await w.pad('the game', (p) => p.word === 'Install');
      await w.click('#go');
      await w.asks(/Exchange/); await w.click('Exchange it');
      await w.sees('work', (s) => s.steps[4]?.startsWith('>'), 'the exchange');
      await sleep(500);
      await w.pretend('unplug');
      const flag = await w.asks(/^It stopped here$/);
      check(/Press Continue to finish/.test(flag.text) && flag.buttons.join() === 'Continue,Back', flag.text);
      if (!goes_back) await w.picture('cable-1-out');
      if (goes_back) {
        await w.pretend('plug-in');
        await w.click('Back');
        const pad = await w.pad('that it was cut off', (p) => p.word === 'Continue' && !p.off && p.small.length === 3); // the lowest line comes with the ruler
        check(/was cut off/.test(pad.title) && !pad.name && pad.small.join() === 'Your save,More,Restore original game', `${pad.title}. ${pad.says} ${pad.small}`);
        await w.picture('cable-2-in-again');
        await w.click('#go');
      } else {
        // Too early: the cable is still out.
        await w.click('Continue');
        const still = await w.sees('flag', (f) => f.title === 'It stopped here' && f.text !== flag.text, 'that there is still no headset');
        check(still.buttons[0] === 'Continue', still.text);
        await w.pretend('plug-in');
        await w.click('Continue');
      }
      await w.ends(/^Ready to play$/);
      await w.plays();
      await w.leaves();
    }
  },
  /** Back to the original game; he opens it once when he is told to. */
  async restore() {
    const w = await open('store', { moves: true });
    await w.pad('the game', (p) => p.word === 'Install');
    await w.type('Ada #1');
    await w.click('#go'); await w.asks(/Exchange/); await w.click('Exchange it');
    await w.ends(/^Ready to play$/);
    await w.click('Done');
    const pad = await w.pad('the mod', (p) => p.word === 'Install again' && !p.off && p.small.length === 3);
    // The mod puts his save into the game at the first start. Until then there is none in it, and nobody reads that he has lost it.
    await w.click('Your save');
    const to_come = await w.sees('card');
    check(to_come[0] === '- Copy it to this PC: Open the game once: your save goes in then.' && to_come[1].startsWith('Put an earlier one back: '), to_come[0]);
    await w.picture('restore-0-save-to-come');
    await w.plays();
    await w.sees('card', (c) => c[0] === 'Copy it to this PC: The one on your headset stays as it is.', 'that it is in the game now', 20);
    await w.key('Escape');
    check(/is installed\. Everything is up to date\.$/.test(pad.says) && pad.small.join() === 'Your save,More,Restore original game', pad.small.join());
    await w.click('Restore original game');
    const question = await w.asks(/Go back to the original game/);
    await w.picture('restore-1-question');
    check(/Nothing has to be downloaded\. Your name and your settings stay on the headset, for the next time\./.test(question.text) && question.buttons.join() === 'Restore it,Cancel', question.text);
    await w.click('Restore it');
    const wait = await w.asks(/Open the original game once/);
    await w.picture('restore-2-waits');
    check(wait.buttons.length === 0 && /Your save comes only after that/.test(wait.text), wait.text);
    const turn = await w.js('eye.label()');
    check(turn.word === 'Open the game once' && turn.why === 'in your headset' && turn.look === 'pale', `the label says that it is his turn, and where: ${turn.word} ${turn.why}`);
    // He has opened it and takes the headset off: it goes on in there, and he reads why nothing happens.
    await w.pretend('game-opens');
    const open_still = await w.sees('flag', (f) => /^The game is still open in the headset\. Quit it from its own menu/.test(f.text), 'that it is still open', 30);
    check(open_still.title === 'Quit the game', open_still.text);
    await w.picture('restore-2-still-open');
    await w.pretend('game-quits');
    const end = await w.ends(/^The original game is back, with your save$/);
    await w.picture('restore-3-done');
    check(end.word === 'Back' && end.buttons.join() === 'Details,Open save backups,Done', `"${end.word}" ${end.buttons}`);
    await w.noted(); await w.click('Open save backups');
    check((await w.noted()).join() === 'opened: saves', 'the folder with the copies');
    await w.click('Done');
    await w.pad('the original game', (p) => p.word === 'Install' && !p.off);
    const { game, name } = await w.invoke('look');
    check(game === 'store' && name === 'Ada #1', `his name is still on the headset: ${name}`);
    await w.end();
  },
  /** The last step alone, which he had put off. */
  async 'save-back'() {
    const w = await open('save-waits');
    const pad = await w.pad('that a step is left', (p) => p.word === 'Put my save back');
    check(pad.title === 'One step is left' && !pad.name && pad.small.join() === 'Your save,More', `${pad.title}. ${pad.says}`);
    await w.picture('states-save-waits');
    await w.click('Your save');
    check((await w.sees('card')).slice(0, 2).every((t) => /^- .*: Press "Put my save back" first\.$/.test(t)), 'the one that waits comes first');
    await w.key('Escape');
    await w.click('#go');
    check((await w.asks(/Open the original game once/)).buttons.length === 0, 'he has to open the game');
    await w.pretend('game-opens'); await w.pretend('game-quits');
    await w.ends(/^Your save is back in the game$/); // the game was back before
    await w.picture('save-back-done');
    await w.end();
  },
  /** What the page can ask the program about the copies of a save, and what is known at once when a work has ended. */
  async copies() {
    const w = await open('modded');
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);
    check((await w.invoke('copies')).length === 0, 'none yet');
    await w.pretend('copies');
    const all = await w.invoke('copies'), [newest, begun, before, old, missing, unknown, named] = all;
    check(all.length === 7 && newest.when === '26 Dec 2026, 18:20' && newest.from === 'from version 20261115D' && newest.files === 28 && newest.fit === 'fits' && newest.says === 'Fits your game.', JSON.stringify(newest));
    check(before.before && all.filter((c) => c.before).length === 1 && before.fit === 'loses' && /will be lost\.$/.test(before.says), JSON.stringify(before));
    check(begun.of_a_new_game && begun.files === 1 && all.filter((c) => c.of_a_new_game).length === 1, JSON.stringify(begun));
    check(missing.missing === 'Stores (save slot 2)' && unknown.from === 'version not known' && named.when === 'before the big fight', [missing.missing, unknown.from, named.when].join(' | '));
    const meant = async (folder) => { const r = await w.invoke('copy_in', { folder }); return r.copy?.folder ?? r.says; };
    check(await meant(`${old.folder}\\SaveData\\Profile0`) === old.folder && await meant(old.folder) === old.folder, 'a folder inside of it is as good as the folder itself');
    check(await meant(dirname(old.folder)) === 'There are 7 saves in this folder. Choose the folder of one of them.' && await meant('C:\\Windows\\Fonts') === 'There is no whole save in this folder.', 'and what is none of them gets a sentence');
    await w.under('Your save', 'Copy it to this PC');
    await w.ends(/^Your save is on this PC$/);
    const known = await w.invoke('known');
    check(known.game === 'modded' && JSON.stringify(known) === JSON.stringify(await w.invoke('look')), 'the end of a work knows what a look says');
    check((await w.invoke('copies')).length === 8, 'the new one is in the list');
    await w.click('Done');
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);

    // The list, as he sees it.
    const opens = async (n) => { await w.under('Your save', 'Put an earlier one back'); return w.sees('copies', (c) => c.all.length === n && !c.says, `${n} copies`, 20); };
    const eight = await opens(8);
    check(/^26 Dec 2026, 17:31 from version 20261115D 1 file .* in the original game before your save came back$/.test(eight.all[2]), eight.all[2]);
    check(eight.all[3] === '26 Dec 2026, 16:05 from version 20261221A 28 files From a newer version: items that only that one has will be lost. from before the last exchange' && eight.elsewhere, eight.all.join(' | '));
    check(await w.js('order.inert && $("foot").inert && document.activeElement === copies'), 'nothing else can be pressed meanwhile');
    // The cable comes out while he reads: the list stays, and says why nothing can be pressed.
    await w.pretend('unplug');
    const out = await w.sees('copies', (c) => c.says === 'Connect your headset first.', 'that the cable is out', 20);
    check(out.all.length === 8 && out.all.every((t) => t.startsWith('- ')) && !out.elsewhere, 'the list stays while the cable is out');
    await w.picture('copies-1-cable-out');
    await w.pretend('plug-in');
    await w.sees('copies', (c) => !c.says && c.elsewhere && c.all.every((t) => !t.startsWith('- ')), 'that it is in again', 20);
    // Another folder: what has nothing to do with a save gets a sentence, and the list stays; any folder in or around a copy is right.
    await w.noted();
    await w.pretend('picks C:\\Windows\\Fonts'); await w.click('Another folder');
    const none = await w.sees('copies', (c) => !!c.says, 'that there is none', 20);
    check(none.says === 'There is no whole save in this folder.' && (await w.noted())[0].startsWith('asked: A copy of your save '), none.says);
    await w.picture('copies-2-no-save-there');
    await w.pretend(`picks ${dirname(old.folder)}`); await w.click('Another folder');
    await w.sees('copies', (c) => c.says === 'There are 8 saves in this folder. Choose the folder of one of them.', 'that there are several', 20);
    await w.click('Another folder'); await sleep(500); // he closes the dialog again
    check((await w.js('eye.copies()')).says === '' && await w.js('!busy'), 'without a folder nothing happens');
    await w.pretend(`picks ${old.folder}\\SaveData\\Profile0`); await w.click('Another folder');
    const by_folder = await w.asks(/^Put this save back\?$/);
    check(/^The save from 26 Dec 2026, 15:43, from version 20261115D, 28 files,/.test(by_folder.text), by_folder.text.split('.')[0]);
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);
    // One press on one of them.
    await opens(8); // the one in the game had been copied, and has not changed since: there is no other one
    await w.key('Escape');
    check(await w.js('eye.copies() === null && !order.inert && document.activeElement.textContent === "Your save"'), 'Escape puts it away');
    await opens(8);
    await w.click('26 Dec 2026, 16:05');
    const newer = await w.asks(/^Put this save back\?$/);
    check(/^The save from 26 Dec 2026, 16:05, from version 20261221A, 28 files, takes the place/.test(newer.text) && /The save in the game now will be replaced\.\nA copy of it is on this PC, in .*\nItems that only the newer version has will be lost\.\nIf you don't want that, press Cancel\.\nThe copy on this PC that you put back stays as it is\.$/.test(newer.text), newer.text);
    await w.picture('copies-3-question');
    await w.click('Put it back');
    await w.ends(/save/);
    await w.plays('the game starts with that save');
    await w.end();
    // None yet; and one that only a later version opens.
    const first = await open('store');
    await first.pad('the game', (p) => p.word === 'Install' && !p.off);
    await first.under('Your save', 'Put an earlier one back');
    const empty = await first.sees('copies');
    check(empty.text === 'There is no copy on this PC yet. One is made each time the game is exchanged, and when you press "Copy it to this PC".' && empty.all.length === 0 && empty.elsewhere, empty.text);
    await first.picture('copies-4-none');
    await first.click('#no-copy');
    await first.pretend('later-save'); await first.pad('the later version', (p) => /20261221A/.test(p.says));
    await first.under('Your save', 'Copy it to this PC'); await first.ends(/^Your save is on this PC$/); await first.click('Done');
    await first.pretend('modded'); await first.pad('the mod', (p) => p.word === 'Install again' && !p.off);
    await first.under('Your save', 'Put an earlier one back');
    const later = await first.sees('copies', (c) => c.all.length === 1);
    check(/^- .* from version 20261221A 28 files Goes with the newest version: go back to the original game for it\.$/.test(later.all[0]), later.all[0]);
    await first.picture('copies-5-later');
    const { folder } = (await first.invoke('copies'))[0];
    await first.pretend(`picks ${folder}`); await first.click('Another folder');
    await first.sees('copies', (c) => /^Goes with the newest version/.test(c.says), 'why not', 20);
    await first.click('#no-copy');
    await first.end();
  },
  /** Every question that can be asked, and the game that is still open. */
  async questions() {
    const w = await open('open');
    await w.pad('the game', (p) => p.word === 'Install');
    await w.click('#go');
    const wait = await w.asks(/Quit the game in your headset/);
    await w.picture('questions-1-open');
    check(/^Close it for me.*lost$/.test(wait.buttons.join()), wait.buttons.join());
    await w.click('Close it for me');
    await w.asks(/Exchange/);
    // Keys from outside never reach what the browser does with them. So the page is asked whether they would get there.
    const kept = (event) => w.js(`!document.body.dispatchEvent(new ${event})`);
    const keys = ['key: "F5"', 'key: "r", ctrlKey: true', 'key: "BrowserRefresh"', 'key: "BrowserBack"', 'key: "r"'], ours = [];
    for (const key of keys) ours.push(await kept(`KeyboardEvent("keydown", { ${key}, bubbles: true, cancelable: true })`));
    check(ours.join() === 'true,true,true,true,false', 'nobody loads the page anew with the keys, and loses the question');
    await w.click('Details'); await sleep(400);
    for (const place of ['#lines', '#bill', '#flag', '#sheet']) check(await w.menu_of(place) === 'none', `nor with the right button on ${place}: there is no menu`);
    await w.click('Hide details');
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    for (const [state, fits, tick] of [['other-account', /2 other accounts/, true], ['no-save', /There is no save/]]) {
      await w.pretend(state);
      await w.pad(state, (p) => p.word === 'Install' && !p.off);
      await w.click('#go');
      const q = await w.asks(/Exchange/);
      check(fits.test(q.text) && !!q.tick === !!tick && q.off.join() === (tick ? 'Exchange it' : ''), `${state}: ${q.tick} [${q.off}]`);
      await w.picture(`questions-2-${state}`);
      if (tick) { check(await w.js('eye.label().look') === 'red' && q.buttons.join() === 'Cancel,Exchange it', 'the label says "Cancel", because a whole save would be lost'); await w.click('.tick'); check((await w.js('eye.flag().off')).length === 0, 'and then he can go on'); }
      await w.click('Cancel');
      await w.asks(/^Stopped$/);
      await w.click('Back');
    }
    await w.pretend('full');
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.click('#go');
    const full = await w.until(async () => { const [p, f] = [await w.js('eye.pad()'), await w.js('eye.flag()')]; return p?.message && p.message !== 'One moment' ? p.message : f?.title === 'It stopped here' && f.text; }, 'that there is no room');
    check(/free space/.test(full), full);
    const order = await w.sees('slips');
    check(order.head === 'Stopped before step 1' && order.steps.every((s) => !s.how && !s.more), `no step has gone wrong: ${order.head}, ${order.steps.map((s) => s.how + s.more).join('')}`);
    await w.picture('questions-4-full');
    if (await w.js('showing') !== 'start') await w.click('Back');
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.end();
  },
  /** Parts of the save can only be read by the game: he hears it before anything goes, also when they lie beside the save that he has put back since. */
  async 'not-whole'() {
    const w = await open('cant-be-read');
    await w.pretend('copies');
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length === 7); await w.click('26 Dec 2026, 18:20');
    const back = await w.asks(/^Put this save back\?$/);
    check(/These parts of the save in the game now can't be copied: MeatmasGifts2026 \(save slot 2\), save slot 3\. They stay on the headset, beside the save, until the game is exchanged\.$/.test(back.text), back.text);
    await w.picture('not-whole-1-put-back');
    await w.click('Put it back'); await w.ends(/^Your save is back in the game$/); await w.picture('not-whole-2-back'); await w.click('Done');
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.click('#go');
    const goes = await w.asks(/^Exchange the game now\?$/);
    check(/Parts of an earlier save will be deleted\.\nThat one lies beside your save on the headset\. These parts can't be copied, and nobody can bring them back: MeatmasGifts2026 \(save slot 2\), save slot 3\. If you don't want to lose them, press Cancel\./.test(goes.text) && goes.tick === "What can't be copied is lost" && goes.off.join() === 'Exchange it', `${goes.text} [${goes.tick}]`);
    await w.picture('not-whole-3-goes');
    await w.click('Cancel'); await w.asks(/^Stopped$/);
    await w.end();
  },
  /** What he loses by a yes stands there large, and a whole save the largest: then it is "Cancel" that lies where he presses. Whoever loses nothing sees no such line. And the longest question that
   *  there is, on every screen: nothing of it is cut, and he sees both buttons without scrolling. */
  async losses() {
    const LOW = [['1080p', 1920, 1032, 1], ['1080p-125', 1920, 1032, 1.25], ['1080p-150', 1920, 1032, 1.5], ['1080p-200', 1920, 1032, 2], ['768-lines', 1366, 728, 1], ['768-lines-150', 1366, 728, 1.5], ['720-lines-150', 1280, 672, 1.5]];
    const ITEMS = '# Items that only the newer version has will be lost.', RUN = '# The run that you have saved will be lost.', OTHERS = '## The saves of the other accounts will be deleted.';
    /** So far the question is there, with the version that the mod needs in a folder when it needs one. */
    const comes_to = async (w, state) => {
      const is_newer = ['newest-save', 'newest-run', 'later-save', 'all-at-once'].includes(state);
      await w.pretend(state);
      // The first page doesn't promise what the question takes back.
      const stays = is_newer ? AN_OLDER_ONE : /be-read$/.test(state) ? 'You are asked before anything of your save is deleted.' : 'Your save and settings stay.';
      await w.pad(`${state}, and "${stays}"`, (p) => p.word === 'Install' && /your headset needs that one/.test(p.says) === is_newer && p.stays === stays);
      if (is_newer) {
        check(await w.js('(({ textContent, firstElementChild: heavy }) => heavy.textContent + "|" + textContent + "|" + getComputedStyle(heavy).fontWeight)(document.getElementById("stays"))') === `${ITEMS.slice(2)}|${AN_OLDER_ONE}|700`, 'on the first page what he loses is heavier than the rest');
        await w.click('a folder on this PC'); await w.pretend(`picks ${await w.pretend('game-in-a-folder')}`); await w.click('Choose folder');
        await w.pad('that it can begin', (p) => !p.off && /is there\./.test(p.from));
      }
      await w.click('#go');
      return w.asks(/^Exchange the game now\?$/);
    };
    /** Its letters, and whether all of it is in sight: the size of each line, of the title, and of the word on the label. */
    const looks = (w) => w.js(`(() => {
      const size = (e) => parseFloat(getComputedStyle(e).fontSize), text = document.getElementById('flag-text'), b = flag.getBoundingClientRect(), colour = (e) => getComputedStyle(e).color;
      const large = [...text.querySelectorAll('.loses')], seen = [go, document.querySelector('#along > .no')].filter((e) => e).map((e) => { const b = e.getBoundingClientRect(), at = document.elementFromPoint(b.x + b.width / 2, b.y + b.height / 2); return b.top >= 0 && b.bottom <= innerHeight && e.contains(at); });
      return { whole: large.filter((e) => e.matches('.whole')).map(size), some: large.filter((e) => !e.matches('.whole')).map(size), usual: size(text), title: size(document.getElementById('flag-title')), word: sets(RESTS.w, RESTS.h, red.word, '', false, 0).size,
        red: large.every((e) => colour(e) === 'rgb(185, 42, 31)' && getComputedStyle(e).textTransform === 'uppercase'), bar: text.scrollHeight > text.clientHeight + 1 || text.offsetWidth > text.clientWidth, inside: b.top >= 0 && b.bottom <= innerHeight, seen, from: Math.round(b.left), to: Math.round(b.right) };
    })()`);
    /** The folder of the copies is shorter for him than in these stories: the program cuts "C:\Users\<name>\" out of it. */
    const opens = async (...more) => { const w = await open(...more); await w.js(`(() => { const { ask } = said; said.ask = (e) => ask.call(said, { ...e, text: e.text.replace(/[^ ]*h3vr2-coop-pretend\\\\PC\\\\/g, '') }); })(); true`); return w; };
    let w = await opens('store', { pace: 60 });
    const goes_back = async () => { await w.asks(/^Stopped$/); await w.click('Back'); };
    for (const [state, losses, buttons, tick] of [
      ['newest-save', [ITEMS], 'Exchange it,Cancel', ''],
      ['newest-run', [ITEMS, RUN], 'Exchange it,Cancel', ''],
      ['cant-be-read', ['# Parts of your save will be deleted.'], 'Exchange it,Cancel', "What can't be copied is lost"],
      ['nothing-can-be-read', ['## Your save will be deleted.'], 'Cancel,Exchange it', "What can't be copied is lost"],
      ['later-save', ['## You start from the beginning.'], 'Cancel,Exchange it', ''],
      ['other-account', [OTHERS], 'Cancel,Exchange it', 'The saves of the other accounts will be deleted'],
      ['store', [], 'Exchange it,Cancel', ''],
    ]) {
      const q = await comes_to(w, state), l = await looks(w), whole = losses[0]?.startsWith('##');
      check(q.losses.join() === losses.join() && q.buttons.join() === buttons && q.tick === tick && q.off.join() === (tick ? 'Exchange it' : ''), `${state}: ${q.losses.join(' ')} [${q.buttons}] [${q.tick}]`);
      check(q.text.split("If you don't want").length === (losses.length ? 2 : 1), 'how he keeps it stands there once');
      if (losses.length) check(l.red && (whole ? l.whole[0] > Math.max(l.title, l.word) : l.some.every((s) => s >= 20 && s > l.usual)), `so large are the letters: ${JSON.stringify(l)}`);
      check(l.seen.join() === 'true,true' && !l.bar && l.inside, 'all of it is in sight, and both buttons');
      await w.picture(`losses-1-${state}`);
      // Enter alone presses nothing; and the first thing that it can press is what stands on the label.
      await w.key('Enter'); check(!!await w.js('eye.flag()'), 'Enter alone answers nothing');
      if (whole) {
        if (tick) await w.key('Tab');
        await w.key('Tab'); check(await w.js('document.activeElement === go'), 'the first button of the keyboard is the label'); await w.key('Enter');
      } else await w.click('Cancel');
      const { text } = await w.asks(/^Stopped$/); check(text === 'Your game and your save are as they were.', text);
      await w.click('Back');
    }
    // He goes on all the same: the other one lies beside the label.
    const other = await comes_to(w, 'nothing-can-be-read'); check(other.off.join() === 'Exchange it', 'not before the tick');
    await w.click('.tick'); await w.click('Exchange it'); await w.ends(/^Ready to play$/); await w.click('Done');
    // Another save takes the place of the one in the game.
    await w.pretend('store'); await w.pretend('copies'); await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.pretend('game-plays');
    await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length > 6); await w.click('26 Dec 2026, 16:05');
    const back = await w.asks(/^Put this save back\?$/);
    check(back.losses.join() === `## The save in the game now will be replaced.,${ITEMS}` && back.buttons.join() === 'Cancel,Put it back', `${back.losses} [${back.buttons}]`);
    await w.picture('losses-2-put-back');
    await w.click('Cancel'); await goes_back();
    await w.end();
    // The longest one, on every screen: where the version comes out of a folder, and before and after a download, when the flag hangs at another place.
    w = await opens('all-at-once', { pace: 60 });
    for (const [name, ...screen] of LOW) {
      await w.on_a_screen(name, ...screen);
      const q = await comes_to(w, 'all-at-once'), l = await looks(w);
      check(q.losses.join() === [OTHERS, ITEMS, RUN, '# Parts of your save will be deleted.'].join() && !!q.tick && q.buttons.join() === 'Cancel,Exchange it', q.losses.join(' '));
      check(l.seen.join() === 'true,true' && !l.bar && l.inside, `${name}: all of it is in sight, and both buttons: ${JSON.stringify(l)}`);
      await w.picture(`losses-3-${name}`);
      await w.click('Cancel'); await goes_back();
    }
    await w.end();
    for (const [name, ...screen] of LOW) {
      w = await opens('all-at-once', { pace: 60, screen: screen.join(' ') });
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off && p.picked === 'Meta'); await w.click('#go');
      for (const [title, picture] of [[/^Before you download$/, 'losses-4'], [/^Exchange the game now\?$/, 'losses-5']]) {
        const q = await w.asks(title), l = await looks(w);
        check(l.seen.join() === 'true,true' && !l.bar && l.inside && q.losses.length === 4, `${name}, ${q.title}: ${JSON.stringify(l)}`);
        await w.picture(`${picture}-${name}`);
        await w.click(picture === 'losses-4' ? 'Go on' : 'Cancel');
      }
      await goes_back();
      // And with a save of the older version on this PC besides: then both buttons are on the flag, each with what it means, and the way out is "Stop". Of so long a text a part can be below the bar.
      await w.pretend('copies');
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go');
      const q = await w.asks(/^Which save do you want to keep playing\?$/), { inside, whole, seen } = await looks(w);
      check(inside && whole[0] > 21 && q.losses[0] === OTHERS && q.off.length === 2 && q.text.includes('press Stop.'), `${name}: ${q.losses.join(' ')} [${q.buttons}] ${seen}`);
      check(await w.js(`(() => { const b = document.getElementById('stop').getBoundingClientRect(); return b.bottom <= innerHeight && document.elementFromPoint(b.x + b.width / 2, b.y + b.height / 2).id === 'stop'; })()`), 'and "Stop" is in sight');
      await w.picture(`losses-6-${name}`);
      for (const what of ['.tick', '#stop']) await w.reach(what);
      await w.click('Stop'); await goes_back();
      await w.end();
    }
  },
  /** The headset has a later version than the one that the mod needs, and that one lies in a folder. */
  async older() {

    for (const [state, says, next] of [['later-version', /Your save comes along: money, level, stash, merchants and statistics\./, /^Your save is put back when/], ['newest-run', /The run that you have saved will be lost\.\nFinish it first if you want to keep it\.\n/, /^Your save is put back when/], ['later-save', /You start from the beginning\.\nThis version can't open your save\. A copy stays on the headset and on this PC\./, /^You start from the beginning\. Your save from version 20261221A is safe on the headset and on this PC\.$/]]) {
      const w = await open(state), new_save = state === 'later-save';
      const pad = await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
      check(pad.says === 'Your game is version 20261221A. This mod is made for version 20261115D, so your headset needs that one.' && /^Take version 20261115D from Meta a folder on this PC/.test(pad.from) && pad.picked === 'Meta', `${pad.says} ${pad.from} [${pad.picked}]`);
      check(pad.stays === AN_OLDER_ONE, pad.stays);
      const folder = await w.pretend('game-in-a-folder');
      const [exact, any] = [await w.invoke('look_in', { folder, target: '', exact: true }), await w.invoke('look_in', { folder: folder.replace(/\\[^\\]+$/, ''), target: '' })];
      check(exact.fits && exact.says === 'Version 20261115D of the game is there.' && any.fits, `${exact.says} ${any.says}`);
      check(await w.invoke('begin', { job: { what: 'install', folder: `${folder}\\not there` } }) === 'Choose the folder with the game.', 'a folder that is not there');
      await w.click('a folder on this PC');
      const empty = await w.pad('that a folder is missing', (p) => p.off && p.picked === 'a folder on this PC');
      check(!empty.account && !/sign-in/.test(empty.from), 'nothing about Meta any more');
      await w.pretend(`picks ${dirname(dirname(folder))}\\AppData`); await w.click('Choose folder');
      check(true, (await w.pad('that it is the wrong one', (p) => p.off && /The game in this folder is version 20261221A\. The mod is made for version 20261115D\./.test(p.from))).from);
      await w.pretend(`picks ${folder}`); await w.click('Choose folder');
      await w.pad('that it can begin', (p) => !p.off && /Version 20261115D of the game is there\./.test(p.from));
      await w.picture(`older-0-${state}`);
      await w.click('#go');
      const q = await w.asks(/^Exchange the game now\?$/);
      check(/^Version 20261221A of the game is removed, and version 20261115D with the mod is installed\./.test(q.text) && says.test(q.text) && q.buttons.join() === (new_save ? 'Cancel,Exchange it' : 'Exchange it,Cancel'), q.text);
      await w.picture(`older-1-${state}`);
      await w.click('Exchange it');
      const end = await w.ends(/^Ready to play$/);
      check(next.test(end.next[1]) && /choose No or Cancel\. A yes deletes the modded game/.test(end.next.join(' ')) && await w.js(IN_SIGHT), `all of it is in sight: ${end.next.join(' | ')}`);
      const { steps } = await w.js('({ steps: heard.filter((e) => e.kind === "end").map((e) => e.text) })');
      check(!steps.some((t) => /has everything/.test(t)) && steps.some((t) => /^The modded game and the mod are on the headset/.test(t)), 'nobody reads that the headset has everything before the data are there');
      await w.picture(`older-2-${state}`);
      check((await w.invoke('look')).older === null, 'the headset has the version that it needs');
      check(((await w.pretend('game-opens')).includes('save: Some(')) !== new_save, new_save ? 'the game begins with nothing' : 'the game starts with his save'); await w.pretend('game-quits');
      if (!new_save) { await w.leaves(); continue; }
      // He has played in it, and weeks later he wants to go back: two saves. When he stops there nothing has changed, and nothing is said of an installation.
      await w.pretend('game-plays'); await w.js('back()');
      await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);
      await w.click('Restore original game');
      const which = await w.asks(/^Which save do you want to keep playing\?$/);
      check(/from version 20261221A, and the one in the game now\./.test(which.text) && which.buttons.join() === 'The earlier save,The save in the game now', which.text);
      await w.picture('older-3-back');
      await w.click('Stop'); await w.asks(/^Stopped$/); await w.click('Back');
      check(/Everything is up to date\.$/.test((await w.pad('the mod, as it was', (p) => p.word === 'Install again' && !p.off)).says), 'the mod is there as it was');
      await w.end();
    }
  },
  /** The same version comes from Meta, with his account: from the first word about it to the end, and with the cable out meanwhile. */
  async meta() {
    const w = await open('later-version', { pace: 12, moves: true }), fetched = await w.fetched();
    const pad = await w.pad('the later version', (p) => p.word === 'Install' && !p.off && /1\.106\.7/.test(p.extra));
    check(pad.title === 'Quest 3 connected' && pad.picked === 'Meta' && /Press Install\. Meta's sign-in page opens in your browser\. Use the account that bought the game\. The game is downloaded, 2\.5 GB\. You can play meanwhile\. You are asked once more before your headset is changed\.$/.test(pad.from) && pad.stays === AN_OLDER_ONE, `${pad.stays} ${pad.from}`);
    check(/^Your Meta account You type your password only on Meta's own page, and this program never sees it\..*Meta can block an account for that\..*Powered by Venture , which is made by other people\./.test(pad.account), pad.account);
    await w.picture('meta-01-start');
    await w.click('More about this');
    const more = await w.asks(/^Your Meta account$/);
    check(/Your browser can stay signed in at Meta/.test(more.text) && /when it stops for any reason/.test(more.text) && /the security settings of your Meta account/.test(more.text) && more.buttons.join() === 'Close' && await w.js('order.inert && $("foot").inert'), 'the rest of it, and nothing else can be pressed');
    await w.picture('meta-02-more');
    await w.key('Escape');
    check(await w.js('flag.hidden && !order.inert && document.activeElement === $("more")'), 'and it is put away');
    await w.noted(); await w.click('#account [data-open]');
    check((await w.noted()).join() === 'opened: venture', "Venture's own page");
    // Until he presses Continue there.
    await w.pretend('meta no-player');
    await w.click('#go');
    const page = await w.asks(/^Sign in at Meta in your browser$/);
    check(/starts with https:\/\/auth\.meta\.com\/ \(with the slash\)/.test(page.text) && page.buttons.join() === 'Open the page again', page.text);
    const turn = await w.js('eye.label()');
    check(turn.word === 'Sign in at Meta' && turn.why === 'in your browser' && turn.look === 'pale' && !(await w.js('one("#flag button").classList.contains("main")')), `the label says where he goes on: ${turn.word} ${turn.why}`);
    const at = await w.js('eye.work()');
    check(at.steps.length === 9 && at.steps[0].startsWith('>') && at.cable === 'Powered by Venture .', `${at.steps.join(' | ')}, ${at.cable}`);
    await w.picture('meta-03-sign-in');
    await w.pretend('meta good'); await w.click('Open the page again');
    await w.sees('work', (s) => s.steps[1]?.startsWith('>') && parseFloat(s.much) > .7, 'the download');
    await w.pretend('unplug');
    const half = await w.sees('work', (s) => parseFloat(s.much) > 1, 'half of it');
    check(/^Download version 20261115D from Meta$/.test(half.now) && / of 2\.4 GB$/.test(half.much) && fits_together(half), `${half.now}, ${half.much}. ${half.cable}`);
    await w.moving_picture('meta-04-download');
    await w.click('Details'); await sleep(400);
    const details = await w.sees('slips');
    check(details.lines.some((l) => /^  > venture-cli install \(the game\) --build \(this build\) --to game$/.test(l[1])) && !details.lines.some((l) => /auth\.meta\.com|MADEUP|Made Up/.test(l[1])), `under Details: ${details.lines.filter((l) => /venture/.test(l[1])).map((l) => l[1].trim()).join(' | ')}`);
    await w.moving_picture('meta-05-details');
    await w.click('Hide details');
    await w.asks(/^Connect your headset$/);
    await w.picture('meta-06-the-cable-is-out');
    await w.pretend('plug-in');
    const q = await w.asks(/^Exchange the game now\?$/);
    check(/^Version 20261221A of the game is removed, and version 20261115D with the mod is installed\./.test(q.text), q.text);
    check(!existsSync(join(fetched, 'account')) && existsSync(join(fetched, 'game')), 'the account is gone, and the files are here');
    await w.picture('meta-07-question');
    await w.click('Exchange it');
    await w.sees('work', (s) => s.steps[5]?.startsWith('>') && / of 2\.4 GB/.test(s.much) && parseFloat(s.much) > 1, 'the data on their way');
    await w.moving_picture('meta-08-sending');
    const end = await w.ends(/^Ready to play$/);
    check(await w.js(IN_SIGHT), `all of it is in sight: ${end.next.join(' | ')}`);
    await w.picture('meta-09-done');
    check(!existsSync(fetched), 'nothing of all that is on the PC any more');
    const seen = await w.invoke('look');
    check(seen.build === 200522 && seen.game === 'modded' && !seen.older && seen.fetched.text === '', JSON.stringify(seen));
    await w.plays();
    await w.leaves();
  },
  /** He stops it, at the page and in the download, and closes the window in the middle of it. What has come is there the next time. */
  async 'meta-stops'() {
    const w = await open('later-version', { pace: 20 }), fetched = await w.fetched(), begins = async () => { await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go'); };
    await w.pretend('meta no-player');
    await begins(); await w.asks(/^Sign in at Meta/);
    const closes = async (text, picture) => {
      const before = await w.js('eye.flag()?.title ?? null');
      await w.click('[data-window="close"]');
      const f = await w.asks(/^Stop and close\?$/);
      check(text.test(f.text), f.text);
      if (picture) await w.picture(picture);
      await w.click('Go on');
      if (before) await w.sees('flag', (f) => f.title === before, 'what was asked before');
    };
    await closes(/^Your game and your save stay as they are\.$/, 'meta-13-closing-early');
    await w.click('Stop');
    const early = await w.asks(/^Stopped$/);
    check(early.text === 'Your game and your save are as they were.' && early.buttons.join() === 'Back' && !existsSync(join(fetched, 'account')), early.text);
    await w.click('Back');
    await w.pretend('meta good');
    await begins(); await w.sees('work', (s) => parseFloat(s.much) > 1, 'half of it');
    await w.click('Stop');
    const stopped = await w.asks(/^Stopped$/);
    check(/^Your game and your save are as they were\. 1\.\d of 2\.4 GB stay on this PC for 14 days, so next time only the rest is downloaded\. The key that Meta gave back is deleted, so you sign in once more the next time\.$/.test(stopped.text) && !existsSync(join(fetched, 'account')), stopped.text);
    await w.picture('meta-10-stopped');
    await w.click('Back');
    const pad = await w.pad('how much is here', (p) => /of 2\.4 GB are on this PC already, the rest is downloaded\. You can play meanwhile\./.test(p.from));
    check(pad.picked === 'Meta' && !!pad.account, pad.from);
    await w.picture('meta-11-a-part-is-here');
    await begins(); await w.sees('work', (s) => s.steps[1]?.startsWith('>') && s.much, 'the download');
    await w.click('[data-window="close"]');
    const closing = await w.asks(/^Stop and close\?$/);
    check(/^Your game and your save stay as they are\. 1\.\d of 2\.4 GB stay on this PC for 14 days, so next time only the rest is downloaded\. The key that Meta gave back is deleted, so you sign in once more the next time\.$/.test(closing.text), closing.text);
    await w.picture('meta-12-closing');
    await w.click('Go on');
    // All of it is here, and he is asked: nothing has to be downloaded the next time.
    await w.asks(/^Exchange the game now\?$/);
    await closes(/^Something is still being done\. .* Your game and your save stay as they are\. All of the game stays on this PC for 14 days, so next time nothing is downloaded\.$/, 'meta-14-closing-at-the-question');
    await w.click('[data-window="close"]'); await w.asks(/^Stop and close\?$/);
    await w.click('Stop and close');
    await w.gone();
    check(!existsSync(join(fetched, 'account')) && existsSync(join(fetched, 'game')), 'the account is gone, and what has come stays');
  },
  /** Everything that Meta or the internet can say to it. */
  async 'meta-says'() {
    const w = await open('later-version', { pace: 120 });
    const BOTH = 'Continue,Back', stops = async (state, text, buttons, picture, meanwhile) => {
      await w.pretend(`meta ${state}`);
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go');
      await meanwhile?.();
      const f = await w.sees('flag', (f) => f.title === 'It stopped here', `the end of "${state}"`);
      check(text.test(f.text) && f.buttons.join() === buttons && !/[Tt]ry again(?! later| tomorrow)/.test(f.text) && f.text.includes('Your game and your save are as they were.'), `${state}: ${f.text} [${f.buttons}]`);
      if (picture) { await w.click('Hide details'); await w.picture(picture); }
      await w.click('Back');
    };
    // The page has been open for too long. He opens it once more, and all goes on.
    await w.pretend('meta slow-player');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go');
    await w.sees('flag', (f) => /^This page has expired\. Open it again\./.test(f.text), 'that the page has expired');
    const only_way = await w.js('eye.label()');
    check(only_way.word === 'Open the page again' && only_way.look === 'red', `now it goes on only with the button, so that stands on the label: ${only_way.word}`);
    await w.picture('meta-20-expired');
    await w.pretend('meta breaks');
    await w.click('Open the page again');
    // In the middle of the download the internet is gone for ten minutes: he sees that, and it goes on by itself.
    await w.sees('work', (s) => s.steps[1]?.startsWith('>') && s.much, 'the download');
    await w.pretend('meta offline');
    const offline = await w.sees('work', (s) => /waiting for the (connection|internet)/.test(s.much), 'that the connection is gone');
    check(/^Download version/.test(offline.now) && offline.cable === NO_CONNECTION, `${offline.now}, ${offline.much}. ${offline.cable}`);
    await w.moving_picture('meta-21-offline');
    // Out of what the page has been told: on a busy PC the rest of it can be here before the picture is taken.
    check(true, await w.until(() => w.js(`heard.find((e) => e.kind === 'part' && / of 2\\.4 GB$/.test(e.text) && parseFloat(e.text) > ${parseFloat(offline.much)})?.text`), 'that it goes on'));
    await w.click('Stop'); await w.asks(/^Stopped$/); await w.click('Back');
    await w.pretend('came 0');
    await stops('offline', /^This PC can't reach Meta\. Look at your internet connection and press Continue\./, BOTH, 'meta-28-offline-at-once');
    // Meta wants a pause, and that goes on by itself as well.
    await w.pretend('meta pause');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go');
    const pause = await w.asks(/^Meta wants us to wait a while$/);
    check(/^You don't have to sign in again\. This goes on by itself at \d+:\d\d\.$/.test(pause.text) && !pause.buttons.length, pause.text);
    await w.picture('meta-22-pause');
    await w.asks(/^Exchange the game now\?$/); await w.click('Cancel');
    const kept = await w.asks(/^Stopped$/);
    check(kept.text === 'Your game and your save are as they were. What was downloaded stays on this PC.', kept.text);
    await w.click('Back');
    const all = await w.pad('that all of it is here', (p) => /^Version 20261115D is on this PC already\.$/.test(p.from));
    check(!all.account && !all.picked && !all.off, 'nothing is asked about Meta any more');
    await w.picture('meta-23-all-of-it-is-here');
    await w.js('window.heard = []; true'); await w.click('#go');
    await w.asks(/^Exchange the game now\?$/); await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    check(await w.js('!heard.some((e) => e.kind === "wait")') && await w.js('heard.find((e) => e.kind === "step").text') === 'Checking the files on this PC', 'and nobody has to sign in');
    // One of the files has been damaged since then: he has to sign in after all, and reads who does the work.
    const game = join(await w.fetched(), 'game'), apk = join(game, readdirSync(game, { recursive: true }).find((f) => f.endsWith('.apk'))), bytes = readFileSync(apk);
    bytes[bytes.length >> 1] ^= 1; writeFileSync(apk, bytes);
    await w.pretend('meta no-player'); await w.pad('that all of it is here', (p) => p.word === 'Install' && !p.off); await w.click('#go');
    await w.asks(/^Sign in at Meta in your browser$/);
    const damaged = await w.js('eye.work()');
    check(damaged.now === 'Sign in at Meta' && damaged.cable === 'Powered by Venture .', `a file is damaged: ${damaged.now}. ${damaged.cable}`);
    await w.click('Stop'); await w.asks(/^Stopped$/); await w.picture('meta-37-stopped-at-the-sign-in'); await w.click('Back');
    await w.pretend('came 0');
    await stops('no-player', /^Nothing has come back from Meta's page, so nothing was downloaded\. Press Continue, and allow the browser/, BOTH);
    await stops('not-accepted', /^Meta didn't accept the sign-in/, 'Back');
    await stops('blocked', /^Meta says that this account is blocked for a while, so nothing was installed\. Don't sign in here again for now/, 'Back', 'meta-34-blocked');
    await stops('link-chosen', /^Windows opens Meta's answer with another program/, 'Back');
    await stops('not-owned', /^Meta doesn't list this game for the account that you have used, so nothing was downloaded\. Your browser can still be signed in with it: sign out at meta\.com first\. Then press Continue, and sign in with the account that bought the game\./, BOTH, 'meta-24-not-owned');
    await stops('not-handed-out', /^Meta doesn't hand out version 20261115D to this account any more\. If you have it in a folder on this PC, choose "a folder on this PC"\./, 'Back', 'meta-25-not-handed-out');
    await stops('unknown', /^Meta has answered something that this program doesn't know/, BOTH);
    await stops('pause-for-good', /^Meta still wants us to wait, so leave it alone until tomorrow\. .* You sign in once more then, and only the rest is downloaded\./, 'Back', 'meta-26-tomorrow');
    await stops('refused', /^Meta has refused this, so nothing was installed\./, 'Back');
    await w.pretend('came 0');
    await stops('breaks-for-good', /^The connection to Meta didn't come back\. .* stay on this PC for 14 days\. Press Continue when you are online: you sign in once more, and only the rest is downloaded\./, BOTH, 'meta-27-no-connection', async () => {
      // The tool has given up, and the internet is there all the time: he reads when it goes on, or he would think that the program hangs.
      const lost = await w.sees('work', (s) => / goes on at /.test(s.much), 'when it goes on');
      check(/^0\.\d of 2\.4 GB, goes on at \d+:\d\d$/.test(lost.much) && lost.cable === NO_CONNECTION, `${lost.much}. ${lost.cable}`);
      await w.moving_picture('meta-29-goes-on-at');
    });
    await w.end();
  },
  /** An installation that was cut off and has nothing left to go on with, without the game and without its data: both get it from Meta. */
  async 'meta-others'() {
    for (const [state, says, word, title, picture] of [['cut-off-empty', /^Don't open the game before it is finished\. The game isn't on this headset\. The installer can get version 20261115D/, 'Continue', /^Finish the installation now\?$/, 'meta-31-cut-off'],
      ['cut-off-no-data', /^Don't open the game before it is finished\. The data of the game isn't on this headset as a whole\. The installer can get version 20261115D once more\./, 'Continue', /^Exchange the game now\?$/, 'meta-35-no-data']]) {
      const w = await open(state, { pace: 40 });
      const pad = await w.pad(state, (p) => p.word === word && !p.off);
      check(says.test(pad.says) && pad.picked === 'Meta' && pad.from.includes(`Press ${word}. Meta's sign-in page`) && !/You can play/.test(pad.from), `${pad.title}. ${pad.says} [${pad.word}]`);
      await w.picture(picture);
      await w.click('#go');
      // Stopped: the game is still away, and he can go on from there.
      const half = await w.sees('work', (s) => parseFloat(s.much) > .5, 'the download');
      check(fits_together(half), `${half.much}. ${half.cable}`);
      await w.click('Stop');
      const f = await w.asks(/^Stopped$/);
      check(/^The game isn't ready yet, so don't open it\. (Your save is safe\. )?Press Continue to finish\. .* of 2\.4 GB stay on this PC/.test(f.text) && f.buttons.join() === 'Continue,Back', f.text);
      await w.picture(state === 'cut-off-empty' ? 'meta-32-stopped-halfway' : 'meta-36-stopped-halfway');
      await w.click('Continue');
      const q = await w.asks(title);
      check((state === 'cut-off-no-data' ? /^The unfinished copy of the game is removed, and version 20261115D with the mod is installed\./ : /^Version 20261115D with the mod is installed\./).test(q.text), q.text);
      await w.click(state === 'cut-off-no-data' ? 'Exchange it' : 'Finish it');
      await w.ends(/^Ready to play$/);
      check((await w.invoke('look')).build === 200522, 'the right version is there');
      await w.pretend('game-opens'); await w.pretend('game-quits');
      await w.leaves();
    }
    // Who would lose his save hears that before he signs in, and not after an hour.
    const w = await open('later-save');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off); await w.click('#go');
    const warning = await w.asks(/^Before you download$/);
    check(/^If you go on, version 20261115D of the game is downloaded first\. You are asked once more before your headset is changed\.\nYou start from the beginning\.\nThis version can't open your save\./.test(warning.text) && warning.buttons.join() === 'Cancel,Go on', warning.text);
    const waits = await w.js('eye.work()');
    check(waits.now === 'One moment' && /^Leave the cable in/.test(waits.cable), `before the first step: ${waits.now}. ${waits.cable}`);
    await w.picture('meta-33-before-you-download');
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    check(await w.js('!heard.some((e) => e.kind === "step" || e.kind === "wait")'), 'and Meta has not been asked for anything');
    // A later mod than ours belongs to another version of the game, most likely. Then nothing is offered but the newest program.
    await w.pretend('newer-mod');
    check(!(await w.pad('the newer mod', (p) => p.word === 'Get the newest program')).from, 'with a later mod than ours nothing is offered');
    await w.end();
  },
  /** Create files only: he shows the game first, on the headset or in a folder. The store's copy of another version is enough, or the right one without its data: then the right one comes from Meta.
   *  Of anything else he reads why it can't be used, and nothing is downloaded. */
  async 'meta-files'() {
    const w = await open('later-version', { pace: 40 }), fetched = await w.fetched(), { target } = await w.invoke('start');
    const chooses = async (which) => { await w.pretend(`picks ${await w.pretend(`apk-in-a-folder ${which}`)}`); await w.click('Choose folder'); };
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
    await w.click('Create files only');
    const other = await w.pad('the files', (p) => p.word === GETS && !p.off);
    check(other.picked === 'the headset' && other.from === `Take the game from the headset a folder on this PC ${OFFER} ${HOW} The game is downloaded, 2.5 GB. You can play meanwhile.` && !!other.account && other.stays === AN_OLDER_ONE, `${other.stays} ${other.from}`);
    await w.picture('meta-40-files');
    // Without a headset and without a folder he has shown nothing.
    await w.pretend('nothing');
    const nothing = await w.pad('that nothing has been shown', (p) => p.picked === 'a folder on this PC' && p.off);
    check(nothing.word === 'Create files' && nothing.why === 'Choose the folder first' && !nothing.account && /^Take the game from the headset a folder on this PC Choose folder Choose the folder with the APK of the game that you have bought\. Any version will do\. Or connect the headset that has the game\.$/.test(nothing.from), `${nothing.from} [${nothing.why}]`);
    await w.picture('meta-41-files-nothing-shown');
    // What is not the store's copy.
    for (const [which, says] of [['foreign', "The APK in this folder isn't the copy from the store: somebody else has signed it."], ['damaged', "The APK in this folder is damaged, or somebody has changed it, so it can't be used."],
      ['half', "The APK in this folder can't be read: it is damaged, or only a part of it is there."], ['another-app', "The APK in this folder isn't H3VR2. It is another app."], ['modded', "The APK in this folder is modded already. It has to be the game's own, as it comes from the store."]]) {
      await chooses(which);
      const no = await w.pad(which, (p) => p.off && p.from.endsWith(`${says} Or connect the headset that has the game.`));
      check(no.word === 'Create files' && no.why === 'Choose the folder first' && !no.account && await w.js(`document.querySelector('#files .note').className === 'note wrong'`), `${which}: ${no.from}`);
      if (which === 'damaged') await w.picture('meta-42-files-damaged');
    }
    // The store's copy, and only the APK of it: of the right version, and of another one.
    await chooses('right');
    const right = await w.pad('that its data are missing', (p) => p.word === GETS && !p.off);
    check(right.from.endsWith(`The game's APK is there, but not its data (footlong.base.hdog). ${OFFER} ${HOW} The game is downloaded, 2.5 GB.`) && !!right.account, right.from);
    await w.picture('meta-43-files-without-its-data');
    await chooses('later');
    const later = await w.pad('that it is another version', (p) => p.word === GETS && !p.off && /20261221A/.test(p.from));
    check(later.from.endsWith(`The game in this folder is version 20261221A. The mod is made for version 20261115D. ${OFFER} ${HOW} The game is downloaded, 2.5 GB.`) && !!later.account && await w.js(`document.querySelector('#files .note').className === 'note'`), later.from);
    await w.picture('meta-44-files-another-version');
    await w.click('#go');
    const half = await w.sees('work', (s) => parseFloat(s.much) > 1, 'half of it');
    check(fits_together(half) && half.steps.length === 6 && half.steps[0].startsWith('+'), `${half.cable} ${half.steps.join(' | ')}`);
    await w.moving_picture('meta-45-files-download');
    const end = await w.ends(/^The files are ready$/);
    await w.picture('meta-46-files-done');
    check(['README.txt', 'com.rustltd.h3vr2-coop.apk', 'com.rustltd.h3vr2'].every((f) => existsSync(join(target, f))) && !existsSync(fetched), end.next.join(' '));
    await w.leaves();
  },
  /** The same out of the headset, stopped in the middle. What has come is used the next time, also without a headset: he has shown the game then. And a headset on which only the data are missing. */
  async 'meta-files-later'() {
    const w = await open('later-version', { pace: 40 }), { target } = await w.invoke('start');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
    await w.click('Create files only'); await w.pad('the files', (p) => p.word === GETS && !p.off);
    await w.click('#go');
    const half = await w.sees('work', (s) => parseFloat(s.much) > 1, 'half of it');
    check(fits_together(half) && half.steps.length === 6 && /^\+The game is on this Quest 3, version 20261221A/.test(half.steps[0]), half.steps.join(' | '));
    await w.click('Stop'); check(/ of 2\.4 GB stay on this PC for 14 days/.test((await w.asks(/^Stopped$/)).text), 'what has come stays'); await w.click('Back');
    const there = await w.pad('the headset', (p) => p.word === GETS && !p.off);
    check(there.picked === 'the headset' && new RegExp(`^Take the game from the headset a folder on this PC ${exactly(`${OFFER} ${HOW}`).source} 1\\.\\d of 2\\.4 GB are on this PC already, the rest is downloaded\\.`).test(there.from), there.from);
    await w.pretend('nothing');
    const last = await w.pad('the download', (p) => p.picked === 'the download' && !p.off);
    check(last.word === GETS && !!last.account && new RegExp(`^Take the game from the headset the download a folder on this PC ${exactly(HOW).source} 1\\.\\d of 2\\.4 GB are on this PC already, the rest is downloaded\\.$`).test(last.from), last.from);
    await w.picture('meta-47-files-last-download');
    await w.click('a folder on this PC'); await w.pad('that a folder is missing', (p) => p.off && p.word === 'Create files' && !p.account);
    await w.click('the download'); await w.pad('the download', (p) => p.word === GETS && !p.off);
    // All of it is here: nobody has to sign in, and nothing is said of an account.
    await w.pretend('came 1');
    const all = await w.pad('that all of it is here', (p) => p.word === 'Create files' && !p.off);
    check(all.from === 'Take the game from the headset the download a folder on this PC Version 20261115D is on this PC already.' && !all.account, all.from);
    await w.picture('meta-48-files-all-is-here');
    await w.pretend('plug-in');
    const again = await w.pad('the headset', (p) => p.picked === 'the headset' && !p.off);
    check(again.word === 'Create files' && again.from === 'Take the game from the headset a folder on this PC Version 20261115D is on this PC already.' && !again.account, again.from);
    await w.pretend('nothing'); await w.pad('the download', (p) => p.picked === 'the download' && !p.off);
    await w.click('#go');
    await w.ends(/^The files are ready$/);
    check(existsSync(join(target, 'com.rustltd.h3vr2-coop.apk')) && await w.js('!heard.some((e) => e.kind === "wait" && /^Sign in/.test(e.title) && heard.indexOf(e) > heard.findLastIndex((e) => e.kind === "plan"))'), 'and nobody has to sign in');
    await w.leaves();
    for (const [state, says] of [['store-no-data', "The game's data isn't on the headset. "], ['no-data', '']]) {
      const w = await open(state, { pace: 40 });
      await w.until(() => w.js('now?.headset === "there"'), 'the headset'); await w.click('Create files only');
      const pad = await w.pad('the files', (p) => p.word === GETS && !p.off);
      check(pad.from === `Take the game from the headset a folder on this PC ${says}${OFFER} ${HOW} The game is downloaded, 2.5 GB.` && (!!says || /^The game's data isn't on the headset\./.test(pad.says)), `${pad.says} ${pad.from}`);
      await w.picture(`meta-49-files-${state}`);
      if (state === 'no-data') {
        // A copy on the headset that somebody else has signed: that one can't be taken, and it is no reason to fetch anything.
        await w.pretend('foreign');
        const no = await w.pad('that it is not the store\'s copy', (p) => /^This isn't the store's copy/.test(p.title) && p.off);
        check(no.picked === 'a folder on this PC' && no.word === 'Create files' && !no.account && !/Meta/.test(no.from), `${no.title}: ${no.from}`);
      }
      await w.end();
    }
  },
  /** Between two looks something can change. The cable is out when the connection breaks, and "Continue" goes on. In his folder is something else when he comes back from another window, or from a work.
   *  The right version turns up when he has pressed already. And what a folder can have in it that needs much room. */
  async 'meta-files-between'() {
    const w = await open('later-version', { pace: 40 }), { target } = await w.invoke('start');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
    await w.click('Create files only'); await w.pad('the files', (p) => p.word === GETS && !p.off);
    await w.pretend('meta breaks-for-good'); await w.click('#go');
    await w.sees('work', (s) => s.steps[2]?.startsWith('>'), 'the download');
    await w.pretend('nothing'); // he plays meanwhile, as he has read it
    const broken = await w.asks(/^It stopped here$/);
    check(/Press Continue when you are online/.test(broken.text) && broken.buttons.join() === 'Continue,Back', broken.text);
    await w.pretend('meta good'); await w.click('Continue');
    const goes_on = await w.sees('work', (s) => parseFloat(s.much) > 1, 'half of it');
    check(fits_together(goes_on) && goes_on.steps.length === 5 && goes_on.steps[0].startsWith('+Signed in'), goes_on.steps.join(' | '));
    await w.moving_picture('meta-60-files-goes-on');
    await w.ends(/^The files are ready$/);
    check(existsSync(join(target, 'com.rustltd.h3vr2-coop.apk')), 'the files are there, and the headset was not needed');
    await w.click('Done');
    // An empty folder; a headset that isn't ready; then he copies the APK into it, and comes back to this window; and he presses when it has gone.
    const folder = await w.pretend('apk-in-a-folder later'), apk = join(folder, 'game.apk'), later = readFileSync(apk), right = readFileSync(join(await w.pretend('apk-in-a-folder right'), 'game.apk'));
    const comes_back = () => w.js('dispatchEvent(new Event("focus"))'), isnt_there = (p) => p.off && p.word === 'Create files' && /The game's APK isn't in this folder\. Or connect the headset that has the game\.$/.test(p.from);
    const chooses = async (path) => { await w.pretend(`picks ${path}`); await w.click('Choose folder'); };
    rmSync(apk);
    await w.pad('the first page', (p) => p.picked === 'a folder on this PC' && p.off); await chooses(folder);
    await w.pad('that it is empty', isnt_there);
    await w.pretend('asks'); await w.pad('what the headset waits for', (p) => / Allow this PC in the headset\.$/.test(p.from));
    await w.pretend('nothing'); await w.pad('that it is away', isnt_there);
    writeFileSync(apk, later); await comes_back();
    await w.pad('that it is there now', (p) => p.word === GETS && !p.off && !!p.account);
    rmSync(apk); await w.click('#go');
    const gone = await w.asks(/^It stopped here$/);
    check(gone.text === "The game's APK isn't in this folder.", gone.text);
    await w.click('Back'); await w.pad('that it has gone', isnt_there);
    // A folder with a folder for each version, and one whose name is too long for its line.
    const long = 'com.rustltd.h3vr2 as it came from the headset in the living room';
    for (const [version, bytes] of [['20261115D', right], ['20261221A', later]]) { mkdirSync(join(folder, version, long), { recursive: true }); writeFileSync(join(folder, version, long, 'base.apk'), bytes); }
    await comes_back();
    const both = await w.pad('that there are two', (p) => p.off && /different APKs/.test(p.from));
    check(both.from.endsWith(`There are different APKs of the game in this folder: 20261115D\\${long}\\base.apk and 20261221A\\${long}\\base.apk. Choose a folder with only one of them. Or connect the headset that has the game.`), both.from);
    await w.picture('meta-61-files-two-versions');
    await chooses(join(folder, '20261221A', long)); await w.pad('the one of them', (p) => p.word === GETS && !p.off);
    const path = await w.js(`document.querySelector('#files .folder .path').textContent`);
    check(path[0] === '\u2026' && path.length > 20 && long.endsWith(path.slice(1)), path);
    await w.picture('meta-62-files-long-name');
    // The page has seen another version, and the headset has the right one when he presses: its data come over the cable, and when that is out nothing comes from Meta instead.
    await w.pretend('later-version'); await w.pretend('plug-in'); await w.pad('that it is connected', (p) => p.title === 'Quest 3 connected');
    await w.click('the headset'); await w.pad('the headset', (p) => p.picked === 'the headset' && p.word === GETS && !p.off);
    await w.js('looking = new Promise(() => {}); true'); await w.pretend('store'); await w.click('#go');
    const cable = await w.sees('work', (s) => /^Copying the game's data/.test(s.now) && parseFloat(s.much) > 0, 'the data');
    check(/^Leave the cable in/.test(cable.cable), cable.cable);
    await w.pretend('nothing'); await w.asks(/^It stopped here$/); await w.js('heard.length = 0'); await w.click('Continue');
    await w.until(() => w.js('heard.some((e) => e.kind === "failed")'), 'that it asks for the headset');
    const without = await w.asks(/^It stopped here$/);
    check(/^No headset is connected/.test(without.text) && await w.js('!heard.some((e) => ["sign-in", "fetch"].includes(e.id))'), without.text);
    await w.js('looking = null; true'); await w.click('Back'); await w.pad('the first page, with his folder', (p) => p.picked === 'a folder on this PC' && p.word === GETS && !p.off);
    await w.end();
  },
  /** All of it on low screens and with other scales. */
  async 'meta-screens'() {
    for (const [name, ...screen] of [['768-lines', 1366, 728, 1], ['720-lines-150', 1280, 680, 1.5], ['1080p-125', 1920, 1032, 1.25], ['1080p-150', 1920, 1032, 1.5]]) {
      const w = await open('later-version', { pace: 20, screen: screen.join(' ') });
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
      await w.picture(`meta-50-${name}`);
      await w.click('More about this'); await w.asks(/^Your Meta account$/);
      await w.picture(`meta-51-${name}-more`);
      await w.click('Close');
      await w.click('Create files only'); await w.pad('the files', (p) => p.word === GETS && !p.off);
      await w.picture(`meta-54-${name}-files`);
      await w.click('Install on this headset'); await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
      await w.pretend('meta no-player'); await w.click('#go');
      await w.asks(/^Sign in at Meta/);
      await w.picture(`meta-52-${name}-sign-in`);
      await w.pretend('meta good'); await w.click('Open the page again');
      const half = await w.sees('work', (s) => s.steps[1]?.startsWith('>') && parseFloat(s.much) > 1, 'half of it');
      check(fits_together(half), `${name}: ${half.much}. ${half.cable}`);
      await w.moving_picture(`meta-53-${name}-download`);
      await w.click('Stop'); await w.asks(/^Stopped$/); await w.click('Back');
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
      await w.end();
    }
  },
  /** What stands below the flags, at every step of the longest ways, on screens of every size: the title does not move, each line is one line, and the flags have air
   *  below them (`trouble` looks at that). Here the page is told by hand, with the longest words that the program has for each step. */
  async 'lower-edge'() {
    const V = 'version 20261115D', CHECKED = 'and it is genuine: 2 files, checked', MB = '2.5 of 2.5 GB';
    const WORDS = { // [on the flag before it begins, while it goes on, how much, what has come of it]
      'sign-in': ['Sign in at Meta', ['Checking the files on this PC', 'Sign in at Meta'], ['', 'Meta is checking the sign-in', 'Putting away what the last time has left'], 'No sign-in needed'],
      fetch: ['Download the game from Meta', `Download ${V} from Meta`, ['0.0 of 2.5 GB', '1.2 of 2.5 GB', '0.1 of 2.5 GB, once more', `${MB}, checking the files`, '2.4 of 2.4 GB, checking the files', '1.2 of 2.5 GB, waiting for the connection', '1.2 of 2.5 GB, waiting for the internet', '1.2 of 2.5 GB, goes on at 21:45'], `V${V.slice(1)} is here, ${CHECKED}`],
      find: ["Check the game's files", "Checking the game's files", ['', MB], `V${V.slice(1)} is in D:\\A folder with a long name\\in which there is another one\\com.rustltd.h3vr2, ${CHECKED}`],
      save: ['Copy your save to this PC', 'Copying your save to this PC', ['', '120 of 120 MB'], 'Save copied to this PC, 1234 files checked'],
      game: ['Make a modded copy of the game', 'Making a modded copy of the game', ['', '106 of 106 MB'], 'Modded copy made and checked: a loader, three permissions, nothing else'],
      send: ['Send the modded game and the mod', 'Sending the modded game and the mod', ['', '116 of 116 MB'], 'The headset has everything, and accepts the modded game'],
      data: ["Send the game's data to the headset", "Sending the game's data to the headset", ['', '2.4 of 2.4 GB'], 'Game data sent, 2.4 GB checked'],
      exchange: ['Exchange the game', 'Exchanging the game', [''], 'The modded game and its data are in place'],
      check: ['Check everything', 'Checking everything', [''], 'Everything is in its place, with mod 10.20.30'],
      tailscale: ['Install Tailscale', 'Installing Tailscale', ['', '38 of 38 MB'], "Tailscale wasn't installed"],
    };
    const META = ['sign-in', 'fetch', 'save', 'game', 'send', 'data', 'exchange', 'check'], WAYS = { nine: [...META, 'tailscale'], eight: META, folder: ['find', ...META.slice(2), 'tailscale'] };
    const SCREENS = [['100', 2560, 1392, 1], ['125', 2560, 1392, 1.25], ['150', 2560, 1392, 1.5], ['1080p-200', 1920, 1032, 2], ['smallest', 1280, 680, 1.5]];
    const PICTURES = { 'sign-in': '', fetch: '1.2 of 2.5 GB', game: '106 of 106 MB', exchange: '' }, LOST = '1.2 of 2.5 GB, waiting for the internet';
    for (const moves of [true, false]) {
      const w = await open('later-version', { pace: 100, moves });
      await w.pad('the later version', (p) => p.word === 'Install' && !p.off && /1\.106\.7/.test(p.extra));
      await w.js(`window.words_of = ${JSON.stringify(WORDS)}; setInterval(() => { busy = true; }, 1); true`);
      const seen = new Set();
      for (const [way, ids] of Object.entries(WAYS)) {
        await w.js(`said.plan({ steps: ${JSON.stringify(ids)}.map((id) => ({ id, text: words_of[id][0] })) }); true`);
        await w.sees('work'); await sleep(900);
        for (const id of ids) {
          for (const doing of [WORDS[id][1]].flat()) for (const [name, ...screen] of SCREENS) {
            await w.js(`said.step(${JSON.stringify({ id, text: doing })}); flow.hurry = true; true`);
            await w.on_a_screen(name, ...screen); await w.js(`scrollTo({ top: 700, behavior: 'instant' }); true`); // on a low one the end of the page is what he sees at work
            for (const much of WORDS[id][2]) {
              const parts = id === 'fetch' ? { percent: Math.floor(parseFloat(much) / 2.5 * 100) } : {};
              const { work, trouble, dots } = await w.js(`said.part(${JSON.stringify({ part: .5, text: much, ...parts })}); ({ work: eye.work(), trouble: eye.trouble(), dots: eye.dots() })`);
              seen.add(work.cable);
              if (trouble.length || dots) check(false, `${moves ? 'moves' : 'calm'}, ${way}, ${name}, "${work.now} ${work.much}" / "${work.cable}": ${dots ? 'the title ends with dots' : ''} ${trouble.join(' | ')}`);
              const lost = / (goes on at|waiting for) /.test(much);
              if (id === 'fetch') check(work.much === much && work.cable === (lost ? NO_CONNECTION : `${parts.percent}% downloaded. Powered by Venture .`), `${way}, ${name}: ${work.much} / ${work.cable}`);
              if (id === 'sign-in') check(work.cable === (doing === 'Sign in at Meta' ? 'Powered by Venture .' : ''), `${way}, ${name}: ${work.now}. ${work.cable}`);
              if (way === 'nine' && (PICTURES[id] === much || much === LOST)) await w.moving_picture(`edge-${moves ? '' : 'calm-'}${much === LOST ? 'no-connection' : id}-${name}`);
            }
          }
          // The links beside it get longer words, and nobody says anything for a quarter of an hour: it finds its room by itself.
          if (way === 'nine' && id === 'fetch') for (const [name, ...screen] of SCREENS) {
            await w.on_a_screen(name, ...screen);
            for (const much of ['1.2 of 2.5 GB, goes on at 21:45', '2.4 of 2.4 GB, checking the files']) {
              await w.js(`said.part(${JSON.stringify({ part: .5, text: much, percent: much.startsWith('2.4') ? 100 : 48 })}); true`);
              for (const link of ['Details', 'Hide details']) {
                await w.js(`[...document.querySelectorAll('#along > .link')].find((b) => b.textContent === ${JSON.stringify(link)}).click(); true`); await sleep(250);
                const { work, trouble, dots } = await w.js('({ work: eye.work(), trouble: eye.trouble(), dots: eye.dots() })');
                if (trouble.length || dots || !/^Download version 20261115D/.test(work.now)) check(false, `${moves ? 'moves' : 'calm'}, ${name}, after "${link}", "${work.now} ${work.much}" / "${work.cable}": ${dots ? 'the title ends with dots' : ''} ${trouble.join(' | ')}`);
                if (link === 'Details' && name === '100') await w.moving_picture(`edge-${moves ? '' : 'calm-'}details-${much.includes('goes') ? 'goes-on-at' : 'checking'}`);
              }
              if (!moves) await w.js('showDetails(false); true');
            }
          }
          const end = await w.js(`said.end({ id: ${JSON.stringify(id)}, text: words_of[${JSON.stringify(id)}][3] }); ({ now: eye.work().now, trouble: eye.trouble(), dots: eye.dots() })`);
          if (end.trouble.length || end.dots && !/ in D:/.test(end.now)) check(false, `${way}, after ${id}: "${end.now}": ${end.dots ? 'the title ends with dots' : ''} ${end.trouble.join(' | ')}`);
        }
        check(true, `${moves ? 'moves' : 'calm'}, ${way}: ${ids.length} flags on ${SCREENS.length} screens`);
      }
      check(!/unplug/.test([...seen].join()), [...seen].join(' | '));
      check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
      await w.outside('close'); await w.gone();
    }
  },
  /** Two saves: both answers go on, and he has to agree first when others lose theirs. */
  async 'two-saves'() {
    for (const [state, answer, files] of [['two-saves', 'The save in the game now', 2], ['two-saves-more', 'The earlier save', 28]]) {
      const w = await open(state), both = state === 'two-saves-more';
      const pad = await w.pad('the cut off installation', (p) => p.word === 'Continue');
      check(/Your earlier save is still there\./.test(pad.says) && /Nobody has tried/.test(pad.says) === both, `${pad.title}. ${pad.says}`);
      await w.picture(`states-${state}`);
      await w.click('#go');
      const q = await w.asks(/Which save do you want to keep playing/);
      check(q.buttons.join() === 'The earlier save,The save in the game now' && q.off.length === (both ? 2 : 0) && (await w.js('eye.label()')).word === 'Choose one', `${q.buttons} [${q.off}] ${q.tick}`);
      await w.picture(`questions-3-${state}`);
      for (const [name, ...screen] of [['768-lines-125', 1366, 728, 1.25], ['720-lines-150', 1280, 672, 1.5], ['1080p-150', 1920, 1032, 1.5]]) {
        await w.on_a_screen(name, ...screen); await w.js('scrollTo(0, 88)'); await sleep(200);
        await w.picture(`questions-3-${state}-${name}`); // it looks whether a word lies under the label
        await w.js('eye.where("The save in the game now")'); await w.picture(`questions-3-${state}-${name}-lower`);
      }
      await w.on_a_screen('1080p', 1920, 1032, 1);
      const version = both ? '20270733A' : '20261115D';
      check(new RegExp(`^\\d+ Dec 2026, \\d\\d:\\d\\d from version ${version}, 28 files \\| from version ${version}, 2 files$`).test(q.saves.join(' | ')), `beside the buttons: ${q.saves.join(' | ')}`);
      if (both) { await w.click('.tick'); check((await w.js('eye.flag().off')).length === 0, 'after the tick both answers count'); }
      await w.click(answer);
      await w.ends(/^Ready to play$/);
      await w.plays(`the game starts with ${answer.toLowerCase()}`, files);
      await w.leaves();
    }
    // A save of the newest version in the game, and one of the older version on this PC: both are offered, the newer one first.
    const w = await open('newest-save');
    await w.pretend('copies');
    await w.pad('the later version', (p) => p.word === 'Install' && !p.off);
    await w.click('a folder on this PC');
    await w.pretend(`picks ${await w.pretend('game-in-a-folder')}`); await w.click('Choose folder');
    await w.pad('that it can begin', (p) => !p.off && /is there\./.test(p.from));
    await w.click('#go');
    const q = await w.asks(/^Which save do you want to keep playing\?$/);
    check(q.buttons.join() === 'The save in the game now,The one from the older version' && q.saves.join(' | ') === 'from version 20261221A, 30 files | 26 Dec 2026, 18:20 from version 20261115D, 28 files', `${q.buttons} | ${q.saves.join(' | ')}`);
    await w.picture('questions-5-of-the-older-version');
    await w.click('The one from the older version');
    await w.ends(/^Ready to play$/);
    await w.plays('the game starts with the one from the older version');
    await w.leaves();
  },
  /** An older program than the mod on the headset. */
  async newer() {
    const w = await open('newer-mod');
    const pad = await w.pad('the newer mod', (p) => p.word === 'Get the newest program');
    check(/9\.8\.7, is newer/.test(pad.says) && !pad.name && pad.anyway === `Install ${VERSION} all the same`, `${pad.says} [${pad.word}] ${pad.anyway}`);
    await w.picture('states-newer-mod');
    await w.click('#go');
    check((await w.noted()).join() === 'opened: releases' && await w.js('!busy && !heard.some((e) => e.kind === "plan")'), 'the page with the newest one, and nothing is done');
    await w.click('#anyway button');
    const older = await w.asks(/Put an older mod on the headset/);
    await w.picture('questions-3-newer-mod');
    check(/9\.8\.7/.test(older.text) && older.buttons[1] === 'Cancel', older.text);
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    await w.pad('the newer mod', (p) => p.word === 'Get the newest program');
    await w.end();
  },
  /** A copy of the game that is not the store's: his save comes out of it. */
  async foreign() {
    const w = await open('foreign');
    const pad = await w.pad('the copy', (p) => p.word === 'Copy my save');
    check(pad.title === "This isn't the store's copy of the game" && /First copy your save to this PC/.test(pad.says) && !pad.name, pad.says);
    await w.picture('states-foreign');
    await w.click('#go');
    const end = await w.ends(/^Your save is on this PC$/);
    check(end.word === 'Saved' && end.next.some((n) => n.includes('press "Your save", then "Put an earlier one back"')) && end.buttons.join() === 'Details,Open save backups,Done', end.next.join(' '));
    await w.picture('foreign-copied');
    await w.click('Done');
    await w.pad('the copy again', (p) => p.word === 'Copy my save');
    await w.pretend('foreign-new');
    const none = await w.pad('one without a save', (p) => !p.word && /^Uninstall it/.test(p.says));
    check(none.why === "The store's game first" && none.look === 'pale', `${none.says} [${none.why}]`);
    await w.picture('states-foreign-new');
    await w.end();
  },
  /** A copy of his save to this PC, he plays on, and the copy comes back: with the mod, and in the original game. */
  async earlier() {
    const w = await open('modded', { pace: 60 });
    for (const [state, word] of [['modded', 'Install again'], ['store', 'Install']]) {
      await w.pretend(state);
      await w.pad(state, (p) => !p.off && p.word === word);
      await w.under('Your save', 'Copy it to this PC');
      const copied = await w.ends(/^Your save is on this PC$/);
      check(copied.word === 'Saved', copied.next[0]);
      if (state === 'store') await w.picture('earlier-1-copied');
      await w.click('Done');
      await w.pad(state, (p) => !p.off && p.word === word);
      // One press on the newest one.
      await w.under('Your save', 'Put an earlier one back');
      const { all } = await w.sees('copies', (c) => c.all.length > 0);
      check(/ from version 20261115D 28 files Fits your game\.$/.test(all[0]), all[0]);
      await w.click('#copies li button');
      const question = await w.asks(/^Put this save back\?$/);
      await w.picture(`earlier-2-${state}`);
      check(/, 28 files, is the one that is in the game now\.$/.test(question.text) && question.buttons.join() === 'Put it back,Cancel', question.text);
      await w.click(question.buttons[0]);
      const end = await w.ends(/save/);
      await w.picture(`earlier-3-${state}`);
      check(end.word === 'Back', `${end.title}: ${end.next[0]}`);
      await w.plays('the game starts with that save');
      await w.click('Done');
    }
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    check(await w.invoke('begin', { job: { what: 'save-from-pc', folder: 'C:\\not there' } }) === 'Choose the folder of the save that you want to put back.', 'a folder that is not there');
    await w.end();
  },
  /** What the page shows of a headset that is not ready, and of every state of the game. */
  async states() {
    const w = await open('store', { pace: 100 });
    for (const [what, title, says, why] of [['nothing', /^Connect your headset$/, /^$/, 'Connect your headset first'], ['asks', /^Allow this PC in the headset$/, /Always allow/, 'Allow this PC in the headset'], ['silent', /doesn't answer$/, /^Unplug the cable/, "The headset doesn't answer"],
      ['several', /^More than one/, /^Unplug/, 'Leave only one connected'], ['phone', /^Connect your headset$/, /^$/, 'Connect your headset first'], ['starting', /still starting$/, /^Wait/, 'Waits for your headset']]) {
      await w.pretend(what);
      const pad = await w.pad(what, (p) => title.test(p.title) && says.test(p.says) && !p.word);
      check(pad.how === ['nothing', 'phone'].includes(what) && !pad.name && pad.small.join() === 'Your save,More' && pad.off && pad.look === 'pale' && pad.why === why, `${what}: ${pad.title}. ${pad.says} [${pad.why}]`);
      await w.picture(`states-${what}`);
    }
    await w.pretend('nothing');
    await w.pad('nothing', (p) => p.how);
    await w.click('Your save');
    check((await w.sees('card')).join(' | ') === '- Copy it to this PC: Connect your headset first. | - Put an earlier one back: Connect your headset first. | Open the folder: All copies of your save are in it.', 'without a headset his copies can still be looked at');
    await w.picture('states-nothing-your-save');
    await w.click('[data-slip="more-slip"]');
    check(/^Save logs: One file for a report, in your documents\. \| (Stop|Play) the animations: .* \| Licences: /.test((await w.sees('card')).join(' | ')), 'and the logs can be saved');
    await w.key('Escape');
    await w.click('Show me how'); await w.under('More', 'Licences'); await w.under('Your save', 'Open the folder');
    check((await w.noted()).join() === 'opened: developer-mode,opened: licences,opened: saves', 'three links');
    await w.pretend('plug-in');
    for (const [state, title, says, word] of [
      ['store', /^Quest 3 connected$/, /isn't installed yet\.$/, 'Install'],
      ['missing', /^H3VR2 isn't on this headset$/, /^Buy the game in the Meta store and install it on your headset first\. This page goes on by itself when it is there\.$/, ''],
      ['only-others', /^Another account on this headset has the game$/, /^Two versions of it can't be on one headset\. If you uninstall it there.* If you do, come back here afterwards: this page goes on by itself\.$/, ''],
      ['modded', /^Quest 3 connected$/, /up to date\.$/, 'Install again'],
      ['old-mod', /^Quest 3 connected$/, exactly(`Co-op mod 0.0.9 is installed. All players need ${VERSION}.`), `Update to ${VERSION}`],
      ['no-data', /^Quest 3 connected$/, /^The game's data isn't on the headset\. Choose "Restore original game"\. Open that once, and then install the mod again\.$/, ''],
      ['cut-off', /^The last installation was cut off$/, /^Don't open the game/, 'Continue'],
    ]) {
      await w.pretend(state);
      const pad = await w.pad(state, (p) => title.test(p.title) && says.test(p.says) && p.word === word);
      check(pad.stays === (['store', 'modded', 'old-mod'].includes(state) ? 'Your save and settings stay.' : '') && pad.look === ({ missing: 'pale', 'only-others': 'pale', 'no-data': 'pale', modded: 'cream' }[state] ?? 'red') && pad.why === ({ missing: "The game isn't there yet", 'only-others': 'Another account has it', 'no-data': "The store's game first" }[state] ?? '') && (state !== 'missing' || !pad.from && !pad.account && !pad.name), `${state}: ${pad.title}. ${pad.says} [${pad.word}] ${pad.small} ${pad.stays}`);
      await w.picture(`states-${state}`);
    }
    await w.end();
  },
  /** The first look at a headset fetches the game, and that takes a while. */
  async reading() {
    const w = await open('store', { pace: 1 });
    await w.pad('the game', (p) => p.word === 'Install');
    // Another copy of it, which nobody has fetched yet.
    await w.pretend('other-build');
    const read = await w.until(() => w.js('heard.findLast((e) => e.kind === "reading")'), 'how far it is', 20);
    check(/^Reading the game, \d+ of \d+ [KM]B$/.test(read.text) && read.part <= 1, read.text);
    // The copies of the tests are small, and are there at once. So the page is told by hand what it is told of a real one.
    await w.pretend('nothing'); await w.pad('nothing', (p) => p.how);
    await w.js('looking = new Promise(() => {}); reading = "Reading the game, 40 of 106 MB"; draw(); true');
    const pad = await w.pad('how much has come', (p) => p.says === 'Reading the game, 40 of 106 MB');
    check(pad.title === 'Your headset is connected' && !pad.how && !pad.word && pad.why === 'Still reading the game', `${pad.title}. ${pad.says} [${pad.why}]`);
    await w.picture('states-reading');
    await w.js('looking = null; true'); await w.pretend('plug-in');
    await w.pad('the game', (p) => p.word === 'Install' && !/Reading/.test(p.says));
    await w.end();
    // Ten times a second another number. Other words on the pad come softly, over a quarter of a second: so this line was never quite there, and flickered.
    const m = await open('store', { moves: true });
    await m.pad('the game', (p) => p.word === 'Install');
    await m.pretend('nothing'); await m.pad('nothing', (p) => p.how);
    const seen = await m.js(`new Promise((r) => { looking = new Promise(() => {}); const line = $('says'), all = []; let mb = 0, begins = performance.now();
      const tells = setInterval(() => hasRead('Reading the game, ' + ++mb + ' of 106 MB'), 100);
      const frame = (now) => { if (now - begins > 600) all.push({ mb, says: line.textContent, opacity: +getComputedStyle(line).opacity, twice: [...document.querySelectorAll('#order p, #order [aria-hidden]')].filter((e) => e !== line && /^Reading the game/.test(e.textContent)).length });
        if (now - begins < 2600) requestAnimationFrame(frame); else { clearInterval(tells); r(all); } };
      requestAnimationFrame(frame); })`);
    const faintest = Math.min(...seen.map((f) => f.opacity)), twice = seen.filter((f) => f.twice).length;
    check(seen.length > 60 && faintest === 1 && !twice, `the line stands still while its number grows: in ${seen.length} frames it is seen to ${Math.round(faintest * 100)}% at the least, and twice in ${twice} of them`);
    const wide = await m.js(`[111, 100].map((n) => { hasRead('Reading the game, ' + n + ' of 206 MB'); const all = document.createRange(); all.selectNodeContents($('says')); return all.getBoundingClientRect().width; })`);
    check(Math.abs(wide[0] - wide[1]) < .1, `what stands behind the number does not move with it: ${wide.map((n) => n.toFixed(1)).join(' and ')} px`);
    check(seen.at(-1).mb > 15 && seen.every((f) => !f.mb || f.says === `Reading the game, ${f.mb} of 106 MB`), `and the number is always the newest: ${seen.at(-1).says}`);
    await m.end();
  },
  /** The lowest line of the first page: the ends of two slips below the ruler, and a flag for what is done at once; what comes out above the ruler; the list of the copies
   *  of his save. As he sees them, on two screens. */
  async 'lowest-line'() {
    for (const [scale, ...screen] of [['100', 2560, 1392, 1], ['150', 2560, 1392, 1.5]]) {
      const w = await open('modded', { pace: 60, moves: true, windows: false, screen: screen.join(' ') });
      const pad = await w.pad('the mod', (p) => p.word === 'Install again' && !p.off && /1\.106\.7/.test(p.extra));
      check(pad.small.join() === 'Your save,More,Restore original game', pad.small.join());
      await w.picture(`line-1-first-page-${scale}`);
      // The paper comes out of the upper edge of the ruler and goes back there. Of each frame: where the paper is, where what is seen of it ends, whether some of it lies over the ruler,
      // how much of it can be seen through, and where its yellow end begins.
      const RULER = '$("ruler").getBoundingClientRect()';
      const watched = (id) => w.js(`new Promise((r) => { const slip = $(${JSON.stringify(id)}), paper = slip.firstElementChild, end = openerOf(slip), all = [];
        const frame = () => { const now = paper.getAnimations(); if (!slip.hidden) all.push({ top: paper.getBoundingClientRect().top, ends: slip.getBoundingClientRect().bottom, over: slip.contains(document.elementFromPoint(slip.getBoundingClientRect().left + 200, ${RULER}.top + 4)), seen: +getComputedStyle(slip).opacity * getComputedStyle(paper).opacity, end: end.getBoundingClientRect().top, takes: now[0]?.effect.getComputedTiming().duration });
          if (now.length) requestAnimationFrame(frame); else r({ all, hidden: slip.hidden, ruler: ${RULER}.toJSON() }); };
        end.click(); frame(); })`);
      for (const id of ['save-slip', 'more-slip']) for (const way of ['comes out', 'goes back']) {
        const { all, hidden, ruler } = await watched(id), tops = all.map((f) => f.top), up = way === 'comes out';
        check(all[0].takes === 220 && new Set(tops).size > 4 && tops.every((t, n) => !n || (up ? t <= tops[n - 1] : t >= tops[n - 1])) && hidden === !up, `${id} ${way} in ${all[0].takes} ms: from ${tops[0].toFixed(0)} to ${tops.at(-1).toFixed(0)} in ${new Set(tops).size} places`);
        check(all.every((f) => Math.abs(f.ends - ruler.top) < .1 && !f.over && f.end > ruler.bottom - 4.1 && f.seen === 1), 'it ends at the upper edge of the ruler all the time, its yellow end stays below, and it is paper all the time');
      }
      // Pressed again on its way it turns round where it is.
      const turns = await w.js(`(() => { const slip = $('more-slip'), paper = slip.firstElementChild, end = openerOf(slip), at = () => paper.getBoundingClientRect().top; end.click(); const [goes] = paper.getAnimations(); goes.pause(); goes.currentTime = 90; const was = at(); end.click(); return [was, at(), slip.getBoundingClientRect().bottom]; })()`);
      check(Math.abs(turns[0] - turns[1]) < 1 && turns[0] < turns[2] - 20, `pressed again on its way it turns round where it is, at ${turns[0].toFixed(0)}`);
      await w.until(() => w.js('$("more-slip").hidden'), 'that it has gone back', 5);
      // The end comes down when it is touched, and goes up again under the button of the mouse: a press at its lowest edge counts all the same.
      const [x, y] = await w.js(`(() => { const b = openerOf($('save-slip')).getBoundingClientRect(); return [b.x + b.width / 2, b.bottom]; })()`);
      await w.send('Input.dispatchMouseEvent', { type: 'mouseMoved', x, y: y - 1 }); await sleep(300);
      const lets_go = await w.draws([x, y + 2]); await sleep(300); await lets_go(); await sleep(60);
      check(await w.js('card === $("save-slip")'), 'a press at the lowest edge of a yellow end counts');
      const save = await w.sees('card');
      check(save.join(' | ') === 'Copy it to this PC: The one on your headset stays as it is. | Put an earlier one back: You choose one of the copies on this PC. | Open the folder: All copies of your save are in it.', save.join(' | '));
      await w.picture(`line-2-your-save-${scale}`);
      await w.click('More');
      const more = await w.sees('card', (c) => c.length === 3 && /^Save logs/.test(c[0]));
      await w.until(() => w.js('$("save-slip").hidden'), 'that the other one has gone', 5);
      check(/^Save logs: .* \| Stop the animations: .* \| Licences: /.test(more.join(' | ')), more.join(' | '));
      await w.picture(`line-3-more-${scale}`);
      await w.key('Escape');
      check(await w.js('eye.card() === null && document.activeElement.textContent === "More"'), 'Escape puts it away');
      await w.pretend('copies');
      await w.under('Your save', 'Put an earlier one back');
      const { text, all } = await w.sees('copies', (c) => c.all.length === 7);
      check(/^Press the one you want\. Nothing changes before you say yes\.$/.test(text) && all[0] === '26 Dec 2026, 18:20 from version 20261115D 28 files Fits your game.', all.join(' | '));
      await w.picture(`line-4-copies-${scale}`); // when it has got there
      check(await w.js('getComputedStyle($("logo")).visibility') === 'hidden', 'a long list covers the name of the program as a whole');
      check(await w.js('copies.getBoundingClientRect().right <= one("#foot .stick").getBoundingClientRect().left'), 'and it ends before the toothpick');
      await w.click('#no-copy');
      check(await w.js('getComputedStyle($("logo")).visibility') === 'visible', 'and then it is there again');
      // Below each of them the ruler has a strip in the colour of the paper, a px narrower at each side. Its places stand in the page in numbers.
      const strip = (id) => w.js(`(() => { const s = getComputedStyle($('ruler'), '::before'), r = ${RULER}, b = $(${JSON.stringify(id)}).getBoundingClientRect(), x = r.left + parseFloat(s.left); return [s.visibility, ...[x - b.left, b.right - x - parseFloat(s.width)].map((v) => Math.round(v * 10) / 10)]; })()`);
      await w.until(() => w.js('copies.hidden'), 'that the list has gone', 5);
      const strips = [(await strip('copies'))[0]];
      for (const [id, words] of [['save-slip', 'Your save'], ['more-slip', 'More'], ['copies']]) {
        if (words) await w.click(words); else await w.under('Your save', 'Put an earlier one back');
        await sleep(400); strips.push((await strip(id)).join(' '));
      }
      check(strips.join() === 'hidden,visible 1 1,visible 1 1,visible 1 1', `and the ruler goes with the paper: ${strips}`);
      await w.click('#no-copy');
      await w.end();
    }
    // With another version of the game the pad reaches over the ruler, and so does the slip about his account. As long as something is out they go under it: it comes out from under
    // the ruler here as well, and not out of a line in the middle of the pad.
    const w = await open('later-version', { pace: 60, moves: true, windows: false, screen: '2560 1392 1.5' });
    await w.pad('the later version', (p) => p.word === 'Install' && !!p.account && /1\.106\.7/.test(p.extra));
    await w.pretend('copies');
    // What lies on the ruler: at its left, between the two papers, and at its right. With the list out nobody can press anything else, and what is inert is not found: so long it is not.
    const on_the_ruler = async () => { await sleep(400); return w.js(`(() => { const y = $('ruler').getBoundingClientRect().top + 9, papers = [order, $('account')], were = papers.map((p) => p.inert); for (const p of papers) p.inert = false;
      const all = [90, 450, 700].map((x) => { const e = document.elementFromPoint(x, y); return order.contains(e) ? 'pad' : $('account').contains(e) ? 'account' : 'ruler'; }).join(); papers.forEach((p, n) => { p.inert = were[n]; }); return all; })()`); };
    check(await on_the_ruler() === 'pad,pad,account', 'the pad and the slip about his account reach over the ruler');
    await w.click('Your save');
    check(await on_the_ruler() === 'ruler,ruler,account', 'with "Your save" out the pad goes under it');
    await w.picture('line-5-later-your-save');
    await w.click('[data-slip="more-slip"]');
    check(await on_the_ruler() === 'ruler,ruler,account', 'and with "More"');
    await w.picture('line-5-later-more');
    await w.under('Your save', 'Put an earlier one back'); await w.sees('copies', (c) => c.all.length === 7);
    check(await on_the_ruler() === 'ruler,ruler,ruler', 'and with the list both of them');
    await w.picture('line-5-later-copies');
    await w.click('#no-copy');
    check(await on_the_ruler() === 'pad,pad,account', 'and then they lie on it again');
    await w.end();
  },
  /** The ends of the slips lie under the ruler, and the flag stands above it. While the bun is exchanged there is none: so long they are not there either, and never stand bare. */
  async 'without-the-ruler'() {
    const w = await open('modded', { pace: 60, moves: true, windows: false });
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off && /1\.106\.7/.test(p.extra));
    await sleep(600);
    // In each frame from now on, until all of it is there again: what is seen of the line, and whether the ruler lies over the upper edges of the ends.
    const watches = () => w.js(`(() => { const seen = (e) => e.checkVisibility() ? +getComputedStyle(e).opacity : 0, ends = [...document.querySelectorAll('#foot .end')], all = window.frames_of_it = []; let gone = 0;
      const frame = () => { const r = $('ruler').getBoundingClientRect(), b = ends.map((e) => e.getBoundingClientRect()), line = Math.max(...[...ends, ...document.querySelectorAll('#foot > .does:not(.gone)')].map(seen));
        const lies = b[0].width > 0 && r.left <= b[0].left && r.right >= b[1].right && Math.abs(r.top - ($('foot').getBoundingClientRect().top - 36)) < 2;
        all.push({ at: performance.now(), start: showing === 'start', line, lies }); if (!line) gone++; if (all.length < 4000 && !window.enough) requestAnimationFrame(frame); };
      window.enough = false; frame(); return true; })()`);
    const tells = async (what, small) => {
      await w.pad(what, (p) => p.small.length === small); await w.until(() => w.js('!serving && document.getAnimations().every((a) => a.effect.getComputedTiming().endTime === Infinity)'), 'everything to stand still', 20);
      const all = await w.js('enough = true; frames_of_it'), first = all.findIndex((f) => f.start), on = all.slice(first);
      const bare = on.filter((f) => f.line > .02 && !f.lies).length, without = on.filter((f) => f.line <= .02), comes = on.findLast((f) => f.line <= .02)?.at - on[0].at;
      check(bare === 0 && without.length > 3 && on.at(-1).line === 1, `${what}: the line is away in ${without.length} of ${on.length} frames, is there again after ${Math.round(comes)} ms, and stands bare in ${bare}`);
    };
    await watches(); await w.pretend('unplug'); await w.pad('nothing', (p) => /Connect your/.test(p.title)); await tells('the cable comes out', 2);
    await watches(); await w.pretend('plug-in'); await w.pad('the mod', (p) => p.word === 'Install again'); await tells('the cable is in again', 3);
    // His save is copied. The slip goes back while that begins, and what stands on it stays as he has read it.
    await w.click('Your save'); await w.sees('card'); await sleep(300);
    await w.js(`(() => { const slip = $('save-slip'), all = window.words_of_it = new Set(); const frame = () => { if (!slip.hidden && slip.checkVisibility()) all.add([...slip.querySelectorAll('button')].map((b) => b.disabled + ' ' + b.textContent.trim().replace(/\\s+/g, ' ')).join(' | ')); if (!slip.hidden) requestAnimationFrame(frame); }; frame(); })()`);
    await w.click('Copy it to this PC');
    await w.ends(/^Your save is on this PC$/);
    const words = await w.js('[...words_of_it]');
    check(words.length === 1 && !/true|Something else/.test(words[0]), `the slip says the same until it has gone: ${words.join(' || ')}`);
    await watches(); await w.click('Done'); await w.pad('the first page', (p) => p.word === 'Install again'); await tells('after a work', 3);
    await w.click('Restore original game'); await w.asks(/Go back/); await w.click('Cancel'); await w.asks(/^Stopped$/);
    await watches(); await w.click('Back'); await w.pad('the first page', (p) => p.word === 'Install again'); await tells('after Back', 3);
    // A slip that is out keeps the ends: he reads on it why nothing can be done now.
    await w.click('Your save'); await sleep(300);
    await w.js(`(() => { const all = window.ends_of_it = new Set(); const until = performance.now() + 4000, frame = () => { all.add(getComputedStyle(one('#foot .end')).opacity); if (performance.now() < until) requestAnimationFrame(frame); }; frame(); return true; })()`);
    await w.pretend('unplug'); await w.sees('card', (c) => /Connect your headset first\.$/.test(c[0]), 'why not', 20); await w.until(() => w.js('!serving'), 'the other bun', 10);
    check((await w.js('[...ends_of_it]')).join() === '1', 'with a slip out the ends stay');
    await w.picture('line-6-cable-out');
    await w.key('Escape');
    await w.end();
  },
  /** The window moves whatever Windows says about its own animations, until he stops that himself; and that is kept for the next time that he opens it. */
  async moves() {
    const is = async (w, moves, what) => {
      const { calm, eyes } = await w.js(`({ calm: document.documentElement.classList.contains('calm'), eyes: matchMedia('(prefers-reduced-motion: reduce)').matches })`);
      check(eyes && calm === !moves, `${what}: ${calm ? 'it stands still' : 'it moves'}, and the animations of Windows are off`);
    };
    const w = await open('store', { pace: 60, moves: true, windows: false });
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await is(w, true, 'the first time');
    await w.under('More', 'Stop the animations');
    await is(w, false, 'stopped');
    check((await w.js('eye.card()')).some((t) => t === 'Play the animations: They are stopped.'), 'and the same button brings them back');
    const at_once = await w.js(`(async () => { const slip = $('save-slip'), end = openerOf(slip); end.click(); const there = getComputedStyle(slip.firstElementChild).transform; end.click(); await null; await new Promise(requestAnimationFrame); const gone = slip.hidden; openerOf($('more-slip')).click(); return [there, gone]; })()`);
    check(at_once.join() === 'none,true', `then a slip is there at once, and gone at once: ${at_once}`);
    const slow = await w.js(`[...document.querySelectorAll('body *')].flatMap((e) => [null, '::before', '::after'].map((part) => [e, part, getComputedStyle(e, part)])).filter(([, part, s]) => (!part || s.content !== 'none') && s.transitionDuration.split(', ').some((t) => parseFloat(t))).map(([e, part]) => (e.id || e.className || e.tagName) + (part ?? ''))`);
    check(slow.length === 0, `and nothing at all changes slowly: ${slow.slice(0, 6)}`);
    await w.picture('moves-1-stopped');
    await w.key('Escape');
    await w.end();
    const again = await open('store', { moves: true, windows: false, again: true });
    await is(again, false, 'opened again');
    await again.under('More', 'Play the animations');
    await is(again, true, 'and brought back');
    await again.key('Escape'); await again.end();
    const third = await open('store', { moves: true, windows: false, again: true });
    await is(third, true, 'opened once more');
    await third.end();
  },
  /** What changes on the pad changes softly, and nothing on it goes by itself while he reads. */
  async soft() {
    const w = await open('modded', { pace: 60, moves: true, windows: false });
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off && /1\.106\.7/.test(p.extra));
    // How long the paper is and where the second choice stands, in each frame of the next third of a second.
    const watched = (deed) => w.js(`new Promise((r) => { const all = [], began = performance.now(), place = () => [lengthOfThePaper(), document.querySelectorAll('.choice')[1].getBoundingClientRect().top - order.getBoundingClientRect().top]; all.push(place()); ${deed};
      const frame = () => { all.push(place()); if (performance.now() - began < 330) requestAnimationFrame(frame); else r(all); }; frame(); })`);
    const glides = (all, n, what) => {
      const way = all.map((f) => f[n]), whole = Math.abs(way.at(-1) - way[0]), step = Math.max(...way.slice(1).map((v, i) => Math.abs(v - way[i])));
      check(whole > 8 && new Set(way).size > 5 && step < whole * .62, `${what}: ${way[0].toFixed(0)} to ${way.at(-1).toFixed(0)} px in ${new Set(way).size} steps, the largest ${step.toFixed(0)}`);
    };
    const files = await watched(`document.querySelector('[name="what"][value="files"]').click()`);
    glides(files, 0, 'the paper gets longer'); glides(files, 1, 'the second choice moves up');
    await sleep(200);
    check(await w.js(`document.querySelectorAll('.gone').length === 0 && picked('what') === 'files' && picked('source') === 'headset'`), 'nothing is left of what has gone, and what is ticked is ticked');
    // Again and again, before it is there.
    for (let n = 0; n < 9; n++) { await w.js(`document.querySelector('[name="what"][value="${n % 2 ? 'files' : 'install'}"]').click(); true`); await sleep(35); }
    await sleep(500);
    check(await w.js(`document.querySelectorAll('.gone').length === 0 && picked('what') === 'install' && eye.trouble().length === 0`), 'and also when he changes his mind before it is there');
    // Something else is drawn while a thing is just coming: it goes on with that.
    const goes_on = await w.js(`(async () => { const e = $('files'), seen = () => +getComputedStyle(e).opacity, frame = () => new Promise(requestAnimationFrame); document.querySelector('[name="what"][value="files"]').click(); const all = [seen()]; for (let n = 0; n < 40 && all.at(-1) < .3; n++) { await frame(); all.push(seen()); } const was = all.at(-1); draw(); const is = seen(); while (seen() < 1) await frame(); return [all[0], was, is]; })()`);
    check(goes_on[0] === 0 && goes_on[1] >= .3 && goes_on[1] < .95 && Math.abs(goes_on[2] - goes_on[1]) < .01, `what is just coming goes on with that when something else is drawn: ${goes_on.map((v) => v.toFixed(2))}`);
    await w.js(`document.querySelector('[name="what"][value="install"]').click(); true`); await sleep(400);
    // The headset comes while he reads: his name and what stands below it stay where they are, and more comes.
    await w.pretend('nothing'); await w.pad('nothing', (p) => p.how);
    await w.pretend('later-version');
    await w.js(`window.lost = []; let seen = ''; setInterval(() => { const now = eye.pad()?.note ?? ''; if (seen && now !== seen) lost.push(now || 'gone'); seen = now; }, 10); true`);
    await w.pretend('plug-in');
    const pad = await w.pad('the later version', (p) => p.word === 'Install' && !!p.account && /1\.106\.7/.test(p.extra));
    await sleep(3000);
    check(/Without one you are called/.test(pad.note) && (await w.js('lost')).length === 0 && await w.js('order.className') === '', `it still stands there: ${pad.note} ${await w.js('lost.join()')}`);
    await w.picture('soft-1-later-version');
    // What he has pressed is answered, and there is no room for that: small words give way to it.
    await w.js(`message('The headset is nearly full. This needs 3.1 GB of free space, and it has 1.5 GB. Make some room in the headset and try again.', true)`); await sleep(300);
    const full = await w.js(`({ whole: $('message').scrollHeight <= $('message').clientHeight + 1, note: eye.pad().note, says: eye.pad().says })`);
    check(full.whole && !!full.note && !!full.says, 'all of it can be read, and what the pad says about him and his headset stays');
    await w.picture('soft-2-with-a-message');
    await w.js(`message(''); true`); await sleep(300);
    check(await w.js('order.className') === '', 'and then they are there again');
    await w.end();
  },
  /** "Save logs" is there whatever the headset does, takes what there is, and says what is missing. When something has stopped the page offers it itself. And the program's own log: each line is in it at
   *  once, also when the program is killed, and his name is neither there nor in what he copies out of the window. */
  async logs() {
    const w = await open('store', { pace: 100 }), home = join(dirname(dirname((await w.invoke('start')).target)), 'AppData', 'H3VR2 Co-op', 'logs');
    const own = () => { const files = readdirSync(home).sort(); return { files, text: readFileSync(join(home, files.at(-1)), 'utf8') }; };
    const ONE_FILE = 'Send this one file to whoever asked for it.', NOBODY = 'No names and no addresses are in it, and nothing about your account.', MORE = '. If they are needed too, connect the headset and save the logs once more.';
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    for (const [state, why] of [['nothing', `The logs of the mod and of the game aren't in it: no headset was connected${MORE}`], ['asks', `The logs of the mod and of the game aren't in it: the headset hasn't allowed this PC yet${MORE}`],
      ['starting', "The logs of the mod and of the game aren't in it: the headset was still starting. If they are needed too, wait until it has started and save the logs once more."]]) {
      await w.pretend(state); await w.pad(state, (p) => !p.word);
      await w.click('More'); await sleep(300); await w.picture(`logs-1-${state}-more`);
      await w.click('Save logs');
      const end = await w.ends(/^The logs are in your documents$/);
      check(end.next.join('|') === [ONE_FILE, NOBODY, why].join('|') && end.word === 'Saved' && end.buttons.join() === 'Details,Open folder,Done', end.next.join(' | '));
      check(await w.js(IN_SIGHT), 'all of it is in sight'); await w.picture(`logs-2-${state}`);
      await w.noted(); await w.click('Open folder'); check((await w.noted()).join() === 'opened: result', 'the file in its folder');
      await w.click('Done'); await w.pad(state, (p) => !p.word);
    }
    // An installation stops in the middle: the link for it stands beside the details. After it the first page says how it goes on.
    await w.pretend('plug-in'); await w.pretend('pace 12'); await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.type('Quillon Vex'); await w.click('#go'); await w.asks(/Exchange/); await w.click('Exchange it');
    check(await w.js('$("report").hidden'), 'as long as it goes well nothing is said of a report');
    await w.until(() => w.js('heard.some((e) => e.text === "The copy that was there is uninstalled")'), 'the uninstall'); await w.pretend('unplug');
    await w.asks(/^It stopped here$/);
    check(await w.js('$("report").textContent') === 'Save logs for a report' && await w.js('Math.abs($("report").getBoundingClientRect().bottom - $("details").getBoundingClientRect().bottom) < 1'), 'the link stands beside the details');
    await w.picture('logs-3-it-stopped');
    check(await w.js('[...lines.children].some((l) => l.textContent.endsWith("Your name in the game: Quillon Vex"))'), 'he reads his name under Details');
    await w.js('window.copied = []; navigator.clipboard.writeText = async (text) => { copied.push(text); }; true');
    await w.click('Copy all'); const copied = await w.until(() => w.js('copied.pop()'), 'what he has copied', 5);
    check(copied.includes('Your name in the game: ***') && !copied.includes('Quillon'), 'and nobody else does');
    const marked = await w.js('(() => { getSelection().selectAllChildren(lines); const all = new DataTransfer(), e = new ClipboardEvent("copy", { clipboardData: all, bubbles: true, cancelable: true }); lines.firstElementChild.dispatchEvent(e); getSelection().removeAllRanges(); return all.getData("text/plain"); })()');
    check(marked.includes('Your name in the game: ***') && !marked.includes('Quillon'), 'also when he marks it himself');
    const { files, text } = own();
    check(files.length === 1 && text.includes(' > adb devices') && text.includes('begins: Install') && text.includes('answer: yes') && text.includes('== it stopped here: ') && text.includes('Your name in the game: ***') && !text.includes('Quillon') && !/users\\/i.test(text), `its own log has ${text.split('\n').length} lines, ${files}`);
    await w.click('Save logs for a report');
    const end = await w.ends(/^The logs are in your documents$/);
    check(end.next[2] === `The logs of the mod and of the game aren't in it: no headset was connected${MORE}`, end.next[2]);
    await w.picture('logs-4-of-what-stopped');
    await w.pretend('plug-in'); await w.click('Done');
    await w.pad('how it goes on', (p) => p.word === 'Continue' && !p.off);
    await w.click('#go'); await w.ends(/^Ready to play$/); await w.click('Done');
    // With the mod on it all of it is there. And one that is killed has said everything up to then.
    await w.pretend('modded'); await w.pad('the mod', (p) => p.word === 'Install again'); await w.under('More', 'Save logs');
    const all = await w.ends(/^The logs are in your documents$/);
    check(all.next.slice(0, 2).join('|') === [ONE_FILE, NOBODY].join('|') && !all.next.join(' ').includes('of the mod'), all.next.join(' | '));
    await w.picture('logs-5-of-the-mod');
    await w.clean();
    w.app.kill(); await w.until(() => w.ended !== null || w.app.signalCode, 'the end', 10);
    check(/== the end: The logs are in your documents\r\n$/.test(own().text), 'killed, and the last line is there');
  },
  /** The small things: logs, a mod that somebody has turned off, a new version of it. */
  async small() {
    const w = await open('old-mod', { pace: 100 });
    await w.pad('the old mod', (p) => /^Update to/.test(p.word));
    await w.under('More', 'Save logs');
    const end = await w.ends(/^The logs are in your documents$/);
    await w.picture('small-1-logs');
    check(end.word === 'Saved' && end.buttons.join() === 'Details,Open folder,Done', `"${end.word}" ${end.buttons}`);
    await w.noted(); await w.click('Open folder');
    check((await w.noted()).join() === 'opened: result', 'the file in its folder');
    await w.click('Done');
    // Turned off in the game: the page says so, and has the button for it. To turn it off is a thing for the game.
    check(await w.js('eye.where("Turn it on").missing') && !/Turn the mod off/.test(await w.js('document.body.textContent')), 'nothing is said of it as long as the mod is on');
    await w.pretend('turned-off');
    const off = await w.pad('that it is off', (p) => /turned off\.$/.test(p.says));
    check(off.says === `Co-op mod ${VERSION} is installed, but turned off.` && off.word === 'Turn it on' && off.look === 'red' && off.anyway === `Install ${VERSION} again` && !off.name, `${off.says} [${off.word}] ${off.anyway}`);
    await w.click('Your save');
    check((await w.sees('card'))[1] === '- Put an earlier one back: Turn the mod on first: it puts the save back.', 'his save has to wait for that');
    await w.key('Escape');
    await w.picture('small-2-off');
    await w.click('#go');
    const turned_on = await w.pad('that it is on', (p) => /^The mod is on/.test(p.message));
    check(/Everything is up to date\.$/.test(turned_on.says) && await w.js('eye.where("Turn it on").missing'), `${turned_on.says} ${turned_on.message}`);
    await w.picture('small-2-on');
    // The other way: installed once more it is on, too. And for the files there is the small button.
    await w.pretend('turned-off'); await w.pad('that it is off', (p) => /turned off\.$/.test(p.says) && !p.off);
    await w.click('Create files only');
    check((await w.pad('the files', (p) => p.word === 'Create files')).anyway === '' && !(await w.js('eye.where("Turn it on").missing')), 'with "Create files only" the button is on the pad');
    await w.click('Install on this headset'); await w.pad('that it is off', (p) => p.word === 'Turn it on' && !p.off);
    await w.click(`Install ${VERSION} again`); await w.ends(/^Ready to play$/); await w.click('Done');
    check(/Everything is up to date\.$/.test((await w.pad('the mod', (p) => p.word === 'Install again' && !p.off)).says), 'and after "Install again" it is on');
    await w.pretend('old-mod'); await w.pad('the old mod', (p) => /^Update to/.test(p.word) && !p.off);
    await w.type('New');
    await w.click('#go');
    const ready = await w.ends(/^Ready to play$/), seen = await w.invoke('look');
    check(ready.next.length === 4 && !(await w.js('heard')).some((e) => e.kind === 'ask') && seen.mod.current && seen.name === 'New', `without a question: ${JSON.stringify(seen.mod)}`);
    await w.picture('small-3-updated');
    await w.leaves();
  },
  /** Create files only, out of the headset and out of a folder. */
  async files() {
    for (const source of ['headset', 'folder']) {
      const w = await open('store', { pace: 100 });
      await w.pad('the game', (p) => p.word === 'Install');
      const { target } = await w.invoke('start');
      check(target.endsWith('Program\\H3VR2 Co-op') && !existsSync(target), `the files go beside the program: ${target}`);
      let made = target;
      if (source === 'headset') {
        await w.click('Create files only');
        const pad = await w.pad('the button for it', (p) => p.word === 'Create files' && !p.off);
        check(pad.extra === '' && (await w.js('document.querySelector("#to .path").textContent')).endsWith('H3VR2 Co-op'), 'where they go, and no Tailscale');
        await w.picture('files-1-headset');
        await w.pretend(`picks ${join(target, '..', 'elsewhere')}`);
        await w.click('#change');
        made = join(target, '..', 'elsewhere', 'H3VR2 Co-op');
        await w.until(() => w.js(`document.querySelector('#to .path').title === ${JSON.stringify(made)}`), 'another folder');
      } else {
        await w.pretend('nothing');
        await w.pad('nothing', (p) => p.how);
        await w.click('Create files only');
        check((await w.pad('the button for it', (p) => p.word === 'Create files')).off, 'without a headset and without a folder there is nothing to do');
        await w.picture('files-2-no-headset');
        const note = (kind) => w.until(() => w.js(`(() => { const n = document.querySelector('#files .folder .note'); return n.className === 'note ${kind}' && n.textContent; })()`), `that the folder is ${kind}`);
        const game = await w.pretend('game-in-a-folder');
        await w.pretend(`picks ${await w.pretend('apk-in-a-folder foreign')}`); await w.click('Choose folder');
        check(true, await note('wrong'));
        await w.picture('files-3-wrong-folder');
        await w.pretend(`picks ${game}`); await w.click('Choose folder');
        check(true, await note('right'));
        await w.pad('that it can begin', (p) => !p.off);
        await w.picture('files-4-right-folder');
      }
      await w.click('#go');
      const end = await w.ends(/^The files are ready$/);
      check(end.buttons.join() === 'Details,Open folder,Done' && ['README.txt', 'LICENSES.txt', 'com.rustltd.h3vr2-coop.apk'].every((f) => existsSync(join(made, f))), end.next.join(' '));
      if (source === 'headset') await w.picture('files-5-done');
      await w.leaves();
    }
  },
  /** Create files only, and the headset goes and comes: what somebody has picked is not changed by that. */
  async source() {
    const w = await open('store', { pace: 100 }), says = () => w.js(`picked('source') + (go.disabled ? ', and it can not begin' : '')`), NOTHING = 'folder, and it can not begin';
    const is = async (expected, what) => { let s; for (let n = 0; n < 80 && (s = await says()) !== expected; n++) await sleep(50); check(s === expected, `${what}: ${s}`); };
    await w.pad('the game', (p) => p.word === 'Install');
    await w.click('Create files only'); await is('headset', 'the headset is there');
    await w.pretend('nothing'); await is(NOTHING, 'its cable is out');
    await w.pretend('plug-in'); await is('headset', 'and in again');
    await w.click('Install on this headset'); await w.pretend('nothing'); await w.pad('nothing', (p) => p.how);
    await w.click('Create files only'); await is(NOTHING, 'chosen while there is none');
    await w.pretend('plug-in'); await is('headset', 'and then it comes');
    // He presses the other one while there is nothing else, and it stays so.
    await w.pretend('nothing'); await is(NOTHING, 'out again');
    await w.click('a folder on this PC'); await w.pretend('plug-in');
    await w.until(() => w.js('!order.elements.source[0].disabled'), 'the headset to be there', 10); await is(NOTHING, 'he has pressed the folder');
    await w.click('the headset'); await is('headset', 'and the headset again');
    // Whoever has chosen a folder wants that one.
    await w.pretend('nothing'); await is(NOTHING, 'out once more');
    await w.pretend(`picks ${await w.pretend('game-in-a-folder')}`); await w.click('Choose folder'); await is('folder', 'he has chosen a folder');
    await w.pretend('plug-in'); await w.until(() => w.js('!order.elements.source[0].disabled'), 'the headset to be there', 10); await is('folder', 'and it stays');
    await w.end();
  },
  /** Everything is pressed twice, as many people do it: once is enough, and nothing is undone. */
  async twice() {
    const w = await open('modded', { pace: 6 });
    await w.pad('the mod', (p) => p.word === 'Install again' && !p.off);
    await w.noted();
    for (const [slip, what, once] of [['Your save', 'Open the folder', 'opened: saves'], ['More', 'Licences', 'opened: licences'], ['Your save', 'Put an earlier one back', '']]) {
      await w.clicks_twice({ 'Your save': '[data-slip="save-slip"]', More: '[data-slip="more-slip"]' }[slip]); await sleep(300);
      check((await w.js('eye.card()')) !== null, `${slip}: the slip is open`);
      await w.clicks_twice(what); await sleep(700);
      const noted = await w.noted();
      check(noted.join(' | ') === once, `${what}: ${noted.join(' | ')}`);
    }
    await w.sees('copies'); await w.clicks_twice('Another folder'); await sleep(700);
    const asked = await w.noted();
    check(asked.length === 1 && /^asked: A copy of your save/.test(asked[0]), `Another folder: ${asked.join(' | ')}`);
    await w.click('#no-copy');
    await w.click('Create files only');
    await w.clicks_twice('#change'); await sleep(700);
    const noted = await w.noted();
    check(noted.length === 1 && /^asked: Save to/.test(noted[0]), `Change: ${noted.join(' | ')}`);
    // Also when they come from elsewhere, or after more time than a double click has: one dialog, and not one on the other.
    const [one, other] = await w.js(`Promise.all(['Save to', 'Save to'].map((title) => window.__TAURI__.core.invoke('pick', { title }).then(() => 1)))`);
    check(one && other && (await w.noted()).length === 1, 'and never two dialogs at once');
    await w.click('Install on this headset');
    await w.clicks_twice('#go');
    await w.sees('work', (s) => s.steps.some((t) => t[0] === '>'), 'the work');
    await w.clicks_twice('#details'); await sleep(500);
    check((await w.sees('slips', () => true, 'the details', 5)).link === 'Hide details', 'the details are open');
    await w.clicks_twice('#details'); await sleep(500);
    check(await w.js('eye.slips() === null'), 'and put away');
    await w.ends(/^Ready to play$/);
    check((await w.js('heard.filter((e) => e.kind === "plan").length')) === 1, 'and it has begun once');
    await w.leaves();
  },
  /** He presses the label while a new bun is still on its way. */
  async early() {
    for (const [before, after, word, mustard] of [['modded', 'store', 'Install', 'at the beginning'], ['store', 'old-mod', `Update to ${VERSION}`, 'at the beginning'], ['modded', 'cut-off', 'Continue', 'where it was'], ['store', 'cut-off', 'Continue', 'where it was']]) {
      const w = await open(before, { pace: 2, moves: true });
      await w.pad(before, (p) => /^Install/.test(p.word) && !p.off); await sleep(1500);
      for (const later of [0, 250]) {
        if (later) { await w.pretend(before); await w.pad(before, (p) => /^Install/.test(p.word) && p.word !== word && !p.off); await sleep(1500); }
        await w.pretend(after);
        // As soon as the word on it has changed.
        await w.js(`new Promise((r) => { const t = setInterval(() => { if (go.firstElementChild.textContent !== ${JSON.stringify(word)}) return; clearInterval(t); setTimeout(() => { go.click(); r(true); }, ${later}); }, 5); })`);
        await w.until(() => w.js('showing === "work"'), 'the work', 10);
        await w.until(() => w.js('$("steps").className !== "waits" && called'), 'the scene', 10); await sleep(300);
        const s = await w.js('({ full: dog.classList.contains("full"), guy: $("guy").dataset.pose, at: flow.at, told: flow.told, from: steps[0].from })');
        check(s.full && s.guy !== 'up' && (mustard === 'where it was' ? s.at > 4 : s.at < 4) && s.at <= Math.max(s.told, s.from) + .1, `${before} to ${after}, pressed ${later} ms after the word: he lies in the bun, and the mustard is ${mustard}, ${s.at.toFixed(1)} in ${JSON.stringify(s)}`);
        if (!later && after === 'store') await w.shot('early-1-pressed');
        if (later) continue;
        await w.until(async () => { if (await w.js('!!asked && !asked[0].closes')) return true; await w.invoke('stop'); return false; }, 'it to stop', 20);
        while (await w.js('!!asked && asked[0].title !== "Stopped"')) { await w.invoke('stop'); await sleep(300); }
        await w.click('Back');
        await w.pad('the pad', (p) => !!p.word && !p.off); await sleep(1500);
      }
      check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
      w.app.kill(); for (let n = 0; open_ones.size && n < 200; n++) await sleep(50);
    }
  },
  /** With one of Windows' contrast themes: it can be seen how the window is closed, and everything has the colours of the paper on which it stands. */
  async contrast() {
    const w = await open('store', { pace: 30 });
    await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    await w.type(TANAKA); await w.until(() => w.js('eye.ways()?.ringed === "CN"'), 'the switch in the field', 5);
    const colours = () => w.js(`['#frame button', '#title', '#says', '#version', '#name', '#turn', '#turn span', '#turn .printed', '#turn .on', '#turn .on .pen', '#tag > i', '#stand span', '#foot .end', '#foot .does', '.choice b', '#flag h2', '#flag .plate', '#along .plate', '#details'].map((s) => { const e = document.querySelector(s), c = e && getComputedStyle(e); return s + ' ' + (c ? [c.color, c.backgroundColor, c.boxShadow.slice(0, 40), c.fill, c.stroke].join(' ') : ''); })`);
    const contrast = (on) => w.send('Emulation.setEmulatedMedia', { features: on ? [{ name: 'forced-colors', value: 'active' }, { name: 'prefers-color-scheme', value: 'dark' }] : [] });
    for (const state of ['start', 'question']) {
      if (state === 'question') { await contrast(false); await w.click('#go'); await w.asks(/Exchange/); }
      const usual = await colours();
      await contrast(true); await sleep(200);
      const now = await colours(), other = usual.filter((c, n) => c !== now[n]);
      check(await w.js('matchMedia("(forced-colors: active)").matches') && !other.length, `${state}: all colours are as usual ${other.map((c) => c + ' -> ' + now[usual.indexOf(c)]).join(' | ')}`);
      await w.picture(`contrast-${state}`);
    }
    await contrast(false);
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    await w.pad('the game', (p) => p.word === 'Install' && !p.off);
    await w.end();
  },
  /** What lies beside the program is not taken for a part of Windows: in the downloads everybody can lay something. */
  async beside() {
    const place = mkdtempSync(join(tmpdir(), 'h3vr2 beside ')), program = join(place, 'H3VR2-Coop-Installer.exe');
    writeFileSync(program, readFileSync(resolve(exe)));
    const says = () => { const r = spawnSync(program, ['--version'], { encoding: 'utf8', timeout: 20000 }); return `${r.status} ${r.stdout.trim()}`; };
    const alone = says();
    check(/^0 H3VR2 co-op installer /.test(alone), alone);
    for (const name of ['dwmapi', 'bcrypt', 'ncrypt', 'version', 'uxtheme', 'userenv', 'winmm', 'cryptbase', 'dbghelp', 'wtsapi32', 'propsys', 'secur32']) {
      const file = join(place, `${name}.dll`);
      writeFileSync(file, 'this is no part of Windows');
      const now = says();
      check(now === alone, `with a ${name}.dll beside it: ${now}`);
      rmSync(file, { maxRetries: 20, retryDelay: 100 });
    }
    // And everything that is loaded later, by Windows' own libraries as well: a copy of each lies beside it, and it takes none of them.
    let w = await open('store', { pace: 100, program });
    const theirs = (await w.outside('libraries')).filter((l) => /^C:\\Windows\\System32\\[^\\]+\.dll$/i.test(l));
    await w.end();
    for (const file of theirs) writeFileSync(join(place, basename(file)), readFileSync(file));
    w = await open('store', { pace: 100, program });
    const taken = (await w.outside('libraries')).filter((l) => l.toLowerCase().startsWith(place.toLowerCase()) && l !== program);
    check(theirs.length > 30 && !taken.length, `copies of ${theirs.length} libraries lie beside it, and it takes these: ${taken.map((l) => basename(l)).join(', ') || 'none'}`);
    await w.end();
    rmSync(place, { recursive: true, force: true, maxRetries: 20, retryDelay: 300 });
  },
  /** Names, of every length. */
  async names() {
    const w = await open('store', { pace: 100 });
    await w.pad('the game', (p) => p.word === 'Install');
    for (const [name, says, off] of [['Ada', /^, shown above your head$/, false], ['x'.repeat(33), /^: up to 32 characters$/, true], ['W'.repeat(32), /^, shown above your head$/, false], ['', /^, shown above your head \[Without one you are called Player and a number\.\]$/, false]]) {
      await w.type(name);
      const pad = await w.pad(`what is said about ${name.length} letters`, (p) => says.test(p.note));
      check(pad.off === off, `${name.length} letters: ${pad.note}`);
      await w.picture(`names-${name.length}`);
    }
    // Of every script, with everything in them that nobody sees. The field takes them as they are, and a name from the right stands as the game writes it.
    for (const [n, name] of NAMES.entries()) {
      await w.type(name);
      await w.pad(`what is said about "${name}"`, (p) => p.note === ', shown above your head');
      check(await w.js('document.getElementById("name").value') === name, `"${name}" stays as it is, ${[...name].length} characters`);
      await w.picture(`names-of-every-script-${n + 1}`);
    }
    // One that is too long is refused, and never cut without a word, however many halves its characters have. Blanks before a name are none of it.
    const TOO_LONG = ': up to 32 characters', SHOWN = ', shown above your head', NONE = ': none. You are Player and a number';
    for (const [what, name, note, px, whole] of [['32 crabs', '\u{1f980}'.repeat(32), SHOWN], ['33 crabs', '\u{1f980}'.repeat(33), TOO_LONG], ['a letter and 17 flags', 'a' + '\u{1f1f9}\u{1f1f7}'.repeat(17), TOO_LONG],
      ['a very long one', 'Ada '.repeat(500), TOO_LONG], ['a name behind 100 blanks', ' '.repeat(100) + 'Ada', SHOWN], ['three blanks', '   ', NONE], ['what nobody can see', '\u{200b}\u{2060}', NONE],
      // What the eye takes for one sign takes the room of one, of however many characters it is.
      ['four flags of England', '\u{1f3f4}\u{e0067}\u{e0062}\u{e0065}\u{e006e}\u{e0067}\u{e007f}'.repeat(4) + 'abc', SHOWN, 22, true], ['four families', '\u{1f468}\u{200d}\u{1f469}\u{200d}\u{1f467}'.repeat(4) + 'Ada', SHOWN, 22, true], ['16 flags', '\u{1f1f9}\u{1f1f7}'.repeat(16), SHOWN, 18.75, true],
      ['30 letters', 'a'.repeat(30), SHOWN, 20, true],
      // Signs of many characters that are wider than a letter: such a name gets only as large as all of it is seen.
      ['a long name of Kerala', LONG_NAME, SHOWN, 0, true], ['16 hands', '\u{1f44b}\u{1f3fd}'.repeat(16), SHOWN, 0, true],
      // Of this one the field has never shown all at once. Beside the switch such a name gets as small as it can still be read, and for these the fonts of the mainland are cut a little.
      ['32 wide letters', 'W'.repeat(32), SHOWN, 18.75], ['32 signs of China', '\u{7530}'.repeat(32), SHOWN, 12 * .952], ['14 signs of China', '\u{7530}'.repeat(14), SHOWN, 22 * .952, true], ['20 signs of China', '\u{7530}'.repeat(20), SHOWN, 0, true],
      ['a long name with signs', TANAKA + ', the Hot Dog King of Osaka!', SHOWN, 17.25, true], ['hands and a sign', '\u{1f44b}\u{1f3fd}'.repeat(15) + '\u{76f4}', SHOWN, 0, true]]) {
      await w.type(name);
      await w.js('judge().then(() => true)'); // not what was said about the one before
      const pad = await w.pad(`what is said about ${what}`, (p) => p.note === note);
      const [there, size, high, over] = await w.js('[document.getElementById("name").value, parseFloat(getComputedStyle(document.getElementById("name")).fontSize), document.querySelector(".name .note").getBoundingClientRect().height, document.getElementById("name").scrollWidth - document.getElementById("name").clientWidth]');
      check(there === name && pad.off === (note === TOO_LONG) && size >= 9 && high < 20 && (!px || Math.abs(size - px) < .01) && (!whole || over <= 0), `${what}: "${pad.note}", ${pad.off ? 'and he cannot go on' : 'and he can go on'}, ${size} px`);
      await w.picture(`names-${what.replaceAll(' ', '-')}`);
    }
    await w.end();
    // The same when the name has come into the field while that was not to be seen, because no headset was there.
    const h = await open('store', { pace: 100 });
    await h.pad('the game', (p) => p.word === 'Install');
    await h.type(LONG_NAME); await h.click('#go'); await h.asks(/Exchange/); await h.click('Exchange it'); await h.ends(/^Ready to play$/); await h.leaves();
    const later = await open('store', { pace: 100, again: true });
    await later.pretend('unplug'); await later.pad('no headset', (p) => p.title === 'Connect your headset' && !p.name);
    await later.js('$("name").value = $("name").style.fontSize = sized = ""; true'); // as at the beginning; the next look puts the name of the last time there
    await later.until(() => later.js(`$("name").value === ${JSON.stringify(LONG_NAME)}`), 'the name', 10);
    check(await later.js('$("name").style.fontSize === ""'), 'without a headset there is no field, and nothing to measure');
    await later.pretend('plug-in');
    await later.pad('the game', (p) => p.word === 'Install' && p.name);
    const [there, size, over] = await later.js('[$("name").value, parseFloat($("name").style.fontSize), $("name").scrollWidth - $("name").clientWidth]');
    check(there === LONG_NAME && size > 18 && size < 22 && over <= 0, `a long name, and the headset comes later: ${size} px, all of it is seen`);
    await later.end();
    // The one from the headset stands there as long as he has not typed one.
    const m = await open('modded', { pace: 100 });
    await m.pad('the mod', (p) => p.word === 'Install again');
    check(await m.js('document.getElementById("name").value') === 'Ada' && await m.js('!typed'), 'the name that he has in the game, and nobody has typed it');
    // He empties the field, and then he has none, as it says there.
    await m.type('');
    await m.pad('what that means', (p) => /Player and a number/.test(p.note));
    await m.click('#go'); await m.ends(/^Ready to play$/);
    check((await m.invoke('look')).name === '' && (await m.invoke('start')).name === '', 'emptied: he has no name in the game any more');
    // One that looks like a folder of Windows is a name as well, and half a character is a question mark in a box. The keyboard can't write that one.
    for (const [typed, name = typed] of [...NAMES.map((n) => [n]), ['C:\\Users\\Ada\\x', 'C:/Users/Ada/x'], ['x\ud83d', 'x\ufffd']]) {
      await m.click('Done');
      await m.pad('the first page', (p) => p.word === 'Install again');
      if (name.includes('\ufffd')) await m.js(`document.getElementById('name').value = ${JSON.stringify(typed)}; document.getElementById('name').dispatchEvent(new Event('input')); true`); else await m.type(typed);
      await m.click('#go'); await m.ends(/^Ready to play$/);
      const said = await m.js('[...document.getElementById("lines").children].map((l) => l.textContent).findLast((l) => l.includes("Your name in the game"))');
      check(said.endsWith(`: ${name}`) && (await m.invoke('look')).name === name && (await m.invoke('start')).name === name, `the game, the details and the next time have "${name}"`);
    }
    await m.leaves();
  },
  /** A name of Chinese signs: the field draws it as the others will see it, the switch in it rings that and changes it, and so it stands on the headset. The languages of the PC are made up. */
  async shapes() {
    const w = await open('modded', { pace: 100, languages: 'en-US' });
    await w.pad('the mod', (p) => p.word === 'Install again');
    await w.send('DOM.enable'); await w.send('CSS.enable');
    /** The fonts with which Windows really draws what stands in the field. */
    const fonts = async () => {
      const find = (n) => /^(.+,)?id,name(,|$)/.test(n.attributes?.join() ?? '') ? n : [...n.children ?? [], ...n.shadowRoots ?? []].map(find).find(Boolean);
      const field = find((await w.send('DOM.getDocument', { depth: -1, pierce: true })).root);
      return (await w.send('CSS.getPlatformFontsForNode', { nodeId: field.shadowRoots[0].children.at(-1).nodeId })).fonts?.map((f) => f.familyName).join(', ') ?? '';
    };
    const field = async () => ({ ...await w.js('judge().then(() => ({ name: $("name").value, lang: $("name").getAttribute("lang"), shapes: shapes.shapes, sides: shapes.sides.join(), chosen, typed, ways: eye.ways() }))'), fonts: await fonts() });
    const ON_IT = { japan: 'JP', china: 'CN', taiwan: 'TW', hongkong: 'HK', korea: 'KR' }, LANDS = { ja: 'Japan', ko: 'Korea', 'zh-CN': 'China', 'zh-TW': 'Taiwan', 'zh-HK': 'Hong Kong' };
    /** The sides stand on the switch, and that is ringed which the field shows; without sides there is none, and the name has the whole field. */
    const rings = ({ sides, shapes, lang, ways }) => !sides ? ways === null : ways.all === sides.split(',').map((s) => ON_IT[s]).join() && ways.ringed === ON_IT[shapes] && ways.says.startsWith(`The characters in this name are drawn as in ${LANDS[lang]}. Press`) && ways.air >= 5;
    const TAIPEI = /JhengHei|MingLiU|\u5fae\u8edf\u6b63\u9ed1|\u7d30\u660e/; // in a name from there Windows says their own names
    const FONTS = { ja: /Yu|Meiryo|MS P?(Gothic|Mincho)| UDP?(Gothic|Mincho)/, ko: /Malgun|Gulim|Dotum|Batang/, 'zh-CN': /YaHei|SimSun|SimHei|DengXian/, 'zh-TW': TAIPEI, 'zh-HK': TAIPEI };
    for (const [languages, name, lang, sides] of [['en-US tr', TANAKA, 'zh-CN', 'japan,china'], ['en-US ja', TANAKA, 'ja', 'japan,china'], ['ko', TANAKA, 'ko', 'japan,china,korea'], ['zh-TW', TANAKA, 'zh-TW', 'japan,taiwan'], ['zh-Hant-HK', TANAKA, 'zh-HK', 'japan,hongkong'],
      ['zh-Hans-CN ja', TANAKA, 'ja', 'japan,china'], ['zh-Hans-CN ja', WANG, 'zh-CN', 'japan,china'],
      // Letters of hangul that stand alone, and kana of half the width: they count like any others.
      ['en-US', '\u{314b}\u{314b}\u{738b}', 'ko', 'japan,china,korea'], ['zh-Hans-CN ko', '\u{738b}\u{3160}\u{3160}', 'ko', 'japan,china,korea'], ['zh-Hans-CN ja', '\u{ff80}\u{ff85}\u{ff76}\u{76f4}', 'ja', 'japan,china']]) {
      await w.pretend(`languages ${languages}`); await w.type(name);
      const f = await field();
      check(f.name === name && f.lang === lang && FONTS[lang].test(f.fonts) && f.sides === sides && f.chosen === null && rings(f), `${languages}: ${name} as in "${f.lang}", with ${f.fonts}; ${f.ways?.ringed} of ${f.ways?.all} is ringed`);
      await w.picture(`shapes-${languages.replaceAll(' ', '-')}-${{ [WANG]: 'wang', [TANAKA]: 'tanaka' }[name] ?? 'with-others'}`);
    }
    const place = () => w.js('(() => { const f = $("name"), s = getComputedStyle(f); return [...["#name", ".name label", ".choice"].map((e) => { const b = document.querySelector(e).getBoundingClientRect(); return [b.x, b.y, b.width, b.height].map((v) => v.toFixed(1)).join(" "); }), s.fontSize, s.padding, s.fontWeight, s.letterSpacing, f.className].join(" | "); })()');
    await w.type('Ada');
    check((await field()).lang === null && rings(await field()), 'a name without such a sign has no language, and no switch');
    const without = await place(), OF_TODAY = '22px | 0px 3px | 400 | normal | ';
    check(without.endsWith(OF_TODAY), `and the field is as if there had never been one: ${without}`);

    // He adds his language in the settings of Windows while the window is open. The field says it by itself, and it is still so when the mod is there.
    const lang_by_itself = (lang) => w.until(() => w.js(`showing === 'start' && $('name').lang === '${lang}'`), `the field as in "${lang}"`, 8);
    await w.pretend('languages en-US'); await w.type(TANAKA); await lang_by_itself('zh-CN');
    await w.pretend('languages en-US ja'); await lang_by_itself('ja');
    check(true, 'another language while the window is open: the field has it by itself');
    await w.pretend('languages en-US ko'); await w.click('#go'); await w.ends(/^Ready to play$/); await w.click('Done');
    await lang_by_itself('ko');
    check((await w.invoke('look')).shapes === 'korea', 'and when it comes just before the installation, the field says afterwards what stands on the headset');
    await w.type('Ada'); await w.click('#go'); await w.ends(/^Ready to play$/); await w.click('Done'); await w.pad('the first page', (p) => p.word === 'Install again');

    // It goes onto the headset with his name, and stands there for the next one who looks.
    const there = async () => { const { name, shapes } = await w.invoke('look'); return `${name} ${shapes}`; };
    const installs = async () => { await w.click('#go'); await w.ends(/^Ready to play$/); await w.click('Done'); await w.pad('the first page', (p) => p.word === 'Install again'); };
    await w.pretend('languages ja'); await w.type(TANAKA);
    await installs();
    check(await there() === `${TANAKA} japan`, `on the headset: ${await there()}`);
    // The PC of somebody else, on which nobody has typed anything: it is as on the headset.
    await w.pretend('languages zh-CN'); await w.js('typed = false; true');
    check((await field()).lang === 'ja', 'another PC changes nothing');
    await installs();
    check(await there() === `${TANAKA} japan`, `and neither does an update: ${await there()}`);

    // He presses the switch: from side to side, and that holds while he types, until there is no such sign any more.
    const turned = async () => { await w.click('#turn span:not(.on)'); return field(); };
    let f = await turned();
    check(f.lang === 'zh-CN' && f.chosen === 'china' && !f.typed && FONTS['zh-CN'].test(f.fonts) && rings(f), `turned: "${f.lang}", with ${f.fonts}`);
    await w.picture('shapes-turned');
    f = await turned();
    check(f.lang === 'ja' && f.chosen === 'japan' && rings(f), `and back: "${f.lang}"`);
    await w.click('#turn .on');
    check((await field()).lang === 'ja' && rings(await field()), 'the one that is ringed is pressed: it stays');
    await w.clicks_twice('#turn span:not(.on)');
    check((await field()).lang === 'zh-CN' && rings(await field()), 'pressed twice, as many people press everything: it is the one that he has pressed');
    await turned();
    // From one to the other with the button down: it was a press on neither of them.
    const halves = await w.js('[...$("turn").children].map((h) => { const b = h.getBoundingClientRect(); return [b.x + b.width / 2, b.y + b.height / 2]; })');
    await (await w.draws(...halves))();
    check((await field()).lang === 'ja' && rings(await field()), 'pressed on one and let go on the other: nothing changes');
    // The cable is out for a moment, and this PC knows another name: when his comes back, it is still as he has chosen.
    await turned(); await w.js('document.activeElement.blur(); remembered = "Ada"; true');
    for (const how of ['unplug', 'silent']) {
      await w.pretend(how); await w.until(() => w.js('now.headset !== "there" && $("name").value === "Ada" && chosen === null'), 'the name of this PC', 10);
      await w.pretend('plug-in'); await w.until(() => w.js(`now.headset === 'there' && $('name').value === '${TANAKA}'`), 'his name', 10);
      f = await field();
      check(f.lang === 'zh-CN' && f.chosen === 'china' && !f.typed && rings(f), `the headset was away for a moment (${how}): "${f.lang}", as he has chosen`);
    }
    await installs();
    check(await there() === `${TANAKA} china` && (await field()).lang === 'zh-CN', `on the headset: ${await there()}`);
    // A PC with another Chinese than that which stands there: both are on the switch, and he comes back to where he was.
    await w.pretend('languages zh-TW');
    const all_round = [];
    for (let n = 0; n < 4; n++) { if (n) { await w.js('$("turn").focus({ preventScroll: true }); true'); await w.key('Enter'); } f = await field(); all_round.push(rings(f) ? `${f.ways.ringed} of ${f.ways.all}` : 'wrong'); }
    check(all_round.join() === ['CN', 'JP', 'TW', 'CN'].map((way) => `${way} of JP,TW,CN`).join(), `a PC from Taiwan, and the name is as in China: ${all_round.join(', ')}`);
    await w.pretend('languages ja'); await w.type(WANG);
    check((await field()).chosen === 'china', 'he types on, and it holds');
    await w.type('Ada'); await w.js('judge().then(() => true)'); await w.type(WANG);
    check((await field()).lang === 'ja', 'without such a sign it held no longer');
    // Too fast for the program to answer in between.
    await turned();
    await w.js(`(() => { const name = $('name'); for (const text of ['', ${JSON.stringify(NAOKI)}]) { name.value = text; name.dispatchEvent(new Event('input')); } })()`);
    await w.until(() => w.js('$("name").lang === "ja"'), 'the language of the name', 5);
    f = await field();
    check(f.name === NAOKI && f.lang === 'ja' && f.chosen === null, 'nor when he is quicker than the answer');

    // As a Japanese keyboard writes it: the signs come in the place of the letters, while the field gets its language.
    await w.type('');
    for (const [text, lang] of [['\u{305f}', null], ['\u{7530}\u{4e2d}', 'ja'], ['\u{7530}\u{4e2d}\u{306a}\u{304a}', 'ja'], [TANAKA + NAOKI, 'ja']]) {
      await w.send('Input.imeSetComposition', { text, selectionStart: text.length, selectionEnd: text.length });
      f = await field();
      if (f.name !== text || f.lang !== lang) check(false, `while it is being written: "${f.name}", "${f.lang}"`);
    }
    // The switch has come meanwhile, and he presses it before the word is finished: it doesn't break off, and what he goes on with comes behind it.
    await w.js(`window.broken = 0; addEventListener('compositionend', () => { broken++; }, true); true`);
    f = await turned();
    check(f.lang === 'zh-CN' && f.name === TANAKA + NAOKI && rings(f) && await w.js('broken === 0 && document.activeElement === $("name")'), `pressed in the middle of a word: "${f.lang}", and he writes on`);
    await turned();
    await w.send('Input.insertText', { text: TANAKA + NAOKI });
    f = await field();
    check(f.name === TANAKA + NAOKI && f.lang === 'ja' && rings(f), `written with a Japanese keyboard: "${f.name}", "${f.lang}"`);
    // Whatever comes and goes at the end of the field, and whoever's signs it has: nothing else moves, and the signs stay as large while the letters for the next one are written.
    const usual = (await place()).split(' | ').slice(0, 3).join(), seen = [];
    await w.pretend('languages zh-CN'); await w.type('');
    for (const [text, taken] of [['w'], ['wang'], [WANG, true], ['m'], ['ming'], [WANG.slice(2), true], ['Ada', true]]) {
      if (taken) await w.send('Input.insertText', { text }); else await w.send('Input.imeSetComposition', { text, selectionStart: text.length, selectionEnd: text.length });
      const { name, ways } = await field(), at = (await place()).split(' | ');
      seen.push(`${name} ${parseFloat(at[3])}${ways ? ' ' + ways.ringed : ''}`);
      if (at.slice(0, 3).join() !== usual) check(false, `"${name}": something else has moved: ${at} and not ${usual}`);
    }
    const CUT = +(22 * .952).toFixed(3), [X, MING] = [WANG, WANG + WANG.slice(2)];
    check(seen.join() === [`w 22`, `wang 22`, `${X} ${CUT} CN`, `${X}m ${CUT} CN`, `${X}ming ${CUT} CN`, `${MING} ${CUT} CN`, `${MING}Ada 22 CN`].join(), `written with a Chinese keyboard: ${seen.join(', ')}`);
    // Both ways of a name have the same length, so that nothing in it moves when he presses, not even in one that is longer than the field.
    for (const name of [TANAKA, `Ada ${TANAKA} \u{305f}\u{308d}\u{3046}`, TANAKA + ', the Hot Dog King of Osaka!', '\u{76f4}'.repeat(31)]) {
      await w.type(name); await w.js('judge().then(() => true)');
      const is = () => w.js(`(() => { const f = $('name'), { font, letterSpacing } = getComputedStyle(f), e = document.createElement('span'); e.lang = f.lang; e.textContent = f.value; Object.assign(e.style, { font, letterSpacing, position: 'absolute', whiteSpace: 'pre' });
        document.body.append(e); const long = e.getBoundingClientRect().width; e.remove(); return [Math.round(long), f.scrollLeft, f.selectionStart].join(); })()`), was = await is();
      f = await turned();
      check(await is() === was && rings(f) && f.typed, `${name}: in both ways ${was.split(',')[0]} px long, seen from ${was.split(',')[1]}`);
    }
    // The last such sign goes from a name that is longer than the field: it is as large as before, and he still sees where he writes, also in the middle of it.
    const KANA = '\u{307b}\u{3063}\u{3068}\u{3069}\u{3063}\u{3050}\u{306e}\u{304a}\u{3046}\u{3055}\u{307e}\u{306e}\u{306a}\u{307e}\u{3048}\u{306f}\u{306a}\u{304a}\u{304d}\u{3068}\u{305f}\u{308d}\u{3046}';
    const seen_part = () => w.js('judge().then(() => { const f = $("name"); return [parseFloat(getComputedStyle(f).fontSize), Math.abs(Math.round(f.scrollLeft)), f.scrollWidth - f.clientWidth]; })');
    for (const [name, at] of [[KANA, KANA.length], [KANA, 20], [KANA, 3], ['W'.repeat(28), 28]]) {
      await w.type(name); await w.js(`judge().then(() => { $('name').setSelectionRange(${at}, ${at}); return true; })`);
      await w.send('Input.insertText', { text: '\u{76f4}' });
      const [small, , over] = await seen_part();
      await w.key('Backspace');
      const [size, left, most] = await seen_part(), caret = await w.js(`(() => { const f = $('name'), e = document.createElement('span'); e.textContent = f.value.slice(0, ${at}); Object.assign(e.style, { font: getComputedStyle(f).font, position: 'absolute', whiteSpace: 'pre' }); document.body.append(e); const long = e.getBoundingClientRect().width; e.remove(); return long - f.clientWidth; })()`);
      check(small < 22 && over <= (name === KANA ? 0 : 30) && size > small && most > 0 && left >= caret - 1 && left <= caret + 393 && (at < name.length || left === most), `a long name, and its last such sign is gone again: ${small} px, then ${size}, seen from ${left} of ${most}`);
    }
    // While it is being installed the name has gone along already, and the switch does nothing any more.
    await w.type('Ada'); await w.js('judge().then(() => true)'); await w.type(TANAKA); await w.js('judge().then(() => true)');
    f = await turned();
    check(f.lang === 'ja' && await w.js('(() => { $("go").click(); const { off } = eye.ways(); $("turn").click(); return off && chosen === "japan" && job.chosen === "japan"; })()'), 'the label is pressed: from now on the switch is locked');
    await w.ends(/^Ready to play$/); await w.click('Done'); await w.pad('the first page', (p) => p.word === 'Install again');
    check(await there() === `${TANAKA} japan` && !(await field()).ways.off && rings(await field()), `on the headset is what was ringed, and then it can be pressed again: ${await there()}`);

    // Chosen by hand, and the program is opened again: he types on, and it still holds.
    await w.type('Ada'); await w.js('judge().then(() => true)');
    await w.pretend('languages zh-CN'); await w.type(NAOKI);
    check((await field()).lang === 'zh-CN', 'his PC says China'); // and he presses only when he sees that
    f = await turned();
    check(f.lang === 'ja' && f.chosen === 'japan' && rings(f), `chosen by hand, against his PC: "${f.lang}"`);
    await installs(); await w.end();
    const again = await open('store', { pace: 100, languages: 'zh-CN', again: true }); // his headset has no name now, and his PC knows it
    await again.pad('the game', (p) => p.word === 'Install');
    const stands = () => again.js('judge().then(() => [$("name").value, $("name").lang, typed, chosen].join())');
    check(await stands() === `${NAOKI},ja,false,`, `opened again: ${await stands()}`);
    await again.type(NAOKI + '1');
    check(await stands() === `${NAOKI}1,ja,true,japan`, `and he types on: ${await stands()}`);
    await again.click('#go'); await again.asks(/Exchange/); await again.click('Exchange it'); await again.ends(/^Ready to play$/);
    const { name, shapes } = await again.invoke('look');
    check(name === NAOKI + '1' && shapes === 'japan', `on the headset: ${name} ${shapes}`);
    await again.click('Done'); await again.pad('the first page', (p) => p.word === 'Install again');
    await again.type('Ada'); await again.js('judge().then(() => true)'); await again.type(WANG);
    check(await stands() === `${WANG},zh-CN,true,`, `without such a sign it holds no longer: ${await stands()}`);
    await again.end();
  },
  /** Tailscale: an older one, one from somewhere else, and no internet. Whatever comes of it, the mod is installed. */
  async tailscale() {
    const installs = async (state, box, says, picture, prepare) => {
      const w = await open(state, { pace: 60 });
      if (prepare) await w.pretend(prepare);
      check(true, (await w.pad('the box', (p) => box.test(p.extra))).extra);
      await w.picture(`tailscale-${picture}-1`);
      await w.click('#go');
      await w.asks(/Exchange/); await w.click('Exchange it');
      const end = await w.ends(/^Ready to play$/);
      check(says.test(end.next.at(-1)), end.next.at(-1));
      await w.picture(`tailscale-${picture}-2`);
      check((await w.invoke('look')).game === 'modded', 'the mod is installed in any case');
      await w.leaves();
    };
    await installs('old-tailscale', /^Update Tailscale to 1\.106\.7 Your headset has 1\.104\.7\. You stay signed in\.$/, /an update ends the connection/, 'older');
    await installs('other-tailscale', /^Update/, /comes from another source/, 'from-elsewhere');
    await installs('store', /^Install Tailscale too/, /couldn't be downloaded.*https:\/\/pkgs\.tailscale\.com/, 'offline', 'no-network');
    const w = await open('newest-tailscale');
    check((await w.pad('the game', (p) => p.word === 'Install')).extra === '', 'he has the newest one, so there is no box');
    await w.end();
    const n = await open('store', { pace: 60 });
    await n.pad('the box', (p) => /1\.106\.7/.test(p.extra));
    await n.click('Install Tailscale too');
    await n.click('#go'); await n.asks(/Exchange/); await n.click('Exchange it');
    check(!(await n.ends(/^Ready to play$/)).next.join().includes('Tailscale'), 'without the tick nothing is said of it');
    await n.leaves();
  },
  /** He stops it, and he closes the window in the middle. */
  async closing() {
    const w = await open('store', { pace: 3, moves: true });
    const begins = async () => { await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.click('#go'); await w.asks(/Exchange/); };
    await begins();
    // While he is asked something. When he stays, he is asked that again.
    await w.click('[data-window="close"]');
    const closing = await w.asks(/^Stop and close\?$/);
    check(closing.buttons.join() === 'Go on,Stop and close' && closing.text === 'Something is still being done. It stops at the next safe place, then the window closes. You can go on later. Your game and your save stay as they are.', closing.text);
    await w.picture('closing-1-in-a-question');
    await w.click('Go on');
    await w.asks(/Exchange/); await w.click('Exchange it');
    await w.sees('work', (s) => s.steps[3]?.startsWith('>'), 'the copying');
    await w.outside('close'); // as the taskbar does it, or Alt+F4
    await w.asks(/^Stop and close\?$/);
    await w.picture('closing-2-at-work');
    const parts = 'heard.filter((e) => e.kind === "part").length', before = await w.js(parts);
    await w.until(async () => await w.js(parts) > before, 'the work, which goes on meanwhile', 10);
    await w.click('Go on');
    check(await w.js('flag.hidden'), 'and is seen again');
    await w.click('Stop');
    const stopped = await w.asks(/^Stopped$/);
    check(stopped.text === 'Your game and your save are as they were.', stopped.text);
    await w.click('Back');
    // When the game is away he can go on from here, and what he reads says so.
    await begins(); await w.click('Exchange it');
    await w.until(() => w.js('heard.some((e) => e.text === "The copy that was there is uninstalled")'), 'the uninstall');
    await w.click('Stop');
    const halfway = await w.asks(/^Stopped$/);
    check(/^The game isn't ready yet, so don't open it\. Your save is safe\. Press Continue to finish\.$/.test(halfway.text) && halfway.buttons.join() === 'Continue,Back', `${halfway.text} [${halfway.buttons}]`);
    await w.picture('closing-3-stopped-halfway');
    await w.click('Continue');
    await w.ends(/^Ready to play$/); await w.plays();
    await w.js('window.heard = []; back()'); await w.pretend('store');
    await begins(); await w.click('Exchange it');
    await w.until(() => w.js('heard.some((e) => e.text === "The copy that was there is uninstalled")'), 'the uninstall once more'); // before that nothing has gone yet
    await w.outside('close');
    const halfway_now = await w.asks(/^Stop and close\?$/);
    check(w.ended === null && /You can go on later\. The game isn't ready yet, so don't open it\.$/.test(halfway_now.text), `the window is still there: ${halfway_now.text}`);
    await w.click('Stop and close');
    await w.gone();
    const again = await open('store');
    await again.outside('close');
    await again.gone();
  },
  /** With the keys alone. */
  async keyboard() {
    const w = await open('store', { pace: 30 });
    await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    const focus = () => w.js('(() => { const e = document.activeElement; return e === document.body ? "" : (e.id ? "#" + e.id + " " : "") + (e.closest("label") ?? e).textContent.trim().replace(/\\s+/g, " ").slice(0, 26); })()');
    const goes = async (to) => {
      const way = [];
      while (way.length < 24) { await w.key('Tab'); way.push(await focus()); if (to.test(way.at(-1))) return way.join(' > '); }
      throw new Error(`not reached ${to}: ${way.join(' > ')}`);
    };
    const way = await goes(/^#go/);
    check(/#name.*Install on this headset.*Install Tailscale too.*#go Install/.test(way), way);
    await w.picture('keyboard-1-label');
    check(true, await goes(/^Your save/)); await w.key('Enter');
    check(true, await goes(/^#earlier/));
    const [ring, stands_out] = await w.js(`(() => { const e = document.activeElement, s = getComputedStyle(e), b = e.getBoundingClientRect(), p = $('save-slip').getBoundingClientRect(), out = parseFloat(s.outlineOffset) + parseFloat(s.outlineWidth); return [s.outlineStyle, Math.max(p.left - b.left + out, b.right - p.right + out)]; })()`);
    check(ring === 'solid' && stands_out <= 0, `the frame around a line of a slip lies on its paper: ${stands_out} px beyond its edge`);
    await w.picture('keyboard-2-your-save');
    await w.key('Enter'); await w.sees('copies');
    check(/^#copies/.test(await focus()), 'the list has the keys');
    check(true, await goes(/^#elsewhere/));
    await w.picture('keyboard-2-list');
    await w.key('Escape');
    check(/^Your save/.test(await focus()), 'and gives them back');
    check(true, await goes(/^More/)); await w.key('Enter');
    check(true, await goes(/^Licences/));
    await w.picture('keyboard-2-more');
    await w.key('Tab'); await w.key('Tab'); // it is the last thing on the page, and then comes the first one
    check(await w.js('eye.card() === null'), 'whoever goes on puts the slip away');
    await goes(/^#name/);
    // The switch in the field for his name comes behind it, and Enter and the space bar change the signs. Neither begins anything.
    await w.send('Input.insertText', { text: TANAKA });
    await w.until(() => w.js('eye.ways()'), 'the switch in the field', 5);
    check(true, await goes(/^#turn/));
    await w.picture('keyboard-3-switch');
    const ringed = [];
    for (const key of ['', 'Enter', ' ', 'Enter']) { if (key) await w.key(key); await sleep(150); ringed.push(await w.js('eye.ways().ringed')); }
    check(ringed.join() === 'CN,JP,CN,JP' && /^#turn/.test(await focus()) && await w.js('!busy && showing === "start" && job === null'), `Enter, the space bar, Enter: ${ringed.join(', ')}, and nothing has begun`);
    const { nodes } = await w.send('Accessibility.getFullAXTree'), read = nodes.filter((n) => !n.ignored && /signs|characters in this name|Your name/.test(n.name?.value ?? '') && ['button', 'textbox'].includes(n.role.value)).map((n) => `${n.role.value}: ${n.name.value}`);
    check(read.join(' | ') === 'textbox: Your name in the game, shown above your head | button: The characters in this name are drawn as in Japan. Press to draw them as in China.', `it is read out: ${read.join(' | ')}`);
    await w.js('$("name").focus(); $("name").select(); true'); await w.send('Input.insertText', { text: 'Ada' });
    await w.until(() => w.js('eye.ways() === null'), 'no switch any more', 5);
    check(/^#name > Install on this headset/.test(`${await focus()}> ${await goes(/^Install on this headset/)}`), 'without such a sign the next one is what to do');
    await w.picture('keyboard-3-choice');
    await w.key('ArrowDown');
    await w.pad('the other choice', (p) => p.word === 'Create files');
    await w.key('ArrowUp');
    await w.pad('the first choice', (p) => p.word === 'Install');
    await goes(/^#go/);
    await w.key('Enter');
    await w.asks(/Exchange/); await sleep(200);
    check(/^#flag/.test(await focus()), 'the question has the keys');
    await goes(/^#go Exchange it/);
    await w.picture('keyboard-4-question');
    await w.key('Enter');
    await w.sees('work', (s) => s.steps[3]?.startsWith('>'), 'the copying');
    await goes(/^#details/); await w.key('Enter');
    check((await w.sees('slips')).link === 'Hide details', 'the details open');
    await w.key('Escape');
    check(await w.js('eye.slips() === null'), 'and close');
    await w.ends(/^Ready to play$/);
    await goes(/^#go Done/);
    await w.picture('keyboard-5-done');
    await w.clean();
    await w.key('Enter');
    await w.pad('the first page', (p) => p.word === 'Install again' && !p.off);
    check(await w.js('document.activeElement === $("title")'), 'the first page has the keys');
    await goes(/^More/); await w.key('Tab');
    check(await focus() === 'Restore original game', 'in the lowest line they go from left to right');
    await w.end();
  },
  /** The two slips below the sheet, from the first step to the end. */
  async details() {
    const w = await open('store', { pace: 4, moves: true });
    await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    await w.type('Ada');
    await w.pretend('pace .15'); // the first step is a short one
    await w.click('#go');
    await w.sees('work', (s) => s.steps[0]?.startsWith('>'), 'the first step');
    check(await w.js('eye.slips() === null') && !await w.takes(250, 800), 'they are not there before he wants to see them');
    await w.click('Details');
    const first = await w.sees('slips');
    check(first.link === 'Hide details' && first.steps.length === 7 && await w.js('$("details").ariaExpanded') === 'true', `${first.head}, "${first.link}"`);
    await w.moving_picture('details-1-begin');
    await w.pretend('pace 4');
    // While he is asked something.
    await w.asks(/Exchange the game now/);
    await w.picture('details-2-question');
    const asked = await w.sees('slips');
    check(asked.steps.some((s) => s.how === 'now' && s.more === 'Waits for your answer') && asked.lines.at(-1)[0] === 'ask' && /Exchange the game now/.test(asked.lines.at(-1)[1]), `${asked.head}: ${asked.lines.at(-1)}`);
    check(asked.lines[0][1] === '  > adb devices' && asked.lines.filter((l) => l[0] === 'run').every((l) => /^  > adb /.test(l[1])) && asked.lines.some((l) => l[0] === 'adb' && /^    adb: 24 files pulled/.test(l[1])), `${asked.lines.length} lines, first the commands`);
    // The click arrives on the slips, and beside them it goes through.
    for (const [x, y, there, what] of [[250, 760, true, 'the order'], [750, 760, true, 'the receipt'], [30, 800, false, 'left of them'], [985, 800, false, 'right of them'], [250, 995, false, 'below them']]) check(await w.takes(x, y) === there, `${there ? 'a click arrives' : 'a click goes through'}: ${what}`);
    await w.click('Exchange it');
    await w.sees('work', (s) => / of 2\.4 GB/.test(s.much) && parseFloat(s.much) > 1, 'a half copied game');
    await w.moving_picture('details-3-middle');
    const half = await w.sees('slips');
    const at = half.lines.findIndex((l) => l[1].includes("It has to say no while the store's copy is still there."));
    check(/^  > adb shell pm install --user 0 \/data\/local\/tmp\//.test(half.lines[at + 1]?.[1]) && /INSTALL_FAILED_UPDATE_INCOMPATIBLE/.test(half.lines[at + 2]?.[1]), `${half.lines[at]?.[1].trim()} ${half.lines[at + 1]?.[1].trim()}`);
    check(half.head === 'Step 4 of 7' && half.steps.filter((s) => s.how === 'over' && /^\d:\d\d$/.test(s.time)).length === 3 && /^\d\.\d of 2\.4 GB, since \d\d:\d\d$/.test(half.steps[3].more), `${half.head}, ${half.total}, ${half.steps[3].more}`);
    // He goes up with the wheel: there it stays, whatever comes, until he wants to see the newest one again.
    await w.wheel('#lines', -600);
    const up = await w.js('({ top: lines.scrollTop, count: lines.childElementCount })');
    await w.until(async () => await w.js('lines.childElementCount') > up.count + 2, 'more lines', 90);
    check(await w.js('lines.scrollTop') === up.top && (await w.sees('slips')).newest, 'he has gone up, and it stays there');
    await w.moving_picture('details-6-scrolled-up');
    await w.click('To the newest line');
    await w.until(async () => (await w.sees('slips')).end, 'the newest line', 5);
    check(!(await w.sees('slips')).newest, 'and now it goes along again');
    await w.ends(/^Ready to play$/);
    await w.picture('details-5-done');
    const end = await w.sees('slips');
    check(end.head === 'All done' && end.steps.every((s) => s.how === 'over') && end.link === 'Hide details' && /Ready to play$/.test(end.lines.at(-1)[1]), `${end.head}, ${end.total}, "${end.link}", ${end.lines.length} lines`);
    writeFileSync(join(pictures, 'details-receipt.txt'), end.lines.map((l) => l[1]).join('\n') + '\n');
    await w.click('Hide details');
    check(await w.js('eye.slips() === null') && (await w.sees('done')).buttons.join() === 'Details,Done' && !await w.takes(250, 800), 'put away, and a click goes through there again');
    await w.leaves();
  },
  /** It fails, and they come out by themselves: once in each run. */
  async 'details-failed'() {
    const w = await open('store', { pace: 12, moves: true });
    const GONE = 'heard.some((e) => e.text === "The copy that was there is uninstalled")'; // from there on it has to go on
    const until_it_fails = async () => {
      await w.pad('the game', (p) => /^(Install|Continue)$/.test(p.word) && !p.off);
      const word = (await w.sees('pad')).word;
      await w.click('#go');
      if (word === 'Install') { await w.asks(/Exchange/); await w.click('Exchange it'); }
      await w.sees('work', (s) => s.steps.some((t) => /^>.*xchang/.test(t)), 'the exchange');
      check(await w.js('eye.slips() === null'), 'as long as it goes well nothing comes out');
      if (word === 'Install') await w.until(() => w.js(GONE), 'the uninstall');
      await w.pretend('unplug');
      return w.asks(/^It stopped here$/);
    };
    await until_it_fails();
    const slips = await w.sees('slips');
    await w.picture('details-4-failed');
    const failed = slips.steps.find((s) => s.how === 'broken failed');
    check(slips.link === 'Hide details' && /^Stopped at step 5 of/.test(slips.head) && /^Stopped here/.test(failed?.more) && slips.lines.at(-1)[0] === 'careful' && slips.end, `${slips.head}: ${failed?.text}. ${slips.lines.at(-1)[1]}`);
    check(await w.js('document.activeElement === flag'), 'the question has the keys all the same');
    await w.click('Hide details');
    check(await w.js('eye.slips() === null'), 'he puts them away');
    await w.click('Continue');
    await w.sees('flag', (f) => f.title === 'It stopped here' && /No headset is connected/.test(f.text), 'that there is no headset');
    await sleep(500);
    check(await w.js('eye.slips() === null'), 'it fails again, and he is left alone');
    await w.pretend('plug-in');
    await w.click('Back');
    // The next run: here they come again. And he looks on while it goes on.
    await until_it_fails();
    check((await w.sees('slips')).link === 'Hide details', 'in the next run they come out again');
    await w.pretend('plug-in');
    const before = await w.js('lines.childElementCount');
    await w.click('Continue');
    await w.ends(/^Ready to play$/);
    const end = await w.sees('slips');
    check(end.lines.some((l, n) => l[0] === 'cut' && n >= before) && end.head === 'All done', 'what goes on stands below a cut');
    await w.picture('details-7-went-on');
    await w.plays();
    await w.leaves();
    // Whoever goes back has them put away again, because he has not opened them himself.
    const b = await open('store', { pace: 30 });
    await b.pad('the game', (p) => p.word === 'Install' && !p.off);
    await b.click('#go'); await b.asks(/Exchange/); await b.click('Exchange it');
    await b.until(() => b.js(GONE), 'the uninstall');
    await b.pretend('unplug'); await b.asks(/^It stopped here$/); await b.sees('slips');
    await b.pretend('plug-in'); await b.click('Back');
    await b.pad('that it was cut off', (p) => p.word === 'Continue' && !p.off);
    check(await b.js('eye.slips() === null'), 'on the pad there are none');
    await b.click('#go'); await b.ends(/^Ready to play$/);
    check(await b.js('eye.slips() === null') && (await b.sees('done')).buttons.join() === 'Details,Done', 'and the next run begins without them');
    await b.leaves();
  },
  /** What he can do with the two slips: scroll with the wheel, the bars and the keys, mark, copy; and lines come faster than anybody reads. The page is told
   *  by hand here. What he has copied himself is left alone: nothing gets as far as Windows. */
  async 'details-lines'() {
    const w = await open('modded', { pace: 100, moves: true }), say = (kind, e) => w.js(`said.${kind}(${JSON.stringify(e)}); true`);
    await w.pad('the mod', (p) => p.word === 'Install again');
    await w.js(`setInterval(() => { busy = true; }, 1); job = { what: 'install' }; copied = [];
      navigator.clipboard.writeText = async (text) => { if (window.refuses) throw new DOMException('no', 'NotAllowedError'); copied.push(text); };
      addEventListener('copy', (e) => { e.preventDefault(); copied.push(getSelection().toString()); }, true); true`);
    await say('plan', { steps: [...Array(12)].map((_, n) => ({ id: `s${n}`, text: `Do the ${n + 1}. of the things that have to be done` })) });
    await w.sees('work');
    for (let n = 0; n < 6; n++) { await say('step', { id: `s${n}`, text: `Doing the ${n + 1}. of the things` }); await say('end', { id: `s${n}`, text: `The ${n + 1}. of the things that had to be done is done, and all of it is as it should be` }); }
    await say('step', { id: 's6', text: 'Doing the 7. of the things' });
    await w.click('Details');
    await sleep(500);
    // Forty in a second, and what is drawn does not fall behind. The page finds out what it will write at the end some seconds after the plan: not now.
    await sleep(3000);
    const flood = await w.js(`new Promise((r) => {
      let n = 0, last = performance.now(), worst = 0, goes = true; const frame = (t) => { worst = Math.max(worst, t - last); last = t; if (goes) requestAnimationFrame(frame); }; requestAnimationFrame(frame);
      const timer = setInterval(() => { said.line({ mark: n % 2 ? 'plain' : 'run', text: n % 2 ? 'adb: Success' : 'adb shell pm install --user 0 /data/local/tmp/h3vr2-coop/' + n + '.apk' }); if (++n === 40) { clearInterval(timer); setTimeout(() => { goes = false; r({ worst, end: atTheEnd(), count: lines.childElementCount }); }, 200); } }, 25);
    })`);
    check(flood.end && flood.count === 53 && flood.worst < 120, `forty lines in a second: the last one is in sight, and the longest frame took ${flood.worst.toFixed(0)} ms`);
    const many = await w.js(`(() => { const began = performance.now(); for (let n = 0; n < 3500; n++) said.line({ mark: 'plain', text: 'adb: ' + n }); lines.offsetHeight; return { ms: performance.now() - began, count: lines.childElementCount }; })()`);
    await sleep(300);
    check(many.ms < 2000 && many.count === 3000 && await w.js('atTheEnd()'), `three and a half thousand at once: ${many.ms.toFixed(0)} ms, ${many.count} of them stay`);
    // One long word, and one long line.
    await say('line', { mark: 'run', text: 'adb shell ls ' + '/sdcard/' + 'x'.repeat(190) });
    await say('line', { mark: 'plain', text: 'adb: ' + 'no such file or directory '.repeat(9) });
    await sleep(200);
    check(await w.js('atTheEnd() && lines.scrollWidth <= lines.clientWidth && lines.lastChild.previousSibling.offsetHeight > 60'), 'two hundred letters without a space: they are broken, and nothing is wider than its place');
    await w.moving_picture('details-8-long-lines');
    // The bar of the receipt, drawn up and down again.
    const bar = await w.js('(() => { const b = lines.getBoundingClientRect(); return { x: b.right - 5, top: b.top + 24, bottom: b.bottom - 20 }; })()');
    await (await w.draws([bar.x, bar.bottom], [bar.x, bar.bottom - 60], [bar.x, bar.bottom - 120]))();
    const looks_at = '({ top: lines.scrollTop, all: lines.scrollHeight, line: document.elementFromPoint(700, 800).textContent })', drawn = await w.js(looks_at);
    await say('line', { mark: 'plain', text: 'one more' }); await sleep(200);
    check(drawn.top < drawn.all * .7 && (await w.js(looks_at)).line === drawn.line && (await w.sees('slips')).newest, `the bar can be drawn: from the end to ${Math.round(100 * drawn.top / drawn.all)} %, and there it stays`);
    await w.click('To the newest line'); await sleep(200);
    check(await w.js('atTheEnd() && document.activeElement === lines'), 'and one button leads back');
    // The order: the wheel, and it comes to rest at an entry. Its bar as well.
    const whole = `(() => { const l = bill.lastElementChild.getBoundingClientRect(), all = [...bill.querySelectorAll('li')].map((e) => e.getBoundingClientRect()); const first = all.find((b) => b.bottom > l.top + 4), last = all.findLast((b) => b.top < l.bottom - 4);
      return { whole: Math.abs(first.top - l.top) < 1.5 && last.bottom <= l.bottom + 1, first: all.indexOf(first), last: all.indexOf(last) }; })()`;
    const at = await w.js(whole);
    check(at.whole && at.first <= 6 && at.last >= 6, `the order shows entry ${at.first + 1} to ${at.last + 1}, each as a whole, and among them the one on which it is`);
    await w.wheel('#bill ol', -2000); await sleep(400);
    const up = await w.js(whole);
    check(up.whole && up.first === 0, `with the wheel: ${up.first + 1} to ${up.last + 1}`);
    const order_bar = await w.js('(() => { const b = bill.lastElementChild.getBoundingClientRect(); return { x: b.right - 5, top: b.top + 24, bottom: b.bottom - 14 }; })()');
    await (await w.draws([order_bar.x, order_bar.top], [order_bar.x, order_bar.top + 40], [order_bar.x, order_bar.bottom]))(); await sleep(700);
    const down = await w.js(whole);
    check(down.whole && down.last === 11, `with its bar: ${down.first + 1} to ${down.last + 1}`);
    await w.moving_picture('details-9-order-scrolled');
    // He marks something, while lines go on coming.
    const place = await w.js('(() => { const b = lines.getBoundingClientRect(); return { x: b.left + 70, y: b.top + 60 }; })()');
    const lets_go = await w.draws([place.x, place.y], [place.x + 60, place.y + 20], [place.x + 150, place.y + 57]);
    const marked = await w.js('getSelection().toString()');
    for (let n = 0; n < 5; n++) await say('line', { mark: 'plain', text: `while he marks ${n}` });
    await sleep(150); await lets_go();
    for (let n = 0; n < 5; n++) await say('line', { mark: 'plain', text: `after that ${n}` });
    await sleep(150);
    check(marked.length > 40 && await w.js('getSelection().toString()') === marked && !await w.js('atTheEnd()'), `${marked.length} letters are marked, and stay where they are`);
    await w.moving_picture('details-10-marked');
    await w.send('Input.dispatchKeyEvent', { type: 'rawKeyDown', key: 'c', code: 'KeyC', windowsVirtualKeyCode: 67, modifiers: 2, commands: ['copy'] });
    await w.send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'c', code: 'KeyC', windowsVirtualKeyCode: 67, modifiers: 2 });
    check(await w.js('copied.pop()') === marked, 'Ctrl+C copies what is marked');
    check(await w.menu_of({ x: place.x + 60, y: place.y + 20 }) === 'none' && await w.js('getSelection().toString()') === marked, 'the right button brings no menu, and what is marked stays so');
    for (const type of ['mousePressed', 'mouseReleased']) await w.send('Input.dispatchMouseEvent', { type, x: 300, y: 665, button: 'left', clickCount: 1 });
    await sleep(200);
    check(await w.js('getSelection().isCollapsed && atTheEnd()'), 'he presses somewhere else: nothing is marked, and it goes along again');
    // All of it, and in the older way when the browser says no.
    const everything = await w.js(`[...lines.children].map((l) => l.textContent).join('\\r\\n')`);
    await w.click('Copy all');
    check(await w.js('copied.pop()') === everything && await w.js('$("copy").textContent') === 'Copied', 'Copy all');
    await w.until(() => w.js('$("copy").textContent === "Copy all"'), 'the button to be as it was', 5);
    await w.js('refuses = true');
    await w.click('Copy all');
    const older = await w.js('copied.pop()');
    check(older?.replace(/\s+/g, ' ').trim() === everything.replace(/\s+/g, ' ').trim() && await w.js('getSelection().isCollapsed') && await w.js('$("copy").textContent') === 'Copied', 'and in the older way');
    await w.js('document.execCommand = () => false; true'); await sleep(1700);
    await w.click('Copy all');
    check(await w.js('$("copy").textContent') === 'Press Ctrl+C' && await w.js('getSelection().toString().length') > 1000, 'neither goes: it is marked for him');
    // The keys: out of the sheet onto the slips, through the receipt, and Esc puts them away.
    await w.js('getSelection().removeAllRanges(); $("details").focus(); true');
    const way = [];
    for (let n = 0; n < 5; n++) { await w.key('Tab'); way.push(await w.js('document.activeElement.id || document.activeElement.ariaLabel || document.activeElement.tagName')); }
    check(/^stop > Steps > lines > copy > /.test(way.join(' > ')), way.join(' > '));
    await w.js('lines.focus(); true'); await w.key('PageUp'); await sleep(400);
    check(await w.js('!atTheEnd() && !$("newest").hidden'), 'Page Up goes up');
    await w.moving_picture('details-11-keys');
    await w.key('End'); await sleep(400);
    check(await w.js('atTheEnd()'), 'End goes to the end');
    await w.key('Escape'); await sleep(400);
    check(await w.js('eye.slips() === null && document.activeElement === $("details") && $("details").textContent === "Details"'), 'Esc puts them away, and the keys are at the link again');
    check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
    await w.outside('close'); await w.gone();
  },
  /** The two slips on screens of every size and scale, in every state: what he needs is in sight, or can be reached. */
  async 'details-screens'() {
    const SCREENS = [['1080p-125', 1920, 1032, 1.25], ['1080p-150', 1920, 1032, 1.5], ['1080p-200', 1920, 1032, 2], ['768-lines', 1366, 728, 1], ['768-lines-125', 1366, 728, 1.25], ['768-lines-150', 1366, 728, 1.5], ['720-lines-150', 1280, 680, 1.5], ['4k-200', 3840, 2064, 2], ['1080p', 1920, 1032, 1]];
    const w = await open('store', { pace: 4 });
    const look = async (state, screens, reach) => {
      for (const [name, ...screen] of SCREENS.filter((s) => screens.includes(s[0]))) {
        const size = await w.on_a_screen(name, ...screen);
        await sleep(900); // the page gets shorter only when nothing moves any more
        const s = await w.js(`(() => {
          const l = bill.lastElementChild.getBoundingClientRect(), all = [...bill.querySelectorAll('li')].map((e) => e.getBoundingClientRect()), first = all.find((b) => b.bottom > l.top + 4), last = all.findLast((b) => b.top < l.bottom - 4), at = draft.steps.findIndex((s) => !s.over);
          return { below, gaps: [first.top - l.top, l.bottom - last.bottom, all.indexOf(first), all.indexOf(last)], high: innerHeight, page: document.documentElement.scrollHeight, top: scrollY, cut: root.contains('cut'), whole: Math.abs(first.top - l.top) < 1.5 && last.bottom <= l.bottom + 1, sees_now: at < 0 || all[at].top >= l.top - 1.5 && all[at].bottom <= l.bottom + 1.5,
            slips: Math.max(bill.getBoundingClientRect().bottom, tape.getBoundingClientRect().bottom), lines: lines.clientHeight, end: atTheEnd() };
        })()`);
        check(s.whole && s.sees_now && s.end && s.lines >= 38 && (s.slips <= s.high || s.cut), `${state}, ${name}: ${size}; the slips reach ${s.below} px down, ${Math.floor(s.lines / 19)} lines, from ${s.top} of ${s.page - s.high}${s.cut ? ', with a bar' : ''}${s.whole && s.sees_now && s.end ? '' : JSON.stringify(s)}`);
        const here = await w.js('scrollY');
        for (const what of [...reach, 'Hide details', 'Copy all', '[data-window="minimise"]']) await w.reach(what);
        await w.js(`scrollTo(0, ${here})`); await sleep(200);
        if (state === 'at work') await w.moving_picture(`details-screens-${name}`); else await w.picture(`details-screens-${name}-${state}`);
      }
    };
    const all = SCREENS.map((s) => s[0]), low = ['768-lines', '768-lines-150', '1080p-125'];
    await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    await w.click('#go'); await w.asks(/Exchange/);
    await w.click('Details');
    await look('question', low, ['Exchange it', 'Cancel']);
    await w.click('Exchange it');
    await w.sees('work', (s) => / of 2\.4 GB/.test(s.much), 'the copying');
    await w.pretend('pace .02'); // it takes long enough for all of them
    await sleep(600);
    await look('at work', all, ['Stop']);
    await w.pretend('unplug'); await w.pretend('pace 60');
    await w.asks(/^It stopped here$/);
    await look('failed', low, ['Continue', 'Back']);
    await w.pretend('plug-in');
    await w.click('Continue');
    await w.asks(/Exchange/); await w.click('Exchange it');
    await w.ends(/^Ready to play$/);
    await look('done', low, ['Done']);
    // From one screen to the other while they are out, and put away on a low one.
    await w.on_a_screen('to 150 %', 2560, 1392, 1.5, 'comes-to-screen'); await w.on_a_screen('to 768 lines', 1366, 728, 1, 'comes-to-screen'); await sleep(900);
    check(await w.js('700 + below - innerHeight === document.documentElement.scrollHeight - innerHeight && root.contains("cut") === (700 + below - innerHeight - 12 > scrollY)'), 'drawn over to another screen the page is as long as it has to be');
    await w.click('Hide details'); await sleep(900);
    check(await w.js('document.documentElement.scrollHeight === innerHeight && !root.contains("cut")'), 'and without them there is nothing to scroll');
    await w.leaves();
  },
  /** On a low screen the sheet is scrolled down for the details. When he puts them away while he is asked something, or when it has stopped, he sees again what that is about: the title, and the large line. */
  async 'details-away'() {
    const w = await open('other-account', { pace: 60 }), LOW = [['720-lines-150', 1280, 672, 1.5], ['768-lines-125', 1366, 728, 1.25], ['1080p-200', 1920, 1032, 2], ['1080p', 1920, 1032, 1]];
    const seen = () => w.js(`(() => { const b = flag.getBoundingClientRect(), l = document.querySelector('#flag-text .loses')?.getBoundingClientRect(); return { top: Math.round(b.top), bottom: Math.round(b.bottom), high: innerHeight, line: l ? Math.round(l.top) : null }; })()`);
    const away = async (what, name) => {
      await w.click('Hide details'); await sleep(700);
      const s = await seen();
      check(s.top >= 0 && s.bottom <= s.high && (s.line ?? 0) >= 0, `${what}, ${name}: the flag from ${s.top} to ${s.bottom} of ${s.high}`);
      for (const thing of what === 'a question' ? ['.tick', 'Cancel'] : ['Continue']) await w.reach(thing);
    };
    for (const [name, ...screen] of LOW) {
      await w.on_a_screen(name, ...screen);
      await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.click('#go'); await w.asks(/^Exchange the game now\?$/);
      await w.click('Details'); await w.sees('slips'); await sleep(500); await away('a question', name);
      if (name === '720-lines-150') await w.picture('details-away-question');
      await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    }
    for (const [name, ...screen] of LOW.slice(0, 2)) {
      await w.pretend('store'); await w.on_a_screen(name, ...screen); await w.pretend('pace 12');
      await w.pad('the game', (p) => p.word === 'Install' && !p.off); await w.click('#go'); await w.asks(/^Exchange the game now\?$/); await w.click('Exchange it');
      await w.until(() => w.js('heard.some((e) => e.text === "The copy that was there is uninstalled")'), 'the uninstall'); await w.pretend('unplug');
      await w.asks(/^It stopped here$/); await w.sees('slips'); await sleep(500); await away('it has stopped', name);
      await w.pretend('plug-in'); await w.pretend('pace 60'); await w.click('Continue'); await w.ends(/^Ready to play$/); await w.click('Done'); await w.js('window.heard = []; true');
    }
    await w.end();
  },
  /** How they come out: smoothly, also in a window that he has moved so low that they would not be seen. And minimised, and back. */
  async 'details-window'() {
    const w = await open('store', { pace: 1, moves: true, screen: '1920 1032 1' });
    await w.pad('the game', (p) => p.word === 'Install');
    await w.click('#go'); await w.asks(/Exchange/); await sleep(3000); // see 'details-lines'
    const watched = (what) => w.js(`new Promise((r) => {
      const all = [], began = performance.now(), place = (e) => e.getBoundingClientRect().bottom;
      ${what};
      const frame = (t) => { all.push({ t: t - began, bill: place(bill), tape: place(tape) }); if (t - began < 420) requestAnimationFrame(frame); else r(all); }; requestAnimationFrame(frame);
    })`);
    for (const [name, down] of [['out', true], ['in', false]]) {
      const all = await watched('$("details").click()'), gaps = all.slice(1).map((f, n) => f.t - all[n].t), way = all.map((f) => f.tape);
      const there = all.find((f) => Math.abs(f.tape - way.at(-1)) < 1)?.t, steady = way.every((y, n) => !n || (down ? y >= way[n - 1] - .5 : y <= way[n - 1] + .5));
      check(steady && all.length >= 15 && Math.max(...gaps) < 50 && there > 150 && there < 360, `they come ${name} in ${Math.round(there)} ms, ${all.filter((f) => f.t <= there).length} frames, the longest ${Math.max(...gaps).toFixed(0)} ms, from ${way[0].toFixed(0)} to ${way.at(-1).toFixed(0)} px`);
    }
    // A picture from the middle of it: the order lies above the receipt, and both come from behind the sheet.
    await w.js(`new Promise((r) => { const stops = () => { const all = document.getAnimations().filter((a) => slips.contains(a.effect.target)); if (!all.length) return requestAnimationFrame(stops); for (const a of all) { a.pause(); a.currentTime = 40; } r(true); }; $("details").click(); stops(); })`);
    await w.shot('details-12-coming-out');
    await w.js('document.getAnimations().forEach((a) => slips.contains(a.effect.target) && a.finish()); true');
    await w.click('Hide details');
    // He has moved the window down. It comes up only as far as it has to, and not at all when there is room.
    const y = async () => (await w.outside('window')).y;
    await w.outside('move', -4000, 500);
    await w.click('Details');
    const way = [];
    for (const end = Date.now() + 2000; Date.now() < end && way.at(-1) !== 32; await sleep(5)) way.push(await y());
    check(way.at(-1) === 32 && new Set(way).size > 4 && way.every((v, n) => !n || v <= way[n - 1]), `it glides: ${[...new Set(way)].join(' ')}`);
    await w.click('Hide details');
    await w.invoke('moves', { on: false });
    for (const [from, to] of [[600, 32], [33, 32], [10, 10]]) {
      await w.outside('move', -4000, from);
      const [before] = [await y(), await w.click('Details')];
      await w.until(async () => await y() === to, `the window at ${to}`, 3);
      await sleep(400);
      check(before === from && await y() === to, `it was at ${from}, and is at ${await y()} now: all of it is on the screen`);
      await w.click('Hide details');
      check(await y() === to, 'and there it stays');
    }
    await w.outside('move', -4000, 0);
    await w.click('Details');
    await w.click('Exchange it');
    await w.sees('work', (s) => s.steps[3]?.startsWith('>'), 'the copying');
    // Minimised it stands still, and when it comes back everything that has been said is there.
    const count = () => w.js('lines.childElementCount'), before = await count();
    await w.click('[data-window="minimise"]'); await w.in_front(false);
    await w.until(async () => (await w.outside('window')).minimised && await w.js('document.hidden'), 'that it is minimised', 5);
    const clock = await w.js('bill.querySelector("p span").textContent');
    await w.until(async () => await count() > before + 6, 'more lines', 60);
    check(await w.js('document.hidden'), 'the work goes on meanwhile, and the page still knows that nobody sees it');
    await w.outside('restore');
    await w.until(async () => !(await w.outside('window')).minimised && !await w.js('document.hidden'), 'that it is there again', 5);
    await w.in_front(true); await sleep(1200);
    const back = await w.sees('slips');
    check(back.end && back.link === 'Hide details' && back.total !== clock, `there again: ${back.head}, ${back.total} (${clock} before), the newest line is in sight`);
    await w.moving_picture('details-13-restored');
    await w.pretend('pace 60');
    await w.ends(/^Ready to play$/);
    await w.leaves();
  },
  /** The longest texts that there can be, each in its place, and the place for what the program does not say yet. Here the page is told by hand. */
  async longest() {
    const w = await open('modded', { pace: 100 }), say = (kind, e) => w.js(`said.${kind}(${JSON.stringify(e)}); true`);
    await w.pad('the mod', (p) => p.word === 'Install again');
    await say('news', { version: '10.20.30' });
    check(await w.js('document.getElementById("news").checkVisibility()'), await w.js('document.getElementById("news").innerText.replace(/\\s+/g, " ")'));
    await w.picture('longest-1-news');
    await w.js(`tellNews('Getting 10.20.30', '99 of 100 MB', 'comes'); true`); await w.picture('longest-1-news-comes');
    await w.js(`tellNews('Updated to 10.20.30', '', 'came'); true`); await w.picture('longest-1-news-has-come');
    const path = 'Documents\\H3VR2 Co-op\\Saves\\2026-12-25 18.20.11\\Vault\\A very long name that somebody has given to one of his loadouts.json';
    await w.js(`message(${JSON.stringify(`Windows doesn't let this program use ${path}. Another program may have it open, or an antivirus protects this folder. Change that and try again. Your game and your save are as they were.`)}, true)`);
    await w.picture('longest-2-message');
    await w.click('Create files only');
    await w.picture('longest-3-message-and-files');
    // The longest pad: a modded game of another version, turned off, and the files. Nobody looks at the headset meanwhile.
    await w.js(`looking = new Promise(() => {}); message(''); now = { ...now, known: false, build: 200609, mod: { ...now.mod, current: false, version: '0.1.10', off: true }, older: { text: 'The modded game on your headset is version 20261221A. This mod is made for version 20261115D, so your headset needs that one.', loses: 'Items that only the newer version has will be lost.', save: 'A copy of your save stays on this PC.' } }; draw(); true`);
    check((await w.pad('the files', (p) => p.word === GETS)).from.includes(OFFER), 'it can come from Meta');
    await w.picture('longest-3-files-from-meta');
    await w.js(`setInterval(() => { busy = true; }, 1); message(''); order.elements.what[0].click(); now = { headset: 'silent', says: ${JSON.stringify(`Windows can't run ${path}: Access is denied (os error 5). An antivirus may be in the way.`)}, model: '', game: '' }; draw(); true`);
    await sleep(300); await w.picture('longest-4-silent');
    await w.js(`job = { what: 'install' }; true`);
    await say('plan', { steps: ['save', 'game', 'send', 'data', 'exchange', 'check', 'tailscale'].map((id) => ({ id, text: 'Do something that has a name of many words' })) });
    await w.sees('work');
    for (const id of ['save', 'game', 'send']) {
      await say('step', { id, text: 'Doing something with your headset that takes many words to say' });
      await say('end', { id, text: 'The headset has everything that it needs, and accepts the modded copy of the game without a word: 1234 files checked' });
    }
    await say('step', { id: 'data', text: "Copying the game's data on the headset, which are more than usual" });
    await say('part', { part: .5, text: '1023.9 of 1023.9 MB' });
    await w.until(() => w.js('flow.at >= flow.told - .3'), 'the mustard');
    await w.picture('longest-5-steps');
    const question = { title: 'Which save do you want to keep playing?', yes: 'The earlier save', no: 'The save in the game now', tick: 'The other accounts\' saves and what can\'t be read are lost', both: true,
      saves: [{ when: '24 Dec 2026, 21:07', from: 'from version 20261221A or a later one', files: 1234, says: '' }, { when: 'In the game now', from: 'version not known', files: 28, says: '' }], text: [
      'The copy from the store is removed and a modded copy of it is installed. This takes a few minutes.', 'Your game is build 200733. The mod is made for build 200522, and nobody has tried it with another one.',
      `The mod on your headset, 9.8.7, is newer than the one in this program, ${VERSION}. Get the newest program instead of putting the older mod back.`,
      'There are two saves: one from 24 December, 21:07, which was waiting to be put back, and the one in the game now. Which one do you want to keep playing? If you have only opened the game since then, take the earlier one. Both stay on this PC, in Documents\\H3VR2 Co-op\\Saves.',
      'The saves of the other accounts will be deleted.', '12 other accounts on this headset have the game too. They lose the game and their saves. Nothing can copy those.',
      'Parts of your save will be deleted.', "They can't be copied, and nobody can bring them back: MeatmasGifts2026 (save slot 2), Stores (save slot 2), save slot 3 and 4 more.", "If you don't want that, press Stop."].join('\n'),
      losses: [{ line: 4, whole: true }, { line: 6, whole: false }] };
    for (const [name, inches] of [['left', 0], ['middle', 5], ['right', 11.5]]) {
      await w.js(`unflag(); letsGo(); flow.at = flow.told = flow.hope = ${inches}; squeeze(${inches}, true); measure(); true`);
      await say('ask', question);
      await w.asks(/Which save/); await sleep(300);
      await w.picture(`longest-6-question-${name}`);
      check((await w.js('eye.flag().off')).length === 2 && !!await w.reach('#stop'), 'both wait for the tick, and he can stop it');
      await w.click('.tick');
      check((await w.js('eye.flag().off')).length === 0, 'and then neither does');
    }
    await w.js('unflag(); true');
    await say('failed', { text: `This file can't be used: ${path}. `.repeat(8) + 'Try again.', again: true });
    await w.asks(/It stopped here/); await sleep(300);
    await w.picture('longest-7-failed');
    await w.js('unflag(); true');
    await say('done', { title: 'The original game is back, with your save', open: 'saves', next: [...Array(7)].map((_, n) => `${n + 1}: ${'What he does now, in more words than anybody wants to read at the end of an evening. '.repeat(2)}`) });
    await w.sees('done', (d) => d.written, 'the last word', 30);
    await w.picture('longest-8-done');
    await w.js(`shows(${JSON.stringify({ title: 'The logs are in your documents', open: 'result', next: ['Send this one file to whoever asked for it.', "No addresses are in it, and nothing about your account. But a player's name can still be in it: it is very short, or a word that every log has.",
      "The logs of the mod aren't in it: the mod isn't on the headset.", "The log of the game isn't in it: the headset has none. It forgets them soon, so save them right after the game was open."] })}); true`);
    await w.sees('done', (d) => d.title.startsWith('The logs') && d.written, 'the last word', 30);
    check(await w.js(IN_SIGHT), 'the longest of "Save logs" is in sight as a whole'); await w.picture('longest-9-logs');
    check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
    await w.outside('close'); await w.gone();
  },
  /** The window itself: no frame, see-through, clicks that go through it, minimised, and how soon it is there. */
  async frame() {
    const w = await open('store', { pace: 100 });
    await w.pad('the game', (p) => p.word === 'Install');
    const at = await w.outside('window');
    check(at.visible && !at.sizable && !at.front && at.width === 1000 && at.height === 1000, JSON.stringify(at));
    const over = w.takes;
    for (const [x, y, there, what] of [[500, 60, false, 'the air above the sheet'], [500, 300, true, 'the sheet'], [790, 70, true, 'his head, above the sheet'], [980, 400, false, 'the air on its right'], [40, 470, true, 'the end of the bun'], [20, 618, true, 'the end of the ruler'],
      [6, 300, false, 'the air on its left'], [500, 698, false, 'below it'], [250, 850, false, 'where the details come out'], [606, 90, true, 'the tip of the bottle']]) check(await over(x, y) === there, `${there ? 'a click arrives' : 'a click goes through'}: ${what}`);
    await w.pretend('nothing');
    await w.pad('nothing', (p) => p.how);
    await w.until(() => w.js('!JSON.parse(traced).some(([x, y]) => x > 700 && y < 60)'), 'his head to go');
    check(!await over(790, 70) && await over(500, 300), 'where his head was a click goes through again, and on the sheet it arrives');
    // He takes it by the sheet: the page asks the window library to move it, and is allowed to.
    // It gets no further than here: nobody's pointer is to be taken along.
    const headers = { 'Tauri-Response': 'ok', 'Content-Type': 'application/json', 'Access-Control-Allow-Origin': '*', 'Access-Control-Allow-Headers': '*', 'Access-Control-Expose-Headers': '*' };
    const drags = new Promise((r) => {
      setTimeout(r, 3000);
      w.paused = async ({ requestId, request }) => {
        await w.send('Fetch.fulfillRequest', { requestId, responseCode: 200, responseHeaders: Object.entries(headers).map(([name, value]) => ({ name, value })), body: btoa('null') });
        if (request.method === 'POST') r(request.url);
      };
    });
    await w.send('Fetch.enable', { patterns: [{ urlPattern: '*start_dragging*' }] });
    for (const type of ['mousePressed', 'mouseReleased']) await w.send('Input.dispatchMouseEvent', { type, x: 700, y: 200, button: 'left', clickCount: 1 });
    const asked = await drags;
    check(!!asked, `the sheet can be taken: ${asked}`);
    await w.send('Fetch.disable');
    // The same said to a window that is not there: whoever may not ask at all hears something else.
    const may = await w.js(`window.__TAURI__.core.invoke('plugin:window|start_dragging', { label: 'nobody' }).then(() => 'done', String)`);
    check(!/not allowed/.test(may), `may it? ${may}`);
    await w.click('[data-window="minimise"]'); await w.in_front(false);
    await w.until(async () => (await w.outside('window')).minimised && await w.js('document.hidden'), 'that it is minimised, and the page knows it', 5);
    await w.outside('restore');
    await w.until(async () => !(await w.outside('window')).minimised && !await w.js('document.hidden'), 'that it is there again', 5);
    await w.in_front(true);
    await w.pretend('plug-in');
    await w.pad('the game', (p) => p.word === 'Install');
    await w.picture('frame-restored');
    // He has signed in at Meta in his browser: "that brings you back here". Beside the screen it does not take the keyboard from anybody.
    await w.click('[data-window="minimise"]'); await w.until(async () => (await w.outside('window')).minimised, 'that it is minimised once more', 5);
    await w.pretend('meta answers');
    await w.until(async () => !(await w.outside('window')).minimised, 'that Meta\'s answer brings it back', 5);
    check(true, 'minimised, it comes back when the answer of Meta\'s page has come');
    check(w.errors.length === 0, `no error in the page ${w.errors.join(' | ')}`);
    await w.outside('close'); await w.gone();
    // How soon it is seen after a double click; and with a page that never says that it is ready.
    for (const [name, screen, most, more] of [['on a screen of 100 %', '', 5000], ['on one of 200 %', '3840 2064 2', 5000], ['when the page says nothing', '', 5000, '--blink-settings=scriptEnabled=false']]) {
      const began = Date.now(), app = spawn(resolve(exe), [], { stdio: 'ignore', env: { ...process.env, H3VR2_COOP_PRETEND: 'store', H3VR2_COOP_ASIDE: '1', H3VR2_COOP_SCREEN: screen, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: more ?? '' } });
      open_ones.add(app);
      let hidden = 0, come = 0;
      while (!come && Date.now() - began < 20000) { const v = await outside('window', app.pid); if (v?.width > 160) { if (v.visible) come = Date.now(); else hidden ||= Date.now(); } await sleep(20); }
      check(come && come - began < most && (!more || come - hidden > 1000 && come - hidden < 2600), `${name}: seen after ${come - began} ms, ${hidden ? come - hidden : 0} of them it was there and hidden`);
      await outside('close', app.pid);
      for (let n = 0; app.exitCode === null && n < 100; n++) await sleep(50);
      open_ones.delete(app);
    }
  },
  /** Screens of every size and scale, also from one to the other while the program is open: all of the width is in sight, and what is below can be reached. */
  async screens() {
    const w = await open('store', { pace: 100, languages: 'ja ko' });
    await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
    await w.type(TANAKA); await w.until(() => w.js('eye.ways()'), 'the switch in the field', 5);
    const on = async (name, ...screen) => check(true, `${name}: ${await w.on_a_screen(name, ...screen)}`);
    for (const screen of [['1080p', 1920, 1032, 1], ['1080p-125', 1920, 1032, 1.25], ['1080p-150', 1920, 1032, 1.5], ['1080p-200', 1920, 1032, 2], ['768-lines', 1366, 728, 1], ['768-lines-125', 1366, 728, 1.25], ['768-lines-150', 1366, 728, 1.5], ['720-lines-150', 1280, 672, 1.5], ['4k-200', 3840, 2064, 2]]) {
      await on(...screen);
      await w.picture(`screens-${screen[0]}`);
      for (const what of ['#name', '#turn span:not(.on)', 'Create files only', '#go', '[data-slip="more-slip"]', 'Install on this headset', '[data-window="minimise"]']) await w.reach(what); // it scrolls there, and the program hears of it
      await w.js('scrollTo(0, 88)');
    }
    // It is drawn over from one screen to another, and back.
    for (const [name, ...screen] of [['to 150 %', 2560, 1392, 1.5], ['to 100 %', 1920, 1032, 1], ['to 200 %, too narrow', 1920, 1032, 2], ['back to 100 %', 1920, 1032, 1]]) await on(`drawn over ${name}`, ...screen, 'comes-to-screen');
    // The list of the copies: on every low screen he sees all of it, with its buttons.
    await w.pretend('copies');
    for (const screen of [['768-lines', 1366, 728, 1], ['768-lines-150', 1366, 728, 1.5], ['720-lines-150', 1280, 672, 1.5]]) {
      await on(...screen);
      await w.under('Your save', 'Put an earlier one back');
      await w.sees('copies', (c) => c.all.length === 7);
      const [top, bottom, high] = await w.js(`(() => { const b = copies.getBoundingClientRect(); return [b.top, b.bottom, innerHeight]; })()`);
      check(top >= 0 && bottom <= high, `${screen[0]}: the list lies from ${Math.round(top)} to ${Math.round(bottom)} of ${high} px`);
      await w.picture(`screens-copies-${screen[0]}`);
      await w.click('#no-copy');
    }
    await on('768-lines-150', 1366, 728, 1.5); await w.click('Your save'); await w.picture('screens-your-save-768-lines-150'); await w.key('Escape');
    // Low, and at work: the question, and the end.
    await on('768-lines-150, at work', 1366, 728, 1.5);
    await w.click('#go'); await w.asks(/Exchange/); await sleep(300);
    await w.picture('screens-low-question');
    await w.click('Exchange it');
    await w.ends(/^Ready to play$/); await sleep(300);
    await w.picture('screens-low-done');
    await w.leaves();
    // Opened there: it paints its things as fine as that screen is.
    for (const [name, screen, points] of [['4k-200', '3840 2064 2', 2], ['1080p-150', '1920 1032 1.5', 1.5], ['768-lines-150', '1366 728 1.5', 1.366]]) {
      const o = await open('store', { pace: 100, screen });
      await o.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
      check(Math.abs(await o.js('S') - points) < .01, `opened at ${name}: ${await o.js('S')} points for each px`);
      await o.picture(`screens-opened-${name}`);
      await o.end();
    }
  },
  /** GitHub does not answer, has nothing, or says something that nobody has expected: not a word in the window, and one line under Details. */
  async 'update-quiet'() {
    const p = await a_player();
    for (const [name, asked_is, latest, line] of [
      ['no internet', 'gone', NEXT, /doesn't say: curl: \(7\)/], ['no such page', 'missing', NEXT, /doesn't say: it answers 404/], ['no release yet', 'none', NEXT, /it leads to .*\/releases$/],
      ['a page to sign in to a network', 'page', NEXT, /it answers 200/], ['an address that leads to itself', 'circle', NEXT, /one address leads to the next/], ['no version', '', 'next', /it leads to .*\/tag\/vnext/],
      ['a preview', '', `${NEXT}-beta`, /it leads to/], ['GitHub says nothing', 'silent', NEXT, null], ['this one', '', VERSION, null], ['an older one', '', '0.1.9', null]]) {
      Object.assign(p.hub, { asked_is, latest, heard: [] });
      if (asked_is === 'gone') p.env.H3VR2_COOP_GITHUB = 'http://127.0.0.1:9/anybody/anything'; else p.env.H3VR2_COOP_GITHUB = p.hub.address;
      const w = await p.open('store');
      await w.pad('the game', (s) => s.word === 'Install' && !s.off);
      if (asked_is !== 'gone') await w.until(() => p.hub.heard.length, 'GitHub to be asked', 10);
      await sleep(600);
      const heard = p.hub.heard.length;
      check(await w.js('eye.news()') === null && (await w.js('eye.pad()')).message === '', `${name}: nothing is to be seen of it`);
      await w.click('#go'); await w.asks(/Exchange/);
      const lines = (await w.js('[...lines.children].map((l) => l.textContent)')).filter((l) => /newer version/.test(l));
      check(line ? lines.length === 1 && line.test(lines[0]) : lines.length === 0, `  under Details: ${lines.join(' | ') || 'nothing'}`);
      check(p.hub.heard.length === heard && heard <= 3, `  it was asked ${heard} times`);
      if (name === 'this one') check(/^HEAD \/anybody\/anything\/releases\/latest \{"host":"[\d.:]+","user-agent":"curl\/[\d.]+","accept":"\*\/\*"\}$/.test(p.hub.heard[0]), `  and hears nothing else: ${p.hub.heard[0]}`);
      if (name === 'GitHub says nothing') { await w.click('Exchange it'); await w.ends(/^Ready to play$/); await w.leaves(); } else { await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back'); await w.end(); }
    }
    p.as_before(); p.ends();
  },
  /** Somebody has the last version of the mod on the headset, and that of this program on the PC. Everything of theirs stays, and it is one press for each of the two. */
  async 'last-version'() {
    const { LAST_MOD, LAST_PROGRAM } = process.env;
    if (!LAST_MOD) return check(false, 'LAST_MOD: the library of the last version of the mod');
    const LAST = /\0(\d+\.\d+\.\d+)\0/.exec(readFileSync(LAST_MOD, 'latin1'))[1], theirs = mkdtempSync(join(tmpdir(), 'last-version-'));
    // After some evenings: the file as that version had brought it, and behind it what the mod has written.
    const SET = ['last_host=100.64.1.2', 'recent=100.64.1.2 Ben%2C, 192.168.1.20:48000 Cem', 'own_body=off', 'friendly_fire=off'];
    writeFileSync(join(theirs, 'libh3vr2-coop.so'), readFileSync(LAST_MOD));
    writeFileSync(join(theirs, 'coop.cfg'), ['# coop.cfg - settings of the H3VR2 co-op mod. Every line is optional.', '#', '# log=info               shorter log files', '#', 'log=debug', 'name=Ada \u00d6z', ...SET, ''].join('\n'));
    const has_it = async (w) => { const said = await w.pretend(`mod-is ${theirs}`); if (said !== 'that mod is on the headset') throw new Error(said); };
    const brings_it = async (w, name, picture) => {
      const pad = await w.pad('the last version of the mod', (p) => p.word === `Update to ${VERSION}` && !p.off), before = JSON.parse(await w.pretend('his'));
      check(pad.title === 'Quest 3 connected' && pad.says === `Co-op mod ${LAST} is installed. All players need ${VERSION}.` && pad.stays === 'Your save and settings stay.' && !pad.message, `${pad.title}. ${pad.says} ${pad.stays} [${pad.word}] ${pad.extra}`);
      check(await w.js('document.getElementById("name").value') === name, `the field has the name ${name}`);
      await w.picture(`last-version-1-${picture}`);
      await w.js('heard = []; true');
      await w.click('#go');
      const end = await w.ends(/^Ready to play$/);
      check(!await w.js('heard.some((e) => ["ask", "wait"].includes(e.kind))'), 'one press, and nothing is asked');
      console.log(`       ${end.next.join('\n       ')}`);
      check(await w.js(IN_SIGHT) && !end.next.some((l) => /save is put back/.test(l)), 'all of it is in sight, and nothing is said of a save that would have to come back');
      await w.picture(`last-version-2-${picture}`);
      const after = JSON.parse(await w.pretend('his')), lines = after.settings.replaceAll('\u00a0', ' ').split('\n'); // before "#" stands a blank that begins no remark
      check(after.save === before.save, 'the save is the same, byte for byte');
      check([`name=${name}`, ...SET, 'log=debug'].every((l) => lines.includes(l)) && lines.filter((l) => l && l[0] !== '#').length === SET.length + 2, `the settings are: ${lines.filter((l) => l && l[0] !== '#').join(', ')}`);
      await w.plays();
      const seen = await w.invoke('look');
      check(seen.mod.version === VERSION && seen.mod.current && seen.name === name, JSON.stringify(seen));
      const receipt = await w.js('[...document.getElementById("lines").children].map((l) => l.textContent).join(" ")');
      check(!/100\.64|192\.168|Ben|Cem/.test(receipt), 'nobody else\'s name or address is under Details');
      await w.clean(); await w.click('Done');
      const first = await w.pad('the first page', (p) => p.word === 'Install again' && !p.off);
      check(first.says === `Co-op mod ${VERSION} is installed. Everything is up to date.`, first.says);
      await w.picture(`last-version-3-${picture}`);
      await w.end();
    };
    // Somebody has given them the new program.
    const w = await open('modded', { pace: 40 });
    await has_it(w);
    await brings_it(w, 'Ada \u00d6z', 'headset');
    if (LAST_PROGRAM) {
      // The one that they have says that there is a newer one, and brings it.
      const p = await a_player({ version: LAST, begins_with: LAST_PROGRAM });
      p.release(VERSION);
      const old = await p.open('modded', { pace: 40 });
      const news = await old.until(() => old.js('eye.news()'), 'the newer version');
      check(await old.js('document.getElementById("version").textContent') === LAST && news.what === `${VERSION} is out` && news.links.join() === "What's new,Update", `${LAST}: ${news.what}: ${news.links}`);
      await old.pad('its own mod', (s) => s.word === 'Install again' && !s.off);
      await old.picture('last-version-0-program');
      await old.type('Ada #1');
      await old.click('Update');
      const next = await p.next(old, VERSION);
      await has_it(next); // each program has a headset of its own here, and on that of the old one lies its own mod
      check(p.is() === VERSION && (await next.js('eye.news()')).what === `Updated to ${VERSION}`, 'the new one has taken its place');
      await next.until(() => p.beside() === '' && p.browsers() === VERSION, 'nothing to be left of the old one', 40);
      await brings_it(next, 'Ada #1', 'program');
      p.ends();
    }
    rmSync(theirs, { recursive: true, force: true });
  },
  /** A newer version is out. He wants it, and goes on in its window with everything that stood in the one of before. */
  async update() {
    for (const moves of [false, true]) {
      const p = await a_player({ file: 'H3VR2-Coop-Installer (1).exe' });
      p.hub.asked_is = moves ? 'renamed' : ''; // the project has got another name since, and GitHub knows that
      const w = await p.open('old-mod', { moves });
      const news = await w.until(() => w.js('eye.news()'), 'the newer version');
      // Its end lies where the place of the bottle begins. A click there is for the line all the same.
      check(await w.js(`(() => { const b = document.querySelector('[data-do="update"]'), r = b.getBoundingClientRect(); return [1, 25, 50, 75, 99].every((n) => document.elementFromPoint(r.left + r.width * n / 100, r.top + r.height / 2) === b); })()`), 'every point of "Update" is its own');
      check(news.what === `${NEXT} is out` && news.links.join() === "What's new,Update" && !news.off.length, `${news.what}: ${news.links}`);
      await w.pad('the older mod', (s) => /^Update to/.test(s.word));
      if (!moves) await w.picture('update-1-out');
      await w.noted(); await w.click("What's new");
      check((await w.noted()).join() === 'opened: news', 'what is new can be read');
      await w.outside('move', -4100, 37);
      const calls = (await w.pretend('report')).split(' calls')[0];
      p.hub.file_is = 'pace 8';
      await w.click('Update');
      const comes = await w.until(async () => { const n = await w.js('eye.news()'); return / of \d+ MB$/.test(n?.much) && n; }, 'how far it is');
      check(comes.what === `Getting ${NEXT}` && comes.links.join() === 'Stop', `${comes.what}, ${comes.much}, ${comes.links}`);
      if (!moves) await w.moving_picture('update-2-comes');
      // Meanwhile nothing else begins, whatever he presses, and he can enter what he likes.
      check((await w.pad('the pad')).off && await w.invoke('begin', { job: { what: 'install' } }) === 'Something else is still being done.', 'nothing else can be begun');
      check((await w.js('[...document.querySelectorAll("[data-do]")].filter((b) => !b.disabled).length')) === 0, 'nor by one of the small links');
      await w.type(`${TANAKA} #1`); await w.js('judge().then(() => true)'); await w.click('#turn span:not(.on)'); await w.click('Create files only'); await w.click('a folder on this PC');
      const his = await w.pretend('game-in-a-folder'); await w.pretend(`picks ${his}`); await w.click('Choose folder');
      await w.until(() => w.js('fits'), 'the folder');
      if (!moves) await w.under('More', 'Play the animations');
      check((await w.pretend('report')).split(' calls')[0] === calls, `the headset has heard nothing: ${calls} calls before and after`);
      // While the new one opens he presses its icon again and again. None of these gets in between.
      const opened = [];
      if (!moves) {
        await w.until(async () => (await w.js('eye.news()'))?.what === `Opening ${NEXT}`, 'it to be opened', 40);
        while (w.ended === null && opened.length < 90) { opened.push(p.again()); await sleep(60); }
      }
      const next = await p.next(w, NEXT), at = await next.outside('window'), said = await next.js('eye.news()');
      if (!moves) {
        const heard = Object.entries(Object.groupBy(await Promise.all([...opened, p.again()]), (what) => what)).map(([what, all]) => `${all.length}x "${what}"`).join(', ');
        check(/^\d+x "This program is open already\."(, \d+x "(EBUSY|ENOENT|UNKNOWN)")?$/.test(heard) && next.ended === null, `opened again and again meanwhile: ${heard}`);
      }
      check(at.x === -4100 && at.y === 37 && at.width === 1000, `the new window is where the old one was: ${at.x} ${at.y}`);
      check(said.what === `Updated to ${NEXT}` && said.links.join() === "What's new" && await next.js('document.getElementById("version").textContent') === NEXT, `${said.what}: ${said.links}`);
      const form = await next.js(`({ name: ${forms.name}, what: ${forms.what}, folder: ${forms.folder}, typed, chosen, lang: $('name').lang, ringed: eye.ways()?.ringed, fits, calm: document.documentElement.classList.contains('calm') })`);
      check(form.name === `${TANAKA} #1` && form.typed && form.chosen === 'japan' && form.lang === 'ja' && form.ringed === 'JP' && form.what === 'files' && form.folder === his && form.fits && !form.calm, `what he has entered stands there: ${JSON.stringify(form)}`);
      const pad = await next.pad('the button', (s) => s.word === 'Create files' && !s.off);
      if (!moves) await next.picture('update-3-has-come');
      check(p.is() === NEXT, 'the program has its old name, and is the new one byte for byte');
      await next.until(() => p.beside() === '' && p.browsers() === NEXT, 'nothing to be left of the old one', 40);
      check(pad.message === '' && existsSync(p.program), `nothing is left of the old one beside it, nor of its browser [${p.beside()}] [${p.browsers()}]`);
      await next.click('#go'); await next.ends(/./);
      await next.leaves();
      p.ends();
    }
  },
  /** He stops it, closes the window in the middle, or it can't be had: everything is as before, and he can try it again. */
  async 'update-not'() {
    const p = await a_player(), offered = async (w) => { const n = await w.until(async () => { const n = await w.js('eye.news()'); return n?.links.includes('Update') && !n.off.length && n; }, 'that it is out'); return n; };
    // Stopped on its way, and with the keys alone.
    p.hub.file_is = 'pace 5';
    let w = await p.open();
    await offered(w); await w.type('Ada'); await w.click('Update');
    await w.until(async () => / of \d+ MB$/.test((await w.js('eye.news()'))?.much), 'how far it is');
    check(await w.js('document.activeElement.id') === 'halt', 'the keyboard is at Stop');
    await w.key('Enter');
    await offered(w);
    check(await w.js('document.activeElement.dataset.do') === 'update' && (await w.pad('the pad', (s) => !s.off)).message === '' && await w.js(forms.name) === 'Ada', 'stopped: it is offered again, without a word');
    p.as_before();
    // Whatever comes instead of it.
    const bytes = p.bytes, good = key.seals_again(bytes, NEXT), one_bit = Buffer.from(good); one_bit[5_000_000] ^= 1;
    const NOT_OURS = /isn't the new version of this program, or it arrived damaged/, NOT_FETCHED = /couldn't be downloaded\. Check this PC's internet connection/;
    for (const [name, file_is, file, says, line] of [
      ['it is not there', 'missing', good, /doesn't have the new version right now/, /\(22\)/], ['a page', 'page', good, NOT_OURS, /no seal/], ['nothing', 'empty', good, NOT_OURS, /no seal/],
      ['it breaks off', 'cut', good, NOT_FETCHED, /\(18\)|\(56\)/], ['half of it', 'short', good, NOT_OURS, /no seal/], ['more than there can be', 'huge', good, NOT_FETCHED, /\(63\)/],
      ['one bit is another one', '', one_bit, NOT_OURS, /changed since/], ['somebody else has sealed it', '', a_key().seals(bytes, NEXT), NOT_OURS, /not ours/], ['nobody has', '', bytes, NOT_OURS, /no seal/],
      ['an older one of ours', '', key.seals_again(bytes, '0.1.9'), NOT_OURS, /it is version 0\.1\.9/], ['another one of ours', '', key.seals_again(bytes, AFTER_NEXT), NOT_OURS, exactly(`it is version ${AFTER_NEXT}`)]]) {
      p.hub.file_is = file_is; p.release(NEXT, file);
      await w.click('Update');
      const pad = await w.pad(name, (s) => s.message && !s.off), lines = await w.js('[...lines.children].map((l) => l.textContent)');
      await offered(w);
      check(says.test(pad.message) && /This version stays as it is\.$/.test(pad.message) && lines.some((l) => line.test(l)), `${name}: ${pad.message} (${lines[0]?.trim()})`);
      p.as_before(`  ${name}: the program is the one of before`);
    }
    // It comes, and cannot be kept: that is not the fault of the network. Another file has its name, or somebody has just taken it for himself.
    p.hub.file_is = ''; p.release(NEXT);
    const on_its_way = join(p.downloads, '..', 'AppData', 'H3VR2 Co-op', 'passing', 'program');
    mkdirSync(on_its_way, { recursive: true });
    await w.click('Update');
    const kept = (await w.pad('that it cannot be kept', (s) => s.message && !s.off)).message;
    check(/^Windows doesn't let this program use .*passing\\program\. .*Change that and try again\.$/.test(kept) && (await w.js('[...lines.children].map((l) => l.textContent)')).some((l) => /passing/.test(l)), `nothing can be written there: ${kept}`);
    rmSync(on_its_way, { recursive: true });
    await offered(w); p.as_before('  the program is the one of before');
    p.hub.file_is = 'page';
    await w.click('Update'); await w.pad('a page', (s) => NOT_OURS.test(s.message) && !s.off); await offered(w);
    p.hub.file_is = ''; p.release(NEXT, key.seals_again(bytes, AFTER_NEXT));
    await w.click('Update'); await w.pad('another one of ours', (s) => NOT_OURS.test(s.message) && !s.off); await offered(w);
    await w.picture('update-4-not-ours');
    // Why it has failed stands at the top of the next receipt, once.
    await w.click('#go'); await w.asks(/Exchange/);
    const top = () => w.js('[...lines.children].slice(0, 2).map((l) => l.textContent).join(" ")');
    check(exactly(`it is version ${AFTER_NEXT}`).test(await top()), await top());
    await w.click('Cancel'); await w.asks(/^Stopped$/);
    check(await w.js('eye.news()') === null, 'while something is done, and as long as its end is shown, nothing of it is to be seen');
    await w.click('Back');
    await offered(w); await w.click('#go'); await w.asks(/Exchange/);
    check(!exactly(AFTER_NEXT).test(await top()), 'and not a second time');
    check(await w.invoke('begin', { job: { what: 'update' } }) === 'Something else is still being done.', 'no update while something is being done');
    await w.click('Cancel'); await w.asks(/^Stopped$/); await w.click('Back');
    // He closes the window in the middle.
    p.hub.file_is = 'pace 5'; p.release(NEXT);
    await offered(w); await w.click('Update');
    await w.until(async () => / of \d+ MB$/.test((await w.js('eye.news()'))?.much), 'how far it is');
    await w.click('[data-window="close"]'); await w.gone(); p.as_before('closed in the middle: the program is the one of before');
    // It has been renamed since it was opened.
    p.hub.file_is = ''; w = await p.open(); await offered(w);
    const elsewhere = join(p.place, 'another name.exe'); renameSync(p.program, elsewhere);
    await w.click('Update');
    check(/moved or renamed/.test((await w.pad('that it has another name', (s) => s.message)).message), 'renamed while it was open: he is told');
    renameSync(elsewhere, p.program);
    // And after all that it goes, also when an antivirus takes each of its files for itself for a moment, as soon as it is there.
    const holds = spawn('pwsh', ['-NoProfile', '-Command', `
      $files = @('${on_its_way.replaceAll("'", "''")}', '${p.program.replaceAll("'", "''").replace(/exe$/, 'new.exe.part')}'); $taken = 0; [Console]::Out.WriteLine('looks')
      foreach ($file in $files) { while ($true) { try { $f = [IO.File]::Open($file, 'Open', 'Read', 'None'); if ($f.Length -lt ${bytes.length}) { $f.Dispose(); continue }; Start-Sleep -Milliseconds 1200; $f.Dispose(); $taken++; break } catch { } } }
      [Console]::Out.WriteLine("taken $taken")`], { stdio: ['ignore', 'pipe', 'inherit'] });
    let taken = ''; holds.stdout.on('data', (d) => { taken += d; });
    await w.until(() => /looks/.test(taken), 'the antivirus', 20);
    await w.click('Update'); const next = await p.next(w, NEXT);
    check(/taken 2/.test(taken), `somebody has held both files for a second: ${taken.trim().split('\n').at(-1)}`);
    holds.kill();
    check(p.is() === NEXT && (await next.js('eye.news()')).what === `Updated to ${NEXT}`, 'then it goes');
    await next.end(); p.ends();
  },
  /** The new version is no good on this PC: this one goes on, in its place, with everything that stands in it. */
  async 'update-no-good'() {
    const p = await a_player(); p.release(NEXT, key.seals(stub ??= a_stub(), NEXT));
    const DOES_NOT_RUN = new RegExp(`^${exactly(`Windows didn't let version ${NEXT} run on this PC.`).source} .* This version stays as it is\\.$`), DOES_NOT_OPEN = new RegExp(`^${exactly(`Version ${NEXT} didn't open on this PC, so this version is back in its place.`).source} .*"What's new" opens its page\\.$`);
    const processes = () => spawnSync('pwsh', ['-NoProfile', '-Command', `@(Get-Process | Where-Object { $_.Path -like '${p.place}*' }).Count`], { encoding: 'utf8' }).stdout.trim();
    for (const [how, says, line] of [['refuses', DOES_NOT_RUN, /without a word, code 0x5/], ['wrong-version', DOES_NOT_RUN, /it says "H3VR2 co-op installer 0\.0\.1/], ['ends', DOES_NOT_OPEN, /without a word, code 0x3/], ['babbles', DOES_NOT_OPEN, /it says "hello"/],
      ...process.env.PATIENCE ? [['mute', DOES_NOT_RUN, /not a word in 60 seconds/], ['hangs', DOES_NOT_OPEN, /not a word in 60 seconds/]] : []]) {
      p.env.STUB = how;
      const w = await p.open();
      await w.until(() => w.js('eye.news()'), 'the newer version'); await w.type('Ada'); await w.click('Update');
      const pad = await w.sees('pad', (s) => s.message && !s.off, how, 90), lines = await w.js('[...lines.children].map((l) => l.textContent)');
      check(says.test(pad.message) && lines.some((l) => line.test(l)), `${how}: ${pad.message} (${lines[0]?.trim()})`);
      p.as_before(); check(processes() === '1', 'nothing of the other one runs on');
      check(await w.js(forms.name) === 'Ada' && (await w.js('eye.news()')).links.includes('Update'), 'what he has entered is still there, and it is offered again');
      if (how === 'ends') await w.picture('update-5-did-not-open');
      // The headset is this one's again, and the program is still the only one.
      await w.click('#go'); await w.asks(/Exchange/); await w.click('Exchange it'); await w.ends(/^Ready to play$/); await w.leaves();
    }
    // It takes its time, and he stops it, or closes the window.
    p.env.STUB = 'late';
    for (const how of ['stops', 'closes']) {
      const w = await p.open();
      await w.until(() => w.js('eye.news()'), 'the newer version'); await w.click('Update');
      await w.until(async () => (await w.js('eye.news()')).what === `Opening ${NEXT}`, 'it to be opened');
      await w.until(() => /\.exe\.old$/.test(p.beside()), 'the exchange', 20); await sleep(300);
      check(p.is() === 'something else' && /\.exe\.old$/.test(p.beside()), `while it opens it has the name of the program, and the old one lies beside it: ${p.beside()}`);
      check(await w.js('order.inert'), 'and nothing can be entered that would not go along');
      if (how === 'stops') { await w.moving_picture('update-6-opens'); await w.click('#halt'); await w.pad('that it is offered again', (s) => !s.off); await w.type('Bob'); check(await w.js(forms.name) === 'Bob', 'afterwards it can again'); await w.end(); } else { await w.outside('close'); await w.gone(); }
      p.as_before(`he ${how} it then: the program is the one of before`); check(processes() === '0', 'and nothing of the other one runs');
    }
    p.ends();
  },
  /** Where the program lies nothing can be written, or it was opened inside a ZIP file: the new one goes to the downloads. */
  async 'update-elsewhere'() {
    const p = await a_player(), me = process.env.USERNAME, NAME = `H3VR2-Coop-Installer ${NEXT}`;
    const rights = (...what) => { const r = spawnSync('icacls', [p.place, ...what], { encoding: 'utf8' }); if (r.status) throw new Error(r.stdout + r.stderr); };
    const there = () => { try { return readdirSync(p.downloads).filter((f) => f.endsWith('.exe')).join(' | '); } catch { return ''; } };
    for (const [time, before] of ['the first time', 'once more', 'and there is another file with that name'].entries()) {
      rights('/deny', `${me}:(WD,AD)`);
      let w, next;
      try {
        w = await p.open();
        // The window begins with an empty PC. What was there before comes back.
        mkdirSync(p.downloads, { recursive: true });
        if (time === 1) writeFileSync(join(p.downloads, `${NAME}.exe`), key.seals_again(p.bytes, NEXT));
        if (time === 2) writeFileSync(join(p.downloads, `${NAME}.exe`), 'something of his');
        p.hub.heard = [];
        await w.until(() => w.js('eye.news()'), 'the newer version'); await w.type('Ada'); await w.click('Update');
        next = await p.next(w, NEXT);
        const pad = await next.pad('where it is', (s) => s.message);
        check(/^This is the new version\. It is in your Downloads folder/.test(pad.message) && await next.js(forms.name) === 'Ada', `${before}: ${pad.message}`);
        if (!time) await next.picture('update-7-in-the-downloads');
        check(there() === (time === 2 ? `${NAME} (2).exe | ${NAME}.exe` : `${NAME}.exe`) && p.hub.heard.filter((h) => /download/.test(h)).length === (time === 1 ? 0 : 1), `in the downloads: ${there()}, fetched ${p.hub.heard.filter((h) => /download/.test(h)).length} times`);
        if (time === 2) check(readFileSync(join(p.downloads, `${NAME}.exe`), 'utf8') === 'something of his', 'and what is his is still there');
        await next.end();
      } finally { rights('/remove:d', me); }
      p.as_before();
    }
    // New files can be put there, but the program itself is not for him to touch: somebody else has put it there.
    const of = (what, ...rest) => { const r = spawnSync('icacls', [what, ...rest], { encoding: 'utf8' }); if (r.status) throw new Error(r.stdout + r.stderr); };
    of(p.place, '/deny', `${me}:(DC)`); of(p.program, '/deny', `${me}:(DE,WD,AD)`);
    try {
      const w = await p.open();
      await w.until(() => w.js('eye.news()'), 'the newer version');
      const began = Date.now(); await w.click('Update');
      const next = await p.next(w, NEXT);
      check(/^This is the new version\. It is in your Downloads folder/.test((await next.pad('where it is', (s) => s.message)).message) && there() === `${NAME}.exe`, `the program is protected, and its folder is not: ${there()}, after ${Date.now() - began} ms`);
      await next.end();
    } finally { of(p.program, '/remove:d', me); of(p.place, '/remove:d', me); }
    p.as_before();
    p.ends();
    // In the folder for what is temporary. There it could be written, but the next time the old one would lie there again.
    const z = await a_player({ in_a_zip: true }), w = await z.open();
    await w.until(() => w.js('eye.news()'), 'the newer version'); await w.click('Update');
    const next = await z.next(w, NEXT);
    check(/^This is the new version\. It is in your Downloads folder/.test((await next.pad('where it is', (s) => s.message)).message) && readdirSync(z.downloads).join() === `${NAME}.exe`, 'opened inside a ZIP file: it goes where it stays');
    await next.end(); z.as_before(); z.ends();
  },
  /** A mod on the headset that is newer than this program: the label gets the newest program itself. And an update while the first look at the headset is still going on. */
  async 'update-first'() {
    const p = await a_player();
    let w = await p.open('newer-mod');
    await w.until(() => w.js('eye.news()'), 'the newer version');
    const pad = await w.pad('the label', (s) => s.word === 'Get the newest program' && !s.off);
    check(pad.anyway === `Install ${VERSION} all the same`, `[${pad.word}] ${pad.anyway}`);
    await w.click('#go');
    let next = await p.next(w, NEXT);
    check(p.is() === NEXT, 'the label gets the newest program itself');
    await next.end(); p.begins();
    // As slow as a bad cable: the game would come for a minute.
    w = await p.open('store', { pace: .05 });
    await w.until(() => w.js('eye.news() && heard.some((e) => e.kind === "reading")'), 'the first look to be under way');
    const began = Date.now();
    await w.click('Update'); next = await p.next(w, NEXT);
    check(Date.now() - began < 20000, `a look at the headset does not hold it up: ${Date.now() - began} ms`);
    check((await next.until(() => next.js('eye.pad()?.says'), 'the first look of the new one')).length > 0, 'and the new one looks for itself');
    next.app.kill(); await sleep(500); p.ends();
  },
  /** Everything is cut off, at whatever moment: the program starts, as the one or the other, and at its next start nothing is left of it. */
  async 'update-cut-off'() {
    const p = await a_player(), seen = {}, times = Number(process.env.TIMES ?? 16), word = basename(p.home).split(' ').at(-1); // it stands in the path of his program and of its browser
    const starts = () => /^H3VR2 co-op installer (\S+),/.exec(spawnSync(p.program, ['--version'], { encoding: 'utf8', env: { ...process.env, ...p.env } }).stdout)?.[1];
    p.hub.file_is = 'pace 60';
    for (let n = 0; n < times; n++) {
      p.begins();
      const w = await p.open();
      await w.until(() => w.js('eye.news()'), 'the newer version'); await w.js('document.querySelector("[data-do=update]").click()');
      await sleep(100 + 2600 * n / times); // from the first byte to the window of the new one
      // Until nothing is left: in that moment one of them can just have started another one.
      for (let more, n = 0; (more = [await w.outside('his', word)].flat().filter((pid) => pid)).length; await sleep(200)) {
        for (const pid of more) try { process.kill(pid); } catch { /* it has gone already */ }
        if (++n > 100) throw new Error(`these don't end: ${more}`);
      }
      const left = p.beside(), is = p.is(), version = starts();
      seen[`${is} [${left}]`] = (seen[`${is} [${left}]`] ?? 0) + 1;
      if (is !== version || ![VERSION, NEXT].includes(is)) check(false, `cut off after ${n}: ${is}, it says ${version}, beside it: ${left}`);
      const again = await p.open('store', { pace: 100 });
      await again.pad('the game', (s) => s.word === 'Install');
      await again.until(() => p.beside() === '', 'everything to be put away', 40);
      await again.end();
      if (p.is() !== is) check(false, 'and it is still the same one');
    }
    check(Object.keys(seen).length > 1, `${times} times: ${Object.entries(seen).map(([what, n]) => `${n}x ${what}`).join(', ')}`);
    p.ends();
  },
  /** What it costs the processors, 20 seconds for each state. With the graphics card, as at his PC. */
  async cost() {
    const seconds = Number(process.env.SECONDS ?? 20);
    for (const moves of [true, false]) {
      // Beside the screen Windows takes it for covered, and then the page would stand still: so nobody asks Windows.
      const w = await open('store', { pace: .08, moves, more: '--disable-features=CalculateNativeWinOcclusion' });
      const costs = async (what, most) => {
        const from = await w.outside('cost'), began = performance.now();
        await sleep(seconds * 1000);
        const ms = (await w.outside('cost') - from) / ((performance.now() - began) / 1000);
        check(ms < most, `${moves ? 'moves' : 'calm '} ${what.padEnd(34)} ${ms.toFixed(1)} ms of one processor a second (${(ms / 10).toFixed(2)} %)`);
      };
      await w.pad('the newest Tailscale', (p) => /1\.106\.7/.test(p.extra));
      await sleep(3000);
      await costs('start, nobody does anything', 60);
      if (moves) { await w.until(() => w.js('document.documentElement.classList.contains("dozes")'), 'him to fall asleep', 90); await costs('start, he has fallen asleep', 30); }
      await w.click('#go');
      await w.asks(/Exchange/); await sleep(2000);
      await costs('a question waits', 60);
      await w.click('Details'); await sleep(2000);
      await costs('a question waits, with the details', 60);
      await w.click('Exchange it');
      await w.sees('work', (s) => s.steps[3]?.startsWith('>'), 'the copying', 300);
      await costs('at work, with the details', 300);
      await w.click('Hide details'); await sleep(1000);
      await costs('at work, the mustard flows', 300);
      await w.js('dispatchEvent(new Event("blur"))'); await w.in_front(false); await sleep(1000);
      await costs('at work, another window is in front', 100);
      await w.click('[data-window="minimise"]'); await w.until(() => w.js('document.hidden'), 'that it is minimised'); await sleep(1000);
      await costs('at work, minimised', 60);
      await w.invoke('stop');
      await w.asks(/^Stopped$/); await sleep(2000);
      await costs('nothing is done, minimised', 20);
      await w.outside('restore'); await w.in_front(true); await w.js('dispatchEvent(new Event("focus"))');
      await w.click('Details'); await sleep(3000);
      await costs('it has ended, with the details', 60);
      w.app.kill();
    }
  },
};

for (const name of chosen.length ? chosen : Object.keys(stories).filter((s) => !['cost', 'last-version'].includes(s))) {
  console.log(name);
  const begun = Date.now();
  try { await stories[name](); } catch (e) { check(false, e.stack); }
  // One that is still open would keep the next one from opening.
  for (const app of open_ones) app.kill();
  for (let n = 0; open_ones.size && n < 100; n++) await sleep(50);
  console.log(`  (${Math.round((Date.now() - begun) / 1000)} s)`);
}
windows.stdin.end();
console.log(wrong ? `${wrong} WRONG` : 'all right');
process.exit(wrong ? 1 : 0);
