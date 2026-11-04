// Agent activity (M14): one log that agents and molten write to, so the editor can show live what each agent is doing
// and which files it touches, and send an agent a note. Each event is one keel-activity@1 line in
// ACTIVITY/YYYY-MM-DD.jsonl (the UTC day), where ACTIVITY is KEEL_ACTIVITY_DIR, else ~/.keel/activity:
//   {"schema":"keel-activity@1","t":"2026-11-03T14:02:11.123Z",
//    "agent":{"id":"...","name":"...","provider":"claude-code|codex|agent|person|..."},"parent":null,
//    "project":"/abs/project","cwd":"/abs/worktree","branch":"sprint/x","kind":"edit","files":["src/a.mol"],
//    "text":"fmt --write: 1 file"}
// kind is start, step, edit, run, result, done, blocked or note. parent and branch are null when there's none. files
// are relative to cwd when they're under it. A note adds "to" (the agent it's for); a delivery is a result with "of"
// (the note's t). "more" is there only when files were left out to keep the line short.
// A line is one write(2) on an O_APPEND descriptor, at most 4096 bytes, so writers in many processes never tear or
// interleave one. A day's file stops taking lines at 16 MiB. Nothing deletes old days. ACTIVITY/cursors/ holds the
// hook's per-agent read position for notes.
// Lines hold paths and short text only: never a file's contents, an environment value other than the agent's own
// identity, or anything that looks like a key or token (that's written [redacted]).
// compiler/tools/activity-hook.mjs writes the same lines from Claude Code's hooks, and hands an agent its notes.
#pragma once
#include <string>

namespace molten {

// A file this command wrote, for its activity line.
void activity_touch(const std::string& path);

// main: after a command, one line when it was one that changes files (fmt --write, lint --fix, project set|unset,
// build, tools install|remove|update, new, step --save, replay --save|--update|--mark-fail, import with a sidecar written).
void activity_after(int argc, char** argv, int code);

// molten activity [--follow] [--since T] [--project P] [--agent A] [--json], molten activity post KIND TEXT, and
// molten activity note TO TEXT.
int run_activity(int argc, char** argv);

}  // namespace molten
