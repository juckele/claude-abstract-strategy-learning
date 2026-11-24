// Tidecourt for the referee: chess under other names. Every position and move is translated to chess, judged
// by chess.js, and translated back, so the two games can never disagree. Nothing this file says to a caller
// uses a chess word.
//
// A state is { c, turn }: c is the chess state and turn is 'P' (Pearl) or 'I' (Ink).
import * as chess from './chess.js';

export const START = 'bceslecb/mmmmmmmm/......../......../......../......../MMMMMMMM/BCESLECB P AHah - 0';
const TO_CHESS = { L: 'K', S: 'Q', B: 'R', E: 'B', C: 'N', M: 'P' }, FROM_CHESS = { K: 'L', Q: 'S', R: 'B', B: 'E', N: 'C', P: 'M' };
const swap = (ch, table) => { const up = ch.toUpperCase(), t = table[up]; return ch === up ? t : t.toLowerCase(); };
const RIGHT_TO = { H: 'K', A: 'Q', h: 'k', a: 'q' }, RIGHT_FROM = { K: 'H', Q: 'A', k: 'h', q: 'a' };
const FILES = 'abcdefgh';
const cellToSquare = c => FILES[Number(c[0]) - 1] + c[1], squareToCell = s => (FILES.indexOf(s[0]) + 1) + s[1];

// Position text <-> FEN. Exported so a Tidecourt engine can be played as a chess engine and the reverse.
export function toFen(text) {
  if (typeof text !== 'string') throw new Error('position must be text');
  const f = text.trim().split(/\s+/);
  if (f.length !== 5) throw new Error('a position has five fields: rows, side, sheltering, wake cell, quiet turns');
  const rows = f[0].split('/');
  if (rows.length !== 8) throw new Error('the board must have eight rows');
  const board = rows.map((row, k) => {
    if (!/^[.LSBECMlsbecm]{8}$/.test(row)) throw new Error(`row ${8 - k} must be eight characters from . L S B E C M l s b e c m`);
    return row.replace(/[A-Za-z]/g, ch => swap(ch, TO_CHESS)).replace(/\.+/g, d => d.length);
  }).join('/');
  if (f[1] !== 'P' && f[1] !== 'I') throw new Error('the side to move must be P or I');
  if (!/^(-|A?H?a?h?)$/.test(f[2]) || f[2] === '') throw new Error('sheltering must be - or letters from AHah, in that order');
  const rights = f[2] === '-' ? '-' : 'KQkq'.split('').filter(c => f[2].includes(RIGHT_FROM[c])).join('');
  if (!/^(-|[1-8][36])$/.test(f[3])) throw new Error('the wake cell must be - or a cell on row 3 or 6');
  if (!/^\d+$/.test(f[4])) throw new Error('quiet turns must be a whole number');
  return `${board} ${f[1] === 'P' ? 'w' : 'b'} ${rights} ${f[3] === '-' ? '-' : cellToSquare(f[3])} ${f[4]} 1`;
}
export function fromFen(fen) {
  const f = fen.split(' ');
  const board = f[0].replace(/\d/g, d => '.'.repeat(Number(d))).replace(/[A-Za-z]/g, ch => swap(ch, FROM_CHESS));
  const rights = f[2] === '-' ? '-' : 'AHah'.split('').filter(c => f[2].includes(RIGHT_TO[c])).join('');
  return `${board} ${f[1] === 'w' ? 'P' : 'I'} ${rights} ${f[3] === '-' ? '-' : squareToCell(f[3])} ${f[4]}`;
}
export const moveToChess = m => {
  const x = /^([1-8][1-8])-([1-8][1-8])(?:=([SBEC]))?$/.exec(m);
  return x ? cellToSquare(x[1]) + cellToSquare(x[2]) + (x[3] ? TO_CHESS[x[3]].toLowerCase() : '') : null;
};
export const moveFromChess = m => squareToCell(m.slice(0, 2)) + '-' + squareToCell(m.slice(2, 4)) + (m[4] ? '=' + FROM_CHESS[m[4].toUpperCase()] : '');

const wrap = c => ({ c, turn: c.turn === 'w' ? 'P' : 'I' });
const REASON = { checkmate: 'the Leviathan is snared and has no legal move', stalemate: 'no legal move',
  'insufficient material': 'not enough creatures left to trap a Leviathan', 'threefold repetition': 'the position came up three times',
  'fifty-move rule': 'fifty turns each with nothing eaten and no Minnow moved' };

export function parse(text) {
  const fen = toFen(text);
  // Whatever chess.js objects to past this point, say it in this game's words.
  try { return wrap(chess.parse(fen)); }
  catch (e) {
    if (/one king/.test(e.message)) throw new Error('each side must have exactly one Leviathan');
    if (/castling right/.test(e.message)) throw new Error('a sheltering letter needs the Leviathan and that Barge on their starting cells');
    if (/in check/.test(e.message)) throw new Error('the side that is not to move has its Leviathan snared');
    throw new Error('position is not valid');
  }
}
export const format = s => fromFen(chess.format(s.c));
export const legalMoves = s => chess.legalMoves(s.c).map(moveFromChess).sort();
export function apply(s, move) {
  const m = moveToChess(move);
  if (!m || !chess.legalMoves(s.c).includes(m)) throw new Error(`illegal move: ${move}`);
  const r = chess.apply(s.c, m);
  return { state: wrap(r.state), notes: { eaten: r.notes.captured ? squareToCell(r.notes.captured) : null } };
}
export function result(s) {
  const r = chess.result(s.c);
  return r && { winner: r.winner === 'draw' ? 'draw' : r.winner === 'w' ? 'P' : 'I', reason: REASON[r.reason] };
}
export function diagram(s) {
  const rows = format(s).split(' ')[0].split('/');
  return rows.map((row, k) => (8 - k) + '  ' + row.split('').join(' ')).join('\n') + '\n   1 2 3 4 5 6 7 8';
}

export default {
  name: 'tidecourt', sides: ['P', 'I'], sideNames: { P: 'Pearl', I: 'Ink' }, start: START,
  parse, format, legalMoves, apply, result, diagram,
  isForced: () => false,
  statusLines: s => [`snared: ${chess.inCheck(s.c) ? 'yes' : 'no'}`],
  summary: () => ({}),
  mix: { scale: 150, margin: 1000 },
};
