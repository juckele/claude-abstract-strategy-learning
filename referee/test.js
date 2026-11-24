// Tests for the referee: the rules on hand-made positions, agreement with the design lab's separate
// implementation over random games, the match runner, and the service. Run: node referee/test.js
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { mkdtempSync, mkdirSync, readFileSync, writeFileSync, chmodSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { START, initial, parsePosition, formatPosition, legalMoves, applyMove, isOver, scores, winner, mulberry32 } from './rules.js';
import { toLab, fromLabMove, makePlayer, parseAnalysis, pickNoisy, MARGIN, EngineFault } from './players.js';
import { playGame } from './match.js';
import { GAMES } from '../lab/games/index.js';
import { GAMES as REF } from './games/index.js';
import * as chess from './games/chess.js';
import * as tide from './games/tidecourt.js';

const here = dirname(fileURLToPath(import.meta.url));
const pos = rows => parsePosition(rows.join('/') + ' B');
const E = '.........';
let checks = 0;
const ok = (name, fn) => { fn(); checks++; console.log('ok  ' + name); };

ok('start position round-trips and has 37 moves', () => {
  assert.equal(formatPosition(initial()), START);
  const ms = legalMoves(initial());
  assert.equal(ms.length, 37);                       // 19 marches from row 2, 18 builds
  assert.ok(ms.includes('e2-e6') && ms.includes('a2-e6') && ms.includes('a1#'));
  assert.ok(!ms.includes('e1-e5') && !ms.includes('a2-e2'));
});
ok('bad positions are refused', () => {
  for (const bad of ['', 'x', START.replace(' B', ''), START.replace('D', 'E'), START.replace('/', ''), START + ' B'])
    assert.throws(() => parsePosition(bad));
});
ok('a march is exact, can not jump, and can not land on a wall or a friend', () => {
  // Blue C (3 marches) on e1. North: a Red troop on e4, which it may capture. North-east: a Red wall on h4.
  // North-west: a Red troop on b4, but a friend on d2 is in the way. West: its own wall. East: a friend.
  const s = pos([E, E, E, E, E, '.a..a..w.', E, '...A.....', '.W..C..A.']);
  assert.deepEqual(legalMoves(s).filter(m => m.startsWith('e1')), ['e1#', 'e1-e4']);
  assert.equal(applyMove(s, 'e1-e4').captured, 'e4');
});
ok('an open line allows the march in all eight directions that stay on the board', () => {
  const s = pos([E, E, E, E, E, '.a.....a.', E, E, '....C....']);
  assert.deepEqual(legalMoves(s), ['e1#', 'e1-b1', 'e1-b4', 'e1-e4', 'e1-h1', 'e1-h4']);
  const mid = pos([E, E, E, E, '....B....', E, E, E, E]);
  assert.deepEqual(legalMoves(mid), ['e5#', 'e5-c3', 'e5-c5', 'e5-c7', 'e5-e3', 'e5-e7', 'e5-g3', 'e5-g5', 'e5-g7']);
});
ok('the number drops by one and a troop with 1 becomes a wall where it lands', () => {
  const s = pos([E, E, E, E, E, E, E, '....a....', '....A....']);
  const a = applyMove(s, 'e1-e2');
  assert.equal(a.captured, 'e2'); assert.equal(a.wall, 'e2');
  assert.equal(formatPosition(a.state), [E, E, E, E, E, E, E, '....W....', E].join('/') + ' R');
  const b = applyMove(pos([E, E, E, E, E, E, E, E, '....D....']), 'e1-e5');
  assert.equal(b.state.cells[4 * 9 + 4], 'C'); assert.equal(b.wall, null);
});
ok('build, forced pass, end of game, scoring and the tie rule', () => {
  let s = pos([E, E, E, E, E, E, '....a....', E, '....D....']);
  s = applyMove(s, 'e1#').state;                     // Blue wall on row 1: 1 point
  assert.deepEqual(legalMoves(s), ['e3#', 'e3-d2', 'e3-d3', 'e3-d4', 'e3-e2', 'e3-e4', 'e3-f2', 'e3-f3', 'e3-f4']);
  assert.throws(() => applyMove(s, 'pass'));
  s = applyMove(s, 'e3-e4').state;                   // Red troop with 1 march becomes a wall on row 4: 6 points
  assert.ok(isOver(s)); assert.deepEqual(legalMoves(s), []);
  assert.deepEqual(scores(s), { B: 1, R: 6 }); assert.equal(winner(s), 'R');
  // Equal totals: Red wins.
  const tie = pos([E, '....w....', E, E, E, E, E, '....W....', E]);
  assert.deepEqual(scores(tie), { B: 2, R: 2 }); assert.equal(winner(tie), 'R');
  // A side with no troops must pass while the other still has one.
  const p = parsePosition([E, E, E, E, E, E, E, '....W....', '....a....'].join('/') + ' B');
  assert.deepEqual(legalMoves(p), ['pass']);
  assert.equal(applyMove(p, 'pass').state.turn, 'R');
});

ok('agrees with the lab implementation over 300 random games', () => {
  const lab = GAMES.marches, rng = mulberry32(7);
  let plies = 0, longest = 0;
  for (let g = 0; g < 300; g++) {
    let s = initial(), L = lab.initial('9-advance-2rows'), n = 0;
    for (;;) {
      const ms = legalMoves(s);
      const labOver = lab.winner(L) !== null;
      assert.equal(ms.length === 0, labOver);
      if (!ms.length) break;
      assert.deepEqual(lab.legalMoves(L).map(fromLabMove).sort(), ms);
      assert.deepEqual([...toLab(lab, s).b], [...L.b]);
      // Bias towards marches so games reach captures and crowded boards.
      const marches = ms.filter(m => m.includes('-'));
      const m = marches.length && rng() < 0.85 ? marches[Math.floor(rng() * marches.length)] : ms[Math.floor(rng() * ms.length)];
      const lm = lab.legalMoves(L).find(x => fromLabMove(x) === m);
      s = applyMove(s, m).state; L = lab.apply(L, lm); n++;
    }
    assert.deepEqual(scores(s), { B: L.score[0], R: L.score[1] });
    assert.equal(winner(s), lab.winner(L) === 0 ? 'B' : 'R');
    assert.ok(n <= 288);
    plies += n; longest = Math.max(longest, n);
  }
  console.log(`      ${plies} plies compared, longest game ${longest}`);
});

ok('a weakened player adds noise to every score and plays the highest total', () => {
  const lines = [{ move: 'a', score: 10 }, { move: 'b', score: 9 }, { move: 'c', score: -100 }];
  const count = noise => {
    const rng = mulberry32(5), n = { a: 0, b: 0, c: 0 };
    for (let i = 0; i < 6000; i++) n[pickNoisy(lines, noise, rng).move]++;
    return n;
  };
  assert.deepEqual(count(0), { a: 6000, b: 0, c: 0 });                 // no noise: the engine's own choice
  const small = count(4);                                             // b is 1 behind: picked 9/32 of the time
  assert.equal(small.c, 0); assert.ok(Math.abs(small.b / 6000 - 9 / 32) < 0.03);
  assert.equal(count(MARGIN).c, 0);                                   // c counts as MARGIN behind, never more
  assert.ok(count(MARGIN + 30).c > 0);
  const huge = count(1e6);                                            // noise swamps the scores: a random mover
  for (const k of 'abc') assert.ok(Math.abs(huge[k] / 6000 - 1 / 3) < 0.03);
  assert.deepEqual(pickNoisy(lines, 0, mulberry32(1)), { move: 'a', rank: 1, loss: 0 });
});
ok('an analysis must score every legal move once, best first', () => {
  const legal = ['a1#', 'a1-a2', 'b1#'];
  assert.deepEqual(parseAnalysis('a1-a2 5\nb1# 5\na1# -3\n', legal).map(l => l.move), ['a1-a2', 'b1#', 'a1#']);
  for (const bad of ['a1-a2 5\nb1# 5\n', 'a1-a2 5\nb1# 5\na1# -3\nz9# 0\n', 'a1-a2 5\na1-a2 5\nb1# 1\n',
    'a1# -3\na1-a2 5\nb1# 5\n', 'a1-a2 five\nb1# 5\na1# -3\n', 'a1-a2\nb1#\na1#\n'])
    assert.throws(() => parseAnalysis(bad, legal), EngineFault);
});

ok('chess: move counts from standard test positions match the published totals', () => {
  const cases = [[chess.START, [20, 400, 8902, 197281]],
    ['r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1', [48, 2039, 97862]],
    ['8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1', [14, 191, 2812, 43238]],
    ['r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1', [6, 264, 9467]],
    ['rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8', [44, 1486, 62379]]];
  for (const [fen, want] of cases) assert.deepEqual(want.map((_, d) => chess.perft(chess.parse(fen), d + 1)), want);
});
ok('chess: the ways a game ends', () => {
  const play = (fen, moves) => moves.reduce((s, m) => chess.apply(s, m).state, chess.parse(fen));
  assert.deepEqual(chess.result(play(chess.START, ['f2f3', 'e7e5', 'g2g4', 'd8h4'])), { winner: 'b', reason: 'checkmate' });
  assert.deepEqual(chess.result(chess.parse('7k/5Q2/6K1/8/8/8/8/8 b - - 0 1')), { winner: 'draw', reason: 'stalemate' });
  assert.equal(chess.result(chess.parse('8/8/4k3/8/8/2B1K3/8/8 w - - 0 1')).reason, 'insufficient material');
  assert.equal(chess.result(chess.parse('8/8/4k3/8/8/2R1K3/8/8 w - - 0 1')), null);
  const shuffle = ['g1f3', 'g8f6', 'f3g1', 'f6g8'];
  assert.equal(chess.result(play(chess.START, shuffle)), null);                       // the start position, twice
  assert.equal(chess.result(play(chess.START, [...shuffle, ...shuffle])).reason, 'threefold repetition');
  assert.equal(chess.result(play('8/8/4k3/8/8/2R1K3/8/8 w - - 99 80', ['c3c4'])).reason, 'fifty-move rule');
  assert.equal(chess.format(play(chess.START, ['e2e4'])), 'rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1');
  assert.throws(() => chess.apply(chess.parse(chess.START), 'e2e5'));
  for (const bad of ['', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQ1BNR w KQkq - 0 1', 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBN1 w KQkq - 0 1', chess.START.replace(' w ', ' x ')])
    assert.throws(() => chess.parse(bad));
});
ok('tidecourt: every position and move translates to chess and back, and nothing it says uses a chess word', () => {
  const rng = mulberry32(3), said = [];
  let c = chess.parse(chess.START), plies = 0;
  for (let g = 0; g < 8; g++) {
    c = chess.parse(chess.START);
    while (!chess.result(c) && plies++ < 3000) {
      const fen = chess.format(c), text = tide.fromFen(fen);
      assert.equal(tide.toFen(text), fen.replace(/ \d+$/, ' 1'));
      const t = tide.parse(text), ms = chess.legalMoves(c);
      assert.deepEqual(tide.legalMoves(t).map(tide.moveToChess).sort(), ms);
      assert.deepEqual(ms.map(tide.moveFromChess).map(tide.moveToChess), ms);
      said.push(text, ...tide.legalMoves(t), ...REF.tidecourt.statusLines(t), tide.diagram(t));
      c = chess.apply(c, ms[Math.floor(rng() * ms.length)]).state;
    }
    const end = tide.result(tide.parse(tide.fromFen(chess.format(c))));
    if (end) said.push(end.reason);
  }
  for (const reason of ['checkmate', 'stalemate']) said.push(tide.result(tide.parse(tide.fromFen(reason === 'checkmate'
    ? 'rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3' : '7k/5Q2/6K1/8/8/8/8/8 b - - 0 1'))).reason);
  for (const bad of ['x', chess.START, tide.START.replace('L', '.'), tide.START.replace('BCESLECB', 'BCESLEC.'), tide.START.replace(' P ', ' w ')])
    try { tide.parse(bad); assert.fail('accepted ' + bad); } catch (e) { said.push(e.message); }
  const leak = said.join('\n').match(/chess|king|queen|rook|bishop|knight|pawn|castl|check|mate|fen\b|en passant/i);
  assert.equal(leak, null);
  assert.equal(tide.format(tide.parse(tide.START)), tide.START);
  console.log(`      ${plies} positions translated`);
});

// A minimal engine for the runner tests. "move" plays the first legal move; "analyze" scores the moves in
// that order. The behaviour word makes it misbehave on purpose.
const engineDir = mkdtempSync(join(tmpdir(), 'castle-test-'));
const engine = join(engineDir, 'engine.mjs');
writeFileSync(engine, `import { parsePosition, legalMoves } from ${JSON.stringify(join(here, 'rules.js'))};
const [behaviour, mode, position] = process.argv.slice(2), ms = legalMoves(parsePosition(position));
if (mode === 'analyze') {
  const lines = ms.map((m, i) => m + ' ' + (100 - 3 * i));
  if (behaviour === 'partial') lines.pop();
  console.log(lines.join('\\n'));
} else if (behaviour === 'illegal') console.log('a1-a9');
else if (behaviour === 'silent') {} else console.log(ms[0]);
`);

await (async () => {
  const a = await playGame({ blue: `cmd:node ${engine} first`, red: 'random', seed: 3, timeMs: 2000 });
  const b = await playGame({ blue: `cmd:node ${engine} first`, red: 'random', seed: 3, timeMs: 2000 });
  assert.equal(a.result.reason, 'score');
  assert.deepEqual(a.moves.map(m => m.move), b.moves.map(m => m.move));   // same seed, same game
  let s = initial();
  for (const m of a.moves) { s = applyMove(s, m.move).state; assert.equal(formatPosition(s), m.position); }
  assert.ok(isOver(s)); assert.equal(winner(s), a.result.winner);
  checks++; console.log(`ok  match runner: engine v random, ${a.moves.length} moves, log replays, seed reproduces`);

  const c = await playGame({ blue: 'random', red: `cmd:node ${engine} illegal`, seed: 4, timeMs: 2000 });
  assert.equal(c.result.reason, 'forfeit'); assert.equal(c.fault.side, 'R'); assert.equal(c.result.winner, 'B');
  const d = await playGame({ blue: `cmd:node ${engine} silent`, red: 'random', seed: 4, timeMs: 2000 });
  assert.equal(d.result.reason, 'forfeit'); assert.equal(d.result.winner, 'R');
  checks++; console.log('ok  match runner: an illegal or missing engine move forfeits');

  // Weakened engines: with no noise the analysis's first move is played, which for this engine is its own move.
  const e = await playGame({ blue: `mix:100:cmd:node ${engine} first`, red: 'random', seed: 3, timeMs: 2000 });
  assert.deepEqual(e.moves.map(m => m.move), a.moves.map(m => m.move));
  assert.ok(e.moves.filter(m => m.side === 'B' && m.by === 'mix').every(m => m.rank === 1 && m.loss === 0));
  const f = await playGame({ blue: `noise:30:cmd:node ${engine} first`, red: 'random', seed: 3, timeMs: 2000 });
  const ranks = f.moves.filter(m => m.by === 'mix').map(m => m.rank);
  assert.ok(ranks.some(r => r > 1) && Math.max(...ranks) <= 11);            // 30 of noise reaches 10 lines down
  const g = await playGame({ blue: `mix:50:cmd:node ${engine} partial`, red: 'random', seed: 3, timeMs: 2000 });
  assert.equal(g.result.reason, 'forfeit'); assert.match(g.fault.reason, /leaves out 1 legal move/);
  const h = await playGame({ blue: 'mix:0:lab:d2', red: 'random', seed: 3 });
  assert.ok(h.moves.every(m => m.by === 'random' || m.by === 'forced'));    // no engine share: the random mover
  await assert.rejects(makePlayer('mix:50:random', { rng: mulberry32(1) }));
  checks++; console.log('ok  weakened engines: no noise plays the analysis, noise reaches lower lines, a short analysis forfeits');

  // The lab bot's analysis and its noise ladder: the full bot must beat the random mover.
  const lab = await makePlayer('lab:d2', { rng: mulberry32(2) });
  const an = await lab.analyze(initial(), legalMoves(initial()));
  assert.equal(an.lines.length, 37); parseAnalysis(an.lines.map(l => l.move + ' ' + l.score).join('\n'), legalMoves(initial()));
  let wins = 0;
  for (let i = 0; i < 6; i++) {
    const r = await playGame({ blue: i % 2 ? 'mix:0:lab:d2' : 'mix:100:lab:d2', red: i % 2 ? 'mix:100:lab:d2' : 'mix:0:lab:d2', seed: 20 + i });
    if (r.result.winner === (i % 2 ? 'R' : 'B')) wins++;
  }
  assert.equal(wins, 6);
  checks++; console.log('ok  lab bot: analysis scores all 37 opening moves; its unweakened mix beat the random mover 6 of 6');
})();

await (async () => {
  const port = 18000 + Math.floor(Math.random() * 2000), logDir = mkdtempSync(join(tmpdir(), 'castle-logs-'));
  const server = spawn('node', [join(here, 'server.js'), '--port', String(port), '--log-dir', logDir],
    { env: { ...process.env, CASTLE_ADMIN_TOKEN: 'test-token' }, stdio: ['ignore', 'pipe', 'inherit'] });
  try {
    await new Promise(r => server.stdout.once('data', r));
    const url = `http://127.0.0.1:${port}`;
    const call = async (path, fields, headers = {}) => {
      const r = await fetch(url + path, fields ? { method: 'POST', body: new URLSearchParams(fields), headers } : {});
      return { status: r.status, text: await r.text() };
    };
    const field = (text, key) => (new RegExp(`^${key}: (.*)$`, 'm').exec(text) || [])[1];
    assert.equal((await call('/legal', { position: START })).text.trim().split(' ').length, 37 + 2);
    assert.equal(field((await call('/apply', { position: START, move: 'e2-e6' })).text, 'position'),
      'ddddddddd/ddddddddd/........./....C..../........./........./........./DDDD.DDDD/DDDDDDDDD R');
    assert.equal((await call('/apply', { position: START, move: 'e1-e5' })).status, 422);
    assert.equal((await call('/legal', { position: 'nonsense' })).status, 400);
    assert.equal((await call('/admin/games', { id: 'g1', side: 'R', opponent: 'random' })).status, 403);
    const made = await call('/admin/games', { id: 'g1', side: 'R', opponent: 'random', seed: '9', 'show-legal': '1' }, { 'x-castle-token': 'test-token' });
    assert.equal(made.status, 200);
    assert.match(made.text, /^Blue played: /m);       // the opponent moves first when the agent is Red
    let text = made.text, illegalSeen = false, turns = 0;
    const rng = mulberry32(11);
    while (field(text, 'over') === 'no') {
      const legal = field(text, 'legal moves').split(' ');
      assert.deepEqual(legal, legalMoves(parsePosition(field(text, 'position'))));
      if (!illegalSeen) { assert.equal((await call('/games/g1/move', { move: 'z9-z9' })).status, 422); illegalSeen = true; }
      const r = await call('/games/g1/move', { move: legal[Math.floor(rng() * legal.length)] });
      assert.equal(r.status, 200);
      text = r.text; turns++;
    }
    assert.equal((await call('/games/g1/move', { move: 'a1#' })).status, 409);
    const log = JSON.parse(readFileSync(join(logDir, 'g1.json'), 'utf8'));
    assert.equal(log.illegal.length, 1); assert.equal(log.result.reason, 'score');
    assert.equal(field(text, 'winner'), log.result.winner === 'B' ? 'Blue' : 'Red');
    let s = initial();
    for (const m of log.moves) { s = applyMove(s, m.move).state; assert.equal(formatPosition(s), m.position); }
    assert.ok(isOver(s));
    checks++; console.log(`ok  service: a full game over HTTP (${turns} agent moves), illegal move counted, admin token enforced, log replays`);
    // The pass gate, through the service. Each engine is a small script that calls the test engine.
    const stub = behaviour => {
      const dir = join(engineDir, behaviour); mkdirSync(dir, { recursive: true });
      const file = join(dir, 'engine');
      writeFileSync(file, `#!/bin/sh\nexec node ${engine} ${behaviour} "$@"\n`); chmodSync(file, 0o755);
      return file;
    };
    const good = await call('/check', { engine: stub('first'), games: '4', ms: '400' });
    assert.match(good.text, /^games finished without a fault: 4 of 4$/m); assert.match(good.text, /^analyses read: 12 of 12$/m);
    assert.match(good.text, /^analysis first line was the move played: 12 of 12/m); assert.match(good.text, /^passed: yes$/m);
    const illegal = await call('/check', { engine: stub('illegal'), games: '2', ms: '400' });
    assert.match(illegal.text, /^fault: check-game-1, move 1 \(Blue\): illegal move: a1-a9; position: /m); assert.match(illegal.text, /^passed: no$/m);
    const partial = await call('/check', { engine: stub('partial'), games: '2', ms: '400' });
    assert.match(partial.text, /^games finished without a fault: 2 of 2$/m); assert.match(partial.text, /^analyses read: 0 of 6$/m);
    assert.match(partial.text, /^analysis fault: analysis leaves out 1 legal move/m); assert.match(partial.text, /^passed: no$/m);
    assert.match((await call('/check', { engine: join(engineDir, 'nothing-here') })).text, /^passed: no$/m);
    assert.equal(JSON.parse(readFileSync(join(logDir, 'check-001.json'), 'utf8')).passed, true);
    checks++; console.log('ok  pass gate: a sound engine passes; an illegal move, a short analysis or a missing program fails; each check is logged');
  } finally { server.kill(); }
})();

console.log(`${checks} checks passed`);
