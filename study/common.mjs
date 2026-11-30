// What every measured run shares: how a headless session is launched, how its cost is recomputed from its
// transcript, and how a filed run is cleaned of the name of the computer it ran on.
import { execFileSync } from 'node:child_process';
import { existsSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { homedir, hostname, userInfo } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
export const git = (...a) => execFileSync('git', ['-C', root, ...a], { encoding: 'utf8' }).trim();
// A run records the commit it started from, so the tree must be clean. Filed runs (runs/) and match logs
// (matches/) are results, not inputs, so they don't count as changes.
export const isDirty = () => git('status', '--porcelain', '--', '.', ':!runs', ':!matches') !== '';

// Where finished runs are filed. $CASTLE_FILED lets a batch run from a second, clean checkout of this repo
// (so the first can be edited meanwhile) and still file into the first's runs/ folder.
export const filedFolder = () => process.env.CASTLE_FILED || join(root, 'runs');

// Where sessions work: outside this repo and on a path that names nobody, since transcripts repeat that path
// and are published.
export const runsFolder = () => process.env.CASTLE_RUNS || '/tmp/castle-runs';

// The launching shell's environment is left out apart from the basics, so a run is the same whoever starts it
// and from wherever.
export const sessionEnv = () => ({
  ...Object.fromEntries(['HOME', 'USER', 'LOGNAME', 'PATH', 'SHELL', 'TMPDIR', 'LANG'].filter(k => process.env[k]).map(k => [k, process.env[k]])),
  TERM: 'dumb',
});
// Safe mode: no project instructions, skills, plugins or MCP servers. The user's own settings are left out
// too (they can add working directories and set defaults).
export const SESSION_FLAGS = ['-p', '--safe-mode', '--setting-sources', 'project'];

// A session's transcript, from Claude Code's own store. null if there is none.
export function findTranscript(session) {
  const projects = join(homedir(), '.claude/projects');
  return readdirSync(projects).map(d => join(projects, d, session + '.jsonl')).find(existsSync) || null;
}

// List prices per million tokens: input, output, cache read. Cache writes cost 1.25x input (kept 5 minutes)
// and 2x input (kept an hour). Checked against the pricing page on 2026-11-24.
export const PRICE = { 'claude-opus-5-5': [4, 20, 0.2], 'claude-sonnet-5-5': [2, 10, 0.1], 'claude-haiku-5-5': [0.1, 0.5, 0.01] };
export function priceOf(message) {
  let p = PRICE[message.model];
  if (!p) return null;
  const u = message.usage, cw = u.cache_creation || {}, total = u.input_tokens + (u.cache_read_input_tokens || 0) + (u.cache_creation_input_tokens || 0);
  if (message.model === 'claude-haiku-5-5' && total > 100000) p = [0.5, 2.5, 0.05];
  return (u.input_tokens * p[0] + u.output_tokens * p[1] + (u.cache_read_input_tokens || 0) * p[2]
    + (cw.ephemeral_5m_input_tokens || 0) * p[0] * 1.25 + (cw.ephemeral_1h_input_tokens || 0) * p[0] * 2) / 1e6;
}
// Cost from a transcript at list prices, as a cross-check on the session's own figure: the last usage seen
// for each API response. costUsd is null if a model in it has no price here.
export function transcriptCost(entries) {
  const calls = new Map();
  for (const e of entries) if (e.type === 'assistant' && e.message?.usage && e.message.id) calls.set(e.message.id, e.message);
  let cost = 0, priced = true;
  for (const m of calls.values()) { const c = priceOf(m); if (c === null) priced = false; else cost += c; }
  return { apiCalls: calls.size, costUsd: priced ? +cost.toFixed(6) : null };
}
// The reasoning effort a transcript records. --effort sets it; without that it is Claude Code's default.
export const effortsIn = file => [...new Set([...readFileSync(file, 'utf8').matchAll(/"effort":"(\w+)"/g)].map(m => m[1]))];

// Filed runs are published, so the name of this computer, the name of its user, the account's email address and
// the ids of the account and its organisation are replaced in the filed copies. (A file listing prints the owner of every file, and Claude Code tells every
// session the account's email address, so it is in every transcript.) Nothing else is changed. The untouched
// transcript stays in Claude Code's own store. Returns how many replacements were made in each file.
export function redactTree(out) {
  const files = [];
  (function scan(dir) {
    for (const f of readdirSync(dir, { withFileTypes: true })) f.isDirectory() ? scan(join(dir, f.name)) : files.push(join(dir, f.name));
  })(out);
  const texts = new Map(files.map(p => [p, readFileSync(p, 'utf8')]));
  // The email address is read from the sentence Claude Code puts in the transcript, so it is written nowhere here.
  const emails = new Set();
  for (const text of texts.values()) for (const m of text.matchAll(/email address is ([\w.+-]+@[\w-]+(?:\.[\w-]+)+?)\. /g)) emails.add(m[1]);
  // Claude Code also writes the account's id and its organisation's id into every transcript. They are read from
  // there too, and replaced wherever they appear (some paths contain them).
  const ids = new Set();
  for (const text of texts.values()) for (const m of text.matchAll(/"(?:accountUuid|organizationUuid)":"([0-9a-f]{8}-[0-9a-f-]{27})"/g)) if (m[1] !== NO_ID) ids.add(m[1]);
  const secret = [...[...emails].map(e => [e, 'user@example.com']), ...[...ids].map(i => [i, NO_ID]), [userInfo().username, 'user'], [hostname().split('.')[0], 'host']].filter(([s, to]) => s && s.length > 2 && s !== to);
  const redacted = {};
  for (const [p, original] of texts) {
    let text = original, n = 0;
    for (const [s, to] of secret) { const parts = text.split(s); n += parts.length - 1; text = parts.join(to); }
    if (n) { writeFileSync(p, text); redacted[p.slice(out.length + 1)] = n; }
  }
  return { what: 'the user name became "user", the computer name "host", the account\'s email address "user@example.com", and the ids of the account and its organisation all zeros', replacements: redacted };
}
const NO_ID = '00000000-0000-0000-0000-000000000000';
