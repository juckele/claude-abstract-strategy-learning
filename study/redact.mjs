#!/usr/bin/env node
// Runs the clean-up of names again on a run that is already filed, and adds what it replaced to run.json.
// For runs filed before the clean-up learned something new.
//   node study/redact.mjs runs/<id> [runs/<id> ...]
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { redactTree } from './common.mjs';

for (const dir of process.argv.slice(2).map(d => resolve(d))) {
  const again = redactTree(dir), file = join(dir, 'run.json');
  const run = JSON.parse(readFileSync(file, 'utf8'));
  const counts = { ...(run.redacted?.replacements || {}) };
  for (const [f, n] of Object.entries(again.replacements)) counts[f] = (counts[f] || 0) + n;
  run.redacted = { what: again.what, replacements: counts };
  writeFileSync(file, JSON.stringify(run, null, 1) + '\n');
  console.log(dir, JSON.stringify(again.replacements));
}
