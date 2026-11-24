// Playtest bots: random, and fixed-depth alpha-beta on each game's cheap evaluate().
import { isRepeat } from './core.js';
const WIN = 1e6;

function search(game, s, depth, alpha, beta, ply) {
  const w = game.winner(s);
  if (w !== null) return (w === s.turn ? 1 : -1) * (WIN - ply);
  if (depth === 0) return game.evaluate(s, s.turn);
  const ms = game.moves(s);
  let kids = [];
  for (let i = 0; i < ms.length; i++) {
    const c = game.apply(s, ms[i]);
    if (!isRepeat(c)) kids.push(c);
  }
  if (!kids.length) {
    if (game.PASS === undefined) return -(WIN - ply);
    kids = [game.apply(s, game.PASS)];
  }
  if (depth >= 2 && kids.length > 1) {
    const me = s.turn;
    for (const c of kids) c._o = game.evaluate(c, me);
    kids.sort((a, b) => b._o - a._o);
  }
  let best = -Infinity;
  for (const c of kids) {
    const v = -search(game, c, depth - 1, -beta, -alpha, ply + 1);
    if (v > best) { best = v; if (v > alpha) { alpha = v; if (alpha >= beta) break; } }
  }
  return best;
}

// A pure defender's view of a position, used when a game doesn't define passiveEval: keep every piece, stay
// near the home rank. Assumes a 7x7 board whose cells hold player+1 (the outnumbered and bump layouts).
function defaultPassiveEval(s, T) {
  let adv = 0;
  for (let c = 0; c < 49; c++) if (s.b[c] === T + 1) adv += T === 0 ? (c / 7 | 0) : 6 - (c / 7 | 0);
  return -s.lost[T] * 100 - adv;
}

// Specs: 'random'; 'dN' = alpha-beta at depth N on the game's evaluate; 'pN' (or 'tN') = a passive bot: the same
// search on an evaluation that ignores the objective and only counts its own losses and how far it has strayed
// from home (game.passiveEval). It still sees outright wins and losses of the game in search.
export function makeBot(spec, rng) {
  if (spec === 'random') return (game, s, legal) => legal[Math.floor(rng() * legal.length)];
  const depth = +spec.slice(1), passive = spec[0] === 'p' || spec[0] === 't';
  return (game, s, legal) => {
    if (legal.length === 1) return legal[0];
    if (passive) {
      const T = s.turn, pe = game.passiveEval || defaultPassiveEval;
      game = { ...game, evaluate: (st, p) => { const v = pe(st, T); return p === T ? v : -v; } };
    }
    const ms = legal.slice();
    for (let i = ms.length - 1; i > 0; i--) { const j = Math.floor(rng() * (i + 1)); [ms[i], ms[j]] = [ms[j], ms[i]]; }
    let best = -Infinity, bm = ms[0];
    for (const m of ms) {
      // Full window below the root keeps ties honest; the shuffle breaks them at random.
      const v = -search(game, game.apply(s, m), depth - 1, -Infinity, -best, 1);
      if (v > best) { best = v; bm = m; }
    }
    return bm;
  };
}

// Every legal move with its exact search score at this depth, from the mover's point of view, in the game's
// evaluate() units. Unlike makeBot, no move is cut off against the best one, so every score is a true value.
export function scoreMoves(game, s, legal, depth) {
  return legal.map(m => ({ move: m, score: -search(game, game.apply(s, m), depth - 1, -Infinity, Infinity, 1) }));
}
