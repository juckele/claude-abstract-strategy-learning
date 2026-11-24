// Prints one game: node lab/sample.js <seed> <variant> [botA=d3] [botB=d3] [rngSeed=1]
import { GAMES } from './games/index.js';
import { playGame, mulberry32 } from './core.js';
import { makeBot } from './bots.js';
const [seed, variant, a = 'd3', b = 'd3', rs = '1'] = process.argv.slice(2);
const game = GAMES[seed], rng = mulberry32(+rs);
console.log(game.render(game.initial(variant)) + '\n');
const r = playGame(game, variant, [makeBot(a, rng), makeBot(b, rng)], rng, { record: true });
const out = [];
for (let i = 0; i < r.moves.length; i += 2) out.push((i / 2 + 1) + '. ' + r.moves[i] + (r.moves[i + 1] ? ' ' + r.moves[i + 1] : ''));
console.log(out.join('  '));
console.log('\n' + game.render(r.final));
console.log(`\nwinner: ${r.winner === 'draw' ? 'draw (ply cap)' : 'player ' + r.winner + (r.noMoves ? ' (opponent had no legal move)' : '')}, ${r.plies} plies (first 4 random), ${r.captures} removals, ${r.leadChanges} lead changes` + (r.margin == null ? '' : `, final margin for player 0: ${r.margin}` + (r.instant ? ' (instant win)' : r.tiebreak ? ' (tie-break)' : '')));
