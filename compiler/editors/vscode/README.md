# Molten for VS Code

Highlighting for `.mol` files, from one TextMate grammar that Monaco loads too. The grammar's words come from the
compiler's parser, and `compiler/test/run.mjs` holds the two together.

Build the package with `npx @vscode/vsce package` in this folder. Install it with
`code --install-extension molten-VERSION.vsix`.

## Modules from other folders

A game that `use`s modules kept somewhere else (the space game uses `space.flight` from the engine's
`compiler/examples`) names those folders in its `molten.json`, so `check`, `build`, `lint` and the editor all find them:

```json
{
  "schema": "molten-project@1",
  "paths": ["${KEEL_ENGINE}/compiler/examples"]
}
```

A path is relative to `molten.json`. `${NAME}` is an environment variable, and an unset one is an error that says
so, unless the path gives a fallback as `${NAME:-../keel-engine}`. With no variable, `${KEEL_ENGINE}` falls back to
the engine checkout `molten` was built in, else `~/.keel/engine`. VS Code started from the Dock doesn't see your
shell's variables, so the `molten.engine` setting can say it instead. `lint` and `fmt` only touch the project's own
files, never a module found through a path. With no `molten.json`, the `molten.modulePaths` setting does the same for
the editor, as `MOLTEN_PATH` does on the command line.

## Projects

`molten new NAME` makes a project that builds and plays: `molten.json`, `src/game.mol`, `replays/` and `assets/`.
`molten new NAME --example space` copies an example from `molten examples` and makes it yours: its name, title and
saves id, with its module paths written to hold from where it lands. `molten project [PATH] --json` is everything an
editor needs to open one: entry, modules, targets with the sections each plays, replays and assets.
