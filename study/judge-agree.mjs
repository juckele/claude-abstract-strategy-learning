// How far each judge disagrees with the ladder's engine: over every position graded, what the judge says the
// ladder engine's first choice gives up (capped at the game's margin), how often the two agree on the best
// move, and what the judge says a random mover gives up. Reads only. Run from the repo root.
import { readFileSync, readdirSync, existsSync } from 'node:fs';

const MARGIN = { chess: 1000, tidecourt: 1000, marches: 60 };
for (const game of ['chess', 'tidecourt', 'marches']) {
  const runs = readdirSync('runs').filter(d => new RegExp(`^(pilot-)?play-\\w+-${game}-`).test(d) && existsSync(`runs/${d}/grades.json`));
  const judges = [...new Set(runs.flatMap(d => readdirSync(`runs/${d}`).filter(f => new RegExp(`^grades-by-${game}-\\d+\\.json$`).test(f))))].sort();
  console.log(`\n${game}: ${runs.length} games`);
  for (const jf of judges) {
    let n = 0, lost = 0, same = 0, rand = 0, spread = 0;
    for (const d of runs) {
      if (!existsSync(`runs/${d}/${jf}`)) continue;
      const own = JSON.parse(readFileSync(`runs/${d}/grades.json`, 'utf8')).moves.filter(m => !m.error && m.lineMoves);
      const by = new Map(JSON.parse(readFileSync(`runs/${d}/${jf}`, 'utf8')).moves.filter(m => !m.error && m.lineMoves).map(m => [m.ply, m]));
      for (const m of own) {
        const j = by.get(m.ply); if (!j) continue;
        const score = new Map(j.lineMoves.map((mv, i) => [mv, j.scores[i]]));
        const s = score.get(m.lineMoves[0]); if (s === undefined) continue;
        n++; lost += Math.min(j.scores[0] - s, MARGIN[game]); same += j.lineMoves[0] === m.lineMoves[0] ? 1 : 0;
        rand += j.scores.reduce((t, x) => t + Math.min(j.scores[0] - x, MARGIN[game]), 0) / j.scores.length;
        spread += Math.min(j.scores[0] - j.scores[Math.floor(j.scores.length / 2)], MARGIN[game]);
      }
    }
    console.log(`  ${jf.padEnd(28)} positions ${n}  ladder engine's choice gives up ${(lost / n).toFixed(2)}  same best move ${(100 * same / n).toFixed(0)}%  random gives up ${(rand / n).toFixed(2)}  middle move gives up ${(spread / n).toFixed(2)}`);
  }
}
