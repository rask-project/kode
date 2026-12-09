# Kode — Agents (the ACP, the `kode-agents` plugin)

A plan for AI agents in Kode over the Agent Client Protocol (ACP), stage P10
of the plugins (`docs/PLUGINS.md`, section 11). Everything here is the
plugin, over the SDK — no ACP code in Kode's core. The SDK already speaks
it: `JsonRpc`'s `Lines` framing is ACP's (JSON-RPC 2.0, one message a line,
on the process's stdio), `Process` runs where the folder is (a host,
through its agent), `Http` fetches, `Secrets` keeps keys, `Workspace`
compares and opens, `ViewRef` edits in one undo step.

Status: **in progress** — A0–A3 done, A4 under way. Stages are marked ✅ done · 🚧 in
progress · ⬜ not started.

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
| A3 — The client side: files, permissions, terminals | ⬜ |
| A4 — Context: document, selection, problems; the host | ⬜ |
| A5 — Tests, the guide, the release | ⬜ |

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

### A4 — Context and the host 🚧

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

### A5 — Tests, the guide, the release ⬜

A stand-in ACP server in the plugin (as Qt Creator's `testserver`) the tests
drive end to end (a session, a streamed turn, a write accepted in the
diff); `tst_agents`; the plugin's CI; the release to the index; the guide
(`docs/GUIDE.md`, as the others'). **Done when:** the tests pass in CI and
the plugin is in the index.

## 5. Left out (for now)

- Binary distributions (Qt Creator's `dlwrapper`: download, extract, cache)
  — the entry's install link instead; add it if an agent needs it.
- The registry's automatic refresh (Qt Creator refreshes when an
  always-allow is remembered) — a manual refresh in A0, the refresh itself
  later.
- Protocol versions beyond what the first agents send (v1 and v2 if
  claude-code-acp needs both), agents' environments and proxies.