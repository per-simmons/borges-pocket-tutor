// Borges, drawn at the BOX-3's 320x240. draw(ctx, state, phase 0..1, mouth 0..1). Every state loops.
const STATES = {
  sleep:  { frames: 24, fps: 8 },
  idle:   { frames: 40, fps: 10 },
  listen: { frames: 20, fps: 10 },
  think:  { frames: 24, fps: 10 },
  talk:   { frames: 12, fps: 12 },
  oops:   { frames: 10, fps: 12 },
};
const C = { bg:'#000', cover:'#d8452f', shade:'#a92d22', spine:'#8a211c', page:'#f6e7c6', line:'#cdb68a', ink:'#1b0d0c',
            glove:'#fff6e2', gold:'#f5b93d', hair:'#ffffff', shoe:'#3f6fe0', tongue:'#ff8f86' };
function draw(g, state, p, mouth = 0) {
  const TAU = Math.PI * 2, s = Math.sin(p * TAU), s2 = Math.sin(p * TAU * 2), c = Math.cos(p * TAU);
  const path = (w, col, f) => { g.beginPath(); f(); g.lineWidth = w; g.strokeStyle = col; g.lineCap = g.lineJoin = 'round'; g.stroke(); };
  const fill = (col, f) => { g.beginPath(); f(); g.fillStyle = col; g.fill(); };
  const circ = (x, y, r) => { g.moveTo(x + r, y); g.arc(x, y, r, 0, TAU); };
  const ell = (x, y, a, b, r = 0) => { g.ellipse(x, y, a, b, r, 0, TAU); };

  // pose for each state
  let bob = 0, tilt = 0, squash = 0, tap = 0, look = [0, 0], lid = .36, brow = [0, 0], browTilt = .3, L, R, Lf = 'fist', Rf = 'fist';
  if (state === 'idle') {
    bob = s * 1.2; tap = Math.max(0, Math.sin(p * TAU * 5)) * (p > .45 ? 1 : 0);
    look = p > .2 && p < .42 ? [-5, 0] : [0, 0];
    if (p > .6 && p < .66 || p > .72 && p < .77) lid = 1;
  } else if (state === 'listen') {
    tilt = .07 + s * .012; bob = s; lid = .1; brow = [-5, -2]; browTilt = .05; look = [3, 0];
    if (p > .8 && p < .88) lid = 1;
    R = [[226, 118], [247, 92], [223, 74 + s]]; L = [[88, 132], [80, 152], [101, 156]]; Rf = 'cup';
  } else if (state === 'think') {
    tilt = -.04 + s * .015; bob = s; lid = .25; brow = [-6, 1]; browTilt = .2; look = [4 + c, -6];
    R = [[224, 142], [220, 172], [178, 148 + s]]; L = [[88, 138], [84, 176], [150, 168]]; Rf = 'point';
  } else if (state === 'talk') {
    bob = -Math.abs(s) * 3; tilt = s * .025; lid = .28; brow = [s2 * 1.5 - 1, -s2 * 1.5 - 1]; look = [0, 0];
    R = [[232, 122], [252, 104], [246 + s2 * 6, 74]]; L = [[80, 126], [70, 146], [101, 154]]; Rf = 'wag';
  } else if (state === 'oops') {
    bob = -4 + s2 * 1.5; tilt = s * .015; lid = 0; brow = [-10, -10]; browTilt = -.15; squash = .02;
    R = [[232, 112], [256, 100], [252, 66 + s2 * 2]]; L = [[88, 112], [64, 100], [68, 66 - s2 * 2]]; Lf = Rf = 'open'; mouth = .45;
  } else {
    bob = s * 2; squash = s * .012; tilt = .05; lid = 1; browTilt = .05; brow = [2, 2];
    R = [[222, 136], [230, 158], [226, 176 + s]]; L = [[96, 136], [90, 158], [92, 176 + s]];
  }

  g.setTransform(1, 0, 0, 1, 0, 0); g.fillStyle = C.bg; g.fillRect(0, 0, 320, 240);

  // legs and shoes stay planted while the body moves
  const hip = 180 + bob;
  for (const [x, f, up] of [[138, -1, 0], [182, 1, tap]]) {
    path(8, C.page, () => { g.moveTo(x, hip); g.quadraticCurveTo(x + f * 3, 200, x + f * 2, 218); });
    g.save(); g.translate(x + f * 1, 224); g.rotate(-f * up * .3);
    fill(C.shoe, () => { g.moveTo(-f * 8, 5); g.lineTo(-f * 8, -4); g.quadraticCurveTo(-f * 6, -11, f * 3, -10); g.quadraticCurveTo(f * 23, -8, f * 23, 5); g.closePath(); });
    path(3.5, C.glove, () => { g.moveTo(-f * 8, 6); g.lineTo(f * 22, 6); });
    g.restore();
  }

  g.save(); g.translate(160, 180 + bob); g.rotate(tilt); g.scale(1 + squash, 1 - squash); g.translate(-160, -180);
  const arm = (from, q, kind, flip) => {
    const [m, e, h] = q;
    path(8, C.page, () => { g.moveTo(...from); g.bezierCurveTo(...m, ...e, ...h); });
    g.save(); g.translate(...h);
    const F = (a, len) => path(6.5, C.glove, () => { g.moveTo(0, 0); g.lineTo(Math.cos(a) * len * flip, Math.sin(a) * len); });
    if (kind === 'open') [-2.5, -1.9, -1.3, -.4].forEach(a => F(a, 15));
    if (kind === 'wag') { F(-1.57 + s2 * .28 * flip, 21); }
    if (kind === 'point') { F(-1.95, 15); }
    if (kind === 'cup') { F(-2.1, 14); F(-1.65, 15); F(-1.2, 14); }
    fill(C.glove, () => circ(0, 0, 9.5));
    if (kind !== 'open') path(2, C.line, () => { g.moveTo(-3 * flip, 0); g.lineTo(4 * flip, -1); g.moveTo(-2 * flip, 4); g.lineTo(4 * flip, 4); });
    g.restore();
  };
  const folded = state === 'idle', front = state === 'think';
  if (!folded && !front) { arm([110, 122], L, Lf, -1); arm([214, 122], R, Rf, 1); }

  // page block behind the cover, then ribbon, cover, spine
  fill(C.page, () => g.roundRect(110, 40, 110, 144, 5));
  for (let i = 0; i < 3; i++) path(1.5, C.line, () => { g.moveTo(211 + i * 3, 46); g.lineTo(211 + i * 3, 178); });
  path(1.5, C.line, () => { g.moveTo(112, 180.5); g.lineTo(216, 180.5); });
  fill(C.gold, () => { const w = s * 3; g.moveTo(190, 176); g.lineTo(200, 176); g.lineTo(201 + w, 204); g.lineTo(195 + w, 198); g.lineTo(189 + w, 204); g.closePath(); });
  fill(C.cover, () => g.roundRect(104, 34, 104, 143, [7, 9, 9, 7]));
  fill(C.shade, () => g.roundRect(104, 168, 104, 9, [0, 0, 9, 7]));
  fill(C.spine, () => g.roundRect(104, 34, 14, 143, [7, 0, 0, 7]));
  for (const y of [48, 160]) path(2.5, C.gold, () => { g.moveTo(105, y); g.lineTo(117, y); });
  path(2, C.gold, () => g.roundRect(124, 41, 77, 121, 5));

  // eyes behind round glasses
  const ex = [142, 184], ey = 84, r = 18;
  ex.forEach((x, i) => {
    fill('#fff', () => circ(x, ey, r));
    g.save(); g.beginPath(); circ(x, ey, r); g.clip();
    if (lid < 1) { fill(C.ink, () => circ(x + look[0] + (i ? -3 : 3), ey + look[1] + 2, 7.5)); fill('#fff', () => circ(x + look[0] + (i ? -1 : 5), ey + look[1] - 1, 2.4)); }
    fill(C.shade, () => g.rect(x - r, ey - r, r * 2, r * 2 * lid));
    if (lid === 1) path(3, C.ink, () => { g.moveTo(x - 10, ey + 3); g.quadraticCurveTo(x, ey + 9, x + 10, ey + 3); });
    else if (lid > .05) path(2.5, C.ink, () => { g.moveTo(x - r, ey - r + r * 2 * lid); g.lineTo(x + r, ey - r + r * 2 * lid); });
    g.restore();
    path(4, C.ink, () => circ(x, ey, r + 1));
    path(1.6, C.gold, () => circ(x, ey, r + 1));
    path(8, C.hair, () => { const d = i ? 1 : -1, y = 56 + brow[i]; g.moveTo(x - d * 12, y + browTilt * 24); g.quadraticCurveTo(x, y - 1, x + d * 14, y - browTilt * 6); });
  });
  path(4, C.ink, () => { g.moveTo(160, 83); g.quadraticCurveTo(163, 79, 166, 83); });

  // mouth under a moustache that lifts as it talks
  const my = 123, o = mouth * 19;
  if (o > 2) {
    fill(C.ink, () => ell(163, my + 5 + o * .45, 11 + o * .22, 3 + o * .55));
    if (o > 8) { g.save(); g.beginPath(); ell(163, my + 5 + o * .45, 11 + o * .22, 3 + o * .55); g.clip(); fill(C.tongue, () => ell(163, my + 9 + o * .95, 9, 5)); g.restore(); }
  } else path(3.5, C.ink, () => { const f = state === 'listen' ? 0 : 4; g.moveTo(152, my + 9 + f * .7); g.quadraticCurveTo(163, my + 9 - f, 174, my + 9 + f * .7); });
  const lift = -o * .16;
  fill(C.hair, () => { g.moveTo(163, my - 8 + lift); g.bezierCurveTo(151, my - 17 + lift, 137, my - 4 + lift, 131, my + 3 - lift); g.bezierCurveTo(142, my + 7 + lift, 157, my + 7 + lift, 163, my + 1 + lift); g.bezierCurveTo(169, my + 7 + lift, 184, my + 7 + lift, 195, my + 3 - lift); g.bezierCurveTo(189, my - 4 + lift, 175, my - 17 + lift, 163, my - 8 + lift); });

  if (front) { arm([110, 122], L, Lf, 1); arm([214, 122], R, Rf, 1); }
  if (folded) {
    path(9, C.page, () => { g.moveTo(108, 120); g.bezierCurveTo(78, 142, 92, 164, 128, 158); g.lineTo(178, 150); });
    path(13, C.cover, () => { g.moveTo(148, 164); g.lineTo(196, 157); });
    path(9, C.page, () => { g.moveTo(214, 120); g.bezierCurveTo(244, 142, 230, 166, 194, 160); g.lineTo(140, 150); });
    fill(C.glove, () => circ(139, 149, 8.5)); fill(C.glove, () => circ(189, 151, 6));
    path(2, C.line, () => { g.moveTo(133, 147); g.lineTo(141, 146); g.moveTo(133, 151); g.lineTo(141, 151); });
  }
  g.restore();

  // little signals around it
  if (state === 'think') for (let i = 0; i < 3; i++) { const a = Math.max(0, Math.sin((p * 2 - i * .16) * TAU)); fill(C.gold, () => circ(236 + i * 16, 52 - i * 9 - a * 5, 4 + i)); }
  if (state === 'listen') for (let i = 0; i < 3; i++) if ((p * 2 % 1) * 4 > i) path(4, C.gold, () => g.arc(238, 72, 16 + i * 11, -.6, .6));
  if (state === 'oops') for (const a of [-2.2, -1.57, -.94]) path(5, C.gold, () => { const q = 16 + s2 * 2; g.moveTo(162 + Math.cos(a) * (q + 14), 38 + Math.sin(a) * q); g.lineTo(162 + Math.cos(a) * (q + 26), 38 + Math.sin(a) * (q + 11)); });
  if (state === 'sleep') for (let i = 0; i < 3; i++) { const q = (p + i / 3) % 1, x = 216 + q * 40 + Math.sin(q * 6) * 4, y = 62 - q * 46, z = 5 + q * 7; if (q < .92) path(3.5, C.gold, () => { g.moveTo(x, y); g.lineTo(x + z, y); g.lineTo(x, y + z); g.lineTo(x + z, y + z); }); }
}
if (typeof module !== 'undefined') module.exports = { draw, STATES };
