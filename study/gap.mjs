#!/usr/bin/env node
// Looks at why a model's place by engine analysis is lower than its place by results. Unmeasured, and it runs
// no engine: it reads the gradings on file (grade.mjs, with and without --opponent).
//
//   node study/gap.mjs [--game marches]
//
// 1. Do graded points turn into real points? For every game: the points the engine says the model lost, the
//    points it says the opponent lost, and the real final margin. If the grading were exact, the margin would
//    be the opponent's lost points minus the model's (plus a constant for who moves first). A least-squares
//    fit of margin = c - a * modelLost + b * opponentLost shows what a graded point is worth for each side.
// 2. What kind of mistakes? The share of moves, and of all points lost, by size of loss, for each model and
//    for the weakened engines.
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { filedFolder } from './common.mjs';

const arg = {};
for (let i = 2; i < process.argv.length; i += 2) arg[process.argv[i].slice(2)] = process.argv[i + 1];
const gameName = arg.game || 'marches';
const sum = xs => xs.reduce((s, x) => s + x, 0);

const games = [];
for (const id of readdirSync(filedFolder())) {
  const dir = join(filedFolder(), id);
  if (!existsSync(join(dir, 'grades.json')) || !existsSync(join(dir, 'grades-opponent.json'))) continue;
  const run = JSON.parse(readFileSync(join(dir, 'run.json'), 'utf8'));
  if (run.game !== gameName || run.trial || run.dirty || run.void || run.outcome === 'unfinished') continue;
  const mine = JSON.parse(readFileSync(join(dir, 'grades.json'), 'utf8')).moves.filter(m => !m.error);
  const theirs = JSON.parse(readFileSync(join(dir, 'grades-opponent.json'), 'utf8')).moves.filter(m => !m.error);
  games.push({ id, model: run.model, opponent: run.opponent, list: !!run.list, margin: run.margin, first: run.side === 'B' ? 1 : 0,
    mine, theirs, modelLost: sum(mine.map(m => m.cappedLoss)), opponentLost: sum(theirs.map(m => m.cappedLoss)) });
}
if (!games.length) { console.error('no games graded for both sides'); process.exit(1); }

// Least squares by the normal equations, for a handful of columns.
function fit(rows, y) {
  const k = rows[0].length, A = Array.from({ length: k }, () => new Array(k + 1).fill(0));
  rows.forEach((r, n) => { for (let i = 0; i < k; i++) { for (let j = 0; j < k; j++) A[i][j] += r[i] * r[j]; A[i][k] += r[i] * y[n]; } });
  for (let i = 0; i < k; i++) {
    let p = i; for (let r = i + 1; r < k; r++) if (Math.abs(A[r][i]) > Math.abs(A[p][i])) p = r;
    [A[i], A[p]] = [A[p], A[i]];
    for (let r = 0; r < k; r++) if (r !== i) { const f = A[r][i] / A[i][i]; for (let c = i; c <= k; c++) A[r][c] -= f * A[i][c]; }
  }
  const beta = A.map((row, i) => row[k] / row[i]);
  const pred = rows.map(r => sum(r.map((x, i) => x * beta[i]))), mean = sum(y) / y.length;
  const r2 = 1 - sum(y.map((v, n) => (v - pred[n]) ** 2)) / sum(y.map(v => (v - mean) ** 2));
  return { beta, r2 };
}
console.log(`${gameName}: ${games.length} games graded for both sides\n`);
console.log('1. What a graded point is worth in real points (margin = c - a x model lost + b x opponent lost)');
const report = (label, set) => {
  if (set.length < 8) return;
  const { beta, r2 } = fit(set.map(g => [1, g.modelLost, g.opponentLost, g.first]), set.map(g => g.margin));
  console.log(`   ${label.padEnd(8)} ${String(set.length).padStart(3)} games   a model point costs ${(-beta[1]).toFixed(2)}   an opponent point gives ${beta[2].toFixed(2)}` +
    `   moving first ${beta[3] >= 0 ? '+' : ''}${beta[3].toFixed(1)}   fit R2 ${r2.toFixed(2)}` +
    `   (mean lost: model ${(sum(set.map(g => g.modelLost)) / set.length).toFixed(0)}, opponent ${(sum(set.map(g => g.opponentLost)) / set.length).toFixed(0)}, margin ${(sum(set.map(g => g.margin)) / set.length).toFixed(0)})`);
};
report('all', games);
for (const model of [...new Set(games.map(g => g.model))].sort()) report(model, games.filter(g => g.model === model));

console.log('\n2. Size of mistakes: share of moves, and share of all points lost, by points lost on the move');
const BANDS = [[0, 0, 'none'], [1, 4, '1-4'], [5, 14, '5-14'], [15, 29, '15-29'], [30, Infinity, '30+']];
const groups = new Map();
const add = (name, moves) => { if (!groups.has(name)) groups.set(name, []); groups.get(name).push(...moves); };
for (const g of games) {
  add(`model ${g.model}`, g.mine);
  const m = /^mix:([\d.]+):/.exec(g.opponent);
  add(m ? `rung ${m[1].padStart(4)}%` : 'full engine', g.theirs);
}
console.log('   ' + 'player'.padEnd(16) + 'moves  lost/move  ' + BANDS.map(b => b[2].padStart(12)).join(''));
for (const [name, moves] of [...groups].sort()) {
  const total = sum(moves.map(m => m.cappedLoss)) || 1;
  const cells = BANDS.map(([lo, hi]) => { const in_ = moves.filter(m => m.cappedLoss >= lo && m.cappedLoss <= hi);
    return `${(in_.length / moves.length * 100).toFixed(0)}% / ${(sum(in_.map(m => m.cappedLoss)) / total * 100).toFixed(0)}%`.padStart(12); });
  console.log('   ' + name.padEnd(16) + String(moves.length).padStart(5) + (total / moves.length).toFixed(2).padStart(11) + '  ' + cells.join(''));
}
