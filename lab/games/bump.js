// Seed B, "bump": pieces slide until stopped; what they hit is knocked one cell on, or off the board.
import { N, NN, RAYS, DIR_NAMES, cellName, keyOf, finalize } from '../core.js';
const mk = (pieces, dirs, cradle) => ({ pieces, dirs, cradle, loseAt: 3 });
const variants = {
  'p5-d4': mk(5, 4, false), 'p5-d8': mk(5, 8, false), 'p5-d4-cradle': mk(5, 4, true),
  'p6-d4': mk(6, 4, false), 'p6-d4-cradle': mk(6, 4, true), 'p6-d8': mk(6, 8, false),
  // Fixes tried after the first playtest: start on ranks 3 and 5; or six pieces and lose at four.
  'p5-d4-r3': { ...mk(5, 4, false), rank: 2 },
  'p6-d4-lose4': { ...mk(6, 4, false), loseAt: 4 },
};
function initial(name) {
  const v = variants[name], b = new Uint8Array(NN);
  const y = v.rank || 1; // 0-based home rank for the first player
  if (v.pieces === 5) for (let x = 1; x <= 5; x++) { b[7 * y + x] = 1; b[7 * (6 - y) + x] = 2; }
  else for (let x = 0; x <= 5; x++) { b[7 + x] = 1; b[35 + x + 1] = 2; } // a-f against b-g
  return { b, turn: 0, lost: [0, 0], parent: null, rev: 0, key: keyOf(b, 0), v };
}
function moves(s) {
  const b = s.b, me = s.turn + 1, out = [], nd = s.v.dirs;
  for (let c = 0; c < NN; c++) {
    if (b[c] !== me) continue;
    for (let d = 0; d < nd; d++) { const t = RAYS[d][c][0]; if (t !== undefined && !b[t]) out.push(c * 8 + d); }
  }
  return out;
}
function apply(s, m) {
  const from = m >> 3, d = m & 7, b = s.b.slice(), ray = RAYS[d][from];
  const lost = [s.lost[0], s.lost[1]];
  let i = 0, removed = 0;
  while (i < ray.length && !b[ray[i]]) i++;
  b[ray[i - 1]] = b[from]; b[from] = 0;
  if (i < ray.length) {
    let j = i;
    if (s.v.cradle) while (j + 1 < ray.length && b[ray[j + 1]]) j++;
    if (j + 1 >= ray.length) { lost[b[ray[j]] - 1]++; b[ray[j]] = 0; removed = 1; }
    else if (!b[ray[j + 1]]) { b[ray[j + 1]] = b[ray[j]]; b[ray[j]] = 0; }
  }
  const turn = 1 - s.turn;
  return { b, turn, lost, parent: s, rev: removed ? 0 : s.rev + 1, key: keyOf(b, turn), v: s.v };
}
function winner(s) {
  const L = s.v.loseAt;
  if (s.lost[0] >= L) return 1;
  if (s.lost[1] >= L) return 0;
  return null;
}
function evaluate(s, p) {
  let e0 = 0, e1 = 0;
  for (let c = 0; c < NN; c++) {
    const t = s.b[c]; if (!t) continue;
    const x = c % N, y = c / N | 0;
    if (x === 0 || x === 6 || y === 0 || y === 6) { if (t === 1) e0++; else e1++; }
  }
  return (s.lost[1 - p] - s.lost[p]) * 100 + 3 * (p === 0 ? e1 - e0 : e0 - e1);
}
function render(s) {
  let o = '';
  for (let y = N - 1; y >= 0; y--) { o += (y + 1) + ' '; for (let x = 0; x < N; x++) o += ' ' + '.XO'[s.b[y * N + x]]; o += '\n'; }
  return o + '   a b c d e f g   (X lost ' + s.lost[0] + '; O lost ' + s.lost[1] + ')';
}
const moveToString = m => cellName(m >> 3) + DIR_NAMES[m & 7];
export default finalize({ name: 'bump', variants, initial, moves, apply, winner, evaluate, render, moveToString });
