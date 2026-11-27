#!/usr/bin/env node
// Tables of the built engines from the matches under matches/batch/. Unmeasured: it reads results only.
//
//   node study/engines.mjs
//
// For each game: what every build cost and how long it took; how Sonnet's and Haiku's engines scored against
// the Opus pilot's engine at each share (matches/batch/<game>-rungs/<run>-vs-<share>/, played by
// study/play.mjs --a <engine> --b mix:<share>:<pilot>); and the league of the Opus engines
// (matches/batch/<game>-opus/).
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { root, filedFolder } from './common.mjs';

const read = f => JSON.parse(readFileSync(f, 'utf8'));
const runs = readdirSync(filedFolder()).filter(d => /^(build|pilot)-(opus|sonnet|haiku)-(chess|marches|tidecourt)-\d+$/.test(d))
  .map(d => ({ id: d, ...read(join(filedFolder(), d, 'run.json')) }));
const pct = x => `${Math.round(x * 100)}%`.padStart(5);

for (const game of ['chess', 'tidecourt', 'marches']) {
  console.log(`\n== ${game}`);
  console.log('builds: cost, minutes, API calls, times the session ran the gate');
  for (const r of runs.filter(r => r.game === game).sort((a, b) => a.id < b.id ? -1 : 1)) {
    console.log(`  ${r.id.padEnd(26)} ${r.void ? 'void ' : '     '}$${r.costUsd.toFixed(2).padStart(5)} ${String(r.minutes).padStart(6)} min ${String(r.apiCalls ?? '').padStart(4)} calls ${String(r.checksRunBySession ?? '').padStart(2)} checks`);
  }
  const rungDir = join(root, 'matches', 'batch', `${game}-rungs`);
  if (existsSync(rungDir)) {
    // A rung's games may be in several folders: <run>-vs-<share>, a replay of it (<...>-replay, which then
    // stands in for it) and further pairs with other seeds (<...>-more).
    const cells = {}, dirs = readdirSync(rungDir);
    for (const d of dirs) {
      const m = /^(.+)-vs-(\d+)$/.exec(d);
      if (!m) continue;
      const parts = [dirs.includes(d + '-replay') ? d + '-replay' : d, d + '-more'].map(x => join(rungDir, x, 'summary.json')).filter(existsSync).map(f => read(f).matches[0]);
      if (!parts.length) continue;
      const sum = k => parts.reduce((t, p) => t + p[k], 0), games = sum('games');
      (cells[m[1]] ||= {})[m[2]] = { games, aWins: sum('aWins'), draws: sum('draws'), bWins: sum('bWins'), aScore: (sum('aWins') + sum('draws') / 2) / games, faults: parts.flatMap(p => p.faults) };
    }
    const shares = [...new Set(Object.values(cells).flatMap(c => Object.keys(c)))].sort((a, b) => b - a);
    console.log(`against the Opus pilot's engine at each share: score (wins-draws-losses)`);
    // The share at which the build would come out even: between the two neighbouring rungs whose scores are
    // either side of a half (the strongest such pair), a straight line in the logarithm of the share.
    const even = c => {
      const pts = shares.filter(s => c[s]).map(s => [Number(s), c[s].aScore]);
      if (pts[0][1] >= 0.5) return `${pts[0][0]}% or more`;
      for (let i = 1; i < pts.length; i++) {
        const [hi, lo] = [pts[i - 1], pts[i]];
        if (lo[1] >= 0.5) return `about ${Math.round(Math.exp(Math.log(hi[0]) + (0.5 - hi[1]) / (lo[1] - hi[1]) * (Math.log(lo[0]) - Math.log(hi[0]))))}%`;
      }
      return `under ${pts.at(-1)[0]}%`;
    };
    console.log(`  ${''.padEnd(26)} ${shares.map(s => `vs ${s}%`.padStart(16)).join('')}   even at`);
    for (const id of Object.keys(cells).sort()) {
      console.log(`  ${id.padEnd(26)} ${shares.map(s => { const c = cells[id][s]; return c ? `${pct(c.aScore)} (${c.aWins}-${c.draws}-${c.bWins})${c.faults.length ? '!' : ' '}`.padStart(16) : ''.padStart(16); }).join('')}   ${even(cells[id])}`);
    }
    const faults = Object.entries(cells).flatMap(([id, c]) => Object.entries(c).flatMap(([s, x]) => x.faults.map(f => `${id} vs ${s}: game ${f.id}, ${f.by === 'a' ? 'the build' : 'the rung'}: ${f.reason}`)));
    if (faults.length) console.log(`  faults (!):\n    ${faults.join('\n    ')}`);
  }
  const league = join(root, 'matches', 'batch', `${game}-opus`, 'summary.json');
  if (existsSync(league)) {
    const s = read(league);
    console.log(`league of the Opus engines, ${s.pairs * 2} games a pairing: score of the row's engine against the column's`);
    const names = s.league.map(r => r.name);
    const cell = (a, b) => { const m = s.matches.find(m => m.aName === a && m.bName === b); if (m) return m.aScore; const w = s.matches.find(m => m.aName === b && m.bName === a); return w ? 1 - w.aScore : null; };
    console.log(`  ${''.padEnd(6)} ${names.map(n => n.padStart(6)).join('')}   all${s.league[0].meanMargin === undefined ? '' : '  mean margin'}  faults`);
    for (const r of s.league) console.log(`  ${r.name.padEnd(6)} ${names.map(n => n === r.name ? '     -' : pct(cell(r.name, n)).padStart(6)).join('')} ${pct(r.score)}${r.meanMargin === undefined ? '' : String(r.meanMargin).padStart(13)}  ${r.faults}`);
  }
}
