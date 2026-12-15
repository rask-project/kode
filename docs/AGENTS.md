# Kode — Agents (the ACP, the `kode-agents` plugin)

A plan for AI agents in Kode over the Agent Client Protocol (ACP), stage P10
of the plugins (`docs/PLUGINS.md`, section 11). Everything here is the
plugin, over the SDK — no ACP code in Kode's core. The SDK already speaks
it: `JsonRpc`'s `Lines` framing is ACP's (JSON-RPC 2.0, one message a line,
on the process's stdio), `Process` runs where the folder is (a host,
through its agent), `Http` fetches, `Secrets` keeps keys, `Workspace`
compares and opens, `ViewRef` edits in one undo step.

Status: **done** — A0–A17: Agents 0.1.0 in the plugins index (Kode 1.5.0 beta 13, SDK 1.16). Stages are marked ✅ done · 🚧 in progress · ⬜ not started.

---

## 1. The ACP

The Agent Client Protocol (<https://agentclientprotocol.com>, Zed's): a
JSON-RPC 2.0 protocol between an editor (the client) and an agent program
(Claude Code, Gemini CLI, …), the agent started by the editor and talked to
over its stdio, one message a line. Versions 1 and 2 differ in details
(tool-call shapes); the plugin answers the version the agent names in
`initialize` (Qt Creator carries adapters for both). What the client does:

| Method | Who asks | What it is |
|---|---|---|
| `initialize`, `session/new`, `session/load` | client | the handshake; a new session (the workspace's folders, the client's capabilities); resuming a past one |
| `session/prompt` | client | the user's message(s); the agent answers when the turn ends |
| `session/update` | agent | the turn's stream: the agent's messages, plans (todo lists), tool calls and their progress |
| `session/cancel` | client | stop the turn |
| `session/request_permission` | agent | may I write this file / run this command; the client answers allow/deny |
| `fs/read_text_file`, `fs/write_text_file` | agent | the client's files — the editor's documents and disk |
| `terminal/*` | agent | run a command in a terminal the client shows |

The agents are programs, not plugins: `claude-code-acp` (npm),
`gemini --experimental-acp`, and dozens more, each an ACP server. What they
need from an editor is exactly the table above and somewhere to show the
conversation.

## 2. How Qt Creator does it

Researched 2026-12-08 from its source (the `acpclient` plugin,
`src/plugins/acpclient`, and the `src/libs/acp` library). What Kode takes
from it and what it leaves:

**The agent list — the registry.** The list in Qt Creator's agent picker is
not in its code: it is fetched from the ACP's official registry,
`https://cdn.agentclientprotocol.com/registry/v1/latest/registry.json`
(`{version, agents}`; 47 agents at the time). Each entry: `id`, `name`,
`version`, `description`, `repository`, `license`, an `icon` (an SVG on the
same CDN) and a `distribution` — `binary` (a `.zip`/`.tar.gz` per platform
plus the command to run after extracting), `npx` or `uvx` (a package and
args). Qt Creator parses it with generated C++ from a JSON schema
(`acpregistry.h`).

**Consent.** The first download asks ("Download Agent Registry": always
allow / allow once / block once / always block); an always-allow is
remembered in settings and lets the registry refresh on start; one fetch at
a time, later callers queued, answered `Updated`/`Denied`/`Failed`.

**The picker.** `<Custom>` first ("Manually specify an agent not listed in
the registry"), then each agent as `name (version)`, its description as the
tooltip, its icon fetched from the CDN and cached on disk (keyed by the
URL's hash and the theme color; `currentColor` replaced with the theme's),
applied when it arrives.

**Agent → server.** Picking a registry agent fills a server's settings from
its template: name and launch command. Candidates in order: the platform's
binary through `dlwrapper` (a small bundled tool that downloads the archive
with progress, extracts it into a five-day cache and removes packages left
unused), else `npx <package> <args>`, else `uvx <package> <args>`. A
registry update re-applies the templates to the configured servers, only
when their settings page is not dirty.

**Runtime.** A chat controller over the agent's stdio (`acpstdiotransport`
+ the v1/v2 adapters), a filesystem handler, a permission handler, a
terminal handler, the chat UI (messages, tool-call details, session
picker), and a stand-in ACP server (`testserver/`) the tests drive.

## 3. What `kode-agents` does in Kode

The `rask-project/kode-agents` plugin, from `kode-plugin-template`:

- **Settings** (its `settingsPage`): the agents — `<Custom>` plus the
  registry's, configured with a name, a command and args (filled from the
  registry's template: `npx`/`uvx` only for now — binary distributions are
  not downloaded, the entry's install link is shown), environment; API keys
  and tokens in `Secrets`; the registry's consent and cache there too.
- **The Agent page** (`panelPages`, right or bottom, like the others): the
  sessions and the conversation — send a prompt, the agent's messages,
  plans and tool calls as they stream, cancel; the session picker
  (`session/load`). Messages rendered as Markdown through **`kode-markdown`**
  (below). The current document, its selection and its problems attachable
  to a prompt (section 11).
- **The client side of the protocol**: `fs/read_text_file` answers with an
  open document's text as edited (else read from disk); `fs/write_text_file`
  goes into an open document as one undo step (`ViewRef`), else written to
  disk — and, by the setting ("review changes", on by default), shown in
  Kode's `DiffView` (`Workspace.compare()`) to accept or reject first;
  `session/request_permission` as buttons; `terminal/*` as a `Process` with
  its output shown.
- **Where the agent runs**: where the folder is — a host's agent, through
  `Process`'s folder (its `npx`/`uvx` there).
- **Markdown through `kode-markdown`** (the first plugin depending on
  another, `docs/PLUGINS.md` section 13's open decision, answered here):
  the manifest's `depends` (`["markdown"]`), read by `Plugins` — a plugin
  whose dependency is not installed or on stays off, listed in Settings >
  Plugins as needing it (its "refused" reason); `kode-markdown` gains a
  small reusable QML component for rendering a stretch of Markdown (its
  presenter formats editor lines; the chat needs the text alone), and the
  chat falls back to plain text while the dependency is missing.

## 4. Stages

Each ends with something usable and tested; none depends on a later one.

| Stage | Status |
|---|---|
| A0 — The registry: fetched, consented, cached, listed | ✅ |
| A1 — Agents configured; the plugin's settings; `depends` | ✅ |
| A2 — Sessions and the chat page | ✅ |
| A3 — The client side: files, permissions, terminals | ✅ |
| A4 — Context: document, selection, problems; the host | ✅ |
| A5 — Sessions from the agent: list, resume, delete, close, title | ✅ |
| A6 — Sign-in: terminal methods, status, sign out | ✅ |
| A7 — Elicitation: the agent's forms and links | ✅ |
| A8 — Images and audio in a prompt | ✅ |
| A9 — MCP servers given to the agent | ✅ |
| A10 — The stream's newer updates: plans by id, notices, compaction, subagents; `$/cancel_request` | ✅ |
| A11 — Following the agent: its tool calls' places | ✅ |
| A12 — From the editor: Ask Agent, `@` files, files dropped | ✅ |
| A13 — Review by change; a turn's edits undone | ✅ |
| A14 — The page: queued prompts, a turn's end told, search, export | ✅ |
| A15 — The registry: binary distributions, refreshed | ✅ |
| A16 — `MarkdownView`: one selection across text and drawings | ✅ |
| A17 — Tests, the guide, the release | ✅ |

### A0 — The registry ✅

`AgentRegistry` (the plugin's C++): `registry.json` fetched with `sdk::Http`
after the consent dialog (Rask.Dialogs' `Alert`; the decision remembered in
the plugin's settings — always/block once remembered only for the session),
parsed, cached in the plugin's cache folder (the JSON and the icons; an icon
cached by its URL and color, its `currentColor` replaced, rendered to a PNG
on a worker — Quick's `Image` reads no SVG without a plugin), a refresh on
request. The list model: `<Custom>` first,
then `name (version)` with the description and the icon. **Done when:** the
list shows in Settings, the consent is asked once, a failed fetch says why.

### A1 — Agents configured ✅

The settings page, as Qt Creator's ACP Servers: the registry with Add
beside it, the configured agents (`ConfiguredAgents`, in the plugin's
settings as JSON) filling the page under them; Add or a click on one opens
its form below, sharing the height — Template (the registry's agents with
their icons, or `<Custom>`), Name, Executable (Choose…), Arguments,
Environment changes (Change…, a sheet) — a draft kept by Save, dropped by
Cancel, Remove for one already kept (Kode's settings give a plugin's page
the height when its root fills it); the agent's command checked with
`Process` (found or not, 400 ms after the last keystroke); keys go in its
environment changes or through the agent's own sign-in (A2). Kode's side: the manifest's `depends` in `Manifest`/`Plugins` (a
plugin off while a dependency is off, its reason listed), `kode-markdown`'s
rendering component. **Done when:** claude-code-acp configured from the
registry and a custom one too, both listed.

### A2 — Sessions and the chat page ✅

The Agent page (`panelPages`, at the right): the folder's sessions as tabs
(`ChatTabs`), any agent in each; + or no tab lists the agents configured
with their icons — a click opens a session, a spinner while the agent
starts — and the recent sessions; `initialize` once per agent and folder
(`AgentConnection`, its process shared by its sessions, ended with its last
tab) + `session/new` (the folder), the prompt field (Return sends, ⇧Return a new
line), `session/prompt`, the `session/update` stream as messages
(`Transcript`: chunks joined, tool calls by id, the turn's plan replaced;
the agent's text through `kode-markdown`'s `MarkdownView`, plain text
without it), thoughts and tool output collapsed to a line until clicked,
Stop (`session/cancel`, the permissions still asked answered cancelled);
`session/request_permission`'s options as buttons (from A3); the agent's
`authMethods` of type agent as buttons when a session needs a sign-in
(`authenticate`); the session picker (`session/load` when the agent can,
else a new one; the last 20 sessions per folder in the plugin's settings,
titled by the agent's `session_info_update` or the first prompt; × takes one
off the list — the ACP has no stable way to delete it, the agent keeps it); the
session's config options (select ones: model, mode, thought level…, as
pop-up buttons in the prompt; `session/set_config_option`; the older
modes, `session/set_mode`, while no option is a mode); the agent's
commands (`available_commands_update`) completed as `/name` is typed; the
context in use and the cost (`usage_update`); each turn's time and tokens
(the draft's `usage` when the agent sends it, else ~4 characters a token,
marked "~"; the rate estimated from the characters written in bursts — a
gap over 750 ms is a tool, a tool call or the next request's prompt — and
shown only past a second of them: an agent that sends its text in a few
large pieces tells nothing). The tabs
and processes outlive the page, which is made while shown
(`Chats.at(folder)`). Tested against a stand-in
agent (`tests/acp-standin`). **Done when:** a conversation with
claude-code-acp in the page, messages and a plan shown as they stream.

### A3 — The client side ✅

`fs/read_text_file` (the open document as edited, else the disk; `line`
and `limit`), `fs/write_text_file` (into an open document as one undo step —
only the lines that change, `Diff::lines` — else written; reviewed by the
setting, on by default: a card in the page with the lines added and
removed, Review opens `Workspace.compare()`, Accept makes it, Reject answers
an error; Stop refuses those still waiting) — an agent that edits files itself
(claude-agent-acp: its Edit and Write tools, after a permission) is reviewed
from the `diff` its tool call carries: the permission and the tool call show
its lines added and removed and Review (the whole file where its text is
found, else the snippet), `terminal/*` (`Process` through
`sh -c` where the folder is, stderr with stdout, kept within
`outputByteLimit`; its output in the tool call that shows the terminal, the
last lines while closed). **Done when:** the agent edits a file and the
change is reviewed in the `DiffView` and accepted (claude-agent-acp's own
edit from its permission; `fs/write_text_file` into the document as one undo
step, or written when the file is closed, against the stand-in agent); a
command run and its output shown.

### A4 — Context and the host ✅

The document in view goes along with each prompt as a `resource_link` (the
first chip, an eye; × leaves it out until another is in view; the agent
reads it through `fs/read_text_file` if it needs to). Attach to a prompt (the composer's paperclip, a native menu; chips above the
text, × leaves one out; the transcript names them under the prompt): the
current document (its text when sent, a `resource` where the agent takes
`embeddedContext`, else a `resource_link`), its selection (read when
attached; a `resource` at `uri#La-Lb`, else text in a fence), its problems
(SDK 1.11's `DocumentRef.problems()`, "line:column severity: message
[code]" as text); on a host the URI is its path there. The agent run where
the folder is — an `ssh://`
folder's agent through `Process`'s folder (its program by name on the
host's PATH; its environment through `env(1)`, which a host's process does
not take; its terminals too), its files over the host's `fs/*`. **Done when:** P10's done-when (`docs/PLUGINS.md`): a prompt to
claude-code-acp edits an open document after the change is accepted, on a
local folder and on a host's.

Each of A5–A16 starts by reading its part of the protocol's schema
(<https://agentclientprotocol.com/protocol/schema>) and is gated by the
capability the agent or the client declares: an agent that does not offer
a feature keeps today's behaviour. Each is tested against the stand-in
agent (`tests/acp-standin`), which learns the feature first.

### A5 — Sessions from the agent ✅

`sessionCapabilities` read from `initialize`. `session/list` (`cwd`, by
`cursor`) fills the session picker from the agent where it lists them —
its titles and times; the plugin's own list (the last 20 per folder) stays
for agents that do not, and for the agent of each entry. The picker lists
the agents alone: a click starts one and shows its sessions in the folder
(its list asked then, kept after its process ends; merged with the
plugin's by id, the user's title over the agent's) and New Session — a tab
opens only once one is chosen; Back ends the agent unless a tab has it.
Opening a past session: `session/load` where offered, as now (its history
replayed: what happened in it shows), else `session/resume` (no history:
empty, with "Resumed"). × in the picker: `session/delete` where offered
(confirmed: the agent's copy goes — the same store as its command line's),
else off the list, the agent's listing included (it keeps the session).
Closing a tab: `session/close` where offered (the agent frees it; the
process ends with the last tab as now). Renaming: a double click on the
tab's title, `session/set_title` where offered, else the plugin's own
title. An agent's instructions (Settings: a text field per agent) as
`systemPrompt` in `session/new` where `sessionCapabilities.systemPrompt`.
`additionalDirectories` stays empty: a window has one folder. **Done
when:** with an agent that lists (claude-agent-acp, Qwen Code), the picker
shows its sessions, one opens with its history (one resumes where the
agent does not load), one is deleted on the agent, a tab renamed keeps its
title there.

### A6 — Sign-in ✅

Client `auth.terminal` declared. An auth method of type `terminal` (its
`args`, `env`): the agent's program run with them in a terminal the user
types in — a tab of the Konsoll plugin's terminal in Kode when it is
installed and on (Agents 0.2.0: `Workspace.runCommand("konsoll.run",
script)`, SDK 1.18), else Terminal.app (`open`); on a host, `ssh -t` to it
through Kode's master connection; a failure waits for Return, as the tab
closes with its script — and, once the user says it is done, the session
asked again; never passed to `authenticate`. The method's older form (`_meta.type`, Qwen Code's) read too.
The state, the ways and Sign Out are in the agent's screen (the picker's,
A5).
Where `auth.status`: `auth/status` when the page opens on the agent and
after a sign-in, `auth/status_update` followed, the state in the agent's
menu (+'s list): signed in, signed out, not required. Where
`auth.logout`: Sign Out in that menu (`logout`, confirmed). **Done when:**
an agent whose only method is a terminal one signs in from Kode, its state
shows, Sign Out signs it out.

### A7 — Elicitation ✅

Client `elicitation` declared (`form`, `url`). `elicitation/create`, of a
session (with its tool call, if any) or of a request, as a card in the
transcript, as permissions are: a form from `requestedSchema` — text
(`format`: email, uri, date as their fields), a choice (`enum`/`oneOf`: a
pop-up, radio buttons when few), number and integer (bounds), a check box,
a multiple choice (`array`), required fields marked, Accept checked against
the schema — or a link (`url`: opened in the browser on a click, the card
waiting for `elicitation/complete`); Accept, Decline, Cancel answered;
Stop answers those still open as cancelled. **Done when:** the stand-in's
form and link are answered from the page, each kind of field included.
An elicitation of a request (no session yet: during `session/new` or a
sign-in) goes to the tab opening its session, shown while it starts. A link
opens only when it is http or https; Open Link answers `accept` and the card
waits. Claude asks its AskUserQuestion this way (claude-agent-acp turns
the tool off for a client without `elicitation.form`). Qwen Code asks its
questions as a permission instead (`toolCall._meta.qwenQuestions`) and reads
the answers from `answers` beside the outcome, by question index: shown as the
same card, a choice per question and an Other field.

### A8 — Images and audio in a prompt ✅

Where `promptCapabilities.image`: an image pasted (⌘V) or dropped on the
composer, or chosen with the paperclip (Image…), goes as an `image` block
(base64, its MIME type; a large one scaled down to the agent's usual limit
first, on a worker); a chip with its thumbnail, × takes it out; the
transcript shows it under the prompt. Where `audio`: an audio file the
same way, as an `audio` block (no recording). Without the capability the
paperclip's items are off and a drop says why. **Done when:** a screenshot
pasted reaches claude-agent-acp and it describes it. A file dropped anywhere on
the conversation (not only the composer: else Kode opens it); an image
in view attached with Document goes as its bytes, not a link (Qwen Code does not
open one). Images as they are when PNG, JPEG, GIF or WebP within 1568 px and
3.75 MB, else scaled and re-encoded (PNG, else JPEG). claude-agent-acp and
codex-acp take images; Qwen Code images and audio.

### A9 — MCP servers ✅

Settings: MCP servers (a list as the agents', a form under it): stdio
(`command` — an absolute path, Choose… —, `args`, `env`), http and sse
(`url`, `headers`; a header's value may be a secret, kept in `Secrets`);
each on for all agents or for some. Sent in `session/new`, `session/load`
and `session/resume`; http and sse only where `mcpCapabilities` says so,
the rest left out with a notice in the transcript. On a host the stdio
command is the host's (its path there; Choose… browses the host). **Done
when:** a stdio server's tool is used by claude-agent-acp in a session, and
an http one where the agent takes it. In Settings beside the agents (Agents,
MCP Servers); the servers by name, a secret header under
`mcp/<server>/<header>` in the plugin's Keychain items, moved on a rename.
Choose… still picks a file of this Mac: a host's path is typed. Tried with
Qt's documentation server (`https://qt-docs-mcp.qt.io/mcp`), DeepWiki's and
Context7's. claude-agent-acp takes http and sse, codex-acp http, Qwen Code
both.

Sign-in (OAuth, as the MCP's authorization): an http or sse server that
asks for it (Atlassian's) is signed in by Kode once for every agent, since
not all of them do it over the ACP (Qwen Code only signs in when
interactive) and none can on a host (no browser there, its tokens on this
Mac). Settings' Sign In…: the protected resource's metadata (the 401's
`resource_metadata`, else the well-known paths), the authorization server's,
a client registered (Kode, a redirect to a port on 127.0.0.1), the browser
with PKCE, then the token, under `mcp/<server>/oauth` in the plugin's
Keychain items (moved on a rename, gone with a new URL). Each session gets
it as an `Authorization: Bearer` header (unless the server has its own),
renewed first when it ends within five minutes (one renewal per server
however many sessions wait: `McpTokens`); an agent on a host reaches the
server with it. A session outliving the token loses the server until the
next one.

### A10 — The stream's newer updates ✅

Client `plan`, `session.notices`, `session.compaction` and `subagents`
declared. `plan_update` (a plan by id, several per turn, each replaced by
its id) and `plan_removed`; `notice` (title, description, severity: a
line in the transcript in the severity's color); `compaction_update` and
`compaction_summary_chunk` (a divider, "Context compacted", its summary
collapsed under it); `subagent_update` and a tool call's `session` content
(the subagent's conversation nested under the tool call, collapsed, its
own messages and tool calls as the main one's). `$/cancel_request` both
ways: received for a request the page is asking (a permission, an
elicitation, a write to review), the card answered with -32800 and
closed; sent when a request of the plugin's is given up (a `session/load`
or `session/list` the user leaves). **Done when:** the stand-in's plans,
notices, compaction and a subagent show, and a permission it cancels
leaves the page. A subagent (claude-agent-acp's "rfd" form, once `subagents`
is declared: its Agent/Task call no longer shown) is a card where the
announcement comes — its title, task and state —, the prompt to it a "To
<subagent>" message, its own updates (by its session id, routed to the chat
that announced it) a conversation of its own nested under the card, its
requests in the main one. Sending `$/cancel_request` waits for the SDK to tell
a request's id (`JsonRpc::request()` returns none): a given-up request's
answer is dropped meanwhile, as before.

### A11 — Following the agent ✅

A tool call's `locations` (absolute path, 1-based line): its first place
under its title as now, every place a link (opened in the active split at
its line). Follow (a toggle in the page's bar, off by default): while on,
each new place of a running tool call opens there — a document reused, not
one per call — so the editor shows what the agent reads and edits. **Done
when:** with Follow on, claude-agent-acp's reads and edits are shown in the
editor as they happen.

Done as SDK 1.12's `Workspace.preview(url, line)`: the file at the line in
the active split, the focus left in the conversation, as a preview tab (the
document a preview opened closed when the next shows another, unless edited
or in another split; one already open left alone). Follow is the eye in the
tabs' bar, kept in the plugin's settings; a subagent's places followed too.
Places come only with the agent's file tools (Claude's Read, Edit, Write,
Grep, Glob): its shell commands carry none.

### A12 — From the editor ✅

Ask Agent (the editor's right-click menu, `editor/context`, and a
shortcut): the page shown, the selection attached (as A4's), the composer
focused. `@` in the composer: the folder's files completed by name (as
⌘K's `FileSearch` scores them; a host's through `Files`), a chosen one a
chip sent as a `resource_link` (a `resource` with `embeddedContext`). Files
dropped on the composer, from the Finder or Kode's sidebar, the same; the
sidebar's drag (file URLs, as the Finder takes them) is Kode's side, in
`Sidebar.qml`. **Done when:** a selection is asked about from the editor,
a file is mentioned with `@` and another dropped from the sidebar, the
agent reading each.

Done with SDK 1.13's `Files::find(folder, query, limit, context, done)`:
Kode's `FileSearch` (⌘K's listing and scores, here or on a host), the
listing kept while finds come and dropped a minute after the last. Ask
Agent is the plugin's first command (`agents.ask`, ⌘⌥⌃A), its service
(`Service.qml`) made when it is first asked; with no conversation open the
selection waits for the next one. A dropped file that is not an image or
audio goes as a `resource_link`, as a mention does.

### A13 — Review by change; a turn's edits undone ✅

A write being reviewed (A3) accepted or rejected change by change: Kode's
`DiffView` gains an action above each change (Accept, Reject) for a
comparison that asks for them (SDK: `Workspace.compare()`'s option, its
choices given back, as `Workspace.merge()`'s `mergeCompleted()`), the
plugin writing the text with the changes accepted and telling the agent
what was rejected. A turn's edits recorded (each file's text before the
turn's first change to it: `fs/write_text_file`'s, and the agent's own,
seen in its tool calls' diffs): Undo Turn under the turn's stats restores
them (an open document as one undo step, else written, only while the file
is as the turn left it; otherwise listed as not restored). **Done when:** a
write with two changes is half accepted, and a turn's three edits are
undone at once.

Done with SDK 1.14's `Workspace.review(file, before, after, titles)`: Kode's
`DiffView` with Accept and Reject above each change on both sides (their rows
keep lines facing lines), a rejected change's lines plain, ✓ Accepted / ✗
Rejected and Undo once decided, Accept All, Reject All and Done (once none is
left undecided), which gives back `before` with the changes accepted and the
rejected ones by line (`reviewCompleted(file, text, rejected)`; a
`kode-review:` document of its own, its choices kept through Inline). The
plugin's Review asks for it: all accepted, the write is made; none, refused;
some, the text given back is written and the agent refused with what was left
out ("lines 3–4 of your content…, read the file again"), the card "Partly
accepted". A turn's files are recorded from `fs/write_text_file` (the text
before it, or none: made by the turn) and from the agent's own completed tool
calls' diffs (the file with the edit taken back), read again as the turn
leaves them; Undo Turn under its stats puts each back (an open document as
one undo step, a file the turn made to the Trash) while it is as the turn left
it, the rest listed as not restored. A write or an undo into an open document
with nothing unsaved saves it too: an agent's own tools read the file.

### A14 — The page ✅

Prompts sent while a turn runs wait in a queue above the composer (each
editable, × removes it), sent in order as turns end; Stop keeps the queue.
A turn's end told when the page is hidden or Kode is not active: a
`Notification` in the status bar and the system's notification ("Agent
finished", the session's title; a click shows the page). ⌘F in the page:
find in the conversation (matches marked, ↑↓ go through them, collapsed
items opened to show one). Export: the conversation as Markdown (the
prompts, messages, tool calls as their titles and output in fences, plans
as lists), saved where the user chooses or opened as a new document.
**Done when:** two queued prompts are sent in turn, a hidden page's end is
notified, a word is found in a long conversation, one is exported.

A turn's end told: done with SDK 1.15's `Workspace.notify(title, body, tag)`
and `notificationActivated(tag)` — Kode posts it through `Rask.Application`'s
`Notifications` (moved there from Konsoll's, for every app). A conversation
is watched while in view in an active window (`Chat.watched`); whatever
waits for the user while it is not — a turn's end (not stopped by the user),
a permission, a write to review, the agent's question, a sign-in — puts its
word in the status bars ("<agent> asks for permission: Edit main.cpp") until
it is watched, and posts the system's notification, whose click brings the
folder's window forward with the page on that session (`Chats.activate()`).

Queued prompts: done in the plugin — a prompt sent during a turn (Return, or
the button, which is Stop only while nothing is typed) waits above the
composer (`Chat.queued`), editable in place, × takes it out; the next goes
when a turn ends, not after a Stop: then ↑ sends one now.

Find: done — the page's magnifying glass (no shortcut: ⌘F stays the editor's)
shows `Rask.Controls`' `SearchBar` over the conversation, its case and
regular expression options too; `Transcript.find()` lists the rows holding
the text (their text, title, output, plan entries), followed as items come,
the last one shown; Return, ⇧Return and its arrows go through them, each opened and scrolled
to its first mark, framed and its matches in full color (the rest faint,
as the editor's). The matches are marked in the texts by Rask's
`TextMarks` (new: a find's matches in a TextEdit), the Markdown plugin's
`MarkdownView` through its `marked` (kode-markdown 0.4.0); thoughts and
tool output, plain labels, are opened unmarked.

Export: done with SDK 1.16's `Workspace.openNew(text, syntax)` (a new
untitled document holding a text, unsaved) — the page's share button: Open
as New Document (Markdown) or Save as Markdown… (`Files.writeText()`);
`Transcript.markdown()`: the title, the prompts and messages under who wrote
them, thoughts quoted, tool calls by title with their output fenced, plans
as task lists, what was asked and answered in italics.

### A15 — The registry ✅

Binary distributions (as Qt Creator's `dlwrapper`): the entry's archive
for this platform (on a host, the host's: `uname`) downloaded with
`sdk::Http` (on a host: by `curl` there, through `Process`), its checksum
checked where the registry gives one, extracted into the plugin's cache by
agent and version (a host's under `~/.cache/kode/agents`), the command
pointing there; an update when the registry's version moves, the old one
removed. The registry refreshed by itself once a day while an always-allow
is remembered (as Qt Creator), a failed refresh keeping the cache. **Done
when:** an agent distributed only as a binary is configured and runs, here
and on a host.

Done: the registry's `binary` builds by platform (`Binary`: archive, `cmd`,
args, env, sha256); such an agent is startable, its configuration
`download` (no executable; Settings says Kode downloads it), its arguments
and environment this Mac's build's. As it starts, `BinaryInstall` (one
shell script, run here or on the host by `Process`, not `sdk::Http`: the
same steps both sides) picks the build (`uname -sm`, `ldd` for musl), downloads
it with curl or wget, checks its SHA-256 (sha256sum or shasum), extracts it
(tar, zip by unzip, bsdtar or Python) into the cache by agent and version
(this Mac's, a host's `~/.cache/kode/agents`), removes the other versions
and gives the program's path; a version there is not downloaded again, a
failed install leaves nothing. An agent the registry gives both as npx or uvx
and as a binary (Claude Agent) starts with the runner, and with the binary
when the runner is not there (it did not start; on a host, 127). An agent that does not tell its sign-in state but offers ways to sign in
(OpenCode: it runs without, `--login` picks a provider) shows them behind its
page's Sign In button; Continue starts it again, to read the new sign-in. The registry is read again once a day when
its page shows (`AgentRegistry.load()`, consented), a failed refresh keeping
the cache. Tried with the stand-in agent as an archive (tst_chat), goose
(.tar.bz2) on a Linux host and opencode (.zip) here.

### A16 — `MarkdownView`: one selection ✅

`kode-markdown`: the message one `TextEdit` again, its drawings inside the
text — each an image in the `QTextDocument` (added as a resource at its
size, scaled down to the width), put there from C++ through the
`TextEdit`'s `textDocument` — so a selection and ⌘C cross text and
drawings (an image copied as its Markdown source) and the height is known
at once (no `Column`). **Done when:** a message with two diagrams is
selected whole and pasted as its Markdown.

Done: `MarkdownText` (was `MarkdownParts`) fills the `TextEdit`'s document,
placed again from the first part that changed (a reply streams at its end);
each drawing an image read at once, its width scaled down to the text's
(`ImageMaxWidth` 100 %). ⌘C copies `markdownOf()` the selection: whole runs
and drawings as written, a run's part as the document gives it, everything
as the message. Kode's Edit menu leaves Cut, Copy, Paste and Select All to
text with the focus outside the editor (they acted on the editor's
selection), so the key reaches it. `tst_view` (kode-markdown): two diagrams
drawn, selected whole and between them.

### A17 — Tests, the guide, the release ✅

The stand-in ACP server (as Qt Creator's `testserver`), with everything
A5–A16 taught it, driven end to end by `tst_agents` (a session, a streamed
turn, a write accepted in the diff, and each stage's done-when that a test
can reach); the plugin's CI; the release of `kode-markdown` 0.4.0 first
(the `MarkdownView` it needs), then the plugin's repository and its
release to the index; the guide (`docs/GUIDE.md`, as the others'). **Done
when:** the tests pass in CI and both plugins are in the index.

Done: `tst_chat` drives the stand-in agent end to end (a session, a streamed
turn, a write reviewed, each stage's done-when it can reach); Kode 1.5.0
beta 13 ships SDK 1.16; Markdown 0.5.0 (`MarkdownView` with marks and one
selection; its `tst_view` drives `MarkdownText`, Rask's modules being
Kode's, not the SDK's) and Agents 0.1.0 (`rask-project/kode-agents`, its
`docs/GUIDE.md`) are released and in the index.

## 5. Left out (for now)

- The protocol's unstable parts until they are stable: `session/fork`,
  archiving, `session/options` and `session/status`, prompt suggestions,
  cursors, providers and quota, `acp` MCP servers.
- Protocol versions beyond what the first agents send (v1 and v2 if
  claude-code-acp needs both), agents' environments and proxies.