// One table per game: each group's engine share by the ladder's own engine and by each independent judge,
// with the geometric mean over the independent judges. Reads analysis/placement-*.json. Run from the repo root.
//   node study/judges.mjs [by-model-list|by-model-view] [-undecided]   (-undecided: the tables place.mjs --decided skip wrote)
import { readFileSync, readdirSync } from 'node:fs';

const suffix = process.argv[2] ?? 'by-model-list', tail = process.argv[3] ?? '';
const files = readdirSync('analysis');
for (const game of ['chess', 'tidecourt', 'marches']) {
  const own = `placement-${game}-${suffix}${tail}.json`;
  const judged = files.filter(f => new RegExp(`^placement-${game}-judged-by-grades-by-${game}-\\d+-${suffix}${tail}\\.json$`).test(f)).sort();
  if (!files.includes(own)) continue;
  const load = f => Object.fromEntries(JSON.parse(readFileSync(`analysis/${f}`, 'utf8')).rows.map(r => [r.group, r]));
  const ownRows = load(own), js = judged.map(f => ({ n: /-(\d+)-by-/.exec(f)[1], rows: load(f) }));
  console.log(`\n${game}: engine share (%), by the ladder's engine and by independent judges`);
  console.log(`${'group'.padEnd(18)} games moves  ladder  ${js.map(j => ('judge ' + j.n).padStart(16)).join('')}   mean of judges (lowest to highest)`);
  for (const g of Object.keys(ownRows).sort()) {
    const shares = js.map(j => j.rows[g]?.engineShare).filter(x => x != null);
    const gm = Math.exp(shares.reduce((s, x) => s + Math.log(x), 0) / shares.length);
    const cell = r => r ? `${r.engineShare.toFixed(1)} (${r.engineShare90[0].toFixed(0)}-${r.engineShare90[1].toFixed(0)})${r.atEdgeOfGrid ? '*' : ''}`.padStart(16) : ''.padStart(16);
    console.log(`${g.padEnd(18)} ${String(ownRows[g].games).padStart(5)} ${String(ownRows[g].moves).padStart(5)}  ${ownRows[g].engineShare.toFixed(1).padStart(6)}  ${js.map(j => cell(j.rows[g])).join('')}   ${gm.toFixed(1)} (${Math.min(...shares).toFixed(1)} to ${Math.max(...shares).toFixed(1)})`);
  }
}
