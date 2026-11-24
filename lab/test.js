// Hand-checked positions for each rule set: node lab/test.js
import assert from 'node:assert/strict';
import { GAMES } from './games/index.js';
import { keyOf, isRepeat, mulberry32 } from './core.js';
import { makeBot } from './bots.js';
import { outnumbered } from './games/outnumbered.js';
const cell = n => 'abcdefg'.indexOf(n[0]) + 7 * (+n[1] - 1);
const mv = (a, b) => cell(a) * 64 + cell(b);
const put = (s, obj) => { s.b.fill(0); for (const [k, v] of Object.entries(obj)) s.b[cell(k)] = v; s.key = keyOf(s.b, s.turn); return s; };

{ // Seed A
  const g = GAMES.outnumbered;
  // Back rank, 4-direction sight: every first rook move is a file advance that sees one enemy and no friend.
  let s = g.initial('s4-rook-back-cap4');
  assert.equal(g.moves(s).length, 7 * 5);
  let t = g.apply(s, mv('d1', 'd2'));
  assert.equal(t.b[cell('d2')], 0); assert.deepEqual(t.lost, [1, 0]);
  // Staggered: b1-b2 sits between a2 and c2 and survives.
  s = g.initial('s4-rook-stag-cap4');
  t = g.apply(s, mv('b1', 'b2'));
  assert.equal(t.b[cell('b2')], 1); assert.deepEqual(t.lost, [0, 0]);
  // No piece is outnumbered at the start with 8-direction sight.
  s = g.initial('s8-rook-stag-cap4');
  for (let c = 0; c < 49; c++) if (s.b[c]) assert.ok(!outnumbered(s.b, c, 8), 'outnumbered at start');
  // b1-b2 uncovers a2: it now sees c... b2 (friend) against a6 and e6 (enemies, e6 on the diagonal) and is removed.
  t = g.apply(s, mv('b1', 'b2')); assert.deepEqual(t.lost, [1, 0]); assert.equal(t.b[cell('a2')], 0);
  // d1-d2 keeps every piece covered.
  t = g.apply(s, mv('d1', 'd2')); assert.deepEqual(t.lost, [0, 0]);
  // Capture: O on d4 sees X d2 (below) and O d6 (above); X slides b1-b4 to add a second attacker. O d4 goes.
  s = put(g.initial('s4-rook-stag-cap4'), { d2: 1, d1: 1, b1: 1, a1: 1, d4: 2, d6: 2, d7: 2 });
  t = g.apply(s, mv('b1', 'b4'));
  assert.equal(t.b[cell('d4')], 0); assert.equal(t.b[cell('b4')], 1); assert.deepEqual(t.lost, [0, 1]);
  // After that removal, d2 now sees d6 (enemy) and d1 (friend): safe. b4 sees nothing: safe.
  assert.equal(t.b[cell('d2')], 1);
  // Far rank win.
  s = put(g.initial('s4-rook-stag-far'), { a2: 1, a1: 1, b7: 1, g7: 2, g6: 2 });
  t = g.apply(s, mv('a2', 'a7')); // a7 sees b7 friend, a1 friend
  assert.equal(g.winner(t), 0);
  assert.equal(g.winner(g.apply(put(g.initial('s4-rook-stag-cap4'), { a2: 1, a1: 1, b7: 1, g7: 2, g6: 2 }), mv('a2', 'a7'))), null);
  // Repetition: shuffle a king back and forth; the move that would repeat is not legal.
  s = g.initial('s8-king-stag-cap4');
  for (const [a, b] of [['b1', 'a1'], ['b7', 'a7'], ['a1', 'b1']]) s = g.apply(s, mv(a, b));
  assert.ok(isRepeat(g.apply(s, mv('a7', 'b7'))));
  assert.ok(!g.legalMoves(s).includes(mv('a7', 'b7')));
  assert.ok(g.moves(s).includes(mv('a7', 'b7')));
}
{ // Seed B
  const g = GAMES.bump, dir = { N: 0, S: 1, E: 2, W: 3 };
  const bm = (c, d) => cell(c) * 8 + dir[d];
  let s = g.initial('p5-d4');
  assert.equal(g.moves(s).length, 5 * 2 + 2); // each up/down, plus b2 west and f2 east
  let t = g.apply(s, bm('b2', 'N'));
  assert.equal(t.b[cell('b5')], 1); assert.equal(t.b[cell('b6')], 0); assert.equal(t.b[cell('b7')], 2);
  // O c6 slides west: b6 is empty now, so it runs to a6.
  t = g.apply(t, bm('c6', 'W')); assert.equal(t.b[cell('a6')], 2);
  // X hits b7 from below? b5 north: b6 empty, b7 occupied and on the edge -> removed.
  t = g.apply(t, bm('b5', 'N'));
  assert.equal(t.b[cell('b6')], 1); assert.equal(t.b[cell('b7')], 0); assert.deepEqual(t.lost, [0, 1]); assert.equal(t.rev, 0);
  // Blocked bump: the cell behind the struck piece is occupied, nothing moves.
  s = put(g.initial('p5-d4'), { a1: 1, d1: 2, e1: 2 });
  t = g.apply(s, bm('a1', 'E'));
  assert.equal(t.b[cell('c1')], 1); assert.equal(t.b[cell('d1')], 2); assert.equal(t.b[cell('e1')], 2); assert.equal(t.b[cell('f1')], 0);
  // Cradle: the last piece in the line moves instead.
  s = put(g.initial('p5-d4-cradle'), { a1: 1, d1: 2, e1: 2 });
  t = g.apply(s, bm('a1', 'E'));
  assert.equal(t.b[cell('d1')], 2); assert.equal(t.b[cell('e1')], 0); assert.equal(t.b[cell('f1')], 2);
  // A piece can't move toward an adjacent piece (zero travel).
  s = put(g.initial('p5-d4'), { a1: 1, b1: 2 });
  assert.ok(!g.moves(s).includes(bm('a1', 'E'))); assert.ok(g.moves(s).includes(bm('a1', 'N')));
  // Bumping your own piece off counts against you; three lost ends the game.
  s = put(g.initial('p5-d4'), { a1: 1, g1: 1, d4: 2 }); s.lost = [2, 0];
  t = g.apply(s, bm('a1', 'E'));
  assert.deepEqual(t.lost, [3, 0]); assert.equal(g.winner(t), 1);
}
{ // Seed C
  const g = GAMES.cadence;
  let s = g.initial('cap4');
  // a1 (1 pip): a2, b2. b1 (2): b3, d3 (via c2); c1 (3): c4, f4; d1 (2): d3, b3, f3; e1 (3): e4, b4; f1 (2): f3, d3; g1 (1): g2, f2.
  assert.equal(g.moves(s).length, 2 + 2 + 2 + 3 + 2 + 2 + 2);
  let t = g.apply(s, mv('c1', 'c4'));
  assert.equal(t.b[cell('c4')], 1); // 3 -> 1
  t = g.apply(t, mv('a7', 'a6'));
  assert.equal(t.b[cell('a6')], 4 + 2); // 1 -> 2
  // Blocked path: X with 3 pips on a1 can't pass a piece on a2 or a3; exact distance only.
  s = put(g.initial('cap4'), { a1: 3, a3: 5, g7: 6 });
  assert.ok(!g.moves(s).includes(mv('a1', 'a4')));
  assert.ok(!g.moves(s).includes(mv('a1', 'a3')));
  assert.ok(g.moves(s).includes(mv('a1', 'd4')));
  // Capture by replacement at exact distance.
  s = put(g.initial('cap4'), { a1: 2, a3: 5, g7: 6 });
  t = g.apply(s, mv('a1', 'a3'));
  assert.equal(t.b[cell('a3')], 3); assert.deepEqual(t.lost, [0, 1]);
  // Crown capture ends the game.
  s = put(g.initial('crown'), { a1: 2, a3: 5 + 8, g7: 6, d1: 2 + 8 });
  t = g.apply(s, mv('a1', 'a3')); assert.equal(g.winner(t), 0);
  // Far rank.
  s = put(g.initial('far'), { a5: 2, g7: 6, g1: 1 });
  t = g.apply(s, mv('a5', 'a7')); assert.equal(g.winner(t), 0);
}
{ // Marches
  const g = GAMES.marches;
  const { geo } = await import('./core.js');
  const G7 = geo(7), c7 = n => 'abcdefg'.indexOf(n[0]) + 7 * (+n[1] - 1);
  const mm = (a, b) => c7(a) * 128 + (b === '#' ? 127 : c7(b));
  const T = (p, k) => (p << 3) | k, W = p => (p << 3) | 5;
  const setb = (s, obj) => { s.b.fill(0); s.troops = [0, 0]; for (const [k, v] of Object.entries(obj)) { s.b[c7(k)] = v; if ((v & 7) !== 5) s.troops[v >> 3]++; } return s; };
  let s = g.initial('7-advance');
  // Opening: each troop can march 3 straight ahead; diagonals only where 3 cells fit; sideways is blocked by neighbours.
  // a:N,NE b:N,NE c:N,NE d:N,NE,NW e:N,NW f:N,NW g:N,NW = 15 marches, plus 7 builds.
  assert.equal(g.moves(s).length, 15 + 7);
  let t = g.apply(s, mm('d1', 'd4'));
  assert.equal(t.b[c7('d4')], T(0, 2)); assert.equal(t.b[c7('d1')], 0); assert.equal(t.turn, 1);
  // Exact distance: a troop with 2 marches left can't stop after 1, and can't pass a piece.
  s = setb(g.initial('7-advance'), { d4: T(0, 2), d5: T(1, 3), a1: T(0, 3), g7: T(1, 3) });
  assert.ok(!g.moves(s).includes(mm('d4', 'd5'))); assert.ok(!g.moves(s).includes(mm('d4', 'd6')));
  assert.ok(g.moves(s).includes(mm('d4', 'f6'))); assert.ok(g.moves(s).includes(mm('d4', 'b4')));
  // Capture by landing on an enemy troop; walls and own troops can't be landed on.
  s = setb(g.initial('7-advance'), { d4: T(0, 2), d6: T(1, 3), f4: W(1), b4: T(0, 1), g7: T(1, 3) });
  assert.ok(g.moves(s).includes(mm('d4', 'd6'))); assert.ok(!g.moves(s).includes(mm('d4', 'f4'))); assert.ok(!g.moves(s).includes(mm('d4', 'b4')));
  t = g.apply(s, mm('d4', 'd6'));
  assert.equal(t.b[c7('d6')], T(0, 1)); assert.deepEqual(t.lost, [0, 1]); assert.deepEqual(t.troops, [2, 1]);
  assert.equal(g.moveToString(mm('d4', 'd6'), s), 'd4xd6');
  // The last march turns the troop into a wall and scores its rank (advance): b4 -> b5 is rank 5.
  t = g.apply(s, mm('b4', 'b5'));
  assert.equal(t.b[c7('b5')], W(0)); assert.deepEqual(t.score, [5, 0]); assert.deepEqual(t.troops, [1, 2]);
  assert.equal(g.moveToString(mm('b4', 'b5'), s), 'b4-b5#');
  // Building early scores the rank where the troop stands; for the second player rank counts from row 7.
  t = g.apply(s, mm('d4', '#')); assert.deepEqual(t.score, [4, 0]);
  t = g.apply(t, mm('g7', '#')); assert.deepEqual(t.score, [4, 1]);
  // Walls block marches.
  s = setb(g.initial('7-advance'), { a1: T(0, 3), a3: W(1), g7: T(1, 3) });
  assert.ok(!g.moves(s).includes(mm('a1', 'a4'))); assert.ok(g.moves(s).includes(mm('a1', 'd4')));
  // Hill: only the central 3x3 scores.
  s = setb(g.initial('7-hill'), { c3: T(0, 1), a1: T(0, 3), g7: T(1, 3) });
  t = g.apply(s, mm('c3', '#')); assert.deepEqual(t.score, [1, 0]);
  t = g.apply(s, mm('a1', '#')); assert.deepEqual(t.score, [0, 0]);
  // Flag: a wall on the enemy back rank wins at once.
  s = setb(g.initial('7-flag'), { c6: T(0, 1), g7: T(1, 3) });
  t = g.apply(s, mm('c6', 'c7')); assert.equal(g.winner(t), 0);
  assert.equal(g.winner(g.apply(setb(g.initial('7-advance'), { c6: T(0, 1), g7: T(1, 3) }), mm('c6', 'c7'))), null);
  // End of game: no troops left; higher score wins, a tie goes to the second player. A side with no troops passes.
  s = setb(g.initial('7-advance'), { a2: T(0, 1), g6: T(1, 1) });
  t = g.apply(s, mm('a2', '#')); assert.equal(g.winner(t), null);
  t = g.apply(t, mm('g6', '#')); assert.deepEqual(t.score, [2, 2]); assert.equal(g.winner(t), 1);
  s = setb(g.initial('7-advance'), { a3: T(0, 1), g6: T(1, 2) });
  t = g.apply(s, mm('a3', '#')); assert.deepEqual(g.legalMoves(g.apply(t, mm('g6', 'g4'))), [g.PASS]);
  // No early build: no build moves; a side whose troops are all stuck fortifies them in place.
  s = setb(g.initial('7-advance-nobuild'), { a1: T(0, 3), a2: W(1), b2: W(1), b1: W(1), g7: T(1, 3) });
  assert.deepEqual(g.moves(s), [-2]);
  t = g.apply(s, -2); assert.equal(t.b[c7('a1')], W(0)); assert.deepEqual(t.troops, [0, 1]); assert.deepEqual(t.score, [1, 0]);
  assert.ok(!g.moves(g.initial('7-advance-nobuild')).some(m => (m & 127) === 127));
  // 9x9: counters start at 4; the opening has a 4-step march straight ahead for all nine troops.
  s = g.initial('9-advance'); assert.equal(s.b.length, 81); assert.equal(s.b[0], T(0, 4)); assert.equal(s.b[80], T(1, 4));
  assert.equal(g.moves(s).filter(m => (m & 127) !== 127 && (m & 127) - (m >> 7) === 36).length, 9);
}
{ // Supply Lines
  const g = GAMES.supply;
  const c9 = n => 'abcdefghi'.indexOf(n[0]) + 9 * (+n[1] - 1);
  const setb = (s, obj) => { s.b.fill(0); s.b[c9('e1')] = 3; s.b[c9('e9')] = 4; s.troops = [0, 0]; for (const [k, v] of Object.entries(obj)) { s.b[c9(k)] = v; s.troops[v - 1]++; } s.key = keyOf(s.b, s.turn); return s; };
  let s = g.initial('9-strict');
  assert.deepEqual(g.moves(s).sort((a, b) => a - b), [c9('d1'), c9('f1'), c9('e2')].sort((a, b) => a - b));
  let t = g.apply(s, c9('e2')); assert.deepEqual(t.troops, [1, 0]);
  assert.deepEqual(g.moves(t).sort((a, b) => a - b), [c9('e8'), c9('d9'), c9('f9')].sort((a, b) => a - b));
  // A chain e8-e4 for O. X has d6 and f6 beside e6, plus a line back to its keep.
  const pos = { e8: 2, e7: 2, e6: 2, e5: 2, e4: 2, d6: 1, f6: 1, e2: 1, e3: 1, d3: 1, f3: 1 };
  // Strict: e6 has two friends (e5, e7) and two enemies: not stormable. The tip e4 has one friend (e5) and one enemy (e3): no.
  s = setb(g.initial('9-strict'), pos);
  assert.ok(!g.moves(s).includes(128 + c9('e6'))); assert.ok(!g.moves(s).includes(128 + c9('e4')));
  // Add d4: the tip now touches two X troops against one friend, so it can be stormed.
  s = setb(g.initial('9-strict'), { ...pos, d4: 1 });
  assert.ok(g.moves(s).includes(128 + c9('e4')));
  t = g.apply(s, 128 + c9('e4')); assert.equal(t.b[c9('e4')], 1); assert.deepEqual(t.lost, [0, 1]); assert.deepEqual(t.troops, [8, 4]);
  // Loose: e6 can be stormed at two against two; e5 and e4 are cut off from the keep and removed.
  s = setb(g.initial('9-loose'), pos);
  assert.ok(g.moves(s).includes(128 + c9('e6')));
  t = g.apply(s, 128 + c9('e6'));
  assert.equal(t.b[c9('e6')], 1); assert.equal(t.b[c9('e5')], 0); assert.equal(t.b[c9('e4')], 0);
  assert.deepEqual(t.lost, [0, 3]); assert.deepEqual(t.troops, [7, 2]);
  // Placement must touch your own network: X can't place next to O's chain only.
  assert.ok(!g.moves(s).includes(c9('f8'))); assert.ok(g.moves(s).includes(c9('g6')));
  // Storming the keep: d9 and f9 against e8 wins at once (strict needs more attackers than defenders).
  s = setb(g.initial('9-strict'), { d9: 1, f9: 1, e8: 2 });
  assert.ok(g.moves(s).includes(128 + c9('e9')));
  assert.equal(g.winner(g.apply(s, 128 + c9('e9'))), 0);
  s = setb(g.initial('9-strict'), { d9: 1, e8: 2 });
  assert.ok(!g.moves(s).includes(128 + c9('e9')));
  // Two passes end the game; more troops wins, a tie goes to the second player.
  s = setb(g.initial('9-strict'), { e2: 1, e8: 2 });
  t = g.apply(g.apply(s, g.PASS), g.PASS); assert.equal(g.winner(t), 1);
  s = setb(g.initial('9-strict'), { e2: 1, d1: 1, e8: 2 });
  t = g.apply(g.apply(s, g.PASS), g.PASS); assert.equal(g.winner(t), 0);
  // 7x7 keeps are on d1 and d7.
  s = g.initial('7-strict'); assert.equal(s.b[3], 3); assert.equal(s.b[45], 4);
}
// The passive bot returns a legal move in both new games.
for (const [seed, v] of [['marches', '7-advance'], ['supply', '9-strict']]) {
  const g = GAMES[seed], s = g.initial(v);
  assert.ok(g.legalMoves(s).includes(makeBot('p2', mulberry32(1))(g, s, g.legalMoves(s))));
}
console.log('all rule tests passed');
