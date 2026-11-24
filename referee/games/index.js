// Every game the referee knows. A game is an object with:
//   name, sides [first, second], sideNames, start (position text), mix { scale, margin }
//   parse(text) -> state (throws on a bad position; state.turn is the side to move)   format(state) -> text
//   legalMoves(state) -> sorted move texts        apply(state, move) -> { state, notes } (throws if illegal)
//   result(state) -> null | { winner: side | 'draw', reason }        isForced(legal) -> the referee plays it
//   statusLines(state), summary(state) (extra fields for logs), diagram(state)
import marches from './marches.js';
import chess from './chess.js';
import tidecourt from './tidecourt.js';
export const GAMES = { marches, chess, tidecourt };
export function gameNamed(name) {
  if (!GAMES[name]) throw new Error(`unknown game: ${name} (known: ${Object.keys(GAMES).join(', ')})`);
  return GAMES[name];
}
