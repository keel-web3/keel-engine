# Running-world camera work

This is an implementation note, not a supported editor contract. At engine
51ac9e193d9cfd56a0e219486d36dbf87f8bcdd3, `cam use editor` does not select
the Scene camera during Play. Do not use it to switch the editor's tabs yet.

The link accepts `cam use editor` and `cam use game` on stdin. Its current
implementation in `editor_cameras.hpp` keeps separate edit and Play choices,
maps editor to game outside edit mode, refuses game in edit mode, and refuses
both when the app declares no camera lines. `edit on` in `desktop_main.cpp`
also goes to tick 0 and pauses; `edit off` runs. Those explicit edit commands
must keep their existing semantics, but tab camera selection cannot use them.

The implementation needs a camera choice independent of edit and pause state.
The chosen editor camera must be installed with `App::view_from` on the same
App before every scene draw, including the auxiliary draws for picks and
outlines. Restore the app's own view for game mode, including an app with its
own `game_camera`/`view_from` and no declared camera lines. Update the outline
cache key and extension projection to reflect the camera actually used.
Camera movement and frame commands must update that view while playing.

The host currently suppresses link clicks only when `editing` is true, and
reads keyboard and pad input separately. Suppress gameplay input while the
editor camera is selected without pausing the simulation, and account for
held keys across mode switches. Keep selection and level identity intact.
Replies need the current tick, camera, selection, edit and pause/run state;
the exact JSON is pending implementation and native verification.

For the real-link regression, start an actual native App with
`KEEL_EDITOR_FRAMES` set, and drive stdin one acknowledged command at a
time. The existing link supports `p 1`, `n`, `d`, `sel ID`, `? X Y` and
`cam ...`; its frame header stores the frame number, dimensions and tick.
At tick 0 and mid-play compare normalized state and digest before and after
game/editor/game, then compare the expected state after a controlled tick.
Save images before and after editor camera movement, verify the changed Scene
projection, pick and outline, and check the selected ID persists. Include a
camera-free app and one with its own camera. The stand-in camera and view hosts
do not prove this native rendering or input behavior.
