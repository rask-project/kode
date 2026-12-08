# Example Tools

A **data-only plugin**: no QML, no C++, nothing to build — just the manifest
contributing a language server, a formatter and a linter
([docs/PLUGINS.md](../../docs/PLUGINS.md), section 6).

## Load it

With the app of this build, pointing at this folder:

```sh
build/Qt_6_12_0_for_macOS_Debug/Kode.app/Contents/MacOS/Kode --plugin-folder examples/example-tools
```

(or `KODE_PLUGIN_PATH=examples/example-tools`, or Settings > Plugins > Install…
once it is zipped as any plugin's).

## What it contributes

| Kind            | Syntax | Command                                |
| --------------- | ------ | -------------------------------------- |
| Language server | Python | `ruff server`                          |
| Formatter       | Python | `ruff format --stdin-filename {file} -` |
| Linter          | Bash   | `shellcheck -f gcc {file}`             |

The programs are looked for as the user's own are — in Settings > Language
Servers' search folders, then the login shell's PATH. An entry whose program
is missing contributes nothing (and a server's missing program takes its
syntax's server away, as a custom server's does).

The plugins' entries come after the user's own and before the built-in
tables: with `ruff` and `shellcheck` installed, the formatter and the linter
here match the built-ins', while the Python server is one Kode has none of
built-in for (pyright and pylsp, both absent, are) — open a `.py` file and
the status bar shows ruff at work.

## Notes

- The manifest's format asks for a `module` even of a plugin with no code;
  this one is never loaded (the plugin has no commands, syntaxes or folders
  to activate on), so the name is never used.
- Turning the plugin off (Settings > Plugins) takes its three entries away;
  safe mode (`--safe-mode`, or ⌥ held at launch) loads none.