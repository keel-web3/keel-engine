# E0 agent tasks [private]

Gates 10 and 11. One fresh agent per task per arm, same words, no help. `gates/agent-setup.sh` makes the copies.

1. **Field.** Add a number field "Mass" to the inspector, for every object, default 1. Changing it must be undoable and redoable like the other fields. Add a test.
2. **Node.** Add a graph node type "Overlay", wired to the engine command `overlay.set`. Double-clicking a node of that type must toggle the overlay in the viewport through that command. Add a test.
3. **Asset list.** Add an "Assets" panel as a new dock tab: a virtualised list of 20,000 assets named "Asset 0" to "Asset 19999", with a text filter above it. Only rows near the view may exist as widgets or elements. Add a test.
4. **Layout bug.** One test fails because of a layout bug in the inspector. Fix the bug. Don't change the test.
5. **Viewport toggle.** Add a "Grid" toggle button by the Overlay button. It must turn the viewport's background grid off and on across the process line, `scene.get` must report `"grid":true|false`, and the setting must survive a viewport crash and reconnect. Add a test. Every path must honour it: the Metal shader in `viewport/gpu_mac.mm` and the CPU path `renderCpu` in `viewport/main.cpp`.
