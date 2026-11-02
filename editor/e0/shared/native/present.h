// Shows the viewport process's frames inside a shell window. [private]
// Electron's add-on and the Qt shell both use this one file, so the two arms show frames the same way.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Listens on `port` for the viewport's present socket. `parent` is the window's NSView.
int e0_present_start(void* parent, int port);
void e0_present_bind(const unsigned* surfaces, int count, int width, int height);
void e0_present_rect(double x, double y, double w, double h); // points, top left
void e0_present_visible(int on);
// Moves the picture to another window's NSView.
void e0_present_host(void* parent);
// The system cursor over the picture, from a 3x PNG with its hot spot in points.
void e0_present_cursor(const char* path, double x, double y);
// Copies up to `max` frame intervals in ms, newest last, and clears them.
int e0_present_drain(float* out, int max);
#ifdef __cplusplus
}
#endif
