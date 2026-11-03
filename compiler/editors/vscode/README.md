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
  "paths": ["${KEEL_ENGINE:-../../../../keel-engine}/compiler/examples"]
}
```

A path is relative to `molten.json`. `${NAME}` is an environment variable, and an unset one is an error that says
so, unless the path gives a fallback as `${NAME:-../keel-engine}`. VS Code started from the Dock doesn't see your
shell's variables, so a fallback keeps the editor working. `lint` and `fmt` only touch the project's own files, never
a module found through a path. With no `molten.json`, the `molten.modulePaths` setting does the same for the editor,
as `MOLTEN_PATH` does on the command line.
