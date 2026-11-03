# Molten for VS Code

Highlighting for `.mol` files, from one TextMate grammar that Monaco loads too. The grammar's words come from the
compiler's parser, and `compiler/test/run.mjs` holds the two together.

Build the package with `npx @vscode/vsce package` in this folder. Install it with
`code --install-extension molten-VERSION.vsix`.
