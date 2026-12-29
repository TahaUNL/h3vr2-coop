'use strict';

// ================================================================ The painter
// No picture is loaded here. Every thing is a height and a colour for each of its points, and then light falls on it.

// So many points of the screen are one of the page. finest: on the finest of his screens, because the window can be drawn over to it (src/frame.rs).
const S = Math.min(2, Math.max(1, window.finest || devicePixelRatio));

const clamp = (x, low = 0, high = 1) => x < low ? low : x > high ? high : x;
const mix = (a, b, t) => a + (b - a) * t;
const smooth = (a, b, x) => { const t = clamp((x - a) / (b - a)); return t * t * (3 - 2 * t); };
const far = (x, y) => Math.sqrt(x * x + y * y); // Math.hypot takes ten times as long

// Chance that is the same every time.
const dice = (seed) => () => {
  seed = seed + 0x6D2B79F5 | 0;
  let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
  t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t;
  return ((t ^ t >>> 14) >>> 0) / 4294967296;
};

// Soft noise, -1 to 1.
const grid = new Float32Array(65536), roll = dice(12);
for (let i = 0; i < grid.length; i++) grid[i] = roll() * 2 - 1;
function noise(x, y) {
  const i = Math.floor(x), j = Math.floor(y), a = x - i, b = y - j;
  const u = a * a * (3 - 2 * a), v = b * b * (3 - 2 * b);
  const left = i & 255, right = i + 1 & 255, row = (j & 255) << 8, next = (j + 1 & 255) << 8;
  const above = grid[row + left], below = grid[next + left];
  const top = above + (grid[row + right] - above) * u;
  return top + (below + (grid[next + right] - below) * u - top) * v;
}
const rough = (x, y) => (noise(x, y) + noise(x * 2.03 + 9, y * 2.03 + 5) * .5 + noise(x * 4.1 + 31, y * 4.1 + 17) * .25) / 1.75;
// What only depends on how far to the right a point is: found once, and then the same in every row.
function perColumn(find) {
  const found = [];
  return (x) => found[x * S | 0] ??= find(x);
}

// Colours are added up as light, and turned into what a screen wants at the very end. The brightest get softer instead of white.
const ink = (hex) => [1, 3, 5].map((i) => {
  const c = parseInt(hex.slice(i, i + 2), 16) / 255;
  return c <= .04045 ? c / 12.92 : ((c + .055) / 1.055) ** 2.4;
});
const BRIGHTEST = 3, FINE = 4096;
const screen = Uint8Array.from({ length: BRIGHTEST * FINE + 1 }, (_, i) => {
  const c = i / FINE, soft = c > .7 ? .7 + .3 * (1 - Math.exp(-(c - .7) / .3)) : c;
  return Math.round(255 * (soft <= .0031308 ? soft * 12.92 : 1.055 * soft ** (1 / 2.4) - .055));
});
const shown = (c) => screen[c < BRIGHTEST ? c * FINE | 0 : BRIGHTEST * FINE];

const SUN = [-.40, -.80, .62].map((part, _, all) => part / Math.hypot(...all));
const lit = [0, 0, 0];

// What is mirrored in a wet surface: a wide window above, a tall one on the left, and a softer light around the first.
function mirrored(nx, ny, nz, wet, side) {
  const x = 2 * nz * nx, y = 2 * nz * ny, edge = (1 - nz) * (1 - nz);
  const above = smooth(.46, .10, Math.abs(x + .24)) * smooth(.19, .05, Math.abs(y + .74));
  const beside = smooth(.13, .05, Math.abs(x + .80)) * smooth(.62, .30, Math.abs(y + .06));
  const around = Math.max(0, 1 - far(x * .6 + .15, y + .70) / .72);
  return (above * .95 + beside * wet * side) * wet * wet + around * around * around * wet * .34 + edge * edge * wet * .10;
}

// The light that comes from a surface with the normal nx ny nz and the colour r g b, into lit. wet: its gloss, 0 to 1. dark: what the things around
// it leave of the light (1: all). soft: how far light goes into it, so that its shadows are never grey. side: how much of the tall window is seen.
function light(nx, ny, nz, r, g, b, wet, dark, soft, side) {
  const sun = nx * SUN[0] + ny * SUN[1] + nz * SUN[2], up = 1 - nz, key = .3 + .7 * dark;
  const sky = (.50 - .28 * ny + .10 * nz) * dark, paper = up * up * (.42 + .30 * ny) * dark; // the white sheet throws light back from below
  const shine = wet > 0 ? mirrored(nx, ny, nz, wet, side) * (.2 + .8 * dark) : 0, green = soft * .55, blue = soft * .32;
  lit[0] = r * (Math.max(0, (sun + soft) / (1 + soft)) * key * 1.10 + sky * .56 + paper * 1.16) + shine;
  lit[1] = g * (Math.max(0, (sun + green) / (1 + green)) * key * 1.05 + sky * .50 + paper * .98) + shine * .98;
  lit[2] = b * (Math.max(0, (sun + blue) / (1 + blue)) * key * .96 + sky * .47 + paper * .80) + shine * .94;
}

function blank(w, h, s = S) {
  const canvas = document.createElement('canvas');
  canvas.width = Math.round(w * s); canvas.height = Math.round(h * s);
  canvas.style.width = w + 'px'; canvas.style.height = h + 'px';
  return canvas;
}

// What a point is like. z: its height. f: how far inside of the thing (outside: below 0). r g b: its colour. wet, dark, soft: as light() wants them.
const point = () => ({ z: 0, f: 0, r: 0, g: 0, b: 0, wet: 0, dark: 1, soft: .4 });
const outside = (p) => p.f < -3; // so far that nobody has to know its colour

// Paints a thing onto a canvas. see(x, y, p) says into p what the point x y of the page is like. s: so many points for one of the page.
// It stops after every few rows, so that whoever has no time can go on later.
function* painting(canvas, see, s = S) {
  const W = Math.round(parseFloat(canvas.style.width) * s), H = Math.round(parseFloat(canvas.style.height) * s), p = point();
  const g = canvas.getContext('2d'), image = g.createImageData(W, H);
  const rows = [0, 1, 2].map(() => ({ z: new Float32Array(W), f: new Float32Array(W), more: new Float32Array(W * 6) }));
  const row = (j) => rows[clamp(j, 0, H - 1) % 3];
  scan(row(0), W, .5 / s, see, s, p);
  for (let j = 0; j < H; j++) {
    if (j + 1 < H) scan(row(j + 1), W, (j + 1.5) / s, see, s, p);
    shade(image.data, j * W * 4, W, row(j - 1), row(j), row(j + 1), s, j && j < H - 1 ? 2 : 1);
    if (j % 8 === 7) yield;
  }
  g.putImageData(image, 0, 0);
}
function scan({ z, f, more }, W, y, see, s, p) {
  for (let k = 0, q = 0; k < W; k++, q += 6) {
    p.wet = 0; p.dark = 1; p.soft = .4;
    see((k + .5) / s, y, p);
    z[k] = p.z; f[k] = p.f;
    more[q] = p.r; more[q + 1] = p.g; more[q + 2] = p.b; more[q + 3] = p.wet; more[q + 4] = p.dark; more[q + 5] = p.soft;
  }
}
// Light on one row, from the heights around each point. high: how many rows lie between the two beside it.
function shade(out, o, W, above, { z, f, more }, below, s, high) {
  for (let k = 0; k < W; k++, o += 4) {
    if (f[k] <= -2) continue;
    const l = k ? k - 1 : 0, r = k < W - 1 ? k + 1 : k, wide = r - l;
    const cover = clamp(f[k] / (far((f[r] - f[l]) / wide, (below.f[k] - above.f[k]) / high) + 1e-6) + .5);
    if (cover <= 0) continue;
    const gx = (z[l] - z[r]) * s / wide, gy = (above.z[k] - below.z[k]) * s / high, nz = 1 / Math.sqrt(gx * gx + gy * gy + 1), q = k * 6;
    light(gx * nz, gy * nz, nz, more[q], more[q + 1], more[q + 2], more[q + 3], more[q + 4], more[q + 5], .6);
    out[o] = shown(lit[0]); out[o + 1] = shown(lit[1]); out[o + 2] = shown(lit[2]); out[o + 3] = cover * 255;
  }
}

// ---------------------------------------------------------------- now, or a little later
const finish = (work) => { let step; do step = work.next(); while (!step.done); return step.value; };
// w x h of the page, painted at once. s: what is turned later on is painted finer.
function picture(w, h, see, s = S) {
  const canvas = blank(w, h, s);
  finish(painting(canvas, see, s));
  return canvas;
}
// What waits until nobody needs the time: it is done in small pieces, between which everything else goes on.
const later = [];
function tidyUp() {
  const until = performance.now() + 7;
  while (later.length && performance.now() < until) if (later[0].next().done) later.shift();
  if (later.length) setTimeout(tidyUp, 5);
}
// What the window begins with: as many points as a screen without scaling has, and a moment later as many as this one.
function sketched(w, h, see) {
  const canvas = picture(w, h, see, 1);
  if (S === 1) return canvas;
  const fine = blank(w, h);
  fine.getContext('2d').drawImage(canvas, 0, 0, fine.width, fine.height);
  later.unshift(painting(fine, see));
  return fine;
}
// What is not needed at once. make: a generator. Whoever asks for it earlier gets it finished.
function lazily(make) {
  let made;
  const work = (function* () { made = yield* make(); })();
  later.push(work);
  return () => { finish(work); return made; };
}

// The shadow of some pictures, [picture, x, y] each, on w x h. It is 60 wider on every side. What is so soft needs no fine points.
const MARGIN = 60;
function shadow(w, h, things, { blur, x: dx, y: dy, dark }) {
  const s = Math.min(S, 4 / blur + .2), canvas = blank(w + 2 * MARGIN, h + 2 * MARGIN, s), g = canvas.getContext('2d');
  g.scale(s, s);
  g.filter = `blur(${blur * s}px)`;
  for (const [thing, x, y] of things) g.drawImage(thing, x + MARGIN + dx, y + MARGIN + dy, parseFloat(thing.style.width), parseFloat(thing.style.height));
  g.filter = 'none';
  g.globalCompositeOperation = 'source-in';
  g.fillStyle = `rgb(48 18 6 / ${dark})`;
  g.fillRect(0, 0, w + 2 * MARGIN, h + 2 * MARGIN);
  canvas.className = 'shadow';
  return canvas;
}
// ================================================================ What is painted
const colour = (p, a, b, t) => { p.r = mix(a[0], b[0], t); p.g = mix(a[1], b[1], t); p.b = mix(a[2], b[2], t); };
const tint = (p, a, t) => { p.r = mix(p.r, a[0], t); p.g = mix(p.g, a[1], t); p.b = mix(p.b, a[2], t); };
const dome = (s) => s >= 0 ? Math.sqrt(s) : -Math.sqrt(-s);

// ---------------------------------------------------------------- the sausage
const MEAT = ink('#CC4E2C'), MEAT_DARK = ink('#A2371D'), MEAT_LIGHT = ink('#EA8B57'), BURNT = ink('#7A2E15'), COAL = ink('#33150B');
const BARS = 74; // from one mark of the grill to the next

// How deep the grill has burnt this point, 0 to 1. a: where on the roll it lies, w: the same as a length; first: the number of the first mark.
function burnt(u, w, a, end, first) {
  const bar = (u + w * .50 + 6 * noise(u / 60, w / 30 + 4)) / BARS, n = Math.round(bar), off = Math.abs(bar - n) * BARS;
  if (n < first || off > 16) return 0;
  const thick = 7 + 2.4 * noise(n * 3.7, 1.5) + 2.2 * noise(u / 9 + n, w / 9);
  return smooth(thick + 3.4, thick - 2.4, off) * smooth(1.36, .7, Math.abs(a + .1)) * (.78 + .22 * noise(u / 7, w / 7)) * smooth(28, 64, end);
}
// u along it, v across, R half as thick; it ends at 0 and at L. Returns where on the roll the point lies: 0 on top, 1.57 at the lower edge.
function sausage(u, v, p, L, R, first = 0) {
  const end = Math.min(u, L - u), t = 1 - end / (R * 1.25), r = R * (1 + .016 * noise(u / 64, 3.3));
  const q = t <= 0 ? r : t < 1 ? r * (1 - t ** 2.3) ** (1 / 2.05) : 0, s = q * q - v * v - (t >= 1 ? end * end + 1 : 0);
  p.f = t > .3 ? s / (2 * R) : q - Math.abs(v);
  p.z = dome(s);
  if (outside(p)) return 0;
  const a = Math.asin(clamp(v / (q || 1), -1, 1)), w = R * a; // seen on the roll: what is on the skin gets narrower toward the edges
  const skin = noise(u / 28, w / 16) * .6 + noise(u / 62 + 7, w / 30) * 1.2 + noise(u / 9, w / 6) * .07, grill = burnt(u, w, a, end, first);
  p.z += skin * smooth(0, 12, p.z) - grill * 1.4;
  colour(p, MEAT, MEAT_DARK, clamp(.40 + .55 * rough(u / 52, w / 26) + .30 * a));
  tint(p, MEAT_LIGHT, clamp(.22 + .55 * noise(u / 90 + 3, w / 40) - .25 * a) * .6);
  tint(p, MEAT_DARK, smooth(.5, 1, t) * .5);
  if (grill) { tint(p, BURNT, Math.min(1, grill * 1.7)); tint(p, COAL, grill * grill * .95); }
  p.wet = .92 - grill * .74; p.soft = .36;
  return a;
}

// ---------------------------------------------------------------- the bun
const CRUST = ink('#DB963F'), CRUST_DARK = ink('#A95A1D'), CRUST_PALE = ink('#F3D292'), CRUMB = ink('#FFF6DF'), HOLE = ink('#F0D29B'), TOAST = ink('#C07A30');

// A long pillow of bread between the lines y0 and y1, from x0 to x1. top, foot: how round it is there; end: how round at both ends.
// browned(up, down): how brown it is so far from its upper and its lower edge.
function loaf({ x0, x1, y0, y1, top, foot, end, high, seed, browned }) {
  const upper = perColumn((x) => y0 + 2.8 * noise(x / 150, seed) + noise(x / 47, seed + 5));
  const lower = perColumn((x) => y1 + 2.4 * noise(x / 120, seed + 9) + .8 * noise(x / 38, seed + 3));
  return (x, y, p) => {
    const up = y - upper(x), down = lower(x) - y, near = Math.min(x - x0, x1 - x), side = near < end + 3 ? near + 3 * noise(y / 36, seed + 2) : near;
    const a = Math.max(0, 1 - up / top, 1 - down / foot), b = Math.max(0, 1 - side / end);
    const m = a && b ? (a ** 2.25 + b ** 2.25) ** (1 / 2.25) : a || b;
    p.f = (1 - m) * 30;
    p.z = high * dome(1 - m ** 2.2);
    if (outside(p)) return;
    // dents, as if somebody had held it, and the fine grain of the crust
    const dents = 3.6 * noise(x / 82, y / 44 + seed) + 1.6 * noise(x / 31, y / 23 + seed) + .15 * noise(x / 5, y / 4.4) + .10 * noise(x / 1.7, y / 1.6);
    p.z += smooth(0, .3, 1 - m) * dents;
    const heat = clamp(browned(up, down) + .30 * rough(x / 70, y / 30 + seed) + .06 * noise(x / 3.2, y / 2.8));
    colour(p, CRUST_PALE, CRUST, smooth(0, .6, heat)); tint(p, CRUST_DARK, smooth(.45, 1.2, heat) * .85);
    p.wet = .14 + .26 * heat; p.soft = .5;
  };
}
// The soft inside has air holes. How near is the middle of the next one? some: how many of the places have one.
function holes(x, y, size, some) {
  const X = x / size - .5, Y = y / size - .5, i = Math.floor(X + .5), j = Math.floor(Y + .5);
  let best = 9;
  for (let b = j - 1; b <= j + 1; b++) for (let a = i - 1; a <= i + 1; a++) {
    const g = (a & 255) + ((b & 255) << 8);
    if (grid[g ^ 9999] > some) continue;
    const d = far(X - a - .46 * grid[g], Y - b - .46 * grid[g ^ 21845]) / (.3 + .7 * Math.abs(grid[g ^ 43690]));
    if (d < best) best = d;
  }
  return best;
}
function crumb(x, y, p, high) {
  const u = x + 4 * noise(x / 10, y / 7), v = y * 1.5 + 3 * noise(x / 9 + 50, y / 8);
  const large = smooth(.72, .1, holes(u, v, 14, .1)), small = smooth(.7, .1, holes(u, v, 6.4, .5));
  p.z = high + 2.2 * noise(x / 34, y / 17) + .8 * noise(x / 9, y / 6) - 1.25 * large - .42 * small + .1 * noise(x / 1.8, y / 1.7);
  colour(p, CRUMB, HOLE, clamp(.75 * large + .42 * small + .16 * rough(x / 24, y / 12)));
  p.wet = 0; p.soft = 1.1;
}

// ---------------------------------------------------------------- the bottle
const PLASTIC = ink('#F4B01E'), PLASTIC_DARK = ink('#DE8A0C'), PAINT = ink('#C22F22'), WHITE = ink('#FBFAF6');

// It stands on its foot, 306 high, its tip at 0. Half of its thickness at the height y:
function girth(y) {
  if (y < 84) return 4.6 + 13.5 * (Math.max(0, y) / 84) ** 1.25 + 3 * smooth(74, 84, y);
  if (y < 88) return mix(21, 33, smooth(84, 88, y));
  if (y < 112) return mix(33, 30, smooth(108, 112, y));
  if (y < 150) return 30 + 30 * Math.sqrt(1 - (1 - (y - 112) / 38) ** 2);
  if (y < 292) return 60 - 2.6 * Math.sin((y - 150) / 142 * Math.PI) ** 2;
  return 46 + 14 * Math.sqrt(1 - Math.min(1, (y - 292) / 14) ** 2);
}
function bottle(v, y, p, bare) {
  const r = girth(y);
  p.f = Math.min(r - Math.abs(v), y + .8, 306 - y);
  p.z = dome(r * r - v * v);
  if (outside(p)) return;
  const a = Math.asin(clamp(v / r, -1, 1));
  colour(p, PLASTIC, PLASTIC_DARK, clamp(.12 + .8 * Math.abs(a / 1.57) ** 3 + .10 * noise(v / 40, y / 60)));
  p.wet = .8; p.soft = .7;
  if (y > 82 && y < 114) cap(a, y, p); else if (y > 164 && y < 282) (bare ? faded : sticker)(a * r, y, p);
}
function cap(a, y, p) {
  if (y > 88 && y < 108) {
    const rib = Math.cos(a * 22);
    p.z += .9 * rib; p.wet = .5;
    tint(p, PLASTIC_DARK, .25 - .25 * rib);
  }
  if (y < 90 || y > 107) p.dark = .72;
}
function sticker(w, y, p) {
  const d = Math.min(72 - Math.abs(w), y - 168, 278 - y), on = smooth(-.6, .6, d);
  tint(p, PAINT, on); tint(p, WHITE, smooth(2.3, 3.8, d) * smooth(5.9, 4.4, d) * .95);
  p.z += .7 * on; p.wet = mix(.8, .42, on); p.soft = mix(.7, .2, on);
}
const PALE = ink('#FFE08F');
function faded(w, y, p) { // where it belongs
  const d = Math.min(72 - Math.abs(w), y - 168, 278 - y), on = smooth(-.8, .8, d);
  tint(p, PALE, on * .5); tint(p, PLASTIC_DARK, smooth(1.5, .2, Math.abs(d)) * .42);
  p.wet = mix(.8, .5, on);
}

// ---------------------------------------------------------------- his glasses, with thick rims, seen from the front, their middle at 0 0
const RIM = ink('#1C3534'), RIM_LIGHT = ink('#3F7069');
const box = (x, y, a, b, r) => {
  const u = Math.abs(x) - a + r, v = Math.abs(y) - b + r;
  return far(Math.max(u, 0), Math.max(v, 0)) + Math.min(Math.max(u, v), 0) - r;
};
const melt = (a, b, k) => { const h = clamp(.5 + .5 * (b - a) / k); return mix(b, a, h) - k * h * (1 - h); };
function glasses(x, y, p) {
  const u = Math.abs(x), v = y + u * .03;
  const ring = Math.max(box(u - 36.3, v, 31.5 - v * .05, 27, 14), -box(u - 36, v - .5, 23.5 - v * .05, 19, 10));
  const bridge = Math.max(Math.abs(v + 9.5 - u * .12) - 4.6, u - 10), arm = Math.max(Math.abs(v + 11) - 7, 62 - u, u - 74);
  const d = melt(melt(ring, bridge, 5), arm, 4);
  p.f = -d; p.z = 5.4 * Math.sqrt(1 - (1 - clamp(-d / 4.6)) ** 2) - (d > 0 ? 3 : 0);
  if (outside(p)) return;
  colour(p, RIM, RIM_LIGHT, .35 + .35 * noise(x / 22, y / 16));
  p.wet = .95; p.soft = .2;
}

// ---------------------------------------------------------------- a towel around him, from 0 down; v from his middle, R how wide he is
const TERRY = ink('#F4F4F3'), TERRY_DARK = ink('#C9CBD6'), STRIPE = ink('#C8392B');
function towel(v, y, p, R) {
  const r = R + 6 + 1.6 * noise(y / 30, 5) + .03 * y, a = Math.asin(clamp(v / r, -1, 1)), d = y - 6 * Math.cos(a) + 5 - 1.6 * noise(v / 30, 60);
  // one end lies over the other, its corner tucked in above, and there the folds run together
  const tuck = far((v - 24) / 17, (d - 6) / 10);
  p.f = Math.min(r - Math.abs(v), Math.max(d, (1 - tuck) * 9));
  p.z = dome(r * r - v * v) * .96;
  if (outside(p)) return;
  const edge = 26 + d * .16 + 3 * noise(d / 26, 71), over = smooth(-1.4, 1.4, edge - v), under = smooth(20, 0, v - edge) * (1 - over);
  const knot = smooth(1, .35, tuck), pull = Math.atan2(v - 24, d + 26), hem = smooth(3, 0, Math.abs(d - 13)) * (1 - knot);
  const wide = 3.2 * Math.sin(a * 6.5 + 1.5 * noise(d / 70, 9)) * smooth(10, 80, d);
  const folds = wide + 3.4 * noise(pull * 5.2, d / 120 + 2) * smooth(4, 40, d) + 1.2 * noise(pull * 12, d / 90 + 7);
  const loops = .34 * noise(v / 1.15, y / 1.15) + .22 * noise(v / 2.4, y / 2.4);
  p.z += 4 * Math.sqrt(clamp(d / 5)) + 4.5 * over + 7 * knot + folds + loops - 1.5 * hem;
  colour(p, TERRY, TERRY_DARK, clamp(.05 + .14 * noise(v / 1.3 + 9, y / 1.3) - folds * .035 + .9 * smooth(.8, 1.5, Math.abs(a))));
  tint(p, STRIPE, Math.max(smooth(6, 5, Math.abs(d - 31)), smooth(2.2, 1.2, Math.abs(d - 42))) * (1 - knot) * .92);
  p.dark = (1 - .5 * under) * (1 - .4 * smooth(.9, 1.15, tuck) * smooth(1.6, 1.15, tuck)); p.soft = .45;
}

// ---------------------------------------------------------------- an enamelled strip w x h, hit at two corners: there the white ground and the iron show
const ENAMEL = ink('#2F469E'), ENAMEL_DARK = ink('#22357A'), IRON = ink('#2B2321'), RUST = ink('#8A4B28'), GROUND = ink('#E4E8EF');
function enamel(x, y, p, w, h) {
  const d = -box(x - w / 2, y - h / 2, w / 2, h / 2, 5), slant = x + y * .9;
  const chip = (cx, cy, r) => Math.abs(x - cx) > 20 ? -20 : r + 1.8 * noise(x / 5, y / 4.6 + cx) + 1.1 * noise(x / 2.1, y / 2.2) - far(x - cx, (y - cy) * 1.15);
  const off = Math.max(chip(0, h, 9), chip(w - 1, 0, 6.5)), shine = smooth(26, 0, Math.abs(slant - 210)) + smooth(9, 0, Math.abs(slant - 252)) + smooth(34, 0, Math.abs(slant - 668)) * .8;
  p.f = d; p.z = 3.4 * Math.sqrt(1 - (1 - clamp(d / 5)) ** 2) + .3 * noise(x / 46, y / 14) - 1.5 * smooth(-.4, .9, off);
  colour(p, ENAMEL, ENAMEL_DARK, clamp(.55 - d / 9) + .08 * noise(x / 30, y / 18));
  tint(p, WHITE, .085 * shine * smooth(2, 5, d));
  if (off > -2) { tint(p, GROUND, smooth(-1.5, -.9, off)); tint(p, IRON, smooth(.0, .6, off)); tint(p, RUST, smooth(.0, 1.2, off) * clamp(.45 + .8 * noise(x / 2.6, y / 2.6))); }
  p.wet = .62 * smooth(0, -1, off); p.soft = .15;
}

// ================================================================ Mustard
// A line that grows, thick and wet, on whatever lies below it.
const YELLOW = ink('#F2A61A'), YELLOW_DARK = ink('#DB860C'), YELLOW_LIGHT = ink('#FFD054');

class Mustard {
  // below(x, y): how high the thing is on which it lies
  constructor(w, h, below) {
    this.canvas = blank(w, h);
    this.g = this.canvas.getContext('2d');
    this.w = this.canvas.width; this.h = this.canvas.height;
    this.z = new Float32Array(this.w * this.h);
    this.below = new Float32Array(this.w * this.h);
    if (below) for (let j = 0, i = 0; j < this.h; j++) for (let k = 0; k < this.w; k++, i++) this.below[i] = below((k + .5) / S, (j + .5) / S);
  }
  // One drop, half as thick as r. Many of them, close together, are the line. lift: how much it is raised by what it crosses.
  drop(x, y, r, lift = 0) {
    const { w, h, z } = this, R = r * S, X = x * S - .5, Y = y * S - .5;
    const x0 = Math.max(0, Math.floor(X - R)), x1 = Math.min(w - 1, Math.ceil(X + R)), y0 = Math.max(0, Math.floor(Y - R)), y1 = Math.min(h - 1, Math.ceil(Y + R));
    for (let j = y0; j <= y1; j++) for (let k = x0; k <= x1; k++) {
      const s = R * R - (k - X) * (k - X) - (j - Y) * (j - Y);
      if (s <= 0) continue;
      const t = Math.sqrt(s) / S * .86 + lift * Math.min(1, s / R / 5), i = j * w + k;
      if (t > z[i]) z[i] = t;
    }
    const b = this.fresh;
    this.fresh = b ? [Math.min(b[0], x0), Math.min(b[1], y0), Math.max(b[2], x1), Math.max(b[3], y1)] : [x0, y0, x1, y1];
  }
  clear() { this.z.fill(0); this.g.clearRect(0, 0, this.w, this.h); this.fresh = null; }
  // Paints what has come since the last time, and its shadow around it.
  paint() {
    if (!this.fresh) return;
    const { w, h } = this, [a, b, c, d] = this.fresh, m = Math.ceil(11 * S);
    const x0 = Math.max(1, a - m), y0 = Math.max(1, b - m), x1 = Math.min(w - 2, c + m), y1 = Math.min(h - 2, d + m);
    this.fresh = null;
    if (x1 <= x0 || y1 <= y0) return;
    const image = this.g.createImageData(x1 - x0 + 1, y1 - y0 + 1);
    for (let j = y0, o = 0; j <= y1; j++) for (let k = x0; k <= x1; k++, o += 4) this.see(j * w + k, image.data, o);
    this.g.putImageData(image, x0, y0);
  }
  // The point i, into out at o.
  see(i, out, o) {
    const { w, z, below } = this, t = z[i], cover = clamp(t * S / 2.2);
    const long = z[i - Math.round(5 * S) * w - Math.round(3 * S)] || 0, short = z[i - Math.round(2.5 * S) * w - Math.round(1.5 * S)] || 0;
    const shade = clamp((Math.max(long, short * .9) - t) / 7) * .42;
    if (cover <= 0) {
      if (shade > 0) { out[o] = 60; out[o + 1] = 12; out[o + 2] = 2; out[o + 3] = shade * 255; }
      return;
    }
    const gx = (z[i - 1] - z[i + 1] + (below[i - 1] - below[i + 1]) * .8) * S / 2, gy = (z[i - w] - z[i + w] + (below[i - w] - below[i + w]) * .8) * S / 2;
    const nz = 1 / Math.sqrt(gx * gx + gy * gy + 1), thin = clamp(1 - t / 5) * .35, deep = clamp(gy * nz * .9);
    const red = mix(mix(YELLOW[0], YELLOW_LIGHT[0], thin), YELLOW_DARK[0], deep), green = mix(mix(YELLOW[1], YELLOW_LIGHT[1], thin), YELLOW_DARK[1], deep);
    light(gx * nz, gy * nz, nz, red, green, mix(YELLOW[2], YELLOW_DARK[2], deep), .84, 1 - thin * clamp(gy + .5), .6, .16);
    out[o] = shown(lit[0]); out[o + 1] = shown(lit[1]); out[o + 2] = shown(lit[2]); out[o + 3] = 255 * (cover + shade * (1 - cover));
  }
}

// A smooth line through the knots, as points one pixel apart: x, y and how thick it is there.
function along(knots, thick) {
  const all = [knots[0], ...knots, knots.at(-1)], line = [knots[0]];
  for (let i = 1; i < all.length - 2; i++) {
    const [a, b, c, d] = all.slice(i - 1, i + 3), n = Math.ceil(far(c[0] - b[0], c[1] - b[1]) * 2);
    const between = (m, t) => .5 * (2 * b[m] + (c[m] - a[m]) * t + (2 * a[m] - 5 * b[m] + 4 * c[m] - d[m]) * t * t + (3 * b[m] - a[m] - 3 * c[m] + d[m]) * t ** 3);
    for (let j = 1; j <= n; j++) {
      const p = [between(0, j / n), between(1, j / n)], last = line.at(-1);
      if (far(p[0] - last[0], p[1] - last[1]) >= 1) line.push(p);
    }
  }
  return line.map(([x, y], i) => [x, y, thick(i)]);
}
// The way of a hand along a sausage: to and fro, and never twice the same.
function zigzag(x0, x1, y, seed) {
  const r = dice(seed), knots = [[x0 - 1, y + 9], [x0 + 3, y - 4]];
  let drift = 0;
  for (let x = x0 + 13, side = -1; x < x1 - 10; x += 23 + (r() - .5) * 8, side = -side) {
    drift = drift * .6 + (r() - .5) * 6;
    const at = y + drift + side * (25.5 + (r() - .5) * 8), wide = 3.2 + r() * 2.4;
    knots.push([x - wide, at - side * (1.5 + 3 * r())], [x + wide, at - side * (1 + 2 * r())]);
  }
  return along([...knots, [x1, y + 2]], (i) => 7.9 + noise(i / 37, 8) + .8 * noise(i / 12, 3));
}

// ---------------------------------------------------------------- the last word, in one line and with one hand
const WORDS = {
  Ready: 'M44 132C46 104 52 66 62 34C66 20 86 12 106 14C134 17 142 44 122 62C108 75 84 80 62 80C84 80 96 96 108 116C118 132 132 138 146 126C160 113 178 104 180 88C181 74 160 72 152 90C142 112 152 136 174 135C190 134 202 122 212 108C222 92 240 76 262 80C268 81 271 85 272 88C258 74 232 84 224 104C215 126 228 138 242 134C258 129 268 108 273 86C268 108 264 134 280 135C294 135 306 118 316 104C326 88 344 76 362 82C344 74 324 88 319 108C315 128 326 138 341 134C362 127 378 80 390 22C382 66 366 130 384 135C398 138 410 120 418 82C412 104 410 132 428 134C446 134 458 110 464 82C460 112 454 168 430 178C412 184 410 164 428 152C456 134 486 130 522 116',
  Saved: 'M122 42C120 22 98 10 78 17C54 26 54 50 80 65C108 80 124 98 112 118C100 138 64 141 47 123C38 112 46 101 61 105C86 111 104 137 132 128C146 123 156 114 164 104C174 92 192 76 214 80C220 81 223 85 224 88C210 74 184 84 176 104C167 126 180 138 194 134C210 129 220 108 225 86C220 108 216 134 232 135C246 135 258 118 268 104C276 91 284 82 291 82C300 82 301 96 304 110C307 126 310 135 316 135C326 135 338 108 341 84C343 96 352 104 366 102C380 100 388 97 389 87C388 73 368 72 360 90C350 112 360 136 382 135C398 134 410 122 420 108C430 88 448 76 466 82C448 74 428 88 423 108C419 128 430 138 445 134C466 127 482 80 494 22C486 66 470 130 488 135C504 138 532 128 580 102',
  Back: 'M46 132C48 104 54 66 64 34C68 20 88 12 106 14C132 17 138 44 120 60C106 72 84 78 66 80C58 82 54 96 52 112C50 128 62 137 84 137C112 137 136 124 136 104C136 94 131 86 124 85C116 84 119 97 134 97C144 97 150 95 158 91C168 87 194 72 210 80C216 81 219 85 220 88C206 74 180 84 172 104C163 126 176 138 190 134C206 129 216 108 221 86C216 108 212 134 228 135C242 135 254 118 264 104C274 88 292 76 306 82C313 85 314 92 310 95C308 80 286 78 276 98C266 120 278 137 296 135C312 134 324 122 334 108C350 88 370 56 380 22C372 60 360 104 356 134C360 110 372 86 390 84C408 83 408 100 392 104C382 107 374 107 368 107C384 107 386 134 404 136C426 138 454 126 494 102',
};
// The points of it: x, y, how thick it is there, and how much it is raised where it crosses itself. A hand is slower and so the line thicker in the
// turns, and at the end it is flicked off.
function written(path, size) {
  const p = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  p.setAttribute('d', path);
  const n = Math.floor(p.getTotalLength() * size), at = Array.from({ length: n + 1 }, (_, i) => { const q = p.getPointAtLength(i / size); return [q.x * size, q.y * size]; });
  const way = at.map((_, i) => { const a = at[Math.max(0, i - 4)], b = at[Math.min(n, i + 4)]; return Math.atan2(b[1] - a[1], b[0] - a[0]); });
  const turn = even(even(way.map((_, i) => Math.abs(Math.sin((way[Math.min(n, i + 8)] - way[Math.max(0, i - 8)]) / 2))), 12), 12);
  const thick = turn.map((t, i) => (7 + 1.5 * t + .45 * noise(i / 31, 2) + .3 * noise(i / 13, 9) + 1.6 * Math.exp(-i / 7)) * (1 - .66 * clamp((i - n + 52) / 52) ** 2));
  const lift = even(at.map((_, i) => climbs(at, way, i, thick[i])), 8);
  return at.map(([x, y], i) => [x, y, thick[i], lift[i]]);
}
// Each number becomes the middle of those around it.
const even = (list, wide) => list.map((_, i) => { let sum = 0; for (let k = i - wide; k <= i + wide; k++) sum += list[clamp(k, 0, list.length - 1)]; return sum / (2 * wide + 1); });
// What the point i of a line has to climb over: an older part of it, the more the less that runs in the same direction.
function climbs(at, way, i, r) {
  let most = 0;
  for (let k = 0; k < i - 30; k += 2) {
    const dx = at[k][0] - at[i][0], dy = at[k][1] - at[i][1], d = dx * dx + dy * dy;
    if (d < r * r) most = Math.max(most, Math.sqrt(r * r - d) * Math.sin(way[i] - way[k]) ** 2);
  }
  return .8 * most;
}

// ================================================================ What lies on the table
const $ = (id) => document.getElementById(id);
const lay = (home, thing, x, y) => { thing.style.left = x + 'px'; thing.style.top = y + 'px'; home.append(thing); return thing; };
const part = (home, className) => { const d = document.createElement('div'); d.className = className; home.append(d); return d; };
// Where a thing is that stands out over the sheet, in boxes [x, y, w, h] of its own: only there the window takes a click.
function reaches(home, ...boxes) {
  for (const [x, y, w, h] of boxes) { const box = lay(home, part(home, 'hull'), x, y); box.style.width = w + 'px'; box.style.height = h + 'px'; }
}
const FALL = { blur: 13, x: 8, y: 13, dark: .40 }, CLOSE = { blur: 3, x: 2, y: 4, dark: .38 }, STAND = { blur: 12, x: 9, y: 10, dark: .33 }; // shadows

// ---- the boxes on the slips, each with a tick of the pen in it, and the round ones, with a dot of the pen
function forThePen(selector, size, printed, pen) {
  for (const svg of document.querySelectorAll(selector)) {
    svg.setAttribute('width', size); svg.setAttribute('height', size);
    svg.innerHTML = `<g class="printed">${printed}</g><path class="pen" pathLength="1" d="${pen}"/>`;
  }
}
forThePen('.box', 14, '<rect width="14" height="14"/>', 'M1 6.500C3 8.500 4.500 10 5.500 12.500C9 5 13 -1 20 -5.500');
forThePen('.mark', 16, '<circle cx="8" cy="8" r="7.500"/>', 'M8.100 5.300C6.500 5.200 5.200 6.500 5.300 8.100C5.300 9.600 6.500 10.800 8 10.700C9.600 10.800 10.800 9.500 10.700 8C10.800 6.500 9.700 5.300 8.100 5.300Z');

// ---------------------------------------------------------------- the sheet: torn off a roll
const SHEET = { left: 56, top: 96, right: 944, bottom: 690 };
function sheetOfPaper() {
  const { left, top, right, bottom } = SHEET, canvas = blank(1000, 700), g = canvas.getContext('2d');
  const teeth = 'l4 -3.4l4 3.4'.repeat(111), back = 'l-4 -3.4l-4 3.4'.repeat(111), edge = new Path2D(`M${left} ${top}${teeth}V${bottom}${back}Z`);
  g.scale(S, S);
  g.fillStyle = '#fcfbf7';
  g.shadowColor = '#160b0657';
  for (const [x, y, blur] of [[3, 4, 10], [1, 2, 3]]) { g.shadowOffsetX = x * S; g.shadowOffsetY = y * S; g.shadowBlur = blur * S; g.fill(edge); }
  g.shadowColor = '#0000';
  g.globalCompositeOperation = 'source-atop';
  g.globalAlpha = .13;
  g.drawImage(printed(), 0, 0, 1000, 700);
  later.push(crumpled(g));
  return canvas;
}

// The three things that the game is called after. fill: a surface; red, white: lines, each with its width.
const PRINTS = {
  hotdog: { fill: 'M-9.5 -9.5h19a9.5 9.5 0 0 1 0 19h-19a9.5 9.5 0 0 1 0 -19zM-19.4 -3.6h38.8a3.6 3.6 0 0 1 0 7.2h-38.8a3.6 3.6 0 0 1 0 -7.2z', red: [],
    white: [['M-19.4 -3.6h38.8a3.6 3.6 0 0 1 0 7.2h-38.8a3.6 3.6 0 0 1 0 -7.2z', 1.6], ['M-17 1.6q3 -5 6 0t6 0t6 0t6 0t6 0t5 0', 1.5]] },
  horseshoe: { fill: '', red: [['M-9 -12C-17 5 -8 13 0 13S17 5 9 -12', 7.5]], white: [['M-10.6 -7l-.3 1M-12 1v1M-6.5 10l.8 .6M10.6 -7l.3 1M12 1v1M6.5 10l-.8 .6', 2]] },
  grenade: { fill: 'M-10.5 4a10.5 13 0 0 0 21 0a10.5 13 0 0 0 -21 0zM-4.5 -8.500h9v-5h-9z', red: [['M4 -12c7 0 10 4 11 13', 2.6], ['M-14.5 -13a4.500 4.500 0 0 0 9 0a4.500 4.500 0 0 0 -9 0', 2]], white: [['M-9.5 1h19M-9.8 7h19.6', 1.7]] },
};
function stamp(g, { fill, red, white }, x, y, turn) {
  g.save(); g.translate(x, y); g.rotate(turn * Math.PI / 180);
  g.fill(new Path2D(fill), 'nonzero');
  for (const [lines, colour] of [[red, '#cf3a2b'], [white, '#fff']]) for (const [d, width] of lines) { g.strokeStyle = colour; g.lineWidth = width; g.lineCap = colour === '#fff' ? 'round' : 'butt'; g.stroke(new Path2D(d)); }
  g.restore();
}
// They get faint where something has to be read: at the bottom, and behind the name.
function printed() {
  const canvas = blank(1000, 700), g = canvas.getContext('2d'), { hotdog, horseshoe, grenade } = PRINTS;
  g.scale(S, S); g.fillStyle = '#cf3a2b';
  g.save(); g.rotate(-8 * Math.PI / 180);
  for (let y = 0; y < 1000; y += 132) for (let x = -148; x < 1036; x += 148) {
    stamp(g, hotdog, x + 30, y + 72, -32); stamp(g, grenade, x + 104, y + 72, 18); stamp(g, hotdog, x + 30, y + 138, 24); stamp(g, horseshoe, x + 104, y + 138, 14);
  }
  g.restore();
  const down = g.createLinearGradient(0, 0, 0, 700), name = g.createRadialGradient(0, 0, 0, 0, 0, 1);
  down.addColorStop(.74, '#000'); down.addColorStop(.80, '#0004');
  name.addColorStop(.4, '#000d'); name.addColorStop(1, '#0000');
  g.globalCompositeOperation = 'destination-in'; g.fillStyle = down; g.fillRect(0, 0, 1000, 700);
  g.globalCompositeOperation = 'destination-out'; g.fillStyle = name; g.translate(170, 122); g.scale(150, 34); g.fillRect(-1, -1, 2, 2);
  return canvas;
}
// It has been crumpled and smoothed out again: many flat pieces, each a little inclined, with folds between them.
function* crumpled(g) {
  const w = 296, h = 198, small = document.createElement('canvas'), wide = SHEET.right - SHEET.left;
  small.width = w; small.height = h;
  const s = small.getContext('2d'), image = s.createImageData(w, h);
  for (let j = 0, i = 0; j < h; j++) {
    for (let k = 0; k < w; k++, i += 4) {
      const x = k * 1.5 + 7 * noise(k / 27, j / 27), y = j * 1.5 + 7 * noise(k / 27 + 9, j / 27);
      image.data.set([92, 70, 60, 255 * clamp(.030 * pieces(x, y, 66) + .020 * pieces(x + 99, y, 27))], i);
    }
    if (j % 8 === 7) yield;
  }
  s.putImageData(image, 0, 0);
  g.globalAlpha = 1;
  g.drawImage(small, SHEET.left, SHEET.top - 4, wide, wide * h / w);
}
function pieces(x, y, size) {
  const i = Math.floor(x / size), j = Math.floor(y / size);
  let one = 9, two = 9, who = 0;
  for (let b = j - 1; b <= j + 1; b++) for (let a = i - 1; a <= i + 1; a++) {
    const n = (a & 255) + ((b & 255) << 8), d = far(x / size - a - .5 - .48 * grid[n], y / size - b - .5 - .48 * grid[n ^ 21845]);
    if (d < one) { two = one; one = d; who = n; } else if (d < two) two = d;
  }
  return .5 + .5 * grid[who ^ 777] + .9 * smooth(.09, 0, two - one) * Math.abs(grid[who ^ 55]);
}
lay($('sheet'), sheetOfPaper(), -56, -92);
reaches($('sheet'), [0, 0, 888, 600]);

// ---------------------------------------------------------------- the bun in two halves, a foot long; he lies in it with his middle at the height AXIS
const FROM = 34, TO = 884, AXIS = 117, X = (inch) => FROM + (TO - FROM) * inch / 12, dog = $('dog');
// The half behind is seen from inside: crust, the toasted edge, then the soft part down into the fold.
const crust = loaf({ x0: FROM + 2, x1: TO - 3, y0: 6, y1: 172, top: 56, foot: 60, end: 84, high: 42, seed: 2, browned: (up) => 1.05 - Math.abs(up - 34) / 44 });
const cut = perColumn((x) => 58 + 2.4 * noise(x / 60, 40) + 1.2 * noise(x / 17, 41) + .6 * noise(x / 5, 44));
function seeBehind(x, y, p) {
  if (y > 132 && x > 150 && x < 780) { p.f = -9; p.z = 0; return; } // there the other half is always before it
  crust(x, y, p);
  if (outside(p)) return;
  const d = y - cut(x);
  if (d <= 0) { p.z -= 4 * smooth(-9, 0, d); tint(p, CRUST_DARK, smooth(-9, 0, d) * .5); return; }
  const deep = clamp(d / 95);
  crumb(x, y, p, p.z - 3 - 26 * deep);
  tint(p, TOAST, smooth(7, 0, d) * .75); tint(p, TOAST, smooth(.45, 1.1, deep) * .4);
  p.dark = mix(1, .4, smooth(.25, 1, deep));
}
const seeBefore = loaf({ x0: FROM, x1: TO, y0: 8, y1: 106, top: 36, foot: 64, end: 78, high: 46, seed: 31, browned: (up) => 1.10 - Math.abs(up - 24) / 70 });
const behind = sketched(1000, 175, seeBehind), before = sketched(1000, 130, seeBefore);
lay($('upper'), shadow(1000, 175, [[behind, 0, 0]], FALL), -60, -60); lay($('upper'), behind, 0, 0);
reaches($('upper'), [44, 14, 30, 130], [36, 34, 20, 90]);
$('lower').prepend(lay($('lower'), shadow(1000, 130, [[before, 0, 0]], FALL), -60, 82), lay($('lower'), shadow(1000, 130, [[before, 0, 0]], CLOSE), -60, 82));

// ---------------------------------------------------------------- the ruler, and over it the same marks in yellow, of which as much is shown as is done
const plate = sketched(890, 36, (x, y, p) => enamel(x, y, p, 890, 36));
function marks(colour) {
  const canvas = blank(890, 36), g = canvas.getContext('2d');
  g.scale(S, S); g.fillStyle = colour; g.font = '700 20px Bahnschrift, "Segoe UI"';
  for (let i = 0; i <= 96; i++) {
    const x = X(i / 8) - 14, inch = i % 8 === 0;
    g.fillRect(x - (inch ? 1 : .55), 2, inch ? 2 : 1.1, inch ? 17 : i % 4 === 0 ? 12 : i % 2 === 0 ? 9 : 6);
    if (inch) { g.textAlign = i === 96 ? 'right' : 'left'; g.fillText(i / 8, x + (i === 96 ? -5 : 5), 30); }
  }
  return canvas;
}
lay($('ruler'), shadow(890, 36, [[plate, 0, 0]], { blur: 4, x: 2, y: 4, dark: .4 }), -60, -60);
$('ruler').append(plate, marks('#f7f8fb'), marks('#ffc53a'));
$('ruler').lastChild.id = 'inches';
reaches($('ruler'), [0, 0, 60, 36]);
lay($('lower'), before, 0, 142);
reaches($('lower'), [44, 156, 30, 80], [35, 172, 20, 50]);

// ---------------------------------------------------------------- the bottle: standing on the first page; and in a hand: standing, lying with its tip to the left, or pouring. Each with its label and without
const TILT = 13 * Math.PI / 180, SMALL = .9;
const standing = sketched(140, 310, (x, y, p) => bottle(x - 70, y - 2, p)), naked = sketched(140, 310, (x, y, p) => bottle(x - 70, y - 2, p, true));
// Where the label belongs four corners are marked, on every look of it.
const fourCorners = (...matrix) => `<svg class="marks" width="140" height="310"><path transform="matrix(${matrix})" d="M20 184v-9q0-2 2-2h11M120 184v-9q0-2-2-2h-11M20 266v9q0 2 2 2h11M120 266v9q0 2-2 2h-11"/></svg>`;
const HULL = [[-5, 0, 10, 24], [-10, 24, 20, 26], [-14, 50, 28, 36], [-33, 86, 66, 28], [-60, 114, 120, 60], [-60, 174, 120, 66], [-60, 240, 120, 66]]; // of the bottle, its tip at 0 0
{
  const home = $('stand').firstElementChild;
  home.prepend(lay(home, shadow(140, 310, [[standing, 0, 0]], STAND), -60, -60), home.firstElementChild, lay(home, naked, 0, 0), lay(home, standing, 0, 0));
  naked.className = 'bare'; standing.className = 'labelled';
  home.insertAdjacentHTML('beforeend', fourCorners(1, 0, 0, 1, 0, 0) + '<span></span>');
  reaches(home, ...HULL.map(([x, y, w, h]) => [x + 70, y + 2, w, h]));
}

// One look of the bottle in the hand. turn: where its foot is, seen from its tip, in degrees (0: to the right, 90: below); size: how large it is painted.
function face(className, turn, size, canvas, bare, where, x, y, shadows, hull) {
  const home = part($('hand'), className);
  for (const s of shadows) lay(home, shadow(parseFloat(canvas.style.width), parseFloat(canvas.style.height), [[canvas, 0, 0]], s), x - 60, y - 60);
  lay(home, canvas, x, y).className = 'labelled'; lay(home, bare, x, y).className = 'bare';
  home.insertAdjacentHTML('beforeend', fourCorners(...where) + '<span></span>');
  reaches(home, ...hull);
  return { home, turn, size };
}
const copy = (canvas, w, h) => { const c = blank(w, h); c.getContext('2d').drawImage(canvas, 0, 0, c.width, c.height); return c; };
const stands = lazily(function* () { return face('stands', 90, 1, copy(standing, 140, 310), copy(naked, 140, 310), [1, 0, 0, 1, -70, -2], -70, -2, [STAND], HULL); });
const pours = lazily(function* () {
  const [canvas, bare] = [0, 1].map(() => blank(170, 296, Math.max(S, 2))), cos = Math.cos(TILT) / SMALL, sin = Math.sin(TILT) / SMALL, c = Math.cos(TILT) * SMALL, s = Math.sin(TILT) * SMALL;
  for (const one of [canvas, bare]) yield* painting(one, (x, y, p) => { const u = x - 36, v = y - 292; bottle(u * cos + v * sin, u * sin - v * cos, p, one === bare); p.z *= SMALL; }, Math.max(S, 2));
  // Its boxes stand upright while it leans: so each is as wide as the piece of it that it is for.
  const boxes = HULL.map(([, y, w, h]) => {
    const middle = (y + h / 2) * SMALL, wide = (w * .94 + h * .12) * SMALL, high = h * SMALL * 1.12;
    return [middle * Math.sin(TILT) - wide / 2, -middle * Math.cos(TILT) - high / 2, wide, high];
  });
  return face('pours', -77, SMALL, canvas, bare, [c, s, s, -c, -70 * c - 2 * s, 2 * c - 70 * s], -36, -292, [{ blur: 10, x: 14, y: 26, dark: .26 }], boxes);
});
const lies = lazily(function* () {
  const [canvas, bare] = [0, 1].map(() => blank(300, 130, Math.max(S, 2)));
  for (const c of [canvas, bare]) yield* painting(c, (x, y, p) => { bottle((y - 65) / SMALL, (x - 8) / SMALL, p, c === bare); p.z *= SMALL; }, Math.max(S, 2));
  return face('lies', 0, SMALL, canvas, bare, [0, SMALL, SMALL, 0, -2 * SMALL, -70 * SMALL], -8, -65, [CLOSE, { blur: 11, x: 7, y: 12, dark: .3 }], HULL.map(([x, y, w, h]) => [y * SMALL, x * SMALL, h * SMALL, w * SMALL]));
});

// ---------------------------------------------------------------- he, standing beside it with a towel around him
const [bare, cloth] = $('guy').firstElementChild.children, him = $('him');
function eyes(home) {
  const f = part(home, 'face');
  f.innerHTML = '<div class="eye"><i class="ball"></i><i class="pupil"></i><i class="lid"></i><i class="lid low"></i></div>'.repeat(2);
}
eyes(him);
// He comes when the window is there already.
function wakeHim() {
  const body = sketched(180, 360, (x, y, p) => sausage(y - 2, x - 90, p, 900, 66, 2));
  lay(bare, shadow(180, 360, [[body, 0, 0]], STAND), -60, -60); lay(bare, body, 0, 0);
  lay(cloth, sketched(180, 236, (x, y, p) => towel(x - 90, y - 14, p, 66)), 0, 190);
  eyes(bare);
  lay(bare, sketched(150, 70, (x, y, p) => glasses(x - 75, y - 35, p)), 15, 49);
  reaches(bare, [52, 2, 76, 14], [36, 16, 108, 20], [24, 36, 132, 30]);
}

// ---------------------------------------------------------------- and lying in it
const middle = (x) => 2.2 * Math.sin(x / 170 + .6) + 1.1 * Math.sin(x / 71); // nobody is quite straight
function seeLying(x, y, p) {
  const a = sausage(x - 6, y - 55 - middle(x), p, 988, 49);
  if (outside(p)) return;
  p.dark = 1 - .55 * smooth(.25, .95, a) * smooth(FROM - 6, FROM + 40, x) * smooth(TO + 14, TO - 30, x);
  p.wet *= mix(.45, 1, smooth(14, 80, x));
}
// He reaches as far as the window, and beyond it nothing can be drawn: before that his shadow has to be gone.
function fadeAtTheEnds(canvas) {
  const g = canvas.getContext('2d'), fade = g.createLinearGradient(MARGIN, 0, MARGIN + 1000, 0);
  for (const [at, alpha] of [[0, 0], [.014, 1], [.972, 1], [.998, 0]]) fade.addColorStop(at, `rgb(0 0 0 / ${alpha})`);
  g.globalCompositeOperation = 'destination-in'; g.fillStyle = fade; g.fillRect(0, 0, 1000 + 2 * MARGIN, 400);
  return canvas;
}
const lying = lazily(function* () {
  const canvas = blank(1000, 110), rims = blank(56, 116);
  yield* painting(canvas, seeLying);
  yield* painting(rims, (x, y, p) => { glasses((y - 58) / .742, (28 - x) / .742, p); p.z *= .742; });
  him.prepend(lay(him, fadeAtTheEnds(shadow(1000, 110, [[canvas, 0, 0]], FALL)), -60, AXIS - 115), lay(him, canvas, 0, AXIS - 55));
  lay(him, rims, 903, AXIS - 58);
  reaches(him, [6, 88, 16, 58], [22, 74, 40, 86], [936, 68, 28, 98], [964, 76, 16, 82], [980, 92, 14, 50]);
  return canvas;
});

// ---------------------------------------------------------------- the mustard on him, and the word on the sheet
const way = zigzag(46, 868, 61, 5), SWELL = 44;
const mustard = lazily(function* () {
  const m = new Mustard(1000, 130, (x, y) => Math.sqrt(Math.max(0, 49 ** 2 - (y - 67 - middle(x)) ** 2)));
  lay($('lower'), m.canvas, 0, 50);
  return m;
});
let drawn = 0; // so many points of the way are covered
// How thick the line is so many points behind the bottle: as thin as its mouth when it comes out, and then it swells and spreads, without a step.
const swollen = (behind) => .44 + .56 * smooth(0, SWELL, behind);
// Goes on along the way, to so many inches. whole: no more comes for now, and what has come lies there in full.
function squeeze(inches, whole) {
  const to = Math.round(clamp(inches / 12) * (way.length - 1));
  if (to === drawn && !whole || !to && !drawn) return;
  const m = mustard();
  if (to < drawn) { m.clear(); drawn = 0; }
  if (!to) return; // not even a drop
  // A point only ever becomes thicker, so it is enough to go over the last ones again.
  for (let i = Math.max(0, drawn - SWELL); i <= to; i++) {
    const [x, y, r] = way[i];
    m.drop(x, y, r * (whole ? 1 : swollen(to - i)));
  }
  drawn = to;
  m.paint();
}

const PAGE = { x: 62, y: 97, size: .82 }; // where the word stands on the sheet, and how large
const word = lazily(function* () { const m = new Mustard(560, 180); lay($('word'), m.canvas, PAGE.x, PAGE.y); return m; });
const letters = {}, line = (name) => letters[name] ??= written(WORDS[name], PAGE.size);
let inked = 0;
function write(name, to) {
  const m = word(), l = line(name);
  for (; inked < to; inked++) m.drop(...l[inked]);
  m.paint();
}

// ================================================================ What moves
// The window always moves, also when Windows' own animations are off. Whoever doesn't want that stops it under "More", and the program keeps that for the next time.
// Calm, nothing moves on its own, and the picture only follows the progress.
const root = document.documentElement.classList;
function calm(on) {
  root.toggle('calm', on);
  const [what, more] = $('motion').children;
  what.textContent = on ? 'Play the animations' : 'Stop the animations';
  more.textContent = on ? 'They are stopped.' : 'Then nothing in this window moves by itself.';
}
calm(false);
const quiet = () => root.contains('calm') || document.hidden; // what there is to see is there at once

const SOFT = 'cubic-bezier(.2,.8,.3,1)', AWAY = 'cubic-bezier(.6,0,.9,.4)';
const rest = (ms) => new Promise((r) => { quiet() ? r() : setTimeout(r, ms); });
const move = (thing, steps, ms, more) => quiet() ? Promise.resolve() : thing.animate(steps, { duration: ms, ...more }).finished.catch(() => {});
// Sends something away, and it stays there. What comes back calls it back.
async function send(thing, steps, ms, more) {
  const back = quiet() ? null : thing.animate(steps, { duration: ms, easing: AWAY, fill: 'forwards', ...more });
  await back?.finished.catch(() => {});
  return () => back?.cancel();
}
// Calls draw with 0 to 1 over so many milliseconds.
const underWay = new Set();
const over = (ms, draw) => new Promise((done) => {
  const end = () => { underWay.delete(end); draw(1); done(); };
  if (quiet()) return end();
  const from = performance.now(), step = () => {
    const t = (performance.now() - from) / ms;
    if (!underWay.has(end)) return;
    if (t >= 1) end(); else { draw(t); requestAnimationFrame(step); }
  };
  underWay.add(end);
  step();
});
// When nobody can see it any more, whatever moves is at its end at once.
function settle() {
  for (const end of underWay) end();
  for (const a of document.getAnimations()) if (a.effect.getComputedTiming().endTime < Infinity) a.finish();
}

// ---------------------------------------------------------------- his eyes
const mood = (m) => { $('guy').dataset.mood = him.dataset.mood = m; };
let gaze = [500, 330];
// They look at a point of the page. The face of the one who lies is turned by a quarter. And he leans a little that way.
function watch(x, y) {
  gaze = [x, y];
  for (const p of document.querySelectorAll('.pupil')) {
    const r = p.parentNode.getBoundingClientRect();
    if (!r.width) continue;
    const dx = x - r.left - r.width / 2, dy = y - r.top - r.height / 2, d = far(dx, dy) || 1, k = 8.5 * Math.min(1, d / 130) / d;
    p.style.transform = him.contains(p) ? `translate(${dy * k}px, ${-dx * k * .7}px)` : `translate(${dx * k}px, ${dy * k * .7}px)`;
  }
  $('guy').firstElementChild.style.rotate = quiet() ? '' : `${clamp((x - 790) / 700, -1, 1) * 2.4}deg`;
}

// What he does when nobody asks him for anything: single movements, and between them nothing at all. After a while he falls asleep.
const DOZES = 45000;
let stirred = 0; // when somebody has moved the pointer the last time, or something has happened
const stir = () => { stirred = performance.now(); root.remove('dozes'); };
const around = [[500, 640], [250, 300], [600, 220], [990, 90], [500, 330]];
function live() {
  setTimeout(live, 2400 + Math.random() * 3600);
  if (quiet() || root.contains('away') || root.contains('dozes')) return;
  const idle = performance.now() - stirred;
  if (!red.on && !red.off && !red.still && idle > 5000 && Math.random() < .4) lift(atEase(), 700, .8);
  if (flow.on || idle < 5000 || Math.random() < .5) blink();
  else if (idle > DOZES) root.add('dozes');
  else if (Math.random() < .3) stretch();
  else watch(...around[Math.floor(Math.random() * around.length)]);
}
function blink() { root.add('blinks'); setTimeout(() => root.remove('blinks'), 120); }
const stretch = () => move(bare, [{}, { transform: 'scale(1.012, .985)', offset: .3 }, { transform: 'scale(.99, 1.02)', offset: .62 }, {}], 1100, { easing: 'ease-in-out' });

// ---------------------------------------------------------------- the bottle in a hand
const hand = $('hand'), stand = $('stand'), standsAt = () => ({ x: 606, y: stand.classList.contains('high') ? 46 : 82, turn: 90, size: 1 }); // on the first page
let held = null; // where it is: x and y of its tip, turn and size as in face()
// There are three looks of it, each with the light from above; the nearest one is taken.
function place(at) {
  const look = at.turn > 62 ? stands() : at.turn > -42 ? lies() : pours();
  for (const other of [stands(), lies(), pours()]) other.home.hidden = other !== look;
  hand.style.transform = `translate(${at.x}px, ${at.y}px) rotate(${at.turn - look.turn}deg) scale(${at.size / look.size})`;
  hand.hidden = false;
  held = at;
  traceSoon();
}
// Carries it to a place, on a way that is so much higher in between.
function carry(to, ms, high = 0) {
  const from = held, ease = (t) => t < .5 ? 4 * t ** 3 : 1 - (2 - 2 * t) ** 3 / 2;
  return over(ms, (t) => {
    const e = ease(t), now = {};
    for (const k in to) now[k] = mix(from[k], to[k], e);
    now.y -= high * 4 * t * (1 - t);
    if (held) place(now);
  });
}
const say = (thing, text) => { if (thing.textContent !== text) thing.textContent = text; };
const label = (text) => { for (const span of document.querySelectorAll('#hand :is(.pours, .lies) span')) say(span, text); }; // of those that are painted already
const putAway = () => { held = null; hand.hidden = true; traceSoon(); };

// ---------------------------------------------------------------- the label: there is one, and where it is says whose turn it is
// At the lower right on its paper: it waits for him, and says what happens when he presses it. On the bottle: the bottle is at work, and there is nothing for him to do.
// Every word that goes on with something stands on it, on every page. A work begins with it flying over there, and when somebody is needed again it comes back.
const ON_IT = { w: 144, h: 110 }, THICK = 58; // on the bottle: so large along its curve, and half of the bottle is so thick there
const RESTS = { w: 206, h: 60, x: 858, y: 683, turn: -3, gives: 28 }; // on its paper: its middle at x y. gives: so far it goes up when the details come out below the sheet
const FLOOR = 728; // so far down reaches what is always there, because it hangs over the end of the sheet; src/frame.rs has the same number (SHEET)
const tag = $('tag'), leaf = $('leaf'), BOX = 300;
// on: the bottle, or on its way there. off: it lies here, but can't be pressed; why says for what it waits. still: it can be, but nothing needs it. does: what a press does, when it isn't that of
// the first page. stays: pressed, it does not fly, because the bottle has nothing to do with it. spent: it has been pressed, or what it was for is over. hop: so high it is in the air. trip: counts
// its flights, an older one stops when it sees that.
const red = { on: false, off: true, still: false, stays: false, spent: false, word: '', why: '', does: null, lift: 0, hop: 0, trip: 0 };
let landed = Promise.resolve(), saysNext = null; // landed: it is where it flies to. saysNext: what it says as soon as it lies on its paper, the newest counts
// On a low screen the end of the sheet is out of sight, and it must not be: then it lies so much higher, at the lower right of what he sees. But never on something that he should read before he
// presses it: it lies above the slip about his account then, and in a question on the lower half of the bun, above the flags of the steps. And it makes room for the details. "Choose one" is only a
// hint, and the flag with the two saves is as wide as the sheet: that one stays at the end of the page.
let higher = 0, rises = null;
const HALF = 41, ABOVE_THE_RULER = 454 - RESTS.y; // half of its height with its paper, turned as it lies; and the place on the bun
function low(ofTheLabel = true) {
  if (ofTheLabel && asked?.[0].both) return 0;
  const sees = clamp(Math.round(scrollY + innerHeight - FLOOR), -400, 0), slip = $('account'), top = RESTS.y + sees - HALF;
  if (showing === 'start' && !slip.hidden && top < slip.offsetTop + slip.offsetHeight) return slip.offsetTop - HALF - 6 - RESTS.y;
  const isFree = flag.hidden || flag.offsetLeft + flag.offsetWidth <= (one('#along > .no') ? besideTheLabel() : RESTS.x - RESTS.w / 2 - 9) || flag.offsetTop + flag.offsetHeight < RESTS.y + ABOVE_THE_RULER - HALF;
  return showing === 'work' && isFree && top < 606 ? ABOVE_THE_RULER : sees;
}
const lowNow = () => Math.min(low(), out ? -RESTS.gives : 0);
function keepInSight(ms = 0) {
  if (!ms && rises) return; // it is on its way there
  if (Math.abs(lowNow() - higher) > 60) ms ||= 240; // to another place, and not only as far as he scrolls
  const from = higher, mine = rises = {};
  const draw = (t) => { if (mine !== rises) return; higher = Math.round(mix(from, lowNow(), 1 - (1 - t) ** 3)); tag.style.transform = higher ? `translateY(${higher}px)` : ''; };
  $('along').style.setProperty('--low', low(false) + 'px'); document.body.style.setProperty('--higher', lowNow() + 'px'); // what lies beside it goes along, and what is written there gives way
  if (ms) over(ms, draw).then(() => { if (mine === rises) { rises = null; keepInSight(); traceSoon(); } }); else { draw(1); rises = null; }
}
for (const [k, v] of Object.entries({ w: RESTS.w, h: RESTS.h, x: RESTS.x, y: RESTS.y })) document.body.style.setProperty(`--${k}`, v + 'px');
document.body.style.setProperty('--turn', RESTS.turn + 'deg'); document.body.style.setProperty('--floor', FLOOR + 'px');
reaches($('go'), [-5, -5, RESTS.w + 10, RESTS.h + 10]); // with its paper

// ---- what is printed on it, for any size between the two that it has. The word is as large as it fits, in one line or in several.
const SHARP = S * 1.2, print = blank(220, 130, SHARP), nib = print.getContext('2d'), widths = {};
const LETTERS = (size) => `700 semi-condensed ${size}px Bahnschrift, "Segoe UI"`, wide = (words) => widths[words] ??= (nib.font = LETTERS(100), nib.measureText(words).width * .96);
function inLines(word, w, h, most) {
  const all = word.split(' ');
  let best = { size: 0 };
  for (let n = 1; n <= Math.min(3, all.length); n++) {
    const tries = n === 1 ? [[word]] : n === 2 ? all.slice(1).map((_, i) => [all.slice(0, i + 1).join(' '), all.slice(i + 1).join(' ')])
      : all.slice(2).flatMap((_, j) => all.slice(1, j + 2).map((_, i) => [all.slice(0, i + 1).join(' '), all.slice(i + 1, j + 2).join(' '), all.slice(j + 2).join(' ')]));
    const longest = (lines) => Math.max(...lines.map(wide)), lines = tries.reduce((a, b) => longest(b) < longest(a) ? b : a);
    const size = Math.min(most, w / longest(lines) * 100, h / n / 1.02);
    if (size > best.size * 1.05) best = { size, lines };
  }
  return best;
}
// Where each line stands. Its right end is kept free: there the corner comes loose.
function sets(w, h, word, why, off, m) {
  const small = off && why ? inLines(why, w - 24, h > 80 ? 34 : 15, 13.5) : null, room = small ? small.lines.length * 15 : 0;
  const { size, lines } = inLines(word, w - mix(off ? 30 : 52, 40, m), h - 18 - room, small ? 25 : off ? 29 : mix(39, 37, m)), line = size * 1.02, high = line * lines.length + room;
  return { small, room, size, lines, high, line, aside: off ? 0 : Math.min(0, w / 2 - 35 - Math.max(...lines.map(wide)) * size / 200) * (1 - m), ends: (i) => -high / 2 + line * (i + .5) + size * .355 };
}
// So much of the corner can be rolled up before it lies over a letter: a short word gives it more room than a long one.
const SLANT = 40, SLOPE = [Math.cos(SLANT * Math.PI / 180), Math.sin(SLANT * Math.PI / 180)], corners = {};
const curls = (curl) => { const round = mix(5, 12, curl / 46), back = Math.min(0, .38 * round - .92 * (curl - 2.75 * round)); return { round, reaches: curl - back }; };
function cornerOf(word) {
  if (corners[word]) return corners[word];
  const [c, s] = SLOPE, { size, lines, aside, ends } = sets(RESTS.w, RESTS.h, word, '', false, 0), end = (RESTS.w * c + RESTS.h * s) / 2;
  const free = end - Math.max(...lines.map((words, i) => (aside + wide(words) * size / 200) * c + ends(i) * s)) - 3.5;
  let most = 46;
  while (most > 20 && curls(most).reaches > free) most--;
  return corners[word] = most;
}
// red: that is to be pressed now. still: it can be, but nothing needs it. pale: not now.
const LOOKS = {
  red: { face: [[0, '#d8402e'], [.45, '#cb3022'], [1, '#b7281b']], line: '#fbfaf6f2', ink: '#fff', shade: '#5a0f08', gloss: .11 },
  still: { face: [[0, '#fffefb'], [1, '#f8efde']], line: '#cb3022', ink: '#b3251a', shade: '#0000', gloss: 0 },
  pale: { face: [[0, '#efe0d6'], [1, '#e8d6ca']], line: '#fffaf4', ink: '#6a4539', shade: '#0000', gloss: 0 },
};
const rim = (g, w, h, r) => { g.beginPath(); g.roundRect(-w / 2, -h / 2, w, h, r); };
function prints(w, h, word, why, off, m) { // m: 0 on its paper, 1 on the bottle
  const g = nib, r = mix(4, 1, m), look = LOOKS[off ? 'pale' : red.still ? 'still' : 'red'], { small, room, size, lines, high, aside, ends } = sets(w, h, word, why, off, m);
  g.setTransform(SHARP, 0, 0, SHARP, print.width / 2, print.height / 2);
  g.clearRect(-110, -65, 220, 130);
  const face = g.createLinearGradient(-w * .1, -h / 2, w * .1, h / 2);
  for (const [at, c] of look.face) face.addColorStop(at, c);
  rim(g, w, h, r); g.fillStyle = face; g.fill();
  if (look.gloss) { // a window is mirrored in it
    g.save(); g.clip(); g.fillStyle = `rgb(255 255 255 / ${look.gloss * (1 - m * .8)})`;
    g.beginPath(); g.moveTo(-w * .5, -h * .5); g.lineTo(-w * .02, -h * .5); g.lineTo(-w * .02 - h * .55, h * .5); g.lineTo(-w * .5, h * .5); g.fill(); g.restore();
  }
  g.strokeStyle = look.line; g.lineWidth = 1.6; g.strokeRect(-w / 2 + 4.6, -h / 2 + 4.6, w - 9.2, h - 9.2);
  g.textAlign = 'center';
  const write = (words, y, size) => { g.save(); g.translate(aside, y - 3.7 * m); g.scale(mix(.96, 1.02, m), 1); g.font = LETTERS(size); g.fillText(words, 0, 0); g.restore(); };
  g.fillStyle = look.ink; g.shadowColor = look.shade; g.shadowOffsetY = SHARP; g.shadowBlur = SHARP;
  lines.forEach((words, i) => write(words, ends(i), size));
  g.shadowColor = '#0000';
  if (small) { g.font = '400 13.5px Bahnschrift, "Segoe UI"'; small.lines.forEach((words, i) => { g.font = `500 ${Math.min(13.5, (w - 20) / g.measureText(words).width * 13.5)}px Bahnschrift, "Segoe UI"`; g.fillText(words, 0, high / 2 - room + 15 * i + 11.5); }); }
}

// ---- and the thing itself, which bends. It is cut into strips across the way in which it bends, and each of them is flat.
leaf.width = leaf.height = Math.round(BOX * S); leaf.style.width = leaf.style.height = BOX + 'px';
const air = blank(BOX, BOX, 1);
// x y: its middle. turn: in the plane of the page; roll and tip: about its upright and its level axis, in degrees. bend: 1 / radius, over all of it, away from him at the
// ends. curl: so many px of the corner at the lower right are rolled up, about a finger `round` thick. high: over what lies below it.
function show({ x, y, w, h, turn = 0, roll = 0, tip = 0, size = 1, bend = 0, curl = 0, round = 9, slant = SLANT, high = 0, m = 0 }) {
  prints(w, h, red.word, red.why, red.off, m);
  const g = leaf.getContext('2d'), rad = Math.PI / 180, c = Math.cos(slant * rad), s = Math.sin(slant * rad), end = (w * c + h * s) / 2, edge = end - curl;
  const [ct, st, cr, sr, cp, sp] = [turn, roll, tip].flatMap((d) => [Math.cos(d * rad), Math.sin(d * rad)]);
  // first about the upright axis, then about the level one, then in the plane
  const at = (a, b, z) => { const x1 = a * cr + z * sr, z1 = z * cr - a * sr, y1 = b * cp - z1 * sp, z2 = b * sp + z1 * cp; return [(x1 * ct - y1 * st) * size, (x1 * st + y1 * ct) * size, z2 * size]; };
  const cuts = [];
  for (let u = -end; u < end;) { cuts.push(u); const step = u < edge - .01 ? bend ? 3 : 1e9 : Math.min(3, round * .16); u = Math.min(end, u < edge - .01 ? Math.min(edge, u + step) : u + step); }
  cuts.push(end);
  // where each cut lies when it is bent, from the part that lies still
  const still = curl > 0 && !bend ? 0 : cuts.reduce((best, u, i) => Math.abs(u) < Math.abs(cuts[best]) ? i : best, 0);
  const lies = cuts.map(() => null); lies[still] = [cuts[still], 0, 0];
  const next = (i, j) => { const [U, Z, a] = lies[i], d = cuts[j] - cuts[i], mid = (cuts[i] + cuts[j]) / 2, k = bend - (mid > edge && curl > 0 ? 1 / round : 0), b = clamp(a + k * d, -2.75, 2.75), q = (a + b) / 2; lies[j] = [U + Math.cos(q) * d, Z - Math.sin(q) * d, b]; };
  for (let i = still; i < cuts.length - 1; i++) next(i, i + 1);
  for (let i = still; i > 0; i--) next(i, i - 1);
  const flat = .57, strips = cuts.slice(1).map((_, i) => {
    const [U0, Z0, a0] = lies[i], [U1, Z1, a1] = lies[i + 1], d = cuts[i + 1] - cuts[i], a = (a0 + a1) / 2;
    const p = at(U0 * c, U0 * s, Z0), q = at(U1 * c, U1 * s, Z1), v = at(-s, c, 0), n = at(Math.sin(a) * c, Math.sin(a) * s, Math.cos(a)).map((k) => k / size);
    return { from: cuts[i], d, p, u: [(q[0] - p[0]) / d, (q[1] - p[1]) / d], v, n, z: (p[2] + q[2]) / 2 };
  });
  const lowest = Math.min(...strips.map((t) => t.z)), sorted = [...strips].sort((a, b) => a.z - b.z);
  const strip = (g, { from, d, p, u, v }, k = S) => {
    g.setTransform(k * u[0], k * u[1], k * v[0], k * v[1], k * (BOX / 2 + p[0] - u[0] * from), k * (BOX / 2 + p[1] - u[1] * from));
    g.beginPath(); g.rect(from - .45, -200, d + .9, 400); g.clip(); g.transform(c, -s, s, c, 0, 0);
  };
  const paint = (t) => {
    const front = t.n[2] >= 0, n = front ? t.n : t.n.map((k) => -k), sun = n[0] * SUN[0] + n[1] * SUN[1] + n[2] * SUN[2] - flat;
    const shine = Math.max(0, n[0] * -.22 + n[1] * -.44 + n[2] * .87) ** 40 - .004;
    g.save(); strip(g, t);
    if (front) g.drawImage(print, -110, -65, 220, 130); else { rim(g, w, h, 4); g.fillStyle = '#f9f2e6'; g.fill(); g.globalAlpha = .3; g.drawImage(print, -110, -65, 220, 130); g.globalAlpha = 1; } // the print is seen through it
    rim(g, w, h, mix(4, 1, m)); g.fillStyle = sun < 0 ? `rgb(48 10 4 / ${Math.min(.62, -sun * (front ? .75 : .3))})` : `rgb(255 244 226 / ${sun * (front ? .17 : .3)})`; g.fill();
    if (shine > .02) { g.fillStyle = `rgb(255 250 240 / ${shine * (front ? .34 : .2)})`; g.fill(); }
    g.restore();
  };
  g.setTransform(1, 0, 0, 1, 0, 0); g.clearRect(0, 0, leaf.width, leaf.height);
  const low = sorted.filter((t) => t.z < lowest + 1.5), up = sorted.filter((t) => t.z >= lowest + 1.5);
  low.forEach(paint);
  const casts = .5 * smooth(1.9, 2.6, curl / round); // only when it is rolled so far that it lies above the rest
  if (casts > 0 && up.length && low.length) { // what is rolled up throws its shadow on the rest
    const a = air.getContext('2d'); a.setTransform(1, 0, 0, 1, 0, 0); a.clearRect(0, 0, BOX, BOX);
    for (const t of up) { a.save(); strip(a, t, 1); rim(a, w, h, 4); a.fillStyle = '#2a0803'; a.fill(); a.restore(); }
    g.save(); g.setTransform(1, 0, 0, 1, 0, 0); g.globalCompositeOperation = 'source-atop'; g.globalAlpha = casts; g.filter = `blur(${2.2 * S}px)`; g.drawImage(air, -1.5 * S, 2 * S, BOX * S, BOX * S); g.restore();
  }
  up.forEach(paint);
  leaf.style.transform = `translate(${x - BOX / 2}px, ${y - higher - BOX / 2}px)`;
  leaf.style.filter = high <= 0 ? '' : `drop-shadow(${high * .1}px ${Math.min(1.2, high * .4)}px ${Math.min(1.2, high * .3)}px rgb(59 22 8 / .45)) drop-shadow(${high * .55}px ${high * .95}px ${high * .8}px rgb(59 22 8 / ${mix(.36, .22, clamp(high / 40))}))`;
}

// ---- on its paper. lift: 0 flat, .5 one corner has come loose, 1 somebody is about to take it
function onPaper(lift) {
  const most = cornerOf(red.word), loose = Math.min(25, most - 7), curl = lift > .02 ? lift < .5 ? mix(4, loose, lift * 2) : mix(loose, most, Math.min(1, lift * 2 - 1)) : 0;
  return { ...RESTS, y: RESTS.y + higher - Math.max(0, lift - .5) * 7 - red.hop, turn: RESTS.turn + red.hop * .16, curl, round: curls(curl).round, high: .8 + 8 * lift + red.hop * .8 };
}
const settles = () => show(onPaper(red.lift));
let lifts = 0;
function lift(to, ms = 170, hops = 0) {
  const mine = ++lifts, from = red.lift;
  if (red.on) return;
  over(ms, (t) => { if (mine !== lifts || red.on) return; const e = 1 - (1 - t) ** 3; red.lift = clamp(mix(from, to, e) + hops * Math.sin(t * Math.PI) * (1 - t), 0, 1.25); settles(); });
}
const isMeant = () => !red.on && !red.off && !red.spent && !isEarly(go) && go.matches(':hover, :focus-visible'), atEase = () => isMeant() ? 1 : red.off || red.still || red.spent || isEarly(go) ? 0 : .5;
// Where it belongs on the bottle four corners light up, wherever the bottle is: only when it is about to go there, or on its way.
const shines = (on = isMeant() || tag.className === 'flies' && red.on) => { for (const b of [stand, hand]) b.classList.toggle('meant', on && !red.stays); };
// Who presses the bottle sees what he looks for: the whole label hops off its paper, twice.
let beckoned = 0;
function beckons() {
  if (red.on || red.spent || tag.inert) return;
  const mine = ++beckoned;
  watch(RESTS.x, RESTS.y + higher);
  if (!red.off) shines(true);
  over(680, (t) => { if (mine === beckoned && !red.on) { red.hop = t < .62 ? 20 * Math.sin(t / .62 * Math.PI) : 6 * Math.sin((t - .62) / .38 * Math.PI); settles(); } });
  setTimeout(() => { if (mine === beckoned) shines(); }, 900);
}
// What it says, and whether that can be done now.
function dress(word, { off = false, why = '', does = null, still = false, stays = false } = {}) {
  const was = { ...red };
  Object.assign(red, { word, off, why: off ? why : '', does, still: still && !off, stays, spent: false });
  const [what, more] = go.children;
  say(what, word); say(more, red.why); go.disabled = off;
  shines(); // he can be on it already
  if (red.on || was.word === word && was.off === off && was.why === red.why && was.still === red.still && !was.spent) return;
  if (was.off && !off && !red.still && !isEarly(go)) return showsItself();
  if (off) { lifts++; red.lift = 0; }
  settles();
  if (!off) lift(atEase());
}

const showsItself = () => lift(atEase(), 520, .9); // now it can be pressed
// ---- What comes to a place where he has just pressed something else takes no press yet, and one sees that: whoever goes on pressing means what lay there a moment ago. Each press that is too early
// makes the pause longer, up to `most`. In a question that has no end, he has to have let go once: a yes that nobody has read can't be taken back. Whoever uses the keys goes to a button before he
// presses it, so for them there is no pause.
const TAKES = 1200, AT_MOST = 2500, news = new Map(); // of each button: from when on it takes a press, and when that is at the latest
const isEarly = (b) => performance.now() < (news.get(b)?.from ?? 0);
function comesNew(b, ms = TAKES, most = AT_MOST) {
  clearTimeout(news.get(b)?.timer);
  news.set(b, { from: performance.now() + ms, most: performance.now() + most });
  waitsForHim(b);
}
function isTooEarly(b) {
  if (!isEarly(b)) return false;
  const n = news.get(b);
  n.from = Math.min(n.most, performance.now() + TAKES);
  waitsForHim(b);
  return true;
}
function waitsForHim(b) {
  const n = news.get(b), left = n.from - performance.now();
  clearTimeout(n.timer);
  b.classList.toggle('early', left > 0);
  if (left > 0) n.timer = setTimeout(waitsForHim, left + 1, b); else if (b === go) { shines(); if (!red.off && !red.still && !red.spent) showsItself(); }
}

// ---- its two ways. It is seen from the front at both ends, and in between it turns over once.
const by = (a, b, c, t) => mix(mix(a, b, t), mix(b, c, t), t);
// Where it belongs on the bottle, wherever that is just now.
function onBottle() {
  const { x, y, turn, size } = held ?? standsAt(), a = turn * Math.PI / 180, long = 223 * size;
  return { x: x + long * Math.cos(a), y: y + long * Math.sin(a), turn: turn > -42 ? turn - 90 : turn + 90, size, ...ON_IT };
}
// To the bottle. What has been pressed is done already, nothing waits for this but the picture.
function sticks() {
  saysNext = null;
  if (red.on) return landed;
  red.on = true; go.disabled = true; tag.className = 'flies'; red.stays = false; shines(true);
  const mine = ++red.trip, from = onPaper(red.lift), long = (from.w * .77 + from.h * .64);
  return landed = over(640, (t) => {
    if (mine !== red.trip) return;
    const to = onBottle(), off = smooth(0, .3, t), e = smooth(.04, 1, t) * .7 + clamp((t - .04) / .96) * .3, m = smooth(.34, .74, t), near = Math.sin(clamp((t - .06) / .94) * Math.PI);
    const loose = smooth(.24, .5, t); // it is off its paper, and springs back
    if (t >= .56) red.still = red.off = false; // on the bottle it is red, always: that comes while it shows its back
    show({
      x: by(from.x, Math.max(from.x, to.x) + 20, to.x, e), y: by(from.y, Math.min(to.y, from.y) - 190, to.y, e) - 6 * near,
      w: mix(from.w, to.w, m), h: mix(from.h, to.h, m), turn: mix(from.turn, to.turn, smooth(.1, .9, t)) + 24 * Math.sin(t * Math.PI) * (1 - t),
      roll: -360 * smooth(.22, .9, t), tip: 26 * Math.sin(smooth(.1, 1, t) * Math.PI),
      size: mix(1, to.size, e) + .16 * near, bend: mix(0, .9 / THICK, smooth(.3, .95, t)), curl: loose < 1 ? mix(from.curl, long, off) * (1 - loose) : 0, round: mix(from.round, 70, off),
      slant: mix(SLANT, 0, smooth(.3, .6, t)), high: mix(from.high, 34, smooth(0, .3, t)) * (1 - smooth(.7, 1, t)), m,
    });
    watch(mix(from.x, to.x, e), mix(from.y, to.y, e));
  }).then(() => { if (mine === red.trip) { red.still = red.off = false; red.hop = 0; isOn(true); } });
}
// It is there: the bottle gives way a little, and something comes out at the top.
function isOn(pressed) {
  tag.className = 'empty'; shines(false); stand.classList.add('labelled'); hand.classList.remove('naked');
  say(stand.querySelector('span'), red.word); fitWord(stand.querySelector('span'));
  const same = stands().home.querySelector('span');
  say(same, red.word); same.style.fontSize = stand.querySelector('span').style.fontSize;
  comesNew($('stop'), 2000, 4000); // that lies where the label was
  traceSoon(); // where it was a click goes through now
  if (!pressed || quiet()) return;
  const squash = [{}, { transform: 'scale(.92, 1.035)', offset: .3 }, { transform: 'scale(1.03, .985)', offset: .66 }, {}];
  if (held) move((held.turn > 62 ? stands() : held.turn > -42 ? lies() : pours()).home, squash.map((s) => s.transform ? { ...s, transform: 'scale(.985, .93)' } : s), 260, { easing: 'ease-out' });
  else move(stand.firstElementChild, squash, 280, { easing: 'ease-out' });
  puff();
}
function puff() {
  const { x, y, turn } = held ?? standsAt(), a = (turn + 180) * Math.PI / 180;
  for (let i = 0; i < 7; i++) {
    const p = part(document.body, 'puff'), b = a + (i - 3) * .27, far = 16 + (i * 7 % 5) * 5, size = 9 + (i * 5 % 4) * 4;
    p.style.cssText = `left:${x - size / 2}px;top:${y - size / 2}px;width:${size}px;height:${size}px`;
    move(p, [{ transform: 'scale(.3)', opacity: 1 }, { opacity: 1, offset: .55 }, { transform: `translate(${Math.cos(b) * far}px, ${Math.sin(b) * far}px) scale(1.25)`, opacity: 0 }], 380 + i * 25, { easing: 'cubic-bezier(.1,.7,.4,1)' }).then(() => p.remove());
  }
}
// And back to its paper, with another word on it: that comes while it shows its back. When it is still on its way to the bottle it gets there first.
async function comesOff(word, more) {
  saysNext = [word, more];
  if (!red.on) { if (tag.className !== 'flies') liesThere(red.spent || red.does !== (more?.does ?? null)); return; }
  if (tag.className === 'flies') { await landed; if (!saysNext || !red.on || tag.className === 'flies') return; }
  const from = onBottle(), was = red.word, mine = ++red.trip, seen = held ? inWords(flow.at) + ' in' : was;
  red.on = false; tag.className = 'flies'; stand.classList.remove('labelled'); hand.classList.add('naked');
  Object.assign(red, { word: seen, off: false, still: false, stays: false, spent: false, why: '', does: null, hop: 0 }); go.disabled = true;
  traceSoon();
  await (landed = over(560, (t) => {
    if (mine !== red.trip) return;
    const to = onPaper(0), e = smooth(0, 1, t), m = 1 - smooth(.3, .7, t), near = Math.sin(t * Math.PI);
    if (t >= .5) { const [word, { off = false, why = '', still = false } = {}] = saysNext; Object.assign(red, { word, off, why: off ? why : '', still: still && !off }); }
    show({
      x: by(from.x, Math.max(from.x, to.x) + 30, to.x, e), y: by(from.y, Math.min(from.y, to.y) - 60, to.y, e), w: mix(to.w, from.w, m), h: mix(to.h, from.h, m),
      turn: mix(from.turn, to.turn, smooth(.05, .85, t)), roll: 360 * smooth(.12, .84, t), tip: -22 * near, size: mix(from.size, 1, e) + .12 * near,
      bend: mix(1 / THICK, 0, smooth(0, .8, t)), high: mix(0, 30, smooth(0, .25, t)) * (1 - smooth(.72, 1, t)) + to.high * smooth(.72, 1, t), slant: 0, m,
    });
  }));
  if (mine !== red.trip) return;
  tag.className = ''; Object.assign(red, { off: true, word: '', lift: 0 });
  liesThere(true);
}
function liesThere(isNew) {
  const [word, more] = saysNext; saysNext = null;
  if (isNew) comesNew(go, TAKES, asked ? Infinity : AT_MOST);
  dress(word, more);
}
// Without its way: the page has come when it was there already.
function isThere(on) {
  red.trip++; landed = Promise.resolve(); saysNext = null;
  red.on = on; keepInSight();
  if (on) isOn(false); else { tag.className = ''; stand.classList.remove('labelled'); hand.classList.add('naked'); go.disabled = red.off; red.lift = atEase(); settles(); shines(); }
  traceSoon();
}

// ---- his press. It counts once, and not when it was meant for what stood here a moment ago: then the flag nods, on which he can read what he is asked now.
function press(withKeys) {
  if (go.disabled || red.on || red.spent) return;
  if (!withKeys && isTooEarly(go)) { if (asked) move(flag, [{}, { transform: 'translateY(7px)' }, {}], 240, { easing: 'ease-in-out' }); return; }
  if (red.does) { const does = red.does; red.spent = true; shines(); lift(0, 200); return does(); }
  if (go.dataset.what === 'releases') { comesNew(go); invoke('open', { what: 'releases' }); } else begin(go.dataset.what);
}
// Somebody can also take it and pull it over to the bottle: then it flies there from his hand. Pulled away to anywhere else it is not pressed, as with every button.
let grip = null, thrown = false;
function pulls({ clientX, clientY }) {
  if (!grip || red.stays || red.on) return;
  const dx = clientX - grip[0], dy = clientY - grip[1], b = onBottle(), to = [b.x - RESTS.x, b.y - RESTS.y - higher];
  if (far(dx, dy) < 9 || dx * to[0] + dy * to[1] < .5 * far(dx, dy) * far(...to)) return;
  grip = null; thrown = true; press();
}

// ================================================================ The mustard follows what the program says
// All in inches. at: so far it is. told: so far the work certainly is. hope: so far it creeps by itself while nothing is said, always slower, so that a
// long silence does not look as if everything stood still; pace: in about how many seconds. ahead: where that has come to. It never goes back.
// late: this page has come when the work was on already. hurry: somebody waits for it, then.
const flow = { at: 0, told: 0, hope: 0, ahead: 0, pace: 10, on: false, late: false, hurry: false, then: [] };
let callOff = null, last = 0, steps = []; // callOff: of the next tick, when there is to be one
const wake = () => {
  if (callOff || !flow.on) return;
  last = performance.now();
  tickSoon();
};
// Each frame; from time to time is enough when he is busy with another window, and still more so when it is calm or not seen.
function tickSoon() {
  if (quiet() || root.contains('away')) {
    const timer = setTimeout(tick, quiet() ? 400 : 250);
    callOff = () => clearTimeout(timer);
  } else {
    const frame = requestAnimationFrame(tick);
    callOff = () => cancelAnimationFrame(frame);
  }
}
function tick() {
  const now = performance.now(), s = (now - last) / 1000;
  last = now; callOff = null;
  if (!flow.on) return;
  advance(s);
  squeeze(flow.at, quiet()); hold(); measure();
  if (flow.at < flow.told || flow.ahead < flow.hope - .002) tickSoon();
  if (flow.at >= flow.told) { flow.hurry = false; for (const f of flow.then.splice(0)) f(); }
}
function advance(s) {
  flow.ahead = Math.max(flow.told, flow.ahead + Math.max(0, flow.hope - flow.ahead) * (1 - Math.exp(-s / flow.pace)));
  if (flow.late) { flow.at = flow.told; return; }
  // Calm, it goes in quarters of an inch. But somebody can wait until it is as far as the work: then it has to get there.
  if (quiet()) { flow.at = Math.max(flow.at, flow.hurry || flow.told === 12 ? flow.told : Math.floor(flow.ahead * 4 + .001) / 4); return; }
  const gap = flow.ahead - flow.at, fastest = flow.hurry ? 7.5 : 3.2;
  if (gap > 0) flow.at = gap < .004 ? flow.ahead : flow.at + Math.min(gap, clamp(gap * (flow.hurry ? 7 : 2.8), .03, fastest) * Math.min(s, .25));
}
// So far the work is; and how far it may creep from there.
function flowTo(told, hope = told, pace = 10) {
  flow.told = Math.max(flow.told, told); flow.hope = Math.max(flow.told, hope); flow.pace = pace;
  if (!flow.on) return;
  if (hope === told && quiet()) flow.at = Math.max(flow.at, flow.told); // what is over has to be reached exactly
  if (quiet() || flow.late) tickNow(); else wake();
}
function tickNow() {
  if (callOff) callOff(); else last = performance.now();
  tick();
}
// Until there is as much as there should be.
const caughtUp = () => new Promise((r) => {
  flow.hope = flow.told;
  if (!flow.on) { flow.at = Math.max(flow.at, flow.told); squeeze(flow.at, true); measure(); }
  if (flow.at >= flow.told) return r();
  flow.then.push(r); flow.hurry = true; wake();
});

const inWords = (n) => { const q = Math.max(0, Math.floor(n * 4 + .02)), whole = q >> 2; return (whole || !(q & 3) ? whole : '') + ['', '\u00bc', '\u00bd', '\u00be'][q & 3]; };
// The ruler, the bottle and the flags say how far it is; and he does not like it when it comes near.
function measure() {
  $('inches').style.clipPath = `inset(0 ${flow.at ? Math.round(902 - X(flow.at)) : 890}px 0 0)`;
  label(inWords(flow.at) + ' in');
  for (const s of steps) if (s.over && !s.past && flow.at >= s.to - .02) pass(s);
  if (flow.on) mood(flow.at < .3 || flow.at > 10.6 ? 'wide' : flow.at > 8 ? 'wary' : 'bored');
}
// Where the hand is while it squeezes. It leans as an arm would that comes from the middle: to the right in the beginning, to the left at the end.
const WORK_AT = 238, MUSTARD_AT = 50;
function atTheTip() {
  const [x, y] = way[Math.max(0, drawn - 1)];
  return { x, y: y + WORK_AT + MUSTARD_AT + 2, turn: -77 + (61 - y) * .09 - 25 * clamp((x - 330) / 540), size: SMALL };
}
function hold() {
  const at = atTheTip();
  place(at); watch(at.x, at.y);
}

// ---------------------------------------------------------------- the steps are flags on toothpicks
// How much of the foot each gets, and about how many seconds it takes.
const STEP = { 'sign-in': [1.5, 60], fetch: [2.1, 400], find: [1.5, 10], save: [1.6, 12], game: [1.75, 8], send: [1.7, 12], data: [1.85, 45], exchange: [1.7, 35], check: [1.55, 4], tailscale: [1.55, 20], 'save-back': [2, 40], mod: [1.7, 5] };
// What stands on a flag that is too narrow for a word of what should stand there.
const SHORT = { check: 'Check it all' };
const share = (id) => (STEP[id] ?? [2, 12])[0], seconds = (id) => (STEP[id] ?? [2, 12])[1];
// from: where the first one begins. What lies there already is from a time before.
function plant(list, from = 0) {
  const all = list.reduce((n, s) => n + share(s.id), 0), length = 12 - from;
  steps = list.map(({ id, text }) => {
    const to = Math.min(12, from + share(id) / all * length), s = { id, text, from, to, now: false, over: false, past: false, li: flagFor(text, from, to) };
    from = to;
    return s;
  });
  $('steps').replaceChildren(...steps.map((s) => s.li));
  $('steps').classList.toggle('many', list.length > 7);
  fitFlags();
}
// Nobody knows how wide a word is before it can be seen.
const fitFlags = () => { for (const s of steps) if (!s.now && !s.over) fit(s, s.text); };
function flagFor(text, from, to) {
  const li = document.createElement('li'), right = Math.min(X(to), TO - 5), left = Math.max(from ? X(from) + 5 : 21, right - 250); // the first one begins with the ruler
  li.innerHTML = '<i class="paper"></i><i class="stick"></i><p><svg width="17" height="14"><path pathLength="1" d="M1.500 7.500l5 5L15.500 1"/></svg><b></b></p>';
  li.querySelector('b').textContent = text;
  li.style.left = left + 'px'; li.style.width = right - left + 'px';
  // The bun is round at its end: there the stick has to be longer to get into it.
  li.style.setProperty('--stick', 68 + 64 * (1 - (1 - Math.max(0, 1 - (TO - right) / 78) ** 2.25) ** (1 / 2.25)) + 'px');
  if (left < SHEET.left) reaches(li, [0, 0, 24, 60]);
  return li;
}
// On the flag stands what has come of its step, in as many words as there is room for; all of them are in the details.
const LINES = 4;
function tell(s, text) {
  s.li.title = text;
  fit(s, text, text.split(/[,:] /)[0]);
}
// The first of these that has room there. A word can be too long for a narrow one.
function fit(s, ...all) {
  const b = s.li.querySelector('b'), p = b.parentNode;
  for (const words of [...all, s.text, SHORT[s.id] ?? s.text]) { b.textContent = words; if (p.scrollHeight <= LINES * 17 + 4 && p.scrollWidth <= p.clientWidth) return; }
}
function pass(s) {
  s.past = true; s.li.className = 'over past';
  move(s.li, [{}, { transform: 'rotate(-5deg)' }, { transform: 'rotate(3deg)' }, {}], 420, { easing: 'ease-out' });
}
// They are stuck in, one after the other.
function stick() {
  const comes = [{ transform: 'translateY(14px) rotate(4deg)', opacity: 0 }, { transform: 'translateY(-7px)', opacity: 1, offset: .65 }, {}];
  steps.forEach((s, i) => move(s.li, comes, 280, { delay: 45 * i, fill: 'backwards', easing: 'ease-out' }));
}

// ================================================================ The scenes
function crumbs(n, x, y, wide, high) {
  if (quiet()) return;
  for (let i = 0; i < n; i++) {
    const c = part(document.body, 'crumb'), r = Math.random, size = 2.5 + r() * 4, dx = (r() - .5) * 120, end = `translate(${dx}px, ${50 + r() * 70}px) rotate(500deg)`;
    c.style.cssText = `left:${x + r() * wide}px;top:${y + r() * high}px;width:${size}px;height:${size * .8}px;background:${r() < .5 ? '#f0cf92' : '#c98338'}`;
    move(c, [{ transform: 'none', easing: 'cubic-bezier(.2,.6,.4,1)' }, { transform: `translate(${dx * .5}px, ${-30 - r() * 50}px) rotate(200deg)`, offset: .4, easing: 'cubic-bezier(.6,0,.9,.5)' },
      { transform: end, opacity: 1, offset: .88 }, { transform: end, opacity: 0 }], 650 + r() * 300).then(() => c.remove());
  }
}

// ---------------------------------------------------------------- the bottle comes and goes; nothing flows before it is there
let visits = 0, called = false, setsOut = false; // visits counts them: an older one stops when it sees that. called: it is there, or on its way. setsOut: it is still on its way from the first page
async function comes(atOnce) {
  if (setsOut) return; // there is only one bottle, and it comes by itself
  const mine = ++visits;
  called = true;
  if (atOnce) isThere(true); else await sticks();
  if (mine !== visits) return;
  if (atOnce) place(atTheTip());
  else {
    if (!held) place(standsAt());
    await carry(atTheTip(), 520, 34);
  }
  if (mine !== visits) return;
  hand.classList.add('squeezed');
  flow.on = true;
  flowTo(flow.told, flow.hope, flow.pace);
}
// It is laid down on the sheet beside the flag, where there is room.
const LYING = { y: 184, turn: 4, size: SMALL };
const goes = async (x) => { letsGo(); if (held) await carry({ x, ...LYING }, 420, 26); };
// Nothing more comes out of it.
function letsGo() {
  visits++;
  flow.on = called = false;
  hand.classList.remove('squeezed');
  squeeze(flow.at, true);
}

// ---------------------------------------------------------------- he gets into his bath
const lieDown = () => { lying(); dog.classList.add('full'); $('guy').dataset.pose = 'away'; };
const FOOT = 743; // so much of him is not to be seen while he stands: he gets as long as he is only when he comes to lie, else his feet came out below the bun

// He crouches, jumps out of the towel, turns over in the air, and lands on his back between the two halves.
async function leap() {
  mood('wide'); lying();
  $('guy').firstElementChild.style.rotate = '';
  await move(bare, [{ transform: 'none' }, { transform: 'translateY(26px) scale(1.06, .93)' }], 170, { easing: 'cubic-bezier(.3,0,.4,1)' });
  if (quiet()) return lieDown();
  bare.style.visibility = 'hidden';
  const falls = send(cloth, [{ transform: 'none' }, { transform: 'translateY(-10px) scale(.95, 1.02)', offset: .25 }, { transform: 'translateY(240px) rotate(9deg)' }], 420, { easing: 'ease-in' });
  him.classList.add('leaps');
  const inset = (x) => ({ clipPath: `inset(6px 0 6px ${x}px round 49px)` });
  move(lying(), [inset(FOOT), { ...inset(FOOT - 20), offset: .35 }, { ...inset(430), offset: .72 }, { ...inset(420), offset: .79 }, { ...inset(385), offset: .86 }, { ...inset(270), offset: .93 }, inset(0)], 430);
  await move(him, [
    { transform: 'translate(-145px, -336px) rotate(-90deg) scale(1.35)', easing: 'cubic-bezier(.1,.7,.5,1)' },
    { transform: 'translate(-128px, -402px) rotate(-82deg) scale(1.28)', offset: .35, easing: 'cubic-bezier(.4,0,.8,.7)' },
    { transform: 'translate(-52px, -268px) rotate(-34deg) scale(1.1)', offset: .72, easing: 'linear' },
    { transform: 'translate(0, 10px)' }], 430);
  lieDown();
  him.classList.remove('leaps');
  crumbs(26, 60, 470, 800, 50);
  move(him, [{ transform: 'translateY(10px)' }, { transform: 'translateY(-9px)', offset: .4 }, { transform: 'translateY(3px)', offset: .75 }, { transform: 'none' }], 330);
  move($('upper'), [{ transform: 'translateY(-9px)' }, { transform: 'translateY(3px)' }, {}], 300);
  falls.then((back) => { $('guy').dataset.pose = 'gone'; bare.style.visibility = ''; back(); });
}

// From the order to the work. goesOn: what lies there has been begun, and is finished now.
async function begins(pressed, goesOn) {
  const inside = dog.classList.contains('full');
  if (!goesOn) flow.at = 0;
  if (!pressed || quiet()) {
    flow.late = !pressed;
    setTimeout(() => { flow.late = false; }, 300);
    view('work'); lieDown(); squeeze(flow.at, true); measure(); dog.dataset.at = 'work';
    return comes(true);
  }
  setsOut = true;
  for (const x of [$('steps'), $('along')]) x.classList.add('waits');
  await sticks(); await rest(110); // it has been pressed, and lands now
  place(standsAt()); label(inWords(flow.at) + ' in');
  stand.style.visibility = 'hidden';
  const flies = send(order, [{}, { transform: 'translateY(-70px) rotate(-5deg)', opacity: 0 }], 260).then((back) => { view('work'); back(); });
  const lifted = carry({ x: X(0) + 60, y: WORK_AT + 82, turn: -72, size: SMALL }, 720, 24);
  if (!inside) { await leap(); squeeze(0); } else if (!goesOn) await fresh();
  await flies;
  dog.dataset.at = 'work'; measure();
  stand.style.visibility = '';
  await rest(200);
  for (const x of [$('steps'), $('along')]) x.classList.remove('waits');
  comesNew($('stop'), 2000, 4000);
  stick(); showSlips();
  await lifted; setsOut = false;
  await comes();
}
// The mustard of the last time goes.
async function fresh() {
  await move(mustard().canvas, [{}, { opacity: 0 }], 240);
  squeeze(0);
}
// What lies there goes to the left, and from the right comes a new bun. between: what else has to change while nobody sees it
let serving = false, buns = 0; // buns counts them: an older one stops when it sees that another one comes
async function serve(between) {
  const mine = ++buns;
  serving = true;
  $('counter').className = 'passes'; $('foot').classList.add('bare');
  const back = await send(dog, [{}, { transform: 'translateX(-1040px)' }], 330, { composite: 'add' });
  whole(); dog.classList.remove('full'); flow.at = 0; squeeze(0); measure();
  dog.style.transition = 'none'; await between(); dog.offsetTop; dog.style.transition = '';
  back();
  await move(dog, [{ transform: 'translateX(1040px)' }, {}], 420, { easing: SOFT, composite: 'add' });
  if (mine !== buns) return;
  $('foot').classList.remove('bare');
  await move($('counter'), [{ '--fade': '56px' }, { '--fade': '0px' }], 160);
  if (mine !== buns) return;
  $('counter').className = '';
  serving = false;
}
// The same one stays, and only moves to where it lies on the first page.
async function comesDown() {
  const mine = buns;
  await Promise.allSettled(dog.getAnimations().map((a) => a.finished));
  if (mine === buns) $('foot').classList.remove('bare');
}

// ---------------------------------------------------------------- the bottle writes the last word and lies down beside it
const REST = { x: 618, y: 187, turn: 4, size: SMALL }; // below the buttons of the window
let act = 0, lastWord = 'Ready'; // act counts what is written: an older one stops when it sees that
async function sign() {
  const mine = ++act, l = line(lastWord), at = ([x, y]) => ({ x: PAGE.x + x, y: PAGE.y + y, turn: 52 - y * .05, size: SMALL });
  mood('bored');
  if (quiet()) { write(lastWord, l.length); return place(REST); }
  await carry(at(l[0]), 560, 30);
  let i = 0, then = performance.now();
  // slower where it turns, and the line is thicker there
  while (i < l.length && mine === act) {
    await new Promise((r) => { quiet() ? r() : requestAnimationFrame(r); });
    const now = performance.now(), s = Math.min(.1, (now - then) / 1000), thick = l[Math.min(l.length - 1, Math.round(i))][2];
    then = now;
    if (mine !== act) return;
    i = quiet() ? l.length : Math.min(l.length, i + s * mix(1100, 560, clamp((thick - 6.4) / 2)));
    write(lastWord, Math.round(i));
    const tip = at(l[Math.max(0, Math.round(i) - 1)]);
    place(tip); watch(tip.x, tip.y);
  }
  if (mine === act) await carry(REST, 520, 24);
}
function wipe() { act++; if (inked) word().clear(); inked = 0; }

// ---------------------------------------------------------------- a bite: the end is painted anew without what is gone, and what it is like inside is seen
const INSIDE = ink('#EFB08C'), INSIDE_DARK = ink('#D98A66'), END = 230, CLOSED = 16; // END: so wide is what is painted anew; CLOSED: so far the upper half has come down
const reach = (a) => 140 + 12 * Math.abs(Math.cos(a * 14 + .4)) ** .7; // of the teeth, from the middle of the mouth at -8 124
const bitten = (see, top, meat) => (x, y, p) => {
  see(x, y, p);
  const dx = x + 8, dy = y + top - 124, d = far(dx, dy) - reach(Math.atan2(dy, dx)), torn = smooth(15, 11, d + 2 * noise(x / 6, y / 6));
  if (torn > 0 && d > -4) {
    const { f, z, r, g, b, dark } = p, slope = z - 9 * (1 - clamp(d / 15)) ** 2;
    if (meat) { p.z = slope + 1.1 * noise(x / 3.5, y / 3.2) + .6 * noise(x / 1.6, y / 1.6); colour(p, INSIDE, INSIDE_DARK, clamp(.4 + .7 * noise(x / 4, y / 4))); p.wet = .35; } else crumb(x, y, p, slope);
    p.f = f; p.z = mix(z, p.z, torn); p.r = mix(r, p.r, torn); p.g = mix(g, p.g, torn); p.b = mix(b, p.b, torn); p.dark = dark * mix(1, .82 + .18 * clamp(d / 12), torn);
  }
  p.f = Math.min(p.f, d);
};
// Takes what is in the mouth out of a picture that lies at left, top.
function gulp(canvas, left, top, blur = 0) {
  const g = canvas.getContext('2d'), s = canvas.width / parseFloat(canvas.style.width);
  g.save(); g.scale(s, s); g.globalCompositeOperation = 'destination-out';
  if (blur) g.filter = `blur(${blur * s}px)`;
  g.beginPath();
  for (let a = -1.7; a <= 1.7; a += .02) g.lineTo(-8 - left + reach(a) * Math.cos(a), 124 - top + reach(a) * Math.sin(a));
  g.lineTo(-90 - left, 330 - top); g.lineTo(-90 - left, -90 - top); g.fill(); g.restore();
  return canvas;
}
// The left end of a picture, so wide.
function endOf(canvas, wide) {
  const h = parseFloat(canvas.style.height), s = canvas.height / h, c = blank(wide, h, s);
  c.getContext('2d').drawImage(canvas, 0, 0);
  return c;
}
let ends = null; // of everything that the teeth reach: the picture, its end as it was, and after the bite
const swap = (after) => {
  for (const [canvas, was, is] of ends) {
    const g = canvas.getContext('2d');
    g.clearRect(0, 0, was.width, was.height);
    g.drawImage(after ? is : was, 0, 0);
  }
};
const bite = lazily(function* () {
  ends = [];
  for (const [canvas, see, top, meat] of [[behind, seeBehind, CLOSED], [lying(), seeLying, AXIS - 55, true], [before, seeBefore, 142]]) {
    const after = blank(END, parseFloat(canvas.style.height));
    yield* painting(after, bitten(see, top, meat));
    ends.push([canvas, endOf(canvas, END), after]);
  }
  for (const canvas of dog.querySelectorAll('.shadow:not(#ruler *)')) {
    const top = parseFloat(canvas.style.top) + (canvas.parentNode.id === 'upper' ? CLOSED : 0);
    ends.push([canvas, endOf(canvas, END + 60), gulp(endOf(canvas, END + 60), -60, top, 7)]);
  }
});
async function eat() {
  bite(); mood('wide'); watch(120, 330);
  await rest(160);
  swap(true); dog.classList.add('bitten'); gulp(mustard().canvas, 0, 50); crumbs(30, 60, 240, 90, 170);
  const pulled = [{ transform: 'none' }, { transform: 'translate(-14px, 3px) rotate(-.5deg)', offset: .2 }, { transform: 'translate(7px, 0) rotate(.2deg)', offset: .55 }, { transform: 'none' }];
  await move(dog, pulled, 340, { composite: 'add', easing: 'ease-out' });
  mood('shut');
  await new Promise((r) => setTimeout(r, quiet() ? 450 : 90)); // it has to be seen, also when nothing moves; but he waits for the first page
}
function whole() { if (dog.classList.contains('bitten')) swap(false); dog.classList.remove('bitten'); }

// ================================================================ The window and the program behind it
// What the two have agreed on stands in the README, under "Between the page and the program".
const { invoke } = window.__TAURI__.core, { listen } = window.__TAURI__.event;
const order = $('order'), flag = $('flag'), go = $('go');
const picked = (name) => order.elements[name].value;
const one = (selector) => document.querySelector(selector);

function button(text, act, kind = '') {
  const b = document.createElement('button');
  b.type = 'button'; b.className = 'plate ' + kind; b.textContent = text; b.onclick = act;
  return b;
}

let version = '', needs = '', canFetch = false; // of this program; of the game, as the mod needs it; and whether this program can fetch that from Meta
let showing = 'start'; // what is shown: start, work or done
let busy = false, job = null; // whether something is going on, and what
let now = null, drawnOnce = false; // what the headset has said last, and whether that has been drawn yet
let reading = ''; // how much of the game has come, while the first look at a headset fetches it
let judged = 'none', typed = false, remembered = ''; // his name, whether he has written it himself, and what he has written an earlier time
let chosen = null, shapes = {}; // whose shapes he has chosen by hand for the Chinese signs in it, "japan" for example; and what judge_name has said about these
const chosenFor = new Map(); // the same for each name that has stood in the field without having been typed
let isWriting = false; // with an input program: what he writes is not a sign yet
let answered = '', sized = ''; // for which answer the field stands as it does, and for which name and which room it has its size
let folder = '', fits = false, isShown = false, target = '', usual = ''; // the folder with the game, whether it fits, or is at least the store's copy; where the files go, and where they would go if he changed nothing
let wish = ''; // where he himself has said that the game comes from: "headset", "meta" or "folder"

function view(name) {
  showing = document.body.dataset.view = name;
  order.hidden = $('foot').hidden = name !== 'start';
  $('along').hidden = $('steps').hidden = name !== 'work';
  $('next').hidden = name !== 'done';
  $('news').hidden = name !== 'start' || !one('#news b').textContent;
  $('ruler').ariaHidden = String(name !== 'work');
  if (name !== 'start') { stand.classList.add('away'); closeCard(); hideCopies(); }
  if (name === 'work') fitFlags();
  showSlips();
  scroll(name === 'start' ? SHEET.top - 8 : 700);
  traceSoon();
}
// On a lower screen a part of the window is out of sight. Without the slips: first the air above the sheet, then the end that is not needed now. With them: first
// that air, then the empty part above the bun, over which only the bottle moves (the title comes along); a flag needs that part. Then the slips get shorter.
const LONGEST = 300, AIR = SHEET.top - 8, EMPTY = 100; // so far the slips reach below the sheet when there is room; and so high are those two
let below = 0, moves = 0;
const wholePage = () => below ? 700 + below : FLOOR; // so long is it
function roomForSlips(flagged) {
  const room = innerHeight - 700 + AIR;
  return flagged ? clamp(room, 110, LONGEST) : clamp(Math.max(room, Math.min(176, room + EMPTY)), 130, LONGEST);
}
const isFlagged = () => showing !== 'work' || !!asked;
function fitSlips() {
  const was = below;
  below = out ? roomForSlips(isFlagged()) : 0;
  if (!out || was === below) return;
  slips.style.setProperty('--below', below + 'px'); slips.classList.toggle('tight', below < LONGEST);
  bringIntoSight(!was); catchUp();
}
// top: what has to be in sight. ms: in so many milliseconds, else as the browser does it.
function scroll(top, ms) {
  const mine = ++moves, from = scrollY, flagged = isFlagged();
  fitSlips();
  lengthen();
  const lowest = Math.max(0, wholePage() - innerHeight), to = Math.min(lowest, out ? flagged ? AIR : lowest : innerHeight > 604 ? 700 : top);
  root.toggle('cut', out ? to < lowest - 12 || to > AIR + EMPTY + 30 : innerHeight < 604);
  keepInSight();
  if (ms) over(ms, (t) => { if (mine === moves) scrollTo(0, mix(from, to, 1 - (1 - t) ** 3)); }); else scrollTo({ top: to, behavior: quiet() || !drawnOnce ? 'auto' : 'smooth' });
}
// The page gets longer at once, and shorter only when nothing is on its way there any more.
let shortens = 0;
function lengthen() {
  const page = document.body, set = () => { page.style.height = wholePage() + 'px'; };
  clearTimeout(shortens);
  if (page.offsetHeight < wholePage()) set(); else shortens = setTimeout(set, 700);
}

// ---------------------------------------------------------------- where the window takes a click: told to the program whenever it has changed
const COARSE = 4; // so exactly: else it would have to be told at every step of the bottle
let traced = '', tracing = 0;
function trace() {
  const all = [...document.querySelectorAll('.hull')].filter((h) => h.checkVisibility({ visibilityProperty: true }));
  const things = [...all, ...[flag].filter((t) => !t.hidden), ...out ? [bill, tape] : []].map((t) => t.getBoundingClientRect());
  const down = (n) => Math.max(0, Math.floor(n / COARSE) * COARSE), up = (n, most) => Math.min(most, Math.ceil(n / COARSE) * COARSE);
  const boxes = things.map(({ left, top, right, bottom }) => [down(left), down(top), up(right, innerWidth) - down(left), up(bottom, innerHeight) - down(top)]);
  const [[x0, y0, wide, high]] = boxes, onTheSheet = ([x, y, w, h]) => x >= x0 && y >= y0 && x + w <= x0 + wide && y + h <= y0 + high;
  const outline = boxes.filter((b, i) => !i || b[2] > 0 && b[3] > 0 && !onTheSheet(b)), bar = innerWidth - document.documentElement.clientWidth;
  if (bar) outline.push([innerWidth - bar, 0, bar, innerHeight]); // of a low window, to scroll with
  if (traced === (traced = JSON.stringify(outline))) return;
  invoke('outline', { boxes: outline });
}
// Soon, and once more when what has begun to move is there.
let settled = 0;
function traceSoon() {
  tracing ||= setTimeout(() => { tracing = 0; trace(); }, 120);
  clearTimeout(settled);
  settled = setTimeout(trace, 650);
}

// ================================================================ Before it begins
// "A sentence. And the rest." becomes what stands above and what stands below.
const split = (says) => { const [, title, text] = /^(.*?[^.])(?:\. (.*)|\.?)$/s.exec(says) ?? [, says]; return [title, text ?? '']; };

// What the headset says, in words: title, what is below it, the word on the label, and what that begins.
function told(s) {
  if (s?.headset === 'there') {
    const [title, text, word, what] = ofTheGame(s);
    return [title, reading || text, word, what];
  }
  if (reading) return ['Your headset is connected', reading];
  if (!s) return ['Looking for your headset', ''];
  if (s.headset === 'none') return ['Connect your headset', ''];
  if (s.headset === 'asks') return ['Allow this PC in the headset', s.says];
  return split(s.says);
}
function ofTheGame(s) {
  const strange = s.known ? '' : ' Nobody has tried this version of the game with the mod yet.', [first, more] = split(s.says), other = s.older?.text;
  if (s.save_waits) return ['One step is left', 'Open the game once, wait for its menu and quit it. Then your save goes back.', 'Put my save back', 'save-back'];
  if (s.game === 'unfinished') return [first, other ? `${more} ${other}` : more + strange, 'Continue', 'install'];
  if (s.game === 'missing') return [first, more]; // he has to have it here before anything can be installed
  // His save goes with that copy. Of a save that is not there nothing is said.
  if (s.game === 'foreign') return ["This isn't the store's copy of the game", more, ...more.includes('copy your save') ? ['Copy my save', 'copy-save'] : []];
  if (other && !s.mod?.newer) return [`${s.model} connected`, other, 'Install', 'install'];
  if (lacksItsData(s)) return [`${s.model} connected`, s.says]; // the mod alone is of no use then
  const [text, word, what = 'install'] = s.mod ? ofTheMod(s) : ["The game is there. The co-op mod isn't installed yet.", 'Install'];
  return [`${s.model} connected`, text + strange, word, what];
}
// Of a modded game that is whole nothing is said but that its mod is a newer one.
const lacksItsData = (s) => s.game === 'modded' && !!s.says && !s.mod?.newer;
function ofTheMod({ mod, says }) {
  const it = mod.version === '?' ? 'A co-op mod' : `Co-op mod ${mod.version}`;
  const ours = mod.current || mod.version === version, word = ours ? 'Install again' : `Update to ${version}`;
  if (mod.newer) return [mod.off ? `${says} It is turned off.` : says, 'Get the newest program', newest ? 'update' : 'releases'];
  if (mod.off) return [`${it} is installed, but turned off.`, ...mod.current ? ['Turn it on', 'on'] : [word]];
  if (mod.current) return [`${it} is installed. Everything is up to date.`, word];
  // Whoever brings an older one up to date plays with somebody, and different ones don't play together.
  return [ours ? `${it} is installed, but something of it is missing.` : `${it} is installed. All players need ${version}.`, word];
}

// Ten times a second another number. It is put into the line that stands there: drawn softly, over a quarter of a second, the line would never be quite there, and flicker.
function hasRead(text) {
  if (!looking) return;
  const was = reading, line = $('says');
  reading = text;
  if (was && line.textContent === was) say(line, text); else draw();
}

const draw = () => softly(drawNow);
function drawNow() {
  if (showing !== 'start') return;
  const there = now?.headset === 'there', alone = isAlone(), files = isFiles();
  let [title, text, word, what] = told(now);
  if (files) what = 'files';
  const comes = source(what);
  if (files) {
    word = comes.isFetched ? 'Download and create files' : 'Create files';
    if (!there) [title, text] = ['Create files only', ''];
  }
  say($('title'), title); $('title').className = '';
  if ($('title').offsetHeight > 40) $('title').className = 'long';
  say($('says'), text); $('says').className = reading && text === reading ? 'counts' : '';
  $('how').hidden = now?.headset !== 'none' || files || !!reading;
  $('anyway').hidden = !['releases', 'update', 'on'].includes(what) || !!now.older; say($('anyway').firstElementChild, `Install ${version} ${what === 'on' ? 'again' : 'all the same'}`);
  $('turn-on').hidden = !there || now.game !== 'modded' || !now.mod?.off || what === 'on';
  one('.name').hidden = !['install', 'files'].includes(what) || alone;
  drawName();
  $('files').classList.toggle('open', files);
  const extra = drawExtra(what === 'install' ? now.tailscale : null);
  drawSource(comes, word);
  // What an installation means for the save, whatever is chosen now. Not when nothing can be installed, or nobody has looked yet.
  drawStays(now?.older?.loses ?? '', now?.older ? now.older.save : !canPlay() ? '' : now.closed ? 'You are asked before anything of your save is deleted.' : 'Your save and settings stay.');
  $('choices').className = alone ? 'alone' : ''; $('choices').hidden = alone && !extra && !comes;
  if (comes?.from === 'folder' && looked !== folder + comes.install) lookIn(); // what is right for the one is not always right for the other
  makeRoom();
  drawPaths();
  drawSmallThings(there);
  drawBottle(word, what, comes?.from === 'folder' && !fits && !comes.gets);
  drawHim(there, word);
  keepInSight(); // the slip about his account has come or gone
  if (renews()) tellEntered();
  drawnOnce = true;
  traceSoon();
}
// What he loses is heavier than what stays.
function drawStays(loses, stays) {
  const line = $('stays'), text = `${loses} ${stays}`.trim();
  line.hidden = !text;
  if (line.textContent === text) return;
  const heavy = document.createElement('strong');
  heavy.textContent = loses;
  line.replaceChildren(...loses ? [heavy, ' '] : [], stays);
}
// Tailscale comes along with the installation, when the program offers it: { title, text } are its words.
function drawExtra(offer) {
  const home = $('extra');
  home.classList.toggle('open', !!offer);
  if (offer) { say(home.querySelector('b'), offer.title); say(home.querySelector('small'), offer.text); }
  return !!offer;
}
const extraIsWanted = () => $('extra').matches('.open:has(:checked)');
// An installation that was cut off goes on, or only his save is missing: then there is nothing to choose.
const isAlone = () => now?.headset === 'there' && (now.save_waits || now.game === 'unfinished');
const isFiles = () => picked('what') === 'files' && !isAlone();
// Where the game comes from: { from: "headset", "meta" or "folder", can: which of them can be had, gets: the version that the mod needs comes from Meta, isHere: it has come already,
// isFetched: it has not }. That is asked for the files always, and to install when the headset needs another version of the game. Else it says nothing.
// For the files he shows the game first, on the headset or in a folder. Only when that is the store's copy, and no files can be made of it, the right version comes from Meta. "meta" is a choice of its
// own there only when an earlier time has begun with that, and no headset is there any more: he has shown the game then.
function source(what) {
  const install = what === 'install' && !!now?.older && !now.mod?.newer;
  if (!install && what !== 'files') return null;
  const isThere = now?.headset === 'there' && ['store', 'modded'].includes(now.game), isNotEnough = isThere && (!now.known || now.no_data), headset = !install && isThere && (canFetch || !isNotEnough);
  const can = { headset, meta: canFetch && (install || !headset && !!now?.fetched?.text), folder: true };
  // What he has said counts again as soon as it can be had.
  const usual = headset ? 'headset' : can.meta ? 'meta' : 'folder', isHere = !!now?.fetched?.all, from = install && isHere ? 'meta' : can[wish] ? wish : usual;
  const gets = from === 'meta' || !install && (from === 'headset' ? isNotEnough : canFetch && isShown);
  return { install, can, isHere, from, gets, isFetched: gets && !isHere };
}
// word: what stands on the label.
function drawSource(s, word) {
  $('older').classList.toggle('open', !!s?.install);
  const account = $('account'), wasHidden = account.hidden;
  const goes = !s?.isFetched;
  if (goes && !wasHidden && drawnOnce) fades(account);
  account.hidden = goes;
  if (!s) return;
  const { install, can, isHere, from, gets, isFetched } = s, home = install ? $('older') : $('files'), nothingToAsk = install && isHere;
  if (!install) $('source').parentNode.classList.toggle('three', can.meta);
  for (const r of order.elements[install ? 'from' : 'source']) {
    r.disabled = !can[r.value]; r.checked = r.value === from;
    r.parentNode.hidden = nothingToAsk || r.value === 'meta' && !can.meta;
  }
  say(home.querySelector('b'), nothingToAsk ? now.fetched.text : install ? `Take version ${needs} from` : 'Take the game from');
  home.querySelector('.folder').hidden = from !== 'folder';
  // Between what he has shown and what happens then. What the headset has instead stands above already, but not that data are missing in the store's copy.
  if (!install) say(home.querySelector('.offer'), from === 'folder' && !gets && !fits ? orTheHeadset() : from === 'meta' || !isFetched ? '' : `${from === 'headset' && now.no_data && !lacksItsData(now) ? "The game's data isn't on the headset. " : ''}The installer can get version ${needs} from Meta.`);
  drawWay(home.querySelector('.how'), !gets || nothingToAsk ? [] : isHere ? [now.fetched.text] : wayOverMeta(install, word));
  account.classList.toggle('high', now?.headset === 'there' && isInBun());
  if (wasHidden && !account.hidden && drawnOnce) move(account, [{ transform: 'translateY(14px)', opacity: 0 }, {}], 260, { easing: SOFT });
}
// Without a headset nobody knows that one is enough. And when it is connected and isn't ready yet, why.
const orTheHeadset = () => now?.headset === 'there' ? '' : now?.headset === 'none' ? 'Or connect the headset that has the game.' : `${told(now)[0]}.`;
// There is a game that can be played: not when something was cut off, or when it or its data aren't there.
const canPlay = () => now?.headset === 'there' && ['store', 'modded'].includes(now.game) && !now.no_data;
// What will happen, one after the other.
function wayOverMeta(install, word) {
  const some = now?.fetched?.text.replace(/\.$/, ''), play = canPlay() ? ' You can play meanwhile.' : '';
  return [
    install ? `Press ${word}. Meta's sign-in page opens in your browser. Use the account that bought the game.` : `Press "${word}" and sign in at Meta in your browser, with the account that bought the game.`,
    (some ? `${some}, the rest is downloaded.` : 'The game is downloaded, 2.5 GB.') + play,
    ...install ? ['You are asked once more before your headset is changed.'] : []];
}
function drawWay(list, all) {
  if (all.join() === [...list.children].map((l) => l.textContent).join()) return;
  list.classList.toggle('one', all.length === 1);
  list.replaceChildren(...all.map((t) => { const li = document.createElement('li'); li.textContent = t; return li; }));
}
// The lowest line and what lies above it. What makes no sense now isn't there. But the slip about his save always has the same three things on it, and says why one of
// them can't be done.
function drawSmallThings(there) {
  const modded = there && now.game === 'modded';
  one('[data-do="restore"]').hidden = !modded && !(there && now.game === 'unfinished');
  drawWhatCanBePressed();
  drawWhetherOneCan();
}
// A slip that goes back is still seen for a moment, and nobody can press anything on it any more: so long it stays as he has read it.
function drawWhatCanBePressed() {
  const stays = (b) => !!b.closest('.slip.gone:not([hidden])');
  for (const b of document.querySelectorAll('[data-do]')) if (!stays(b)) b.disabled = busy;
  $('turn').disabled = busy && !renews(); // his name has gone along already
  for (const [b, usual, why] of [[one('[data-do="copy-save"]'), 'The one on your headset stays as it is.', whyNot(false)], [$('earlier'), 'You choose one of the copies on this PC.', whyNot(true)]]) {
    if (!stays(b)) { b.disabled = !!why; say(b.lastElementChild, why || usual); }
  }
}
// Why his save can't come to this PC now, or (back) none from here into the game. Empty: it can.
function whyNot(back) {
  if (busy) return 'Something else is being done.';
  if (now?.headset !== 'there') return 'Connect your headset first.';
  const { game, mod, save_waits, save_to_come } = now, byTheMod = back || save_to_come; // it is the mod that puts it into the game
  if (game === 'missing') return "H3VR2 isn't on this headset.";
  if (game === 'unfinished') return 'Press Continue first.';
  if (save_waits) return 'Press "Put my save back" first.';
  if (game === 'foreign') return back ? "The game from the store has to be there first." : ofTheGame(now)[3] ? '' : 'There is no save in this copy of the game.';
  if (byTheMod && game === 'modded' && !mod) return 'Install the mod again first.';
  if (byTheMod && mod?.off) return 'Turn the mod on first: it puts the save back.';
  return back || !save_to_come ? '' : 'Open the game once: your save goes in then.';
}
// On the bottle, too, the word is as large as it fits.
function fitWord(on) {
  let size = 37;
  do on.style.fontSize = --size + 'px'; while ((on.scrollWidth > on.clientWidth || on.scrollHeight > on.clientHeight) && size > 16);
}
// The label lies there from the beginning. As long as nothing can be done it is pale, and says for what it waits.
function drawBottle(word, what, isMissing) {
  go.dataset.what = what ?? '';
  stand.classList.toggle('away', !word);
  if (busy && !renews()) return; // it is on its way, or there
  const why = renews() ? 'The new version comes first' : tag.inert ? 'Press Close first' : !word ? waitsForWhat() : judged === 'long' ? 'Up to 32 characters' : isMissing ? 'Choose the folder first' : '';
  comesOff(word || 'Install', { off: !!why, why, stays: ['releases', 'update'].includes(what), still: word === 'Install again' && !!now?.mod?.current });
}
function waitsForWhat() {
  if (reading) return 'Still reading the game';
  if (!now) return 'Looking for your headset';
  if (now.headset === 'there') return now.game === 'foreign' || lacksItsData(now) ? "The store's game first" : /^Another account/.test(now.says) ? 'Another account has it' : "The game isn't there yet";
  if (now.headset === 'silent' && !/^[^.]*doesn't answer/.test(now.says)) return 'Waits for your headset'; // it says something else about that
  return { none: 'Connect your headset first', asks: 'Allow this PC in the headset', several: 'Leave only one connected' }[now.headset] ?? "The headset doesn't answer";
}
// What he has pressed on the pad or on one of the slips, and not on the label: that goes to the bottle with a word of its own.
const OTHERS = { install: 'Install', on: 'Turn it on', restore: 'Restore', logs: 'Save logs', 'copy-save': 'Copy my save', 'save-from-pc': 'Put it back' };
const isInBun = () => now.game === 'modded' && !!now.mod || now.game === 'unfinished';
// He gets up as far as there is something to do for him. He lies in his bun already when the mod is there.
let greeted = false, served = Promise.resolve(); // served: the bun that comes just now is there
function drawHim(there, word) {
  if (serving) return;
  const inside = there && isInBun();
  const pose = () => {
    if (inside) lying();
    dog.classList.toggle('full', inside); dog.dataset.at = inside ? 'high' : 'start';
    stand.classList.toggle('high', inside);
    $('guy').dataset.pose = inside || !greeted ? 'away' : word ? 'up' : now?.headset === 'asks' ? 'half' : 'peeps';
    flow.at = !inside ? 0 : now.game === 'unfinished' ? flow.at > 0 && flow.at < 12 ? flow.at : 5.2 : 12;
    squeeze(flow.at, true); measure();
    mood(now?.mod?.off ? 'shut' : 'bored');
  };
  if (dog.classList.contains('full') === inside || !drawnOnce) pose(); else served = serve(pose).then(draw);
}

// How large his name stands there. A sign counts as two letters at most, of however many characters it is: a flag, or a picture of several. In some scripts one is wider than that. So when the end
// would be cut off the name gets smaller, but not smaller than by all of its characters, and never smaller than can be read. Where the switch takes room from it, all of it is seen before that if it can
// still be read then.
function drawName() {
  const field = $('name'), name = typedName(), size = (n) => Math.min(22, 600 / Math.min(64, n)), sides = shapes.sides?.length;
  // Nothing but such signs: then those of mainland China are cut to the size of the others. The letters that an input program puts there while he writes the next sign change nothing in it.
  const isPure = !!sides && (/^[\p{Script=Han}\s]+$/u.test(name) || isWriting && field.classList.contains('pure')), cut = isPure && field.lang === 'zh-CN' ? .952 : 1;
  if (!field.clientWidth || sized === (sized = [name, field.lang, field.clientWidth, sides, isPure].join())) return;
  field.classList.toggle('pure', isPure);
  if (!name) { field.style.fontSize = ''; return; }
  const least = sides ? Math.min(12, size(name.length)) : size(name.length);
  let now = size([...new Intl.Segmenter().segment(name)].reduce((n, s) => n + Math.min(2, s.segment.length), 0));
  while (field.style.fontSize = now * cut + 'px', field.scrollWidth > field.clientWidth && now > least) now = Math.max(least, now - .5);
}

// What stands in the field. Half a character, which a page can have and no file, is a question mark in a box there, and so it is in the game.
const typedName = () => $('name').value.replace(/\p{Surrogate}/gu, '\ufffd');
// It is asked again and again, because the answer can be another one for the same name: he has added a language in the settings of Windows, or another headset is on the cable.
async function judge() {
  const name = typedName(), mine = chosen, says = await invoke('judge_name', { name, typed, chosen }), note = $('name-note'), at = $('name').scrollLeft, before = shapes.sides?.length;
  const holds = chosen === mine;
  if (holds) chosen = says.chosen; // also when he has typed on: without such a sign it held no longer
  if (name !== typedName()) return; // he has typed on in the meantime
  if (!holds) return judge(); // this answer was about another choice
  if (answered === (answered = JSON.stringify([name, says]))) return;
  judged = says.is; shapes = says;
  // He sees the signs as the others will see them.
  if (says.lang) $('name').lang = says.lang; else $('name').removeAttribute('lang');
  drawWays();
  // What becomes of him without a name stands in the empty field. Blanks, and what nobody can see, hide that, and are none either.
  say(note, judged === 'long' ? ': up to 32 characters' : judged === 'none' && name ? ': none. You are Player and a number' : ', shown above your head');
  note.classList.toggle('wrong', judged === 'long'); $('name').ariaInvalid = String(judged === 'long');
  draw();
  $('name').scrollLeft = at; // of a name that is longer than the field he sees the same part
  if (says.sides.length !== before) showWhereHeWrites();
}
// The switch has come or gone, and a long name has another size and more room or less: what he sees of it is still that part in which he writes. No field says where that is, so it is measured.
// (A name from the right is never so long.)
function showWhereHeWrites() {
  const field = $('name'), pen = document.createElement('canvas').getContext('2d'), long = (text) => pen.measureText(text).width;
  if (document.activeElement !== field || field.scrollWidth <= field.clientWidth) return;
  pen.font = getComputedStyle(field).font;
  const caret = field.scrollWidth * long(field.value.slice(0, field.selectionDirection === 'backward' ? field.selectionStart : field.selectionEnd)) / long(field.value);
  field.scrollLeft = Math.max(caret + 8 - field.clientWidth, Math.min(caret - 8, field.scrollLeft));
}
// The ways in which the signs of his name can be drawn, side by side at the end of the field: what stands on each, and in which land it is so. Without sides there is nothing to choose, and no button.
const WAYS = { japan: ['JP', 'Japan'], china: ['CN', 'China'], taiwan: ['TW', 'Taiwan'], hongkong: ['HK', 'Hong Kong'], korea: ['KR', 'Korea'] };
const WAY = '<span aria-hidden="true"><svg width="31" height="25"><ellipse class="printed" cx="15.500" cy="12.500" rx="13.500" ry="10.800"/><path class="pen" pathLength="1" d="M23.600 4.300C18.200 1.300 8.400 1.500 4.200 7C.4 12.200 2.700 19.700 9.400 22.300C16.200 24.900 25.700 22.900 28.500 16.800C31.200 10.600 27.600 3.900 17.600 .2"/></svg><i></i></span>';
function drawWays() {
  const turn = $('turn'), { sides, shapes: is, next } = shapes, name = (way) => WAYS[way][1];
  turn.hidden = !sides.length;
  if (turn.hidden) return;
  if (turn.childElementCount !== sides.length) turn.innerHTML = WAY.repeat(sides.length);
  one('.name').style.setProperty('--sides', sides.length);
  const now = `The characters in this name are drawn as in ${name(is)}.`, other = (way) => `${now} Press to draw them as in ${name(way)}.`;
  turn.ariaLabel = other(next); // this is what is read out, and what stands on it is only for the eye
  for (const [n, way] of sides.entries()) {
    const half = turn.children[n];
    half.classList.toggle('on', way === is); half.title = way === is ? now : other(way); say(half.lastElementChild, WAYS[way][0]);
  }
}
// By mouse he takes the one that he presses, and the ringed one stays; by keyboard it goes on to the next one. Pressed on one and let go on another is a press on none, as with any two buttons.
async function turnShapes(e) {
  const way = e.detail ? shapes.sides[[...$('turn').children].findIndex((half) => half.contains(e.target))] : shapes.next;
  if (way && way !== (chosen ?? shapes.shapes)) { chosen = way; await judge(); }
}
let looking = null; // the first look at a headset can take a minute: meanwhile nobody asks again
async function look() {
  const s = await (looking ??= invoke('look').finally(() => { looking = null; }));
  const read = reading, name = s.name || remembered;
  reading = '';
  if (busy || showing !== 'start') return;
  const another = !typed && $('name').value !== name && document.activeElement !== $('name');
  // What he has chosen was about the one of before. That one comes back when only the cable was out for a moment, and with it what he has chosen.
  if (another) { chosenFor.set($('name').value, chosen); $('name').value = name; chosen = chosenFor.get(name) ?? null; }
  judge();
  if (!read && JSON.stringify(s) === JSON.stringify(now)) return;
  now = s;
  stir(); draw();
}
// Of a path that is too long the end counts: there he finds his own names again. So it is, too, of a single name that is too long.
function drawPath(home, path) {
  home.title = path;
  say(home, path);
  for (let rest = path; home.scrollWidth > home.clientWidth && rest;) {
    const [, folder, others] = /^([^\\]*\\|.[ .]*)(.*)$/su.exec(rest);
    rest = others; say(home, (folder.endsWith('\\') ? '\u2026\\' : '\u2026') + rest);
  }
}
function drawPaths() {
  for (const home of document.querySelectorAll('.folder .path')) { home.hidden = !folder; drawPath(home, folder); } // hidden first: that has no width
  drawPath(one('#to .path'), target);
}
// To install only the version counts that the mod needs. For the files any of the store's will do, because that one can come from Meta then.
// again: it is the same folder, and what is in it can be different by now. Until that is known what he has read about it stays.
let looked = '', looks = 0;
async function lookIn(again) {
  const exact = !!source(isFiles() ? 'files' : 'install')?.install, mine = ++looks;
  looked = folder + exact; if (!again) fits = isShown = false;
  const r = await invoke('look_in', { folder, target, exact });
  if (mine !== looks) return;
  softly(() => {
    fits = r.fits; isShown = r.is_shown;
    for (const note of document.querySelectorAll('.folder .note')) { say(note, r.says); note.className = r.fits ? 'note right' : folder && !(isShown && canFetch) ? 'note wrong' : 'note'; }
    drawNow();
  });
}
// He has been in another window, or something has been done with it: what is in his folder can be different.
const lookAgain = () => { if (folder && showing === 'start' && !busy) lookIn(true); };

// The rest of what he should know about his account, on a large flag: until he has put it away nothing else can be pressed.
const MORE = ['It is used for who you are, the list of your games, and this game: its page, its versions and its files.',
  'The account has to own the game. It doesn\'t have to be the one on your headset.',
  'The key is encrypted for your Windows user. Beside it lie your account\'s number and the list of your games, not encrypted.',
  'All of it is deleted when the files are here, when it stops for any reason, or, after a crash, the next time you open this program.',
  'Your browser can stay signed in at Meta, as after every sign-in. If this isn\'t your PC, sign out there too, or use a private window.',
  'Deleting it here doesn\'t end the sign-in at Meta. You can do that in the security settings of your Meta account.'];
function tellMore() {
  const close = button('Close', tellNoMore, 'main');
  setApart(true);
  hang({ title: 'Your Meta account', text: MORE.join('\n') }, [close], () => [{ left: 398, width: 456, side: '' }], 480);
}
function tellNoMore() {
  setApart(false);
  unflag(); $('more').focus({ preventScroll: true });
}

// What has come of something that needs no work to be watched, or why it has not begun.
const message = (text, wrong) => softly(() => {
  say($('message'), text);
  $('message').className = wrong ? 'note wrong' : 'note';
  makeRoom();
});
// The pad does not get any longer than its place on the sheet. Everything has room on it, in every state, so nothing goes by itself while he reads. Only a message can
// need more: that is the answer to what he has pressed, and for as long as it stands there small words give way to it, first those about what he hasn't chosen.
function makeRoom() {
  const lacks = () => [order, $('message')].some((e) => e.scrollHeight > e.clientHeight + 1);
  order.classList.remove('close', 'tight');
  for (const how of ['close', 'tight']) if (lacks()) order.classList.add(how);
}
let patience = 0; // until the program says its first word it can take some seconds: then the bottle is shaken
function hurryUp(on) {
  clearTimeout(patience);
  stand.classList.remove('shaken');
  if (on) patience = setTimeout(() => {
    stand.classList.add('shaken'); message('One moment');
    if (order.className) message(''); // that is not worth it that anything gives way to it
  }, 950); // the label has landed by then
}
// more: what else is in the job. The game comes from where he has said, unless this says something else about it.
async function begin(what, more = {}) {
  if (busy) return;
  if (what === 'update') return renew();
  busy = true; stir(); message(''); closeCard(); hideCopies();
  if (showing === 'start') { if (!unread) lines.replaceChildren(); unread = false; detailsBeginAnew(); } else log('cut', ''); // what goes on after a failure is written below that
  if (what !== (showing === 'start' ? go.dataset.what : job?.what)) dress(OTHERS[what]);
  sticks();
  drawWhatCanBePressed();
  const { from, gets = false } = source(what) ?? {};
  job = { what, name: typedName().trim(), typed, chosen, tailscale: what === 'install' && extraIsWanted(), folder: from === 'folder' ? folder : null, meta: gets, goes_on: what === 'files' && from === 'meta', target, ...more };
  hurryUp(showing === 'start');
  await served; // else the mustard would come onto an empty bun
  const wrong = await invoke('begin', { job });
  if (wrong) said.failed({ text: wrong, again: false }); // else it speaks for itself from now on, below
}
// It has come to an end before there was anything to see: that is said on the pad.
async function endsOnThePad(text, wrong) {
  hurryUp(false);
  busy = false; job = null;
  await looking; // that was before it had ended
  await whatIsKnown();
  message(text, wrong);
}
// The first page as the work has left the headset. The program knows that already, so nothing is read for it; and if it is not so any more the next look says it. Only when
// nobody knows it (the cable is out) that look has to come first.
async function whatIsKnown() {
  now = await invoke('known');
  judge(); draw();
  if (!now) await look();
}

// ================================================================ A newer version of this program
// One line beside its own version: which one is out; when he wants it, how far it is; and in the window of the new one, that it has come. Everything else stays as it
// is meanwhile, only that nothing else can be begun. What he enters until the new one opens goes along.
let newest = '', unread = false; // unread: it has failed, and why is still to be read: it stands at the beginning of the next receipt
const renews = () => busy && job?.what === 'update';
function tellNews(text, amount = '', state = 'out') {
  const [what, much] = $('news').children;
  say(what, text); say(much, amount);
  $('news').dataset.now = state; $('news').hidden = showing !== 'start' || !text;
}
const tellEntered = () => invoke('entered', { all: { name: typedName(), typed, chosen, what: picked('what'), source: wish, folder, target: target === usual ? '' : target, extra: one('#extra input').checked } });
async function renew() {
  busy = true; job = { what: 'update' }; stir(); message('');
  lines.replaceChildren(); unread = false;
  tellNews(`Getting ${newest}`, '', 'comes'); $('halt').focus({ preventScroll: true });
  draw();
  const wrong = await invoke('begin', { job });
  if (wrong) hasNotCome(wrong);
}
// It has failed, or he has stopped it. This one goes on, and the other one is still out.
function hasNotCome(why) {
  const wasThere = $('halt') === document.activeElement;
  busy = order.inert = false; job = null; unread = !!why;
  if (why) log('careful', why);
  tellNews(`${newest} is out`); message(why ?? '', true); draw();
  if (wasThere) one('[data-do="update"]').focus({ preventScroll: true });
}
// This window has taken the place of that of an earlier version, which has handed over what stood in it.
function takesOver({ entered, in_the_downloads }) {
  const was = entered ?? {};
  if (was.typed || was.chosen) { typed = !!was.typed; chosen = was.chosen ?? null; $('name').value = was.name ?? ''; }
  if (was.what) order.elements.what.value = was.what;
  wish = was.source ?? ''; folder = was.folder ?? ''; target = was.target || target;
  one('#extra input').checked = was.extra ?? true;
  tellNews(`Updated to ${version}`, '', 'came');
  if (in_the_downloads) message("This is the new version. It is in your Downloads folder, because it couldn't be put where the old one is. Open this one from now on.");
}

// ================================================================ Below the sheet: how far it is, and what is being run
// "Details" lets two slips come out at the lower end of the sheet, and in again: the order, on which every step is ticked off, and a receipt with everything
// that is run and answered. The window reaches that far down from the beginning; as long as they are behind the sheet nothing is seen there.
const slips = $('slips'), bill = $('bill'), tape = $('tape'), lines = $('lines');
let wanted = false, out = false; // whether he wants to see them, which stays so as long as the window lives; and whether they are out: only while there is something to tell
const detailsAgain = $('details').cloneNode(true); // the same beside the buttons at the end
detailsAgain.id = '';

function showDetails(on) {
  if (!on && slips.contains(document.activeElement)) (showing === 'done' ? detailsAgain : $('details')).focus({ preventScroll: true });
  wanted = on; byItself = false;
  for (const b of [$('details'), detailsAgain]) { b.ariaExpanded = String(on); b.textContent = on ? 'Hide details' : 'Details'; }
  showSlips();
}
// It has failed: what is to be known about that stands there. Once in each run: whoever closes it then has seen it.
let shownOnce = false, byItself = false;
function detailsOfTheFailure() {
  if (!shownOnce && !wanted) { showDetails(true); byItself = true; }
  shownOnce = true;
}
// The next run begins as he has left it himself.
function detailsBeginAnew() {
  if (byItself) showDetails(false);
  shownOnce = false;
}
function showSlips() {
  const comes = wanted && showing !== 'start' && !$('along').classList.contains('waits');
  if (comes === out) return;
  out = comes;
  slips.inert = !out;
  unmark();
  if (out) comeOut(); else goIn();
  keepInSight(300);
}
// First they are painted as they will be seen, still behind the sheet, and that takes some frames. Else the way would be half over when the first of it is seen.
async function comeOut() {
  drawBill(); fitSlips();
  follows = true; toTheEnd();
  if (!quiet()) {
    slips.classList.add('near');
    for (let n = 0; n < 2; n++) await new Promise(requestAnimationFrame);
    if (!out) return;
  }
  slips.classList.add('out');
  setTimeout(() => slips.classList.remove('near'), 400);
  scroll(700, 300);
  invoke('window', { what: 'whole' });
  traceSoon();
}
// The very first time takes longest. So once, while nobody waits for anything, they are painted where nobody sees them.
function rehearse() {
  if (quiet() || out) return;
  slips.style.setProperty('--below', LONGEST + 'px'); slips.classList.add('near');
  setTimeout(() => { if (!out) slips.classList.remove('near'); }, 300);
}
function goIn() {
  slips.classList.remove('near', 'out');
  scroll(flag.hidden ? 700 : SHEET.top - 8, 300); // when he is asked something he sees what about: on a low screen that is not at the lower end
  traceSoon();
}

// ---------------------------------------------------------------- the order
let draft = { steps: [], began: 0, ended: 0, how: '', waits: '', seen: '' }; // how: it has ended: "done", "failed" or "stopped". waits: for whom. seen: which entry has been brought into sight, and in which state
const clock = (time) => new Date(time).toTimeString().slice(0, 5), lasted = (ms) => { const s = Math.max(0, Math.round(ms / 1000)); return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`; };
function newBill() {
  draft = { steps, began: Date.now(), ended: 0, how: '', waits: '', seen: '' };
  bill.lastElementChild.replaceChildren(...steps.map((s, i) => {
    s.entry = document.createElement('li');
    s.entry.innerHTML = `<i>${i + 1}</i><svg width="14" height="14"><path pathLength="1" d="M1 6.500C3 8.500 4.500 10 5.500 12.500C8 6.500 11 2 16 -1.500"/><path pathLength="1" d="M1.500 2C5 5 8.500 8.500 12 12.500M12.500 1.500C8.500 5 5 8.500 1.500 13"/></svg><p><span class="unseen"></span><b></b><small></small></p><span></span>`;
    return s.entry;
  }));
  drawBill();
}
function drawBill() {
  if (!out) return;
  const { steps, how, waits, began, ended } = draft, at = steps.findIndex((s) => !s.over), now = how ? ended : Date.now(), before = how && !steps.some((s) => s.now || s.over);
  steps.forEach((s, i) => {
    const is = s.over ? 'over' : i !== at || before ? '' : how ? how === 'failed' ? 'broken failed' : 'broken' : s.now || waits ? 'now' : '', [state, name, more] = s.entry.querySelector('p').children;
    if (s.entry.className !== is) s.entry.className = is;
    say(state, { over: 'Done: ', now: 'Now: ' }[is] ?? (is && 'Stopped: '));
    say(name, s.over ? s.what : s.now ? s.doing : s.text);
    if (s.over) name.title ||= s.what; else if (i === at) s.entry.style.setProperty('--part', s.part ?? 0);
    say(more, !is || s.over ? '' : how ? `Stopped here${s.much ? `, at ${s.much}` : ''}` : waits || (s.much ? `${s.much}, since ${clock(s.since)}` : `Since ${clock(s.since)}`));
    more.className = is === 'now' && waits ? 'pen' : '';
    say(s.entry.lastElementChild, s.over ? s.took === null ? '' : lasted(s.took) : s.now ? lasted(now - s.since) : '');
  });
  const [head, all] = bill.firstElementChild.children;
  say(head, !steps.length ? 'Before the first step' : at < 0 ? 'All done' : before ? 'Stopped before step 1' : `${how ? 'Stopped at step' : 'Step'} ${at + 1} of ${steps.length}`);
  say(all, lasted(now - began));
  const seen = [at, steps[at]?.now, waits, how].join();
  if (seen !== draft.seen) { draft.seen = seen; bringIntoSight(); }
}
// The entry on which it is, and as many of those before and after it as there is room for. An entry is there as a whole or not at all: the first one begins at the
// upper edge, and the list ends at a rule.
function bringIntoSight(atOnce) {
  if (!below) return;
  const at = draft.steps.findIndex((s) => !s.over);
  showEntries((tops, room) => {
    const last = tops.length - 2, on = at < 0 ? last : at;
    let from = on, to = on;
    const fits = (a, b) => a >= 0 && b <= last && tops[b + 1] - tops[a] <= room;
    for (let more = true; more;) {
      more = false;
      if (fits(from - 1, to)) { from--; more = true; }
      if (fits(from, to + 1)) { to++; more = true; }
    }
    return from;
  }, atOnce);
}
// choose(tops, room): which entry is the first one to be seen. tops: where each begins, and where the last one ends.
const RULE = 3; // so much of the list lies below its last entry: the end of the mustard, or the rule of the next one
function showEntries(choose, atOnce) {
  const list = bill.lastElementChild, all = [...list.children], place = (e) => e.getBoundingClientRect(), look = getComputedStyle(bill);
  if (!all.length) return;
  const zero = place(all[0]).top, tops = [...all.map((e) => place(e).top - zero), place(all.at(-1)).bottom - zero];
  const room = parseFloat(look.maxHeight) - parseFloat(look.paddingBottom) - (place(list).top - place(bill).top) - RULE + .5, first = choose(tops, room);
  let end = first + 1;
  while (end < all.length && tops[end + 1] - tops[first] <= room) end++;
  list.style.height = first || end < all.length ? tops[end] - tops[first] + RULE + 'px' : '';
  if (Math.abs(list.scrollTop - tops[first]) > 1) list.scrollTo({ top: tops[first], behavior: atOnce || quiet() ? 'auto' : 'smooth' });
}
// He has turned the wheel over it: it comes to rest at the next entry.
function settleEntries() {
  const list = bill.lastElementChild, { scrollTop } = list, atTheEnd = scrollTop > 1 && scrollTop + list.clientHeight > list.scrollHeight - 2;
  showEntries((tops, room) => tops.findIndex((top, i) => atTheEnd ? tops.at(-1) - top <= room : (top + tops[i + 1]) / 2 > scrollTop));
}
function waitsFor(whom, title) {
  draft.waits = whom;
  if (title) log('ask', title);
  drawBill();
}
function billEnds(how) { Object.assign(draft, { how, ended: Date.now(), waits: '' }); drawBill(); }
setInterval(() => { if (out && !draft.how && !document.hidden) drawBill(); }, 1000);

// ---------------------------------------------------------------- the receipt
const MOST = 3000, SIGNS = { good: '  \u2713 ', careful: '  ! ', ask: '  ? ', run: '  > ', plain: '    ', head: '', cut: '' };
function log(mark, text) {
  const line = document.createElement('div');
  line.className = mark === 'plain' && text.startsWith('adb:') ? 'adb' : mark;
  line.textContent = (SIGNS[mark] ?? SIGNS.plain) + text;
  lines.append(line);
  if (lines.childElementCount > MOST) { lines.firstElementChild.remove(); reached = 0; }
  catchUp();
}
// The newest line stays in sight, unless he has scrolled up or is marking something. What is marked stays so until he presses somewhere else.
// Only who goes up from where it has come to by itself has scrolled: lines that come in the same moment do not count.
let follows = true, holds = false, reached = 0, due = 0; // holds: the button of the mouse is down in it. reached: where it has come to
const atTheEnd = () => lines.scrollHeight - lines.scrollTop - lines.clientHeight < 24;
const isMarked = () => { const s = getSelection(); return !s.isCollapsed && s.containsNode(lines, true); };
const unmark = () => { if (isMarked()) getSelection().removeAllRanges(); };
const catchUp = () => { due ||= setTimeout(() => { due = 0; if (out) toTheEnd(); }, 40); };
function toTheEnd() {
  if (follows && !holds && !isMarked()) { lines.scrollTop = lines.scrollHeight; reached = lines.scrollTop; }
  showEnds();
  traceSoon();
}
function showEnds() {
  $('newest').hidden = atTheEnd();
  lines.style.setProperty('--above', Math.min(20, lines.scrollTop) + 'px');
  lines.style.setProperty('--under', clamp(lines.scrollHeight - lines.scrollTop - lines.clientHeight, 0, 20) + 'px');
}
async function copyAll() {
  const text = await invoke('clean', { text: [...lines.children].map((l) => l.textContent).join('\r\n') }); // it goes to somebody else: without his name
  let done = true;
  // The browser lets a page write there when somebody has pressed a button in it, so the program has to allow it nothing. If it does not, there is the older way.
  try { await navigator.clipboard.writeText(text); } catch {
    getSelection().selectAllChildren(lines);
    done = document.execCommand('copy');
    if (done) getSelection().removeAllRanges(); // else it stays marked, and he can do it himself
  }
  say($('copy'), done ? 'Copied' : 'Press Ctrl+C');
  setTimeout(() => say($('copy'), 'Copy all'), 1600);
}

// ================================================================ While it works
// What is being done, in large letters below the flags; and what he has to do meanwhile: nothing.
const LONG = 12000; // without a word for so long: it is said that this is as it should be
let silence = 0;
// percent: so much of the game has come from Meta, out of the same number as the amount.
function nowDoing(text, amount = '', percent) {
  const leaveIt = 'Leave the cable in and don\'t open the game yet.', isHere = percent !== undefined;
  const noCable = job?.what === 'files' && (!!job.folder || hasShown());
  headline(text, amount);
  clearTimeout(silence);
  if (isMetas()) return meanwhile(/, (goes on at|waiting for) /.test(amount) ? 'No connection. The download goes on by itself when the internet is back.' : isHere ? `${percent}% downloaded.` : '', isHere || !allIsHere());
  meanwhile(noCable ? '' : leaveIt);
  silence = setTimeout(() => meanwhile(`This one takes a while.${noCable ? '' : ' ' + leaveIt}`), LONG);
}
// It always has one line, and stands at the same place below the flags. What is too long for that gets smaller letters, then fewer words, and at last it ends with
// dots: all of it is in the details.
const atWork = { title: ['', ''], hint: [''], room: 0 }; // what the two lines say, and how wide they can be
function headline(text, amount) {
  atWork.title = [text, amount];
  const line = $('now'), [what, much] = line.children;
  say(much, amount);
  for (const words of [text, text.split(/[,:] /)[0]]) {
    say(what, words);
    for (let size = 18; size > 14; size -= .5) { line.style.fontSize = size + 'px'; if (hasRoom(what)) return; }
  }
}
// scrollWidth and clientWidth are whole numbers, and for a tenth of a px too much the browser puts dots in the place of three letters.
const hasRoom = (e) => { const all = document.createRange(); all.selectNodeContents(e); return all.getBoundingClientRect().width <= e.getBoundingClientRect().width + .01; };
// powered: the program of other people does it. If there is ever no room for that beside the text it gives way.
function meanwhile(text, powered = false) {
  atWork.hint = [text, powered];
  const line = $('cable');
  say(line.firstElementChild, text);
  $('powered').hidden = !powered; line.hidden = !text && !powered;
  if (text && powered && line.offsetHeight > 30) $('powered').hidden = true;
}
// The buttons beside them get other words ("Hide details"), or go: then there is another room for both, and nobody says a new word perhaps for a quarter of an hour.
new ResizeObserver(([{ contentRect: { width } }]) => {
  if (width === atWork.room) return;
  atWork.room = width;
  if (width) { headline(...atWork.title); meanwhile(...atWork.hint); }
}).observe($('now').parentElement);
// For the files he has shown the game, and the right version comes from Meta: from then on nobody needs the headset or his folder. But he can have shown the right one after all.
const hasShown = () => job.goes_on || job.what === 'files' && job.meta && !!stepOf('find')?.over && !stepOf('sign-in')?.what?.startsWith('Not needed');
const stepOf = (id) => steps.find((s) => s.id === id);
// He signs in, or the game comes from Meta: for that nobody needs the headset.
const isMetas = () => ['sign-in', 'fetch'].includes(running()?.id);
// So it is called when nobody has to sign in, because all of it is on this PC. When a file turns out to be damaged the step gets its usual name.
const allIsHere = () => steps.find((s) => s.id === 'sign-in')?.doing === 'Checking the files on this PC';
const hush = () => clearTimeout(silence);

// ---------------------------------------------------------------- a large flag, stuck in where the mustard has stopped
// asked: what stands on it, { title, text, losses, tick, both, bad, elsewhere }, and the buttons that answer it; onLabel: which of these stands on the label; beneath: what has to be asked again after it.
let asked = null, onLabel = null, beneath = null;
function ask(e, ...buttons) {
  asked = [e, ...buttons]; onLabel = belongsOnTheLabel(e, buttons);
  const [x, y] = way[Math.max(0, drawn - 1)], held = e.both ? buttons : buttons.slice(0, 1), other = onLabel && buttons.find((b) => b !== onLabel);
  beside(other); $('along').classList.toggle('asks', !!e.both && !!e.losses);
  const places = () => [...leavesRoom(besideTheMustard(x), e.both), ...e.losses ? [acrossTheSheet(x)] : []];
  const { hangs, bottle } = hang(e, onLabel ? [] : buttons, places, y + WORK_AT + MUSTARD_AT, held);
  goes(bottle); hush();
  // Of those that don't stand on the label whatever goes on takes no press at once either: it can have come to where he has just pressed something else.
  for (const b of onLabel ? losesASave(e) ? [other] : [] : buttons) comesNew(b, TAKES, Infinity);
  if (onLabel) goesOnTheLabel(); else if (e.both) comesOff('Choose one', { off: true }); else if (e.elsewhere) comesOff(e.elsewhere[0], { off: true, why: e.elsewhere[1] }); else sticks();
  return hangs;
}
// The one that goes on stands on the label, and the other one lies beside it. But when a whole save would be lost the label says "Cancel": whoever presses what lies there without having read anything
// loses nothing, and neither does who presses Enter. Only when both of them go on (which save he wants) they are on the flag, each with what it means. What he has to do in the headset or in his browser
// stands on the label, pale: it is his turn, but not here. If there is another way out of that it is a plain button on the flag, because it is not what he should press. And when nobody has to do anything
// the label is on the bottle.
const losesASave = (e) => !!e.losses?.some((l) => l.whole);
const belongsOnTheLabel = (e, buttons) => e.both || e.elsewhere ? null : losesASave(e) ? buttons.at(-1) : buttons.find((b) => b.classList.contains('main')) ?? buttons[0] ?? null;
const goesOnTheLabel = () => comesOff(onLabel.textContent, { does: onLabel.onclick, off: onLabel.disabled, why: 'Tick the box first', stays: onLabel.onclick === back || losesASave(asked[0]) });
function beside(other) {
  one('#along > .no')?.remove();
  if (other) { other.classList.add('no'); other.classList.remove('main'); $('along').prepend(other); }
}
let hung = null; // the flag that is there: find looks for its room, and bottle is where that lies then
// buttons: those that are on it. places: where it can hang now, the best one first. down: so far its stick reaches. held: the buttons, wherever they are, that count only after the tick.
function hang(e, buttons, places, down, held = []) {
  flag.style.setProperty('--stick', down - 104 + 9 + 'px');
  say($('flag-title'), e.title);
  const large = new Map((e.losses ?? []).map((l) => [l.line, l.whole ? 'loses whole' : 'loses']));
  $('flag-text').replaceChildren(...e.text.split('\n').map((t, n) => { const p = document.createElement('p'); p.textContent = t; p.className = large.get(n) ?? ''; return p; }));
  tickFirst(e.tick, held);
  const saves = e.saves?.length === buttons.length ? e.saves : null; // he chooses one of them: beside each button stands which save that is
  flag.lastElementChild.classList.toggle('saves', !!saves);
  flag.lastElementChild.replaceChildren(...saves ? buttons.map((b, i) => whichOne(b, saves[i])) : buttons);
  flag.lastElementChild.hidden = !buttons.length;
  flag.hidden = false;
  const find = () => {
    const place = findsRoom(places(), e.bad), covers = place.left < $('version').getBoundingClientRect().right + 8;
    for (const n of [$('logo'), $('version')]) n.classList.toggle('covered', covers);
    return place;
  };
  const { left, width, bottle } = find(); hung = { find, bottle };
  scroll(SHEET.top - 8); flag.focus({ preventScroll: true }); watch(left + width / 2, 170); traceSoon();
  return { bottle, hangs: move(flag, [{ transform: 'translateY(-60px)', opacity: 0 }, { transform: 'translateY(8px)', opacity: 1, offset: .7 }, {}], 300, { easing: 'ease-out' }) };
}
// The window has come to another screen: there can be less room now, and nothing of a question may be cut off.
function hangsAnew() {
  if (flag.hidden) return;
  const was = hung.bottle, { bottle } = hung.find();
  hung.bottle = bottle;
  if (asked && bottle !== was) goes(bottle);
}
// What he loses is written as large as there is room for: a whole save in the largest letters of the window, anything else a step below that. All of the text has to be seen without a bar, and on a low
// screen it must not lie on the two buttons either. So a long one hangs across the sheet, and the longest gets smaller letters.
function findsRoom(places, bad) {
  const text = $('flag-text'), large = !!text.querySelector('.loses'), goesUp = Math.min(0, SHEET.top - 8 + innerHeight - FLOOR);
  text.style.overflow = '';
  const isClear = ({ left, width }) => !goesUp || left + width <= besideTheLabel() || flag.offsetTop + flag.offsetHeight <= 634 + goesUp;
  for (const crowded of [false, true]) for (const place of places) {
    flag.className = place.side + (bad ? ' bad' : '') + (crowded ? ' crowded' : '');
    flag.style.left = place.left + 'px'; flag.style.width = place.width + 'px'; flag.style.setProperty('--at', (place.at ?? 0) + 'px');
    const hasBar = text.scrollHeight > text.clientHeight + 1;
    if (!large && hasBar && place.slim) continue;
    if (!large) return place;
    for (let size = 40; size >= (crowded ? 22 : 28); size -= 1) {
      flag.style.setProperty('--whole', size + 'px'); flag.style.setProperty('--some', clamp(size * .56, 16.5, 21) + 'px');
      if (text.scrollHeight > text.clientHeight + 1 || !isClear(place)) continue;
      text.style.overflow = 'hidden'; // for the fraction of a px there would be a bar
      return place;
    }
  }
  return places.at(-1);
}
// So far to the right it can reach when it must not lie on the button beside the label. (Where that is before the label has come back from the bottle, too: `#along` in style.css.)
const besideTheLabel = () => RESTS.x - RESTS.w / 2 - 16 - (one('#along > .no') ?? $('stop')).offsetWidth - 8;
function whichOne(button, { when, from, files }) {
  const row = document.createElement('div'), p = document.createElement('p');
  p.textContent = (when === 'In the game now' ? '' : when + '\n') + `${from}, ${soMany(files)}`; // that one says it itself
  row.append(button, p);
  return row;
}
const soMany = (files) => files === 1 ? '1 file' : `${files} files`;
// It hangs to the side with more room, and the bottle is laid down where the flag is not.
function besideTheMustard(x) {
  const WIDE = 520, BOTTLE = 290, FRAME = 856; // there the two buttons of the window begin
  if (x <= 440) {
    const room = 990 - BOTTLE - x, width = Math.min(WIDE, room > 400 ? room : FRAME - x);
    return { left: x, width, side: '', bottle: room > 400 ? x + width + 14 : 10 };
  }
  const right = 1000 - x > BOTTLE, width = Math.min(WIDE, x - (right ? 40 : BOTTLE));
  return { left: x - width, width, side: 'left', bottle: right ? x + 14 : 10 };
}
// On a low screen the label lies above the flags of the steps (`low`), as long as the question leaves so much room beside itself. So a slim one comes first there, if it can be read like that.
function leavesRoom(place, isWide) {
  const width = besideTheLabel() - place.left;
  return !isWide && innerHeight < 604 && !place.side && width < place.width && width >= 400 ? [{ ...place, width, slim: true, bottle: place.left + width + 14 }, place] : [place];
}
// As wide as the sheet has room beside the label. The stick is behind it then, and the bottle goes half under it.
function acrossTheSheet(x) {
  const left = SHEET.left + 8, right = innerHeight < 604 ? besideTheLabel() : RESTS.x - RESTS.w / 2 - 9;
  return { left, width: right - left, side: 'across', at: clamp(x, left + 14, right - 32) - left, bottle: Math.min(right + 14, 728) };
}
// What he has to know before one of these counts.
function tickFirst(text, held) {
  const line = flag.querySelector('label'), box = line.firstElementChild;
  line.hidden = !text; line.lastElementChild.textContent = text ?? ''; box.checked = false;
  const ticks = () => { for (const b of held) { b.disabled = !box.checked; b.title = b.disabled ? 'Tick the box first' : ''; } };
  box.onchange = () => { ticks(); if (onLabel) goesOnTheLabel(); };
  if (text) ticks();
}
function unflag() {
  flag.hidden = true; asked = onLabel = null; uncover(); beside(null); $('along').classList.remove('asks');
  if (red.does && !red.on) { red.spent = true; shines(); lift(0, 200); } // what stands on the label was the answer to that
  if (saysNext?.[1]?.does) saysNext = ['Stopping', { off: true }]; // and so was what it is just bringing
  traceSoon();
}
const uncover = () => { for (const n of document.querySelectorAll('.covered')) n.classList.remove('covered'); };
const proceed = () => { unflag(); scroll(700); comes(); };
const answer = (yes) => { const both = asked[0].both; invoke('answer', { yes }); if (yes) proceed(); else { unflag(); if (!both) stops(); } };
// He has taken the other answer, and what stands on the label is over. Mostly something new comes at once.
const stops = (why = '') => setTimeout(() => { if (!red.on && !asked && busy) comesOff('Stopping', { off: true, why }); }, 200);

// ---------------------------------------------------------------- what the program says
// planned: there are steps to be watched. The way from the order to the work (scene) takes a while, and what is said does not wait for it; talks counts that:
// what is over before the scene is ready is not shown any more.
let planned = false, scene = Promise.resolve(), talks = 0;
async function ready(all) {
  const mine = ++talks;
  await scene;
  if (all) await caughtUp();
  return mine === talks;
}
const running = () => steps.findLast((s) => s.now && !s.over);
const waysOn = (again) => [...again ? [button('Continue', goOn, 'main')] : [], button('Back', back)];
// It has stopped in the middle.
async function halts(e, ...buttons) {
  if (!planned) return endsOnThePad(e.text, e.bad);
  if (!await ready(true)) return; // what is done is done: so far the mustard still comes
  busy = false; flow.told = flow.hope = flow.ahead = flow.at;
  $('stop').hidden = true; meanwhile(''); hush();
  $('report').hidden = !e.bad || job?.what === 'logs'; drawWhatCanBePressed();
  const hangs = ask(e, ...buttons);
  if (e.bad) detailsOfTheFailure();
  await hangs;
  mood(e.bad ? 'wary' : 'bored');
}
const LAST_WORD = { logs: 'Saved', hide: 'Saved', 'copy-save': 'Saved', restore: 'Back', 'save-back': 'Back' }; // by the last step, or by what he has pressed
// What the program asks. If he is about to close the window, that comes first.
const asks = (e, ...buttons) => { if (asked?.[0].closes) beneath = [e, ...buttons]; else ask(e, ...buttons); };

// The title says it, and where; shorter, or its letters would be too small. But when Meta wants to be left alone nobody has to do anything; and after a page that has expired it goes on only with the button.
function whatHeDoes({ title, text }) {
  if (/^Meta wants /.test(title) || /^This page has expired/.test(text)) return null;
  const [, what, where] = /^(.*?)(?: (in your \w+))?$/.exec(title);
  return [what.replace('the original game', 'the game'), where ?? (/^Connect /.test(title) ? 'Then it goes on by itself' : 'in your headset')];
}

const said = {
  plan({ steps: list }) {
    const again = planned, goesOn = again || now?.game === 'unfinished' && !now.older && job?.what !== 'restore';
    talks++; busy = planned = true; hurryUp(false); message(''); unflag(); stir();
    $('stop').hidden = $('stop').disabled = false; $('stop').textContent = 'Stop'; $('report').hidden = true;
    nowDoing('One moment');
    if (!goesOn) flow.at = 0;
    flow.on = false; flow.told = flow.hope = flow.ahead = flow.at;
    plant(list, clamp(12 - 1.75 * list.length, 0, flow.at)); newBill();
    lastWord = LAST_WORD[list.at(-1)?.id] ?? LAST_WORD[job?.what] ?? 'Ready';
    setTimeout(() => line(lastWord), 2500); // it is found out now, where nobody waits for it
    scene = again ? scene.then(() => { stick(); return comes(); }) : begins(!!job, goesOn);
  },
  step({ id, text }) {
    if (renews()) { order.inert = id === 'opens'; return tellNews(text, '', 'comes'); }
    const s = steps.find((s) => s.id === id);
    if (!s) return nowDoing(text);
    for (const before of steps.slice(0, steps.indexOf(s))) if (!before.over) said.end({ id: before.id, text: before.text });
    s.now = true; s.doing = text; nowDoing(text); s.since = Date.now(); draft.waits = ''; log('head', `${clock(s.since)}  ${text}`); drawBill();
    s.li.className = 'now'; fit(s, text);
    flowTo(s.from, mix(s.from, s.to, .9), seconds(id));
  },
  part({ part, text, percent }) {
    if (renews()) return tellNews(one('#news b').textContent, text, 'comes');
    const s = running();
    if (!s) return;
    const at = mix(s.from, s.to, clamp(part));
    s.part = clamp(part); s.much = text; drawBill();
    nowDoing(s.doing ?? s.text, text, percent);
    flowTo(at, mix(at, s.to, .25), seconds(s.id));
  },
  end({ id, text }) {
    const s = steps.find((s) => s.id === id);
    if (!s || s.over) return;
    s.over = true; s.what = text || s.text; s.took = s.now ? Date.now() - s.since : null;
    if (s.what !== s.text) log('good', s.what);
    drawBill(); s.li.className = 'over';
    tell(s, text || s.text);
    if (s === steps.findLast((s) => s.now)) nowDoing(text || s.text);
    flowTo(s.to); measure();
  },
  all({ part }) { $('ruler').ariaValueNow = Math.round(part * 100); $('ruler').ariaValueText = `${inWords(flow.told)} of 12 inches`; },
  line({ mark, text }) { log(mark, text); },
  async ask(e) {
    if (!planned) said.plan({ steps: [] });
    waitsFor('Waits for your answer', e.title);
    if (await ready(true)) asks(e, button(e.yes, () => answer(true), 'main'), button(e.no, () => answer(false)));
  },
  async wait(e) {
    if (!planned) said.plan({ steps: [] });
    waitsFor(/^Meta /.test(e.title) ? 'Waits for Meta' : 'Waits for you', e.title);
    if (!await ready(true)) return;
    asks({ ...e, elsewhere: whatHeDoes(e) }, ...e.other ? [button(e.other, () => answer(true))] : []);
    if (!isMetas()) meanwhile(/^Connect /.test(e.title) ? '' : 'Leave the cable in.'); // what he has to do in the headset stands on the flag
  },
  on() {
    const mine = ++talks;
    waitsFor('');
    if (asked?.[0].closes) beneath = null; else if (asked) proceed();
    else setTimeout(() => { if (mine === talks && busy && !called) proceed(); }, 250); // it goes on after a "no" as well, if nothing else comes
  },
  // He closes the window in the middle of it. As long as nothing is to be seen there is nothing to ask.
  async closing(text) {
    if (!planned) return invoke('leave');
    await scene;
    if (!busy || asked?.[0].closes) return;
    beneath = asked;
    ask({ title: 'Stop and close?', text, closes: true },
      button('Go on', () => { if (beneath) ask(...beneath); else proceed(); }), button('Stop and close', () => { unflag(); stopping(); stops('Then the window closes'); invoke('leave'); }));
  },
  failed({ text, again }) {
    if (renews()) return hasNotCome(text);
    if (planned) text = text.replace(/\b(t)ry again(?! (?:later|tomorrow))/gi, (_, t) => `${t === 't' ? 'p' : 'P'}ress Continue`); // so it is called here
    log('careful', text); billEnds('failed');
    halts({ title: 'It stopped here', text, bad: true }, ...waysOn(again));
  },
  stopped({ text, again }) { if (renews()) return hasNotCome(); log('plain', text); billEnds('stopped'); halts({ title: 'Stopped', text: text.replace(/^Stopped\.\s*/, '') }, ...waysOn(again)); },
  async done(e) {
    if (!planned) return endsOnThePad([e.title, ...e.next].join('. ').replace(/\.\. /g, '. '));
    unflag(); hush(); billEnds('done'); log('head', `${clock(Date.now())}  ${e.title}`);
    if (!flow.on) comes();
    flowTo(12);
    if (!await ready(true)) return;
    await rest(420);
    letsGo();
    steps = []; busy = planned = false;
    view('done'); shows(e); dog.dataset.at = 'done';
    move($('next'), [{ transform: 'translateY(14px)', opacity: 0 }, {}], 260, { delay: 320, fill: 'backwards', easing: SOFT });
    const mine = act;
    scroll(0);
    await sign();
    if (mine + 1 !== act) return; // he has pressed Done already
    scroll(700);
  },
  news({ version }) { newest = version; if (!renews()) tellNews(`${version} is out`); draw(); },
};
// The same button once more. What lies there already stays, and what he has shown he doesn't have to show again.
function goOn() { beginsAgain(); begin(job.what, { folder: job.folder, meta: job.meta, goes_on: hasShown() }); }
// It has stopped, and somebody wants to know why: all that there is about it goes into one file. After that the first page says how it goes on.
function report() { beginsAgain(); begin('logs'); }
function beginsAgain() { unflag(); $('stop').hidden = false; $('report').hidden = true; nowDoing('One moment'); }
function stopping() { $('stop').disabled = true; $('stop').textContent = 'Stopping'; }
// What he does now, one after the other.
function shows({ title, next, open }) {
  const home = $('next'), opens = open === 'result' ? 'Open folder' : 'Open save backups';
  home.querySelector('h2').textContent = title;
  home.querySelector('ol').replaceChildren(...next.map((t) => { const li = document.createElement('li'); li.textContent = t; return li; }));
  home.querySelector('.row').replaceChildren(detailsAgain, ...open ? [button(opens, () => invoke('open', { what: open }))] : []);
  comesOff('Done', { does: leave, stays: true });
  home.classList.remove('told');
  // The less there is to say, the more room has what lies above it.
  document.body.style.setProperty('--down', Math.round(clamp((204 - home.scrollHeight) * .5, 0, 46)) + 'px');
  home.classList.add('told');
  home.querySelector('h2').focus({ preventScroll: true });
}

// ---------------------------------------------------------------- and from there back
// The first page is there at once, with what the work has left on the headset. The bun and the bottle come while he can read it already.
async function back() {
  letsGo();
  unflag(); hush(); steps = []; $('steps').replaceChildren(); $('along').hidden = $('next').hidden = true; wipe();
  busy = planned = false; job = null;
  const left = await invoke('known'), bitten = dog.classList.contains('bitten');
  now = left; judge();
  if (held) stand.style.visibility = 'hidden'; // there is only one bottle, and it still lies here
  drawnOnce = false; serving = bitten; // the one that has been bitten stays as it is until the new one comes
  $('foot').classList.add('bare');
  view('start'); drawNow(); lookAgain();
  move(order, [{ transform: 'translateY(-70px) rotate(-5deg)', opacity: 0 }, {}], 320, { easing: SOFT });
  $('title').focus({ preventScroll: true });
  if (!left) look();
  if (bitten) await (served = serve(() => { serving = drawnOnce = false; drawNow(); standAgain(); })); else { comesDown(); await standAgain(); }
  if (left) look(); // is it still so?
}
// The bottle goes back to where it stands on the first page.
async function standAgain() {
  if (!held) return;
  const at = standsAt();
  if (stand.classList.contains('away')) await carry({ ...at, y: at.y + 330 }, 400); else await carry(at, 480, 30);
  stand.style.visibility = '';
  putAway();
}
async function leave() {
  $('next').inert = true; act++;
  await eat();
  $('next').inert = false;
  back();
}

// ================================================================ The lowest line, and the slips that lie above it
let card = null; // the one that is open
const openerOf = (slip) => one(`[data-slip="${slip.id}"]`);
function openCard(slip) {
  closeCard();
  card = slip;
  openerOf(slip).ariaExpanded = 'true';
  comesOut(slip); drawWhatCanBePressed();
  watch(slip.getBoundingClientRect().left + 150, 560);
}
function closeCard(again) {
  if (!card) return;
  const slip = card, opener = openerOf(slip);
  card = null;
  if (again) opener.focus({ preventScroll: true });
  opener.ariaExpanded = 'false';
  goesBack(slip);
}
// The paper slides out from under the ruler, and back. Pressed again on its way, it turns round where it is.
const isOut = (slip) => slip.classList.contains('out');
function comesOut(slip) {
  slip.hidden = slip.inert = false; slip.classList.remove('gone');
  slip.offsetTop; // it comes from below the ruler, so it has to have been there
  slip.classList.add('out');
}
async function goesBack(slip) {
  slip.inert = true; slip.classList.replace('out', 'gone'); // now it is only still seen
  await Promise.allSettled(slip.firstElementChild.getAnimations().map((a) => a.finished));
  if (!isOut(slip)) slip.hidden = true;
}
// What goes away at once is still seen for a moment.
function fades(thing) {
  if (quiet() || !thing.checkVisibility()) return;
  const copy = thing.cloneNode(true);
  isNothing(copy);
  thing.after(copy);
  move(copy, [{}, { opacity: 0 }], 130).then(() => copy.remove());
}
// Such a copy is only there to be seen: nobody reads it out, presses it, or takes what is ticked in it for his answer.
function isNothing(copy) {
  copy.inert = true; copy.ariaHidden = 'true'; copy.classList.add('gone');
  for (const i of copy.querySelectorAll('[name]')) i.removeAttribute('name');
}

// ---------------------------------------------------------------- the copies of his save on this PC: the program knows them, and he does not have to look for a folder
const copies = $('copies'), listed = copies.querySelector('ol');
// As long as something lies over the page nothing on it can be pressed, and the label says so.
const setApart = (on) => { order.inert = $('account').inert = $('foot').inert = tag.inert = on; draw(); };
async function showCopies() {
  closeCard();
  await listCopies();
  if (busy || showing !== 'start') return;
  tellCopies('');
  setApart(true);
  comesOut(copies); listed.scrollTop = 0; fadeTheEnds();
  // A long list reaches up to the name of the program: half of that would look out above it.
  const covers = copies.getBoundingClientRect().top < $('logo').getBoundingClientRect().bottom + 6;
  for (const n of [$('logo'), $('version'), $('news')]) n.classList.toggle('covered', covers);
  drawWhetherOneCan();
  copies.focus({ preventScroll: true }); watch(340, 380);
}
function hideCopies(again) {
  if (!isOut(copies)) return;
  setApart(false); uncover();
  if (again) openerOf($('save-slip')).focus({ preventScroll: true });
  goesBack(copies);
}
let listedFor; // the version of the game for which the list says what goes with it
async function listCopies() {
  listedFor = now?.build;
  const all = await invoke('copies');
  listed.replaceChildren(...all.map(oneCopy));
  copies.classList.toggle('none', !all.length);
  say($('copies-text'), all.length ? 'Press the one you want. Nothing changes before you say yes.'
    : 'There is no copy on this PC yet. One is made each time the game is exchanged, and when you press "Copy it to this PC".');
}
function oneCopy({ folder, when, from, files, fit, says, before, of_a_new_game, missing }) {
  const li = document.createElement('li'), b = document.createElement('button');
  b.type = 'button'; b.dataset.fit = fit;
  for (const [tag, text] of [['b', when], ['span', from], ['i', soMany(files)], ['small', says], ['em', before ? 'from before the last exchange' : of_a_new_game ? 'in the original game before your save came back' : ''], ['small', missing && `Not in this copy: ${missing}`]]) {
    if (!text) continue;
    const e = document.createElement(tag); e.textContent = text; b.append(e, ' ');
    if (text.startsWith('Not in')) e.className = 'wrong';
  }
  b.onclick = () => begin('save-from-pc', { folder });
  li.append(b);
  return li;
}
function tellCopies(text, wrong) { say($('copies-says'), text); $('copies-says').className = wrong ? 'note wrong' : 'note'; }
// The cable can come out while he reads the list: then it stays, and says why nothing can be pressed.
let cant = '';
function drawWhetherOneCan() {
  if (!isOut(copies)) return;
  const why = whyNot(true);
  for (const b of [...listed.querySelectorAll('button'), $('elsewhere')]) b.disabled = !!why || b.dataset.fit === 'later';
  if (why || cant) tellCopies(why);
  cant = why;
  if (!why && listedFor !== now.build) listCopies().then(drawWhetherOneCan);
}
async function fromElsewhere() {
  tellCopies('');
  const folder = await invoke('pick', { title: 'A copy of your save', saves: true });
  if (!folder || !isOut(copies)) return;
  const { copy, says } = await invoke('copy_in', { folder });
  if (!isOut(copies) || busy) return;
  if (copy && copy.fit !== 'later') begin('save-from-pc', { folder: copy.folder }); else tellCopies(says || copy.says, true);
}
// Where there are more of them above or below, they fade.
function fadeTheEnds() {
  listed.style.setProperty('--above', Math.min(20, listed.scrollTop) + 'px');
  listed.style.setProperty('--under', clamp(listed.scrollHeight - listed.scrollTop - listed.clientHeight, 0, 20) + 'px');
}

// ================================================================ What changes on the pad changes softly
// Nothing on it jumps: what is new comes, what is gone fades, what has other words does both, the rest moves to its new place, and the paper gets as long as it has to be.
// Each of these is one piece; one can lie in another, and then it only moves within that.
const PIECES = '#title, #says, #turn-on, #anyway, #how, .name, #choices, .choice, .choice > small, .below, .tied, .ruled, .ruled > .folder, .folder > div, .ruled > .offer, .ruled > .how, .rule, #message, #foot > *';
const READ = '#title, #says, .choice > small, .tied, .folder > div, .ruled > .offer, .ruled > .how, #message'; // of these the words count
let softened = [], left = [], isDrawing = false; // what still moves, and the copies of what has gone
function piecesNow() {
  const all = new Map();
  for (const e of document.querySelectorAll(PIECES)) {
    if (e.closest('.gone')) continue;
    const { left: x, top: y, width, height } = e.getBoundingClientRect();
    if (!width || !height) continue;
    const home = e.closest('#order, #foot').getBoundingClientRect();
    all.set(e, { x: x - home.left, y: y - home.top, width, words: e.matches(READ) ? e.textContent : '' });
  }
  return all;
}
const lengthOfThePaper = () => parseFloat(getComputedStyle(order, '::before').height);
function softly(change) {
  if (isDrawing || quiet() || !drawnOnce || order.hidden) return change();
  isDrawing = true;
  const was = piecesNow(), long = lengthOfThePaper();
  for (const [e, w] of was) w.copy = e.cloneNode(true);
  // Something else can change before all of the last time is there: what was just coming then goes on with that, and is not there at once.
  const coming = new Map(softened.filter((a) => a.id === 'comes' && a.playState === 'running').map((a) => [a.effect.target, a.currentTime]));
  for (const a of softened.splice(0)) a.cancel();
  for (const c of left.splice(0)) c.remove();
  try { change(); } finally { isDrawing = false; }
  if (order.hidden) return;
  const is = piecesNow(), around = (e) => e.parentElement.closest(PIECES), plays = (e, steps, ms, more) => softened.push(e.animate(steps, { duration: ms, ...more }));
  const far = (e) => { const a = was.get(e), b = is.get(e); return a && b ? [a.x - b.x, a.y - b.y] : [0, 0]; };
  const hasOtherWords = (e) => was.has(e) && is.has(e) && was.get(e).words !== is.get(e).words;
  for (const e of is.keys()) {
    const home = around(e), isNew = !was.has(e);
    if (isNew && home && !was.has(home)) continue; // it comes with what it lies in
    const begun = isNew || hasOtherWords(e) ? 0 : coming.get(e);
    if (begun !== undefined) { plays(e, [{ opacity: 0 }, {}], 200, { id: 'comes', delay: 50, fill: 'backwards', easing: 'ease-out' }); softened.at(-1).currentTime = begun; }
    const [[x, y], [hx, hy]] = [far(e), home ? far(home) : [0, 0]];
    if (!isNew && Math.abs(x - hx) + Math.abs(y - hy) > .5) plays(e, [{ transform: `translate(${x - hx}px, ${y - hy}px)` }, { transform: 'none' }], 240, { easing: SOFT });
  }
  for (const [e, w] of was) {
    const home = around(e);
    if (is.has(e) ? hasOtherWords(e) : !(home && was.has(home) && !is.has(home))) stillSeen(e, w);
  }
  const longNow = lengthOfThePaper();
  if (Math.abs(long - longNow) > .5) plays(order, [{ height: long + 'px' }, { height: longNow + 'px' }], 240, { easing: SOFT, pseudoElement: '::before' });
}
// A copy of what has gone, at the place where it was.
function stillSeen(e, { copy, x, y, width }) {
  const home = e.closest('#order, #foot').getBoundingClientRect();
  isNothing(copy);
  copy.style.cssText += `position:absolute;left:0;top:0;width:${width}px;margin:0;`;
  e.parentElement.append(copy); left.push(copy);
  const at = copy.getBoundingClientRect();
  copy.style.left = x + home.left - at.left + 'px'; copy.style.top = y + home.top - at.top + 'px';
  const goes = copy.animate([{}, { opacity: 0 }], { duration: 130, fill: 'forwards' });
  softened.push(goes);
  goes.finished.then(() => copy.remove(), () => copy.remove());
}

// ================================================================ What he does
const on = (what, act, kind = 'click') => { for (const x of typeof what === 'string' ? document.querySelectorAll(what) : [what]) x.addEventListener(kind, act); };
// Many people press everything twice. The second time is not meant for what the first one has brought there, and does not undo it either. (The label knows that by itself, and for how long.)
addEventListener('click', (e) => { const b = e.target.closest('button'); if (e.detail && b && b !== go && (isTooEarly(b) || e.detail > 1)) { e.preventDefault(); e.stopPropagation(); } }, true);
let withKeys = false; // the last press on the label: Enter in the field for his name is one, too
on(go, (e) => { withKeys = !e.detail; });
on(order, (e) => {
  e.preventDefault();
  if (!thrown) press(withKeys);
}, 'submit');
on('[name="source"], [name="from"]', (e) => { wish = e.target.value; }, 'change'); // before all of it is drawn
on(order, draw, 'change');
on('#name', () => { if (!typed) chosen ??= shapes.chosen_before ?? null; typed = true; judge(); }, 'input'); // what he has chosen an earlier time holds on, too
on('#name', () => { isWriting = true; }, 'compositionstart');
on('#name', () => { isWriting = false; drawName(); }, 'compositionend');
on('#turn', turnShapes);
on('#turn', (e) => e.preventDefault(), 'mousedown'); // he can write on
on('[name="source"]', (e) => { wish = e.target.value; }); // also when that one is there already, because nothing else is
on('.folder button', async () => { const f = await invoke('pick', { title: 'The folder with the game' }); if (f) { folder = f; wish = 'folder'; lookIn(); } });
on('#change', async () => { const f = await invoke('pick', { title: 'Save to', into: true }); if (f) { target = f; lookIn(); } });
on('#more', tellMore);
on('#stop', () => { stopping(); invoke('stop'); });
on('#halt', () => invoke('stop'));
on('#report', report);
on('[data-details]', () => showDetails(!wanted));
on(detailsAgain, () => showDetails(!wanted));
on(lines, () => { follows = atTheEnd() || follows && lines.scrollTop >= reached - 1; showEnds(); }, 'scroll');
on('#newest', () => { unmark(); follows = true; catchUp(); lines.focus({ preventScroll: true }); });
on(window, (e) => { holds = lines.contains(e.target); if (!holds) unmark(); }, 'pointerdown');
for (const kind of ['pointerup', 'pointermove']) on(window, (e) => { if (holds && !e.buttons) { holds = false; catchUp(); } }, kind);
on(document, () => { if (!isMarked()) catchUp(); }, 'selectionchange');
on('#copy', copyAll);
// What he marks himself goes to somebody else, too. In all of it there is one line with his name (`clean` in src/own_log.rs says the same of it).
on(lines, (e) => { e.preventDefault(); e.clipboardData.setData('text/plain', getSelection().toString().replace(/(Your name in the game: ).+/g, '$1***')); }, 'copy');
on(bill.lastElementChild, settleEntries, 'scrollend');
on('[data-do]', (e) => begin(e.currentTarget.dataset.do));
on('[data-slip]', (e) => { const slip = $(e.currentTarget.dataset.slip); if (card === slip) closeCard(); else openCard(slip); });
on('[data-open]', (e) => { closeCard(true); invoke('open', { what: e.currentTarget.dataset.open }); });
on('#earlier', showCopies);
on('#elsewhere', fromElsewhere);
on('#no-copy', () => hideCopies(true));
on(listed, fadeTheEnds, 'scroll');
// He goes on with something else: then the slip above the lowest line is put away.
for (const kind of ['pointerdown', 'focusin']) on(window, (e) => { if (card && !card.parentElement.contains(e.target)) closeCard(); }, kind);
on('[data-window]', (e) => invoke('window', { what: e.currentTarget.dataset.window }));
on('#motion', () => { calm(!root.contains('calm')); invoke('moves', { on: !root.contains('calm') }); settle(); stretch(); });
for (const [kind, near] of [['pointerenter', true], ['pointerleave', false], ['focus', true], ['blur', false]]) on(go, () => {
  if (!busy && !now?.mod?.off) mood(near && isMeant() ? 'wary' : 'bored');
  shines(); if (!red.on && !red.off) lift(atEase());
}, kind);
on(go, (e) => { thrown = false; if (go.disabled || red.spent || isEarly(go) || e.button) return; grip = [e.clientX, e.clientY]; lift(.12, 70); }, 'pointerdown');
on(window, pulls, 'pointermove');
on(window, () => { if (grip) lift(atEase(), 70); grip = null; setTimeout(() => { thrown = false; }); }, 'pointerup');
for (const bottle of [stand, hand]) on(bottle, beckons);
on(window, (e) => { stir(); if (!flow.on) watch(e.clientX, e.clientY); }, 'pointermove');
on(window, () => { root.remove('away'); lookAgain(); }, 'focus'); on(window, () => root.add('away'), 'blur');
on(window, () => { root.toggle('deep', scrollY > 210); keepInSight(); traceSoon(); }, 'scroll'); on(window, () => { hangsAnew(); keepInSight(); if (out) { scroll(700); bringIntoSight(true); } else root.toggle('cut', innerHeight < 604); traceSoon(); }, 'resize');
on(document, () => { if (document.hidden) settle(); if (flow.on) tickNow(); }, 'visibilitychange');
// The page is a window: what a browser does with these would throw away what is on it.
on(window, (e) => {
  if (e.key === 'Escape') if (card) closeCard(true); else if (isOut(copies)) hideCopies(true); else if (showing === 'start' && !flag.hidden) tellNoMore(); else showDetails(false);
  if (/^(F[357]|Browser.*)$/.test(e.key) || e.ctrlKey && /^[fgpr]$/i.test(e.key) || e.key === 'Enter' && e.repeat) e.preventDefault();
}, 'keydown');
on(window, (e) => e.preventDefault(), 'contextmenu');
for (const kind of ['dragover', 'drop']) on(window, (e) => e.preventDefault(), kind);

// ================================================================ The beginning
// A window that nobody sees yet gets no frames: so nothing here may wait for one before it is ready.
const inSight = () => new Promise((r) => { if (!document.hidden) r(); else on(document, r, 'visibilitychange'); });
async function greet() {
  wakeHim();
  await inSight();
  $('guy').offsetTop; // he comes from below, so he has to have been there
  greeted = true; watch(...gaze); draw();
  setTimeout(live, 3000); setTimeout(tidyUp, 500); setTimeout(rehearse, 1200);
}
(async () => {
  await Promise.all([
    listen('said', (e) => said[e.payload.kind]?.(e.payload)),
    listen('closing', (e) => said.closing(e.payload)),
    listen('reading', (e) => hasRead(e.payload.text)),
  ]);
  const s = await invoke('start');
  version = s.version; say($('version'), version); needs = s.needs; canFetch = !!s.venture; calm(!s.moves);
  $('name').value = remembered = s.name; target = usual = s.target;
  if (s.before) takesOver(s.before);
  const pause = new Promise((r) => setTimeout(r, 60));
  await Promise.all([judge(), lookIn(), Promise.race([look(), pause])]); // what is known at once is there from the beginning
  isThere(false);
  if (showing === 'start') { draw(); scroll(SHEET.top - 8); }
  trace();
  await invoke('window', { what: 'ready' });
  setTimeout(greet);
  setInterval(() => { if (!busy && !serving && !document.hidden && showing === 'start') look(); }, 2000);
})();
