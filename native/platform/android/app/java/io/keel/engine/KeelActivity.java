package io.keel.engine;

import org.libsdl.app.SDLActivity;

/** SDL's activity, with everything in libmain.so and the launch's `args` extra as the program's arguments. */
public class KeelActivity extends SDLActivity {
  @Override
  protected String[] getLibraries() {
    return new String[] {"main"};
  }

  @Override
  protected String[] getArguments() {
    String args = getIntent().getStringExtra("args");
    return args == null || args.isEmpty() ? new String[0] : args.trim().split("\\s+");
  }
}
