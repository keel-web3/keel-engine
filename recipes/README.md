# Recipes

Generators in the checked subset and the target profiles in `targets/`.

A module can't import this folder, because recipe inputs ban `..`. Generated copies go into `packages/`.

`typecheck`, `test`, `quality` and `native:origin` already cover this folder.
