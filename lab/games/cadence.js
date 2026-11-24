// Seed C, "cadence": a piece moves exactly its pip count, then its pips cycle 1 -> 2 -> 3 -> 1.
// Cell code: pips (1-3), +4 for the second player, +8 for a crown.
import { N, NN, RAYS, cellName, keyOf, finalize } from '../core.js';
const variants = {
  cap4: { win: 'cap4' }, far: { win: 'far' }, crown: { win: 'crown' },
  // Fixes tried after the first playtest: every piece starts on 1 pip; or movement is orthogonal only.
  'cap4-all1': { win: 'cap4', pips: [1, 1, 1, 1, 1, 1, 1] },
  'cap4-orth': { win: 'cap4', dirs: 4 },
};
const PIPS = [1, 2, 3, 2, 3, 2, 1];
function initial(name) {
  const v = variants[name], b = new Uint8Array(NN);
  for (let x = 0; x < N; x++) {
    const cr = v.win === 'crown' && x === 3 ? 8 : 0;
    const p = (v.pips || PIPS)[x];
    b[x] = p + cr; b[42 + x] = p + 4 + cr;
  }
  return { b, turn: 0, lost: [0, 0], parent: null, rev: 0, key: keyOf(b, 0), v, crownLost: -1 };
}
const owner = t => (t & 4) >> 2;
function moves(s) {
  const b = s.b, me = s.turn, out = [], nd = s.v.dirs || 8;
  for (let c = 0; c < NN; c++) {
    const t = b[c]; if (!t || owner(t) !== me) continue;
    const p = t & 3;
    for (let d = 0; d < nd; d++) {
      const ray = RAYS[d][c]; if (ray.length < p) continue;
      let ok = true;
      for (let i = 0; i < p - 1; i++) if (b[ray[i]]) { ok = false; break; }
      if (!ok) continue;
      const dest = b[ray[p - 1]];
      if (!dest || owner(dest) !== me) out.push(c * 64 + ray[p - 1]);
    }
  }
  return out;
}
function apply(s, m) {
  const from = m >> 6, to = m & 63, b = s.b.slice(), t = b[from];
  const lost = [s.lost[0], s.lost[1]];
  let crownLost = s.crownLost, cap = 0;
  if (b[to]) { cap = 1; lost[1 - s.turn]++; if (b[to] & 8) crownLost = 1 - s.turn; }
  b[to] = (t & 12) | ((t & 3) % 3 + 1); b[from] = 0;
  const turn = 1 - s.turn;
  return { b, turn, lost, parent: s, rev: cap ? 0 : s.rev + 1, key: keyOf(b, turn), v: s.v, crownLost };
}
function winner(s) {
  if (!s.parent) return null;
  const m = 1 - s.turn, w = s.v.win;
  if (w === 'crown') return s.crownLost >= 0 ? 1 - s.crownLost : null;
  if (s.lost[1 - m] >= 4) return m;
  if (w === 'far') { const base = m === 0 ? 42 : 0; for (let x = 0; x < N; x++) { const t = s.b[base + x]; if (t && owner(t) === m) return m; } }
  return null;
}
function evaluate(s, p) {
  let a0 = 0, a1 = 0;
  for (let c = 0; c < NN; c++) { const t = s.b[c]; if (!t) continue; if (owner(t) === 0) a0 += (c / N | 0); else a1 += 6 - (c / N | 0); }
  return (s.lost[1 - p] - s.lost[p]) * 100 + (p === 0 ? a0 - a1 : a1 - a0);
}
function render(s) {
  let o = '';
  for (let y = N - 1; y >= 0; y--) {
    o += (y + 1) + ' ';
    for (let x = 0; x < N; x++) { const t = s.b[y * N + x]; o += t ? ' ' + ((t & 8) ? 'XO' : 'xo')[owner(t)] + (t & 3) : '  .'; }
    o += '\n';
  }
  return o + '    a  b  c  d  e  f  g   (x moves up, lost ' + s.lost[0] + '; o lost ' + s.lost[1] + '; digit = pips; capital = crown)';
}
const moveToString = (m, s) => cellName(m >> 6) + (s && s.b[m & 63] ? 'x' : '-') + cellName(m & 63);
export default finalize({ name: 'cadence', variants, initial, moves, apply, winner, evaluate, render, moveToString });
