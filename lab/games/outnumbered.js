// Seed A, "outnumbered": identical pieces; a piece that sees more enemies than friends is removed.
import { N, NN, RAYS, cellName, keyOf, finalize } from '../core.js';
const mk = (sight, move, setup, far) => ({ sight, move, setup, far, loseAt: 4 });
const variants = {
  's4-rook-stag-cap4': mk(4, 'rook', 'stag', false),
  's4-rook-stag-far': mk(4, 'rook', 'stag', true),
  's4-king-back-cap4': mk(4, 'king', 'back', false),
  's4-king-back-far': mk(4, 'king', 'back', true),
  's4-king-stag-cap4': mk(4, 'king', 'stag', false),
  's8-rook-stag-cap4': mk(8, 'rook', 'stag', false),
  's8-rook-stag-far': mk(8, 'rook', 'stag', true),
  's8-king-stag-cap4': mk(8, 'king', 'stag', false),
  's8-king-stag-far': mk(8, 'king', 'stag', true),
  's4-rook-back-cap4': mk(4, 'rook', 'back', false),
};
function initial(name) {
  const v = variants[name], b = new Uint8Array(NN);
  if (v.setup === 'back') for (let x = 0; x < N; x++) { b[x] = 1; b[42 + x] = 2; }
  else {
    // Staggered: rank 2 on a,c,e,g and rank 1 on b,d,f (mirrored for the second player).
    for (const x of [0, 2, 4, 6]) { b[7 + x] = 1; b[35 + x] = 2; }
    for (const x of [1, 3, 5]) { b[x] = 1; b[42 + x] = 2; }
  }
  return { b, turn: 0, lost: [0, 0], parent: null, rev: 0, key: keyOf(b, 0), v };
}
export function outnumbered(b, c, nd) {
  const o = b[c]; let f = 0, e = 0;
  for (let d = 0; d < nd; d++) {
    const ray = RAYS[d][c];
    for (let i = 0; i < ray.length; i++) { const t = b[ray[i]]; if (t) { if (t === o) f++; else e++; break; } }
  }
  return e > f;
}
function moves(s) {
  const b = s.b, me = s.turn + 1, out = [], rook = s.v.move === 'rook';
  for (let c = 0; c < NN; c++) {
    if (b[c] !== me) continue;
    if (rook) for (let d = 0; d < 4; d++) { const ray = RAYS[d][c]; for (let i = 0; i < ray.length && !b[ray[i]]; i++) out.push(c * 64 + ray[i]); }
    else for (let d = 0; d < 8; d++) { const t = RAYS[d][c][0]; if (t !== undefined && !b[t]) out.push(c * 64 + t); }
  }
  return out;
}
function apply(s, m) {
  const from = m >> 6, to = m & 63, b = s.b.slice(), me = s.turn + 1, opp = 3 - me, nd = s.v.sight;
  const lost = [s.lost[0], s.lost[1]];
  b[to] = me; b[from] = 0;
  let dead = [];
  for (let c = 0; c < NN; c++) if (b[c] === opp && outnumbered(b, c, nd)) dead.push(c);
  for (const c of dead) b[c] = 0;
  lost[1 - s.turn] += dead.length;
  let n = dead.length; dead = [];
  for (let c = 0; c < NN; c++) if (b[c] === me && outnumbered(b, c, nd)) dead.push(c);
  for (const c of dead) b[c] = 0;
  lost[s.turn] += dead.length; n += dead.length;
  const turn = 1 - s.turn;
  return { b, turn, lost, parent: s, rev: n ? 0 : s.rev + 1, key: keyOf(b, turn), v: s.v };
}
function winner(s) {
  if (!s.parent) return null;
  const m = 1 - s.turn, L = s.v.loseAt;
  if (s.lost[1 - m] >= L) return m;
  if (s.lost[m] >= L) return 1 - m;
  if (s.v.far) { const base = m === 0 ? 42 : 0; for (let x = 0; x < N; x++) if (s.b[base + x] === m + 1) return m; }
  return null;
}
function evaluate(s, p) {
  let a0 = 0, a1 = 0;
  for (let c = 0; c < NN; c++) { const t = s.b[c]; if (t === 1) a0 += (c / N | 0); else if (t === 2) a1 += 6 - (c / N | 0); }
  return (s.lost[1 - p] - s.lost[p]) * 100 + (p === 0 ? a0 - a1 : a1 - a0);
}
function render(s) {
  let o = '';
  for (let y = N - 1; y >= 0; y--) { o += (y + 1) + ' '; for (let x = 0; x < N; x++) o += ' ' + '.XO'[s.b[y * N + x]]; o += '\n'; }
  return o + '   a b c d e f g   (X moves up, lost ' + s.lost[0] + '; O lost ' + s.lost[1] + ')';
}
const moveToString = m => cellName(m >> 6) + '-' + cellName(m & 63);
export default finalize({ name: 'outnumbered', variants, initial, moves, apply, winner, evaluate, render, moveToString });
