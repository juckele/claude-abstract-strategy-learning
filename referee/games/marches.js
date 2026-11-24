// Marches (../rules.js) behind the interface the match runner and the service use for every game.
import * as R from '../rules.js';
export default {
  name: 'marches', sides: ['B', 'R'], sideNames: { B: 'Blue', R: 'Red' }, start: R.START,
  parse: R.parsePosition, format: R.formatPosition, legalMoves: R.legalMoves, diagram: R.diagram,
  apply(state, move) { const s = R.applyMove(state, move); return { state: s.state, notes: { captured: s.captured, wall: s.wall } }; },
  result: state => R.isOver(state) ? { winner: R.winner(state), reason: 'score' } : null,
  // A player with no troops left has only the pass, which the referee plays for them.
  isForced: legal => legal.length === 1 && legal[0] === 'pass',
  statusLines(state) { const sc = R.scores(state); return [`score: Blue ${sc.B}, Red ${sc.R}`]; },
  summary: state => ({ scores: R.scores(state) }),
  // The noise scale and the margin of a weakened player, in the unit engines score in. Marches: points of
  // final score; 9 is one wall on the far row.
  mix: { scale: 9, margin: 60 },
};
