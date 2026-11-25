#!/usr/bin/env node
// Adds up what the measured runs on file have cost, at list price. Trials of the harness (ids starting dry-
// or trial-) are left out. A void run's cost counts, since it was spent.
//
//   node study/spent.mjs            prints the total and a line per kind, game and model
//   node study/spent.mjs --below N  prints nothing; exits 0 if the total is below N dollars, 1 if not
import { existsSync, readdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';
import { filedFolder } from './common.mjs';

const by = {};
let total = 0;
for (const id of readdirSync(filedFolder())) {
  const f = join(filedFolder(), id, 'run.json');
  if (/^(dry|trial)-/.test(id) || !existsSync(f)) continue;
  const r = JSON.parse(readFileSync(f, 'utf8'));
  if (r.trial || typeof r.costUsd !== 'number') continue;
  const k = `${r.kind || 'engine-build'} ${r.game} ${r.model}`;
  by[k] = by[k] || { runs: 0, usd: 0 };
  by[k].runs++; by[k].usd += r.costUsd; total += r.costUsd;
}
const at = process.argv.indexOf('--below');
if (at > 0) process.exit(total < Number(process.argv[at + 1]) ? 0 : 1);
for (const [k, v] of Object.entries(by).sort()) console.log(`${k.padEnd(34)} ${String(v.runs).padStart(3)} runs  $${v.usd.toFixed(2)}`);
console.log(`total $${total.toFixed(2)}`);
