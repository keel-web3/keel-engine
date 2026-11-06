# Running-world camera link

`cam use editor` selects the free Scene camera. `cam use game` restores the
live game camera or the app's own view when it declares no camera lines. The
commands select a view on the current App; they do not pause, run, seek, reset,
change the selection or reload the level. They work while paused or playing,
including tick 0. `cam orbit`, `pan`, `fly`, `zoom`, `look` and `frame` move
the editor camera. Picks and outlines use the chosen projection.

The existing `edit on` still stops to edit: it seeks tick 0 and pauses.
`edit off` still runs. Edit and Play each retain a camera choice; edit starts
on editor each time and Play starts on game. Camera choice within either mode
is independent of the simulation state. Scene camera input does not go to the
game; held pad/key input must return to neutral before game input resumes.

Send one line on the existing `KEEL_EDITOR_FRAMES` stdin link and wait for its
`cam` reply. Example for an app with no declared cameras, paused at tick 12:

```
cam use editor
cam {"frame": 42, "tick": 12, "selection": "shape#tower", "paused": true, "view_applied": true, "using": "editor", "editing": false}
cam use game
cam {"frame": 43, "tick": 12, "selection": "shape#tower", "paused": true, "view_applied": true, "using": "game", "editing": false, "camera": null}
```

`frame` is the frame showing the response, `tick` is that frame's simulation
tick, `selection` is the current object or UI ID or null, and `paused` is the
link's pause state. `view_applied: false` means the App did not accept the
requested editor or declared-camera override; a caller must not claim that
view is displayed. A game with declared cameras includes its live camera frame
in the game reply. Unsupported names and malformed lines return `Refused ...`.
While playing, successive replies can report different ticks.

The real-link check uses the existing camera-free shape-level fixture and its
actual desktop App, not the stand-in host:

```
molten build --target steam-mac --play compiler/test/shapes/field.mol -o /tmp/e4-camera-app
node compiler/test/cameras/native.mjs /tmp/e4-camera-app/KEEL.app/Contents/MacOS/KEEL compiler/test/shapes/field.level.json [EVIDENCE_DIR]
```

The runner needs a working GPU and editor link. It compares a separate control
App's normalized objects and digest at controlled ticks, verifies the level's
bytes, compares game and Scene pixels, picks and outlines the framed tower,
checks both choices while the clock runs, and checks the recorded tape for
Scene clicks and held keys across a switch back to game. It removes its frame
files and closes both Apps. Space and a game with declared cameras need separate native
integration checks; this fixture has no declared camera lines. The runner and
contract remain subject to the native gate on the candidate build.

An optional third argument retains eight raw editor frame files and an
`index.json`: game, framed Scene, moved Scene and restored game at ticks 0 and
12. Each file includes the 64-byte editor frame header followed by BGRA rows;
the index records its filename, view, width, height, tick and frame number.
The index is updated as frames are captured, so a failed run can retain
partial evidence. Use a new directory: existing index or frame files are not
overwritten. Without this argument, only temporary frames are written and
they are removed on exit.

The editor link and camera dispatch are compiled for non-Windows native hosts
(`!_WIN32`), including macOS and Linux. A native Windows build does not expose
this link; running a Linux build under WSL exercises the Linux host, not the
Windows host.
