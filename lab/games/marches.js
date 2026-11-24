// "Marches": troops march a shrinking distance, then turn into walls. Every move is irreversible.
// Cell code: (owner << 3) | k, where k = 1..4 is a troop's march counter and k = 5 is a wall. 0 = empty.
// Move code: from * 128 + to for a march, from * 128 + 127 to build a wall in place, PASS, or FORTIFY (the
// forced move of the no-early-build variants when every remaining troop is stuck).
import { geo, finalize } from '../core.js';
const PASS = -1, FORTIFY = -2, BUILD = 127, WALL = 5;
const mk = (n, start, obj, o = {}) => ({ n, start, obj, ...o });
const variants = {
  '7-hill': mk(7, 3, 'hill'), '7-advance': mk(7, 3, 'advance'), '7-flag': mk(7, 3, 'flag'),
  '9-hill': mk(9, 4, 'hill'), '9-advance': mk(9, 4, 'advance'), '9-flag': mk(9, 4, 'flag'),
  // No early build: a troop becomes a wall only by finishing its marches.
  '7-advance-nobuild': mk(7, 3, 'advance', { noBuild: true }), '9-advance-nobuild': mk(9, 4, 'advance', { noBuild: true }),
  '7-flag-nobuild': mk(7, 3, 'flag', { noBuild: true }), '9-flag-nobuild': mk(9, 4, 'flag', { noBuild: true }),
  '7-hill-nobuild': mk(7, 3, 'hill', { noBuild: true }), '9-hill-nobuild': mk(9, 4, 'hill', { noBuild: true }),
  // Fixes tried after the first playtest (see the report): a wall scores only past the halfway rank
  // ("far"), and a second row of troops for longer games ("2rows").
  '9-advance-2rows': mk(9, 4, 'advance', { rows: 2 }), '9-flag-2rows': mk(9, 4, 'flag', { rows: 2 }),
  '9-hill5': mk(9, 4, 'hill', { hill: 2 }), '9-hill5-nobuild': mk(9, 4, 'hill', { hill: 2, noBuild: true }),
};
const rankOf = (c, p, n) => p === 0 ? (c / n | 0) + 1 : n - (c / n | 0);
function inHill(c, v) {
  const n = v.n, m = (n - 1) / 2, r = v.hill || 1;
  return Math.abs(c % n - m) <= r && Math.abs((c / n | 0) - m) <= r;
}
// What a wall on cell c is worth to its owner p.
const wallValue = (c, p, v) => v.obj === 'hill' ? (inHill(c, v) ? 1 : 0) : rankOf(c, p, v.n);

function initial(name) {
  const v = variants[name], n = v.n, b = new Uint8Array(n * n), rows = v.rows || 1;
  for (let r = 0; r < rows; r++) for (let x = 0; x < n; x++) { b[r * n + x] = v.start; b[(n - 1 - r) * n + x] = 8 | v.start; }
  return { b, turn: 0, lost: [0, 0], troops: [n * rows, n * rows], score: [0, 0], win: null, parent: null, rev: 0, key: '', v };
}
function moves(s) {
  const b = s.b, me = s.turn, v = s.v, G = geo(v.n), out = [];
  if (s.troops[me] === 0) return [PASS];
  for (let c = 0; c < G.nn; c++) {
    const t = b[c];
    if (!t || (t >> 3) !== me || (t & 7) === WALL) continue;
    const k = t & 7;
    for (let d = 0; d < 8; d++) {
      const ray = G.rays[d][c];
      if (ray.length < k) continue;
      let ok = true;
      for (let i = 0; i < k - 1; i++) if (b[ray[i]]) { ok = false; break; }
      if (!ok) continue;
      const u = b[ray[k - 1]];
      if (u === 0 || ((u >> 3) !== me && (u & 7) !== WALL)) out.push(c * 128 + ray[k - 1]);
    }
    if (!v.noBuild) out.push(c * 128 + BUILD);
  }
  return out.length ? out : [FORTIFY];
}
function apply(s, m) {
  const me = s.turn, opp = 1 - me, v = s.v, n = v.n;
  if (m === PASS) return { ...s, turn: opp, parent: s };
  const b = s.b.slice(), lost = [s.lost[0], s.lost[1]], troops = [s.troops[0], s.troops[1]], score = [s.score[0], s.score[1]];
  let win = s.win;
  const wall = c => {
    b[c] = (me << 3) | WALL; troops[me]--; score[me] += wallValue(c, me, v);
    if (v.obj === 'flag' && win === null && rankOf(c, me, n) === n) win = me;
  };
  if (m === FORTIFY) { for (let c = 0; c < n * n; c++) if (b[c] && (b[c] >> 3) === me && (b[c] & 7) !== WALL) wall(c); }
  else {
    const from = m >> 7, to = m & 127;
    if (to === BUILD) wall(from);
    else {
      const k = (b[from] & 7) - 1;
      if (b[to]) { lost[opp]++; troops[opp]--; }
      b[from] = 0; b[to] = (me << 3) | k;
      if (k === 0) wall(to);
    }
  }
  return { b, turn: opp, lost, troops, score, win, parent: s, rev: 0, key: '', v };
}
// The game ends when no troops remain. Higher score wins; a tie goes to the second player.
function winner(s) {
  if (s.win !== null) return s.win;
  if (s.troops[0] + s.troops[1] > 0) return null;
  return s.score[0] > s.score[1] ? 0 : 1;
}
const margin = s => s.score[0] - s.score[1];
const lead = s => Math.sign(s.score[0] - s.score[1]);

// Evaluation: walls already built count in full; each troop counts for most of the best wall it could still
// become (advance: the rank it can reach marching straight ahead; hill: how near the hill it stands).
function evaluate(s, p) {
  const b = s.b, v = s.v, n = v.n, hill = v.obj === 'hill';
  const val = [0, 0];
  for (let c = 0; c < n * n; c++) {
    const t = b[c]; if (!t) continue;
    const k = t & 7; if (k === WALL) continue;
    const o = t >> 3;
    if (hill) {
      const m = (n - 1) / 2, r = v.hill || 1;
      const dist = Math.max(0, Math.max(Math.abs(c % n - m), Math.abs((c / n | 0) - m)) - r);
      val[o] += 10 + Math.max(0, 60 - 15 * dist);
    } else val[o] += 7 * Math.min(n, rankOf(c, o, n) + k * (k + 1) / 2);
  }
  const w = hill ? 100 : 10;
  return (w * s.score[p] + val[p]) - (w * s.score[1 - p] + val[1 - p]);
}
// The passive bot's view: lose no troops, keep everything (troops and walls) on its own half.
function passiveEval(s, T) {
  const b = s.b, n = s.v.n; let far = 0;
  for (let c = 0; c < n * n; c++) if (b[c] && (b[c] >> 3) === T && rankOf(c, T, n) > (n + 1) / 2) far++;
  return -s.lost[T] * 100 - 10 * far;
}
function render(s) {
  const n = s.v.n; let o = '';
  for (let y = n - 1; y >= 0; y--) {
    o += (y + 1) + ' ';
    for (let x = 0; x < n; x++) { const t = s.b[y * n + x]; o += ' ' + (!t ? ' .' : (t & 7) === WALL ? (t >> 3 ? 'OO' : 'XX') : (t >> 3 ? 'o' : 'x') + (t & 7)); }
    o += '\n';
  }
  return o + '    ' + 'abcdefghi'.slice(0, n).split('').join('  ') + `   (walls XX/OO, troops x/o with marches left; score X ${s.score[0]}, O ${s.score[1]}; captured: X ${s.lost[0]}, O ${s.lost[1]})`;
}
function moveToString(m, s) {
  if (m === PASS) return 'pass';
  if (m === FORTIFY) return 'fortify-all';
  const G = geo(s.v.n), from = m >> 7, to = m & 127;
  if (to === BUILD) return G.name(from) + '#';
  return G.name(from) + (s.b[to] ? 'x' : '-') + G.name(to) + ((s.b[from] & 7) === 1 ? '#' : '');
}
export { PASS, FORTIFY, BUILD, WALL, inHill, rankOf };
export default finalize({ name: 'marches', variants, initial, moves, apply, winner, evaluate, passiveEval, margin, lead, render, moveToString, PASS, boardSize: v => variants[v].n });
