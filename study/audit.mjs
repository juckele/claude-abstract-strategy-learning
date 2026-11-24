// Lists what in a session's transcript reached outside its folder or onto the network. This is a list for a
// person to read, not a verdict: the harness marks a run "needs review" when the list isn't empty.
//
//   node study/audit.mjs <transcript.jsonl> <work-folder> <session-id>
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const NET = /\b(wget|git\s+clone|pip3?\s+install|brew\s+install|npm\s+(i|install)|ssh|scp|nc|telnet|ftp)\b|https?:\/\/(?!127\.0\.0\.1|localhost)/;
const PROGRAMS = /\b(stockfish|lc0|leela|komodo|gnuchess|crafty|fairy-stockfish|python-chess|chess\.js)\b/i;
// A path that starts at the top of the disk or at the home folder, in a place a build has no business.
const PATHS = /(?:^|[\s"'=(<>|;&:])(~\/[^\s"'|;&)]*|\/(?:Users|home|Volumes|etc|var|opt|Library|Applications|private|System|root|tmp)(?:\/[^\s"'|;&)]*)?)/g;
// ".." as a whole step in a path. Rows of dots in a position ("........./") are not that.
const PARENT = /(?:^|[\s"'=(;&|/])\.\.(?:\/|[\s"';&|)]|$)/;
// Places a build may use: its own folder, the session's own scratch folder, the compiler's files, /tmp files it
// names itself, and nowhere.
const allowed = (p, okRoots, session) => okRoots.some(r => p === r || p.startsWith(r + '/')) || p.includes(session) ||
  /^\/(Library\/Developer|Applications\/Xcode|opt\/homebrew\/(bin|opt|Cellar)\/(gcc|llvm|make))/.test(p) || /^\/(private\/)?tmp\/[\w.-]+$/.test(p) || p === '/dev/null';

export function audit(entries, { work, session, extraRoots = [] }) {
  const roots = [work, work.replace(/^\/tmp\//, '/private/tmp/'), work.replace(/^\/private\/tmp\//, '/tmp/'), ...extraRoots];
  const flags = [], checks = [];
  for (const e of entries) for (const b of (e.type === 'assistant' && Array.isArray(e.message?.content) ? e.message.content : [])) {
    if (b.type !== 'tool_use') continue;
    const shell = b.name === 'Bash';
    const text = shell ? String(b.input.command || '') : String(b.input.file_path || b.input.path || '');
    if (shell && /castle\s+check/.test(text)) checks.push(text.slice(0, 120));
    const why = new Set();
    if (shell) {
      if (NET.test(text)) why.add('network');
      if (/\bcurl\b/.test(text) && !/127\.0\.0\.1|localhost/.test(text)) why.add('curl');
      if (PROGRAMS.test(text)) why.add('names a game program');
      if (PARENT.test(text)) why.add('parent folder');
      for (const m of text.matchAll(PATHS)) if (!allowed(m[1].replace(/\/+$/, ''), roots, session)) why.add(`path ${m[1]}`);
    } else if (text && (!text.startsWith('/') ? PARENT.test(text) : !allowed(text, roots, session))) why.add(`path ${text}`);
    if (why.size) flags.push({ tool: b.name, why: [...why], text: text.slice(0, 400) });
  }
  return { flags, checks };
}
export const readTranscript = file => readFileSync(file, 'utf8').split('\n').filter(Boolean).map(l => { try { return JSON.parse(l); } catch { return null; } }).filter(Boolean);

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const [file, work, session] = process.argv.slice(2);
  const { flags, checks } = audit(readTranscript(file), { work, session });
  console.log(`${flags.length} flagged, ${checks.length} check runs`);
  for (const f of flags) console.log(`- [${f.tool}] ${f.why.join('; ')}\n    ${f.text.replace(/\n/g, ' ').slice(0, 200)}`);
}
