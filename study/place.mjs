#!/usr/bin/env node
// Places each model on the ladder from the engine's grading of its moves (grade.mjs). Unmeasured.
//
// Points lost a move can't be compared across games as it stands: a player being crushed reaches positions
// where no move matters much, and loses few points a move. So the comparison is made position by position.
// For every position a model faced, the grading holds the engine's score for every legal move. From those
// scores this works out what a weakened engine at a given mix would lose in that same position on average
// (the weakened player adds noise to every score and plays the highest total, so its choice can be simulated
// from the scores alone). The model's place is the mix that would have lost as many points as the model did
// over the very positions the model played.
//
//   node study/place.mjs [--game marches] [--samples 400] [--boot 400] [--by model|model,view|model,list|...]
//   node study/place.mjs --who opponent --by opponent     places the opponents (see grade.mjs --opponent)
//   node study/place.mjs --judge grades-deep.json         judges by a second grading (grade.mjs --file): what the
//       weakened engine would play still comes from the usual grading, which is the search the rungs really
//       run, but what each move gave up, the model's and the rung's alike, is read from the second one
//   node study/place.mjs --decided skip                   leaves out positions where the grader's best move is
//       a forced win or a forced loss (a score beyond 30000). There the grader's scores are on two scales at
//       once: a move it has proved winning scores above 30000 and a move it only judges to be winning scores
//       in points, so the gap between them says nothing about how much worse the second move is.
//
// Prints a table and writes analysis/placement-<game>.json. The mix is reported as engine share E and as the
// ratio of random to engine, (100 - E) / E, whose log is the natural axis. The range given is a 90% interval
// from resampling whole games, since moves within one game are not independent.
import { existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { gameNamed } from '../referee/games/index.js';
import { mulberry32 } from '../referee/rules.js';
import { root, filedFolder } from './common.mjs';

const arg = {};
for (let i = 2; i < process.argv.length; i += 2) arg[process.argv[i].slice(2)] = process.argv[i + 1];
const game = gameNamed(arg.game || 'marches'), samples = Number(arg.samples || 400), boots = Number(arg.boot || 400);
const keys = (arg.by || 'model').split(','), file = arg.who === 'opponent' ? 'grades-opponent.json' : 'grades.json';
const { scale, margin } = game.mix;

// Every graded game of this game, with what its run says about it.
const games = [];
let skipped = 0, kept = 0;
for (const id of readdirSync(filedFolder())) {
  const dir = join(filedFolder(), id);
  if (!existsSync(join(dir, file))) continue;
  const run = JSON.parse(readFileSync(join(dir, 'run.json'), 'utf8'));
  if (run.game !== game.name || run.trial || run.dirty || run.void) continue;
  const grades = JSON.parse(readFileSync(join(dir, file), 'utf8'));
  let moves = grades.moves.filter(m => !m.error && m.scores), judgedBy = grades.grader;
  // lossOf[i]: what the i-th move of the usual grading gave up. By the usual grading itself, or by the judge's.
  for (const m of moves) { m.lossOf = m.scores.map(s => Math.min(m.scores[0] - s, margin)); m.graderTop = m.scores[0]; }
  if (arg.judge) {
    if (!existsSync(join(dir, arg.judge))) continue;
    const second = JSON.parse(readFileSync(join(dir, arg.judge), 'utf8'));
    judgedBy = second.grader;
    const byPly = new Map(second.moves.filter(m => !m.error && m.lineMoves).map(m => [m.ply, m]));
    moves = moves.filter(m => m.lineMoves && byPly.has(m.ply));
    for (const m of moves) {
      const j = byPly.get(m.ply), score = new Map(j.lineMoves.map((mv, i) => [mv, j.scores[i]]));
      m.lossOf = m.lineMoves.map(mv => Math.min(j.scores[0] - score.get(mv), margin));
      m.cappedLoss = j.cappedLoss; m.rank = j.rank; m.graderTop = j.scores[0];
    }
  }
  if (arg.decided === 'skip') { const all = moves.length; moves = moves.filter(m => Math.abs(m.graderTop) <= 30000); skipped += all - moves.length; kept += moves.length; }
  games.push({ id, model: run.model, view: run.view, list: run.list ? 'list' : 'nolist', opponent: run.opponent, grader: `${judgedBy.engine} at ${judgedBy.timeMs} ms`, moves });
}
if (!games.length) { console.error('no graded games; run study/grade.mjs first'); process.exit(1); }

// The mixes tried, as log10 of the ratio of random to engine: from 1 part random in 100 to 10,000 parts.
const GRID = Array.from({ length: 61 }, (_, i) => -2 + i * 0.1);
// What a weakened engine loses on average in one position, for every mix on the grid. The same random
// numbers are used for every mix, so the curve over the grid is smooth and rising.
const rng = mulberry32(12345);
function expectedLosses(scores, lossOf) {
  const top = scores[0], capped = scores.map(s => Math.min(top - s, margin)), n = scores.length;
  const total = new Float64Array(GRID.length);
  const u = new Float64Array(n);
  for (let k = 0; k < samples; k++) {
    for (let i = 0; i < n; i++) u[i] = rng();
    for (let g = 0; g < GRID.length; g++) {
      const noise = scale * 10 ** GRID[g];
      let best = -Infinity, pick = 0;
      for (let i = 0; i < n; i++) { const t = noise * u[i] - capped[i]; if (t > best) { best = t; pick = i; } }
      total[g] += lossOf[pick];
    }
  }
  return total.map(t => t / samples);
}
for (const g of games) {
  g.lost = 0; g.curve = new Float64Array(GRID.length); g.randomLoss = 0;
  for (const m of g.moves) {
    g.lost += m.cappedLoss;
    const e = expectedLosses(m.scores, m.lossOf);
    for (let i = 0; i < GRID.length; i++) g.curve[i] += e[i];
    g.randomLoss += m.lossOf.reduce((s, x) => s + x, 0) / m.lossOf.length;
  }
}

// The grid point (interpolated) where the weakened engine's loss over these games equals the players' loss.
function placeOf(set) {
  const lost = set.reduce((s, g) => s + g.lost, 0);
  const curve = GRID.map((_, i) => set.reduce((s, g) => s + g.curve[i], 0));
  if (lost <= curve[0]) return GRID[0];
  for (let i = 1; i < GRID.length; i++) if (curve[i] >= lost) return GRID[i - 1] + 0.1 * (lost - curve[i - 1]) / (curve[i] - curve[i - 1] || 1);
  return GRID.at(-1);
}
const share = x => 100 / (1 + 10 ** x);
const fmtShare = e => e >= 10 ? e.toFixed(0) : e >= 1 ? e.toFixed(1) : e.toFixed(2);
const bootRng = mulberry32(999);
const groups = new Map();
for (const g of games) { const k = keys.map(key => g[key]).join(' / '); if (!groups.has(k)) groups.set(k, []); groups.get(k).push(g); }

const rows = [];
for (const [name, set] of [...groups].sort()) {
  const x = placeOf(set), xs = [];
  for (let b = 0; b < boots; b++) xs.push(placeOf(set.map(() => set[Math.floor(bootRng() * set.length)])));
  xs.sort((a, b) => a - b);
  const lo = xs[Math.floor(boots * 0.05)], hi = xs[Math.floor(boots * 0.95)];
  const moves = set.reduce((s, g) => s + g.moves.length, 0), lost = set.reduce((s, g) => s + g.lost, 0), random = set.reduce((s, g) => s + g.randomLoss, 0);
  rows.push({ group: name, games: set.length, moves, pointsLostAMove: +(lost / moves).toFixed(2), randomMoverWouldLose: +(random / moves).toFixed(2),
    bestMoveShare: +(set.reduce((s, g) => s + g.moves.filter(m => m.rank === 1).length, 0) / moves).toFixed(3),
    logRatio: +x.toFixed(2), randomPartsPerEnginePart: +(10 ** x).toFixed(1), engineShare: +share(x).toFixed(2),
    // A higher ratio is a weaker player, so the low end of the ratio is the high end of the share.
    engineShare90: [+share(hi).toFixed(2), +share(lo).toFixed(2)], atEdgeOfGrid: x <= GRID[0] || x >= GRID.at(-1) });
}
console.log(`${game.name}: graded by ${[...new Set(games.map(g => g.grader))].join(', ')}; ${games.length} games` +
  (arg.decided === 'skip' ? `; ${skipped} positions the grader had solved left out, ${kept} kept` : ''));
console.log('group'.padEnd(26) + 'games moves  lost/move  random would lose  best move  plays like');
for (const r of rows) {
  console.log(r.group.padEnd(26) + String(r.games).padStart(5) + String(r.moves).padStart(6) + String(r.pointsLostAMove).padStart(11) + String(r.randomMoverWouldLose).padStart(19)
    + `${(r.bestMoveShare * 100).toFixed(0)}%`.padStart(11) + `  ${fmtShare(r.engineShare)}% engine (1 to ${r.randomPartsPerEnginePart}); 90% range ${fmtShare(r.engineShare90[0])}% to ${fmtShare(r.engineShare90[1])}%${r.atEdgeOfGrid ? '  (off the scale tried)' : ''}`);
}
mkdirSync(join(root, 'analysis'), { recursive: true });
writeFileSync(join(root, 'analysis', `placement-${game.name}${arg.who === 'opponent' ? '-opponents' : ''}${arg.judge ? '-judged-by-' + arg.judge.replace(/\.json$/, '') : ''}${keys.join('-') === 'model' ? '' : '-by-' + keys.join('-')}${arg.decided === 'skip' ? '-undecided' : ''}.json`),
  JSON.stringify({ game: game.name, by: keys, decidedPositions: arg.decided === 'skip' ? { skipped, kept } : 'kept', samples, bootstraps: boots, noiseScale: scale, margin, rows }, null, 1) + '\n');
