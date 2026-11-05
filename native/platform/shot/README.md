# Native capture identity and tapes

Play-enabled desktop builds can record a tape for `keel_app_shot`. The tape's
`source` digest identifies the generated game's program, host and built level.
Its `render` digest identifies the compatible native capture sources. Capture
summaries report `sourceIdentity`, `renderSourceIdentity`, `renderSourceScope`
and, for a tape, `tapeRenderSourceIdentity`.

`keel-render-sources@2` inventories engine native and compiler source, app glue,
private and selected pack native source, and the private plugin manifest. It
includes build descriptions, source code and shader files. Files of any format
in named `assets`, `asset`, `data`, `resources`, `shaders`, `vectors`,
`manifest`, `textures`, `fonts`, `audio`, `images` or `models` directories are
source data, including binary assets; common compiler products remain excluded.
The checked-in generated shader headers
`gpu/src/generated/gles_text.inc`, `gpu/src/generated/shaders.inc` and private
`rictus/gpu/src/generated/house.inc` are explicitly inventoried. Other
generated trees, build directories, caches, tests, and common compiler or build
products are excluded without descending into those directories.

A game's `ENTRY.app.cmake` may name required source files outside those data
directories. Each entry uses a portable stable name and an absolute file path;
only the name and file bytes enter the digest:

```cmake
list(APPEND KEEL_CAPTURE_SOURCE_INPUTS "mesh=${CMAKE_CURRENT_LIST_DIR}/ship.kbin")
```

Give each extra file a distinct stable name. Missing files, duplicate names and
symlink source directories fail configuration. The inventory does not identify
the executable, compiler version, system libraries or graphics driver.

A legacy tape with a valid `source` but no `render` record can be replayed in
non-exact mode; its summary says `tapeRenderSourceIdentity: unavailable`.
Exact capture refuses it because its renderer is unknown. A tape with a
recorded `render` digest that differs from the build is refused in either
mode. In particular, tapes written with the earlier `keel-render-sources@1`
inventory must be recorded again for `@2`; never edit a tape's identity to
make it match.

To make a new tape after building the **final integrated sources** and a
play-enabled desktop App, run:

```sh
python3 native/platform/shot/test/record_tape.py \
  --app /absolute/path/to/desktop-executable --output /absolute/path/to/new-tape.txt \
  --seed 7 --ticks 60 --tap-center
```

The script starts the real desktop App with recording enabled, pauses and steps
it through the editor link, and asks that App to save the tape. It sets
`KEEL_NO_REPLAY=1`, so manual Play does not import replay controls. The output
path must not already exist. It prints the tape and App SHA-256s, tick count,
seed, and source/render identities; it does not rewrite any tape fields. Omit
`--seed` to retain the App's default. Use `keel_app_shot` or `molten shot` on
that saved tape to verify capture summaries and exact pictures.
