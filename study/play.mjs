// Plays matches between engines with nobody in the loop, several games at once, and files every game.
// Unmeasured: it calls no model.
//
//   One match:  node study/play.mjs --game chess --a <player> --b <player> --out matches/<name>
//   A ladder:   node study/play.mjs --game marches --ladder <player> --out matches/<name>
//               (the player against weakened versions of itself: mix:<share>:<player> for every share)
//   A chain:    node study/play.mjs --game marches --chain <player> --out matches/<name>
//               (each share against the next one down the list, which measures the gap between rungs)
//   A league:   node study/play.mjs --game marches --league a=<player>,b=<player>,c=<player> --out matches/<name>
//               (every player against every other; the summary ends with a table of scores)
//   Options:    --pairs 8 (games come in pairs)   --shares 100,75,50,35,25,15,10,5,0   --time-ms 1000
//               --opening-plies 4   --seed 1   --jobs 8
//
// Games come in pairs. Both games of a pair use one seed, so they start from the same random opening plies,
// and each player moves first in one of them. Players are described in referee/players.js.
// Results: <out>/summary.json and <out>/games/<match>/<pair><a|b>.json (the referee's full game log).
import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { playGame } from '../referee/match.js';
import { gameNamed } from '../referee/games/index.js';

function args(argv) {
  const o = {};
  for (let i = 0; i < argv.length; i += 2) o[argv[i].replace(/^--/, '')] = argv[i + 1];
  return o;
}
const a = args(process.argv.slice(2));
if (!a.out || !(a.ladder || a.chain || a.league || (a.a && a.b))) {
  console.error('usage: node study/play.mjs --game G (--a <player> --b <player> | --ladder <player> | --chain <player>) --out DIR [--pairs N] [--shares ...] [--time-ms T] [--opening-plies P] [--seed S] [--jobs J]');
  process.exit(2);
}
const game = gameNamed(a.game || 'marches');
const pairs = Number(a.pairs || 8), timeMs = Number(a['time-ms'] || 1000), openingPlies = Number(a['opening-plies'] ?? 4);
const seed0 = Number(a.seed || 1), jobs = Number(a.jobs || 8);
const shares = (a.shares || '100,75,50,35,25,15,10,5,0').split(',').map(Number);

// A match is { name, a, b }. Results are counted from a's side.
const pad = e => String(e).padStart(3, '0');
const matches = a.ladder
  ? shares.map(e => ({ name: `share-${pad(e)}`, share: e, a: a.ladder, b: `mix:${e}:${a.ladder}` }))
  : a.chain
    ? shares.slice(1).map((lo, i) => ({ name: `share-${pad(shares[i])}-vs-${pad(lo)}`, share: shares[i], lowerShare: lo,
      a: `mix:${shares[i]}:${a.chain}`, b: `mix:${lo}:${a.chain}` }))
    : a.league
      // --league name=player,name=player,...: every player against every other.
      ? a.league.split(',').map(x => x.split('=')).flatMap(([n1, p1], i, all) => all.slice(i + 1).map(([n2, p2]) => ({ name: `${n1}-vs-${n2}`, aName: n1, bName: n2, a: p1, b: p2 })))
      : [{ name: 'match', a: a.a, b: a.b }];

const queue = [];
for (const m of matches) {
  m.games = [];
  mkdirSync(join(a.out, 'games', m.name), { recursive: true });
  for (let p = 0; p < pairs; p++) for (const aFirst of [true, false]) queue.push({ m, p, aFirst });
}
const total = queue.length;
let finished = 0;
const [first] = game.sides;

async function worker() {
  for (let job; (job = queue.shift());) {
    const { m, p, aFirst } = job;
    const id = `${String(p + 1).padStart(3, '0')}${aFirst ? 'a' : 'b'}`;
    const log = await playGame({ game, blue: aFirst ? m.a : m.b, red: aFirst ? m.b : m.a, seed: seed0 + p, timeMs, openingPlies, id });
    writeFileSync(join(a.out, 'games', m.name, id + '.json'), JSON.stringify(log, null, 1));
    const w = log.result.winner, aSide = aFirst ? first : game.sides[1];
    const sc = log.result.scores, margin = sc ? (aFirst ? sc.B - sc.R : sc.R - sc.B) : null;
    m.games.push({ id, aFirst, outcome: w === 'draw' ? 'draw' : w === aSide ? 'a' : 'b', reason: log.result.reason, plies: log.moves.length,
      margin, fault: log.fault ? { by: log.fault.side === aSide ? 'a' : 'b', reason: log.fault.reason } : null });
    finished++;
    console.log(`${finished}/${total}  ${m.name} ${id}  ${w === 'draw' ? 'draw' : w === aSide ? 'a won' : 'b won'} (${log.result.reason})` +
      `  plies=${log.moves.length}${margin === null ? '' : `  margin=${margin}`}${log.fault ? `  FAULT: ${log.fault.reason}` : ''}`);
  }
}
const started = Date.now();
await Promise.all(Array.from({ length: jobs }, worker));

const mean = xs => xs.length ? xs.reduce((s, x) => s + x, 0) / xs.length : null;
const summary = { game: game.name, timeMs, openingPlies, pairs, seed: seed0, jobs, minutes: Math.round((Date.now() - started) / 6000) / 10,
  matches: matches.map(m => {
    const n = m.games.length, count = k => m.games.filter(g => g.outcome === k).length;
    const wins = count('a'), draws = count('draw'), losses = count('b');
    const margins = m.games.map(g => g.margin).filter(x => x !== null);
    return { name: m.name, share: m.share, lowerShare: m.lowerShare, aName: m.aName, bName: m.bName, a: m.a, b: m.b, games: n, aWins: wins, draws, bWins: losses,
      aScore: Math.round((wins + draws / 2) / n * 1000) / 1000, aMeanMargin: margins.length ? Math.round(mean(margins) * 10) / 10 : undefined,
      meanPlies: Math.round(mean(m.games.map(g => g.plies))), faults: m.games.filter(g => g.fault).map(g => ({ id: g.id, ...g.fault })),
      results: m.games.sort((x, y) => x.id < y.id ? -1 : 1) };
  }) };
// A league's table: each player's score over all its games, and its mean margin where the game has one.
if (a.league) {
  const table = {};
  const row = n => (table[n] ||= { games: 0, points: 0, margin: 0, faults: 0 });
  for (const m of summary.matches) {
    const ra = row(m.aName), rb = row(m.bName);
    ra.games += m.games; rb.games += m.games;
    ra.points += m.aWins + m.draws / 2; rb.points += m.bWins + m.draws / 2;
    if (m.aMeanMargin !== undefined) { ra.margin += m.aMeanMargin * m.games; rb.margin -= m.aMeanMargin * m.games; }
    ra.faults += m.faults.filter(f => f.by === 'a').length; rb.faults += m.faults.filter(f => f.by === 'b').length;
  }
  summary.league = Object.entries(table).map(([name, r]) => ({ name, games: r.games, score: Math.round(r.points / r.games * 1000) / 1000,
    meanMargin: summary.matches[0].aMeanMargin === undefined ? undefined : Math.round(r.margin / r.games * 10) / 10, faults: r.faults }))
    .sort((x, y) => y.score - x.score);
}
writeFileSync(join(a.out, 'summary.json'), JSON.stringify(summary, null, 1) + '\n');
console.log(`\n${game.name}, ${timeMs} ms a move, ${openingPlies} random opening plies, ${summary.minutes} min`);
for (const m of summary.matches) {
  console.log(`${m.name.padEnd(18)} a ${m.aWins}  draw ${m.draws}  b ${m.bWins}   a scored ${(m.aScore * 100).toFixed(0)}%` +
    `${m.aMeanMargin === undefined ? '' : `   mean margin ${m.aMeanMargin}`}   plies ${m.meanPlies}${m.faults.length ? `   FAULTS ${m.faults.length}` : ''}`);
}
if (summary.league) {
  console.log('\nleague');
  for (const r of summary.league) console.log(`${r.name.padEnd(22)} ${(r.score * 100).toFixed(0).padStart(3)}% of ${r.games} games${r.meanMargin === undefined ? '' : `   mean margin ${r.meanMargin}`}${r.faults ? `   faults ${r.faults}` : ''}`);
}
