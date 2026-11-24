// "Supply Lines": grow a network of troops out from your keep; storm outnumbered enemy troops; troops cut
// off from their keep are removed.
// Cell code: 0 empty, 1 / 2 = first / second player's troop, 3 / 4 = their keeps.
// Move code: cell = place a troop there; 128 + cell = storm the enemy piece there; PASS.
import { geo, keyOf, finalize } from '../core.js';
const PASS = -1, STORM = 128;
const mk = (n, o = {}) => ({ n, ...o });
const variants = {
  '9-strict': mk(9), '9-loose': mk(9, { loose: true }),
  '7-strict': mk(7), '7-loose': mk(7, { loose: true }),
  // Fixes tried after the first playtest (see the report).
  // The keep itself still needs strictly more attackers than defenders beside it.
  '9-loose-safekeep': mk(9, { loose: true, strictKeep: true }),
  // Keeps in opposite corners (a1 and i9) instead of mid-edge, so a front line can't be a single straight row.
  '9-loose-corner': mk(9, { loose: true, corner: true }),
};
const keepCell = (p, n, v) => v && v.corner ? (p === 0 ? 0 : n * n - 1) : p === 0 ? (n - 1) / 2 : n * (n - 1) + (n - 1) / 2;
// How far cell c is from player q's home edge (or home corner), 0 .. n-1.
const progress = (c, q, n, v) => { const x = c % n, y = c / n | 0; const d = v.corner ? (x + y) / 2 : y; return q === 0 ? d : n - 1 - d; };

function initial(name) {
  const v = variants[name], n = v.n, b = new Uint8Array(n * n);
  b[keepCell(0, n, v)] = 3; b[keepCell(1, n, v)] = 4;
  return { b, turn: 0, lost: [0, 0], troops: [0, 0], cnt: 0, passes: 0, win: null, parent: null, rev: 0, key: keyOf(b, 0), v };
}
// Storm test for the enemy piece on c: the mover needs at least one piece beside it, and more pieces beside
// it than its owner has (or, in the loose variants, at least as many). Keeps count as pieces.
function canStorm(b, c, me, v, G) {
  let mine = 0, theirs = 0;
  for (const t of G.nbr4[c]) { const x = b[t]; if (x) { if (((x - 1) & 1) === me) mine++; else theirs++; } }
  if (!mine) return false;
  const isKeep = b[c] > 2;
  return v.loose && !(isKeep && v.strictKeep) ? mine >= theirs : mine > theirs;
}
function moves(s) {
  const b = s.b, me = s.turn, v = s.v, G = geo(v.n), out = [];
  if (s.win !== null || s.passes >= 2) return out;
  for (let c = 0; c < G.nn; c++) {
    const x = b[c];
    if (x === 0) {
      for (const t of G.nbr4[c]) { const y = b[t]; if (y && ((y - 1) & 1) === me) { out.push(c); break; } }
    } else if (((x - 1) & 1) !== me && canStorm(b, c, me, v, G)) out.push(STORM + c);
  }
  return out;
}
function apply(s, m) {
  const me = s.turn, opp = 1 - me, v = s.v, n = v.n;
  if (m === PASS) return { ...s, turn: opp, passes: s.passes + 1, parent: s, rev: s.rev + 1, key: keyOf(s.b, opp) };
  const b = s.b.slice(), lost = [s.lost[0], s.lost[1]], troops = [s.troops[0], s.troops[1]];
  let win = s.win;
  if (m < STORM) { b[m] = me + 1; troops[me]++; }
  else {
    const c = m - STORM;
    if (b[c] > 2) win = me;                      // the keep falls
    else {
      b[c] = me + 1; troops[me]++; troops[opp]--; lost[opp]++;
      // Remove enemy troops no longer connected to their keep.
      const G = geo(n), seen = new Uint8Array(n * n), stack = [keepCell(opp, n, v)];
      seen[stack[0]] = 1;
      while (stack.length) for (const t of G.nbr4[stack.pop()]) if (!seen[t] && b[t] === opp + 1) { seen[t] = 1; stack.push(t); }
      for (let i = 0; i < n * n; i++) if (b[i] === opp + 1 && !seen[i]) { b[i] = 0; troops[opp]--; lost[opp]++; }
    }
  }
  // rev = how far back a repeat could lie: removals free cells, so the whole game so far.
  return { b, turn: opp, lost, troops, cnt: troops[0] * 128 + troops[1], passes: 0, win, parent: s, rev: s.rev + 1, key: keyOf(b, opp), v };
}
// Ends when a keep is stormed, or when both sides pass in a row (neither has a legal action). Then the side
// with more troops wins; a tie goes to the second player.
function winner(s) {
  if (s.win !== null) return s.win;
  if (s.passes < 2) return null;
  return s.troops[0] > s.troops[1] ? 0 : 1;
}
const margin = s => s.troops[0] - s.troops[1];
const lead = s => Math.sign(s.troops[0] - s.troops[1]);

// Evaluation: troops on the board plus the empty cells each side would reach first (nearest network wins the
// cell, as in a race to fill the board), plus a small term for how far forward the network reaches.
function evaluate(s, p) {
  const b = s.b, n = s.v.n, G = geo(n), nn = n * n;
  const dist = [new Int8Array(nn).fill(-1), new Int8Array(nn).fill(-1)], front = [0, 0];
  for (let q = 0; q < 2; q++) {
    const d = dist[q], queue = [];
    for (let c = 0; c < nn; c++) if (b[c] && ((b[c] - 1) & 1) === q) {
      d[c] = 0; queue.push(c);
      const r = progress(c, q, n, s.v); if (r > front[q]) front[q] = r;
    }
    for (let i = 0; i < queue.length; i++) { const c = queue[i]; for (const t of G.nbr4[c]) if (d[t] < 0 && !b[t]) { d[t] = d[c] + 1; queue.push(t); } }
  }
  let terr = [0, 0];
  for (let c = 0; c < nn; c++) if (!b[c]) {
    const a = dist[0][c], z = dist[1][c];
    if (a >= 0 && (z < 0 || a < z)) terr[0]++; else if (z >= 0 && (a < 0 || z < a)) terr[1]++;
  }
  const side = q => 10 * (s.troops[q] + terr[q]) + 2 * front[q];
  return side(p) - side(1 - p);
}
// The passive bot's view: lose no troops, keep them on its own half.
function passiveEval(s, T) {
  const b = s.b, n = s.v.n; let far = 0;
  for (let c = 0; c < n * n; c++) if (b[c] === T + 1 && progress(c, T, n, s.v) > (n - 1) / 2) far++;
  return -s.lost[T] * 100 - 10 * far;
}
function render(s) {
  const n = s.v.n; let o = '';
  for (let y = n - 1; y >= 0; y--) { o += (y + 1) + ' '; for (let x = 0; x < n; x++) o += ' ' + '.xoXO'[s.b[y * n + x]]; o += '\n'; }
  return o + '   ' + 'abcdefghi'.slice(0, n).split('').join(' ') + `   (keeps X/O, troops x/o; troops: x ${s.troops[0]}, o ${s.troops[1]}; removed: x ${s.lost[0]}, o ${s.lost[1]})`;
}
function moveToString(m, s) {
  if (m === PASS) return 'pass';
  const G = geo(s.v.n);
  if (m < STORM) return G.name(m);
  return 'x' + G.name(m - STORM) + (s.b[m - STORM] > 2 ? '!' : '');
}
export { PASS, STORM, keepCell, canStorm };
export default finalize({ name: 'supply', variants, initial, moves, apply, winner, evaluate, passiveEval, margin, lead, render, moveToString, PASS, boardSize: v => variants[v].n });
