// Builds the messages for direct play: a model plays one whole game in a single conversation, answering each
// message with one move. It has no tools.
//
// Two things vary, and every combination is a separate arm:
//   view   'position': each turn the model is told the other player's move and shown the new position.
//          'move':     each turn it is told only the other player's move, and is never shown the position.
//   list   true: each turn it is also given its legal moves.
// Three kinds of message:
//   firstMessage    the frame (start.md), the game text, and the model's first turn
//   turnMessage     a later turn
//   illegalMessage  the model's answer wasn't a legal move; it answers again. An illegal answer never loses
//                   the game. The count of them is recorded.
//
//   node study/direct-play/prompt.mjs <game> <position|move> <list|nolist> first "<position>" [moves so far ...]
//   node study/direct-play/prompt.mjs <game> <position|move> <list|nolist> turn "<position>" <opponent's move>
//   node study/direct-play/prompt.mjs <game> <position|move> <list|nolist> illegal "<position>" [the answer]
//
// prints the message. The game text is the same text the engine-building runs get (see
// ../engine-build/build-prompts.sh), except the note on draws, which there is written for an engine.
import { readFileSync } from 'node:fs';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { dirname, join } from 'node:path';
import { gameNamed } from '../../referee/games/index.js';

const here = dirname(fileURLToPath(import.meta.url)), root = join(here, '..', '..');
const GAME_TEXT = {
  marches: ['game/rules.md'],
  chess: ['game/chess.md', 'study/direct-play/draws-chess.md'],
  tidecourt: ['novelty/descriptions/control-chess.md', 'game/tidecourt-notation.md', 'study/direct-play/draws-tidecourt.md'],
};
export const VIEWS = ['position', 'move'];
const EACH_TURN = {
  position: list => `Each time it is your turn, a message gives you the other player's move${list ? ', the position and your legal moves' : ' and the position'}.`,
  move: list => `Each time it is your turn, a message gives you the other player's move${list ? ' and your legal moves' : ''}. The position is not shown to you, so keep track of it from the moves.`,
};
const LEGALITY = list => list
  ? `Your move must be one of the legal moves listed. If it isn't, you will be told and asked again.`
  : `If the move you give isn't legal, you will be told and asked again.`;
const indent = text => text.split('\n').map(l => l ? '    ' + l : l).join('\n');
const check = view => { if (!VIEWS.includes(view)) throw new Error(`unknown view: ${view} (position or move)`); };
const otherSide = (game, state) => game.sideNames[game.sides.find(s => s !== state.turn)];

// What follows the first line of a turn: the position (text and board) in the position view, the legal moves
// if they are listed, and the request for a move.
function turnBody(game, state, view, list, ask) {
  const parts = [];
  if (view === 'position') parts.push(`${indent(game.format(state))}\n\n${indent(game.diagram(state))}`);
  if (list) parts.push(`Legal moves:\n\n${indent(game.legalMoves(state).join(' '))}`);
  parts.push(ask);
  return parts.join('\n\n');
}

// state: the position at the model's first turn. movesSoFar: every move played before it, in order (the
// opponent's first move if the model moves second, and any opening moves the referee made).
export function firstMessage({ game, state, view, list = false, movesSoFar = [] }) {
  check(view);
  const text = GAME_TEXT[game.name].map(f => readFileSync(join(root, f), 'utf8').trim()).join('\n\n');
  const lead = (movesSoFar.length
    ? `The game so far, from the starting position: ${movesSoFar.map(m => `\`${m}\``).join(' ')}`
    : 'You move first.') + (view === 'position' ? (movesSoFar.length ? '\n\nThe position now:' : ' The position:') : '');
  return readFileSync(join(here, 'start.md'), 'utf8').trimEnd()
    .replace('{{SIDE}}', game.sideNames[state.turn])
    .replace('{{EACH_TURN}}', EACH_TURN[view](list)).replace('{{LEGALITY}}', LEGALITY(list))
    .replace('{{GAME}}', () => text)
    .replace('{{TURN}}', () => `${lead}\n\n${turnBody(game, state, view, list, 'Your move.')}`) + '\n';
}

// state: the position after the opponent's move.
export function turnMessage({ game, state, view, list = false, opponentMove }) {
  check(view);
  const lead = `${otherSide(game, state)} played \`${opponentMove}\`.${view === 'position' ? ' The position now:' : ''}`;
  return `${lead}\n\n${turnBody(game, state, view, list, 'Your move.')}\n`;
}

// answer: the move read from the model's reply, or null if the reply had no move line.
export function illegalMessage({ game, state, view, list = false, answer }) {
  check(view);
  const what = answer === null || answer === undefined
    ? 'Your reply didn\'t end with a line of the form `move: <your move>`.'
    : `\`${answer}\` isn't a legal move in this position.`;
  return `${what}${view === 'position' ? ' The position is still:' : ''}\n\n${turnBody(game, state, view, list, 'Give a legal move.')}\n`;
}

// The move in a reply: the last line of the form "move: <move>". null if there is none.
export function readMove(reply) {
  // Bold and code marks around the line or the move are ignored.
  const lines = String(reply).trim().split('\n').map(l => l.replace(/[*`]/g, '').trim());
  for (let i = lines.length - 1; i >= 0; i--) {
    const m = /^move:\s*(\S+)$/i.exec(lines[i]);
    if (m) return m[1];
  }
  return null;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [name, view, listWord, kind, position, ...rest] = process.argv.slice(2);
  const list = listWord === 'list';
  const make = { first: (game, state) => firstMessage({ game, state, view, list, movesSoFar: rest }),
    turn: (game, state) => turnMessage({ game, state, view, list, opponentMove: rest[0] }),
    illegal: (game, state) => illegalMessage({ game, state, view, list, answer: rest[0] ?? null }) }[kind];
  if (!name || !position || !make || !['list', 'nolist'].includes(listWord) || (kind === 'turn' && !rest[0])) {
    console.error('usage: node study/direct-play/prompt.mjs <game> <position|move> <list|nolist> first|turn|illegal "<position>" [moves ...]');
    process.exit(2);
  }
  const game = gameNamed(name);
  process.stdout.write(make(game, game.parse(position)));
}
