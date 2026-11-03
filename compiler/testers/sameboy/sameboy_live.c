/* The SameBoy tester, live: the gate's emulator, at the gate's version, drawing for the KEEL editor's viewport. It speaks
 * the desktop player's protocol (native/platform/desktop/src/editor_link.hpp), so Play and the replay gate run one core.
 * Usage: sameboy_live --frames FILE [--target T] [--sha256 HEX] [--seed N] [--molten MOLTEN --entry ENTRY] ROM
 * A .gbc ROM runs on a CGB, anything else on a DMG, each with SameBoy's own boot ROM from beside this program, set up as
 * sameboy_tester sets it up: no randomness, no key bounce.
 *
 * Frames go into FILE: 16 words of header (frame number, width, height, tick shown, ticks on the tape), then BGRA rows at
 * the machine's own 160x144, top first. Lines on stdin:
 *   k 1 Left          a key down by SDL scancode name (k 0 for up); the rest of the line is the name, so `Right Shift` works
 *   m Start Return    the key for a button, by the button's name: Right Left Up Down A B Select Start
 *   p 1, p 0, n, g N  pause, run, one tick while paused, go to tick N (back is a fresh start with the tape played again, fast)
 *   d                 the digest of the shown tick, as `molten replay` gives it for the tape so far, on a line of stdout
 *   w FILE, l FILE    save the tape there, or open one and go to its start, paused
 *   c and s lines are taken, and change nothing: there's no touch screen, and the editor scales the picture.
 *
 * A tick is one of the game's frames, and it starts where the game reads the pad: the write to JOYP that selects a row
 * after it was left with none. molten's runtime reads it once a frame, so the tick here is the `frame` of a replay, and a
 * tape is a molten-replay@1 of input.pad per frame from power-on, with the ROM's sha256: what `molten replay`, `molten
 * test` and test/replay_gate.sh take. Each tick's pad is set before the game reads it, so a tape plays back exactly.
 *
 * Audio goes out through SDL3 when it's built with KEEL_LIVE_SDL, and stops while paused or going to a tick. */
// SDL first: SameBoy's own headers, with GB_INTERNAL, take words SDL's use.
#ifdef KEEL_LIVE_SDL
#include <SDL3/SDL.h>
#endif
#define GB_INTERNAL
#include <Core/gb.h>
#include <Core/random.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

// --- What the editor asked for, from the stdin thread. ---

#define HELD_MAX 32
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char held[HELD_MAX][40];
static int held_count;
// Each button's key, by SDL scancode name, in GB_key_t order. The design's map: arrows, Z and X, Return and right Shift.
static const char* const button_names[GB_KEY_MAX] = {"Right", "Left", "Up", "Down", "A", "B", "Select", "Start"};
static char button_keys[GB_KEY_MAX][40] = {"Right", "Left", "Up", "Down", "Z", "X", "Right Shift", "Return"};
static volatile int gone, paused, steps, asked;
static volatile long long seek_to = -1;
static char save_to[PATH_MAX], open_from[PATH_MAX];

static void trim(char* s) {
  size_t n = strlen(s);
  while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
}

static const char* word_after(const char* s) {
  while (*s && !isspace((unsigned char)*s)) s += 1;
  while (*s && isspace((unsigned char)*s)) s += 1;
  return s;
}

static void key(const char* name, int down) {
  int at = -1;
  for (int i = 0; i < held_count; i += 1) {
    if (strcasecmp(held[i], name) == 0) at = i;
  }
  if (down && at < 0 && held_count < HELD_MAX) snprintf(held[held_count++], sizeof held[0], "%s", name);
  if (!down && at >= 0) memmove(held[at], held[--held_count], sizeof held[0]);
}

static void* read_editor(void* unused) {
  (void)unused;
  char line[PATH_MAX + 16];
  while (fgets(line, sizeof line, stdin) != NULL) {
    trim(line);
    const char* rest = word_after(line);
    pthread_mutex_lock(&lock);
    if (line[0] == 'k' && line[1] == ' ') {
      key(word_after(rest), atoi(rest) != 0);
    } else if (line[0] == 'm' && line[1] == ' ') {
      for (int b = 0; b < GB_KEY_MAX; b += 1) {
        size_t n = strlen(button_names[b]);
        if (strncasecmp(rest, button_names[b], n) == 0 && isspace((unsigned char)rest[n])) snprintf(button_keys[b], sizeof button_keys[0], "%s", word_after(rest));
      }
    } else if (line[0] == 'p') {
      paused = atoi(rest) != 0;
    } else if (strcmp(line, "n") == 0) {
      steps += 1;
    } else if (line[0] == 'g') {
      long long to = atoll(rest);
      seek_to = to < 0 ? 0 : to;
    } else if (strcmp(line, "d") == 0) {
      asked = 1;
    } else if ((line[0] == 'w' || line[0] == 'l') && line[1] == ' ') {
      snprintf(line[0] == 'w' ? save_to : open_from, PATH_MAX, "%s", rest);
    }
    pthread_mutex_unlock(&lock);
  }
  gone = 1;  // The editor closed the pipe: it's done with us.
  return NULL;
}

// The pad the held keys make, as the game reads it: J_RIGHT is bit 0, J_START bit 7. SameBoy never shows two opposite
// directions at once, so neither does the tape.
static uint8_t live_pad(void) {
  uint8_t pad = 0;
  pthread_mutex_lock(&lock);
  for (int b = 0; b < GB_KEY_MAX; b += 1) {
    for (int i = 0; i < held_count; i += 1) {
      if (strcasecmp(held[i], button_keys[b]) == 0) pad |= (uint8_t)(1 << b);
    }
  }
  pthread_mutex_unlock(&lock);
  if (pad & 1) pad &= (uint8_t)~2;
  if (pad & 4) pad &= (uint8_t)~8;
  return pad;
}

// --- The machine. ---

static GB_gameboy_t gb;
static const char *rom_path, *target = "gbc", *sha = "", *molten, *entry;
static unsigned long seed = 7;
static int cgb;
static char boot_path[PATH_MAX];
static uint32_t pixels[256 * 224], shown[256 * 224];
static int fresh;
// The tape: one pad a tick. `at` is the tick the game has reached, and `pending` says it's waiting to read its pad.
static uint8_t* tape;
static size_t tape_len, tape_cap;
static long long at;
static int pending, deselected = 1;

static uint32_t rgb_encode(GB_gameboy_t* g, uint8_t r, uint8_t gr, uint8_t b) {
  (void)g;
  return 0xFF000000u | (uint32_t)r << 16 | (uint32_t)gr << 8 | b;  // B, G, R, A in memory.
}

static void vblank(GB_gameboy_t* g, GB_vblank_type_t type) {
  (void)type;
  memcpy(shown, pixels, sizeof(uint32_t) * GB_get_screen_width(g) * GB_get_screen_height(g));
  fresh = 1;
}

static bool joyp_written(GB_gameboy_t* g, uint16_t addr, uint8_t data) {
  if (addr != 0xFF00) return true;
  int selects = (data & 0x30) != 0x30;
  if (selects && deselected && g->boot_rom_finished) pending = 1;
  deselected = !selects;
  return true;
}

static void quiet_log(GB_gameboy_t* g, const char* text, GB_log_attributes_t attributes) { (void)g, (void)text, (void)attributes; }

#ifdef KEEL_LIVE_SDL
static SDL_AudioStream* speaker;
static GB_sample_t heard[4096];
static size_t heard_count;
static int silent = 1;
static void sample(GB_gameboy_t* g, GB_sample_t* s) {
  (void)g;
  if (!silent && heard_count < sizeof heard / sizeof heard[0]) heard[heard_count++] = *s;
}
#endif

static const char* folder_of_program(void) {
  static char path[PATH_MAX];
  if (path[0]) return path;
#ifdef __APPLE__
  uint32_t size = sizeof path;
  if (_NSGetExecutablePath(path, &size) != 0) path[0] = 0;
#else
  ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
  path[n > 0 ? n : 0] = 0;
#endif
  char* slash = strrchr(path, '/');
  if (slash != NULL) *slash = 0;
  return path;
}

// A fresh machine, as at power-on. Going back starts from here.
static int power_on(void) {
  static int made;
  if (made) GB_free(&gb);
  made = 1;
  GB_init(&gb, cgb ? GB_MODEL_CGB_E : GB_MODEL_DMG_B);
  if (GB_load_boot_rom(&gb, boot_path) != 0) return fprintf(stderr, "sameboy_live: no boot ROM at %s\n", boot_path), 0;
  GB_set_vblank_callback(&gb, vblank);
  GB_set_pixels_output(&gb, pixels);
  GB_set_rgb_encode_callback(&gb, rgb_encode);
  GB_set_log_callback(&gb, quiet_log);
  GB_set_color_correction_mode(&gb, GB_COLOR_CORRECTION_MODERN_BALANCED);
  GB_set_rtc_mode(&gb, GB_RTC_MODE_ACCURATE);
  GB_set_emulate_joypad_bouncing(&gb, false);
  GB_set_write_memory_callback(&gb, joyp_written);
#ifdef KEEL_LIVE_SDL
  GB_set_sample_rate(&gb, 48000);
  GB_apu_set_sample_callback(&gb, sample);
#endif
  if (GB_load_rom(&gb, rom_path) != 0) return fprintf(stderr, "sameboy_live: can't load %s\n", rom_path), 0;
  at = 0, pending = 0, deselected = 1;
  return 1;
}

static void set_pad(uint8_t pad) {
  for (int b = 0; b < GB_KEY_MAX; b += 1) GB_set_key_state(&gb, (GB_key_t)b, (pad >> b) & 1);
}

static void record(uint8_t pad) {
  if ((size_t)at < tape_len) tape_len = (size_t)at;  // Going on by hand from an earlier tick cuts the tape there.
  if (tape_len == tape_cap) {
    tape_cap = tape_cap ? tape_cap * 2 : 4096;
    tape = realloc(tape, tape_cap);
  }
  tape[tape_len++] = pad;
}

// --- The frames file. ---

static const char* frames_path;
static uint8_t* mem;
static size_t mem_size;
static uint32_t frame_number;

static void show(void) {
  const unsigned w = GB_get_screen_width(&gb), h = GB_get_screen_height(&gb);
  const size_t bytes = (size_t)w * h * 4 + 64;
  if (bytes != mem_size) {
    if (mem != NULL) munmap(mem, mem_size);
    mem = NULL, mem_size = 0;
    int fd = open(frames_path, O_RDWR | O_CREAT, 0600);
    if (fd < 0 || ftruncate(fd, (off_t)bytes) != 0) return;
    void* m = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return;
    mem = m, mem_size = bytes;
  }
  memcpy(mem + 64, shown, (size_t)w * h * 4);
  volatile uint32_t* head = (volatile uint32_t*)mem;
  head[1] = w, head[2] = h, head[3] = (uint32_t)at, head[4] = (uint32_t)tape_len;
  __sync_synchronize();
  head[0] = ++frame_number;
}

// --- Tapes: molten-replay@1, input.pad when it changes. ---

// TO from FOLDER, both absolute: what a replay's `entry` is, so a tape moves with its project.
static void relative(const char* folder, const char* to, char* out, size_t size) {
  size_t i = 0, same = 0;
  for (; folder[i] && folder[i] == to[i]; i += 1) {
    if (folder[i] == '/') same = i + 1;
  }
  if (folder[i] == 0 && to[i] == '/') same = i + 1;
  out[0] = 0;
  for (const char* p = folder + same; *p; p += 1) {
    if (p[0] != '/' && (p[1] == '/' || p[1] == 0)) strncat(out, "../", size - strlen(out) - 1);
  }
  strncat(out, to + same, size - strlen(out) - 1);
}

static int write_tape(const char* file, const uint8_t* pads, size_t ticks, int entry_absolute) {
  FILE* f = fopen(file, "wb");
  if (f == NULL) return 0;
  fprintf(f, "{\n  \"schema\": \"molten-replay@1\",\n");
  if (entry != NULL) {
    char where[PATH_MAX], folder[PATH_MAX], from[PATH_MAX];
    snprintf(where, sizeof where, "%s", file);
    char* slash = strrchr(where, '/');
    if (slash != NULL) *slash = 0;
    if (entry_absolute || realpath(slash != NULL ? (where[0] ? where : "/") : ".", folder) == NULL) snprintf(from, sizeof from, "%s", entry);
    else relative(folder, entry, from, sizeof from);
    fprintf(f, "  \"entry\": \"%s\",\n", from);
  }
  fprintf(f, "  \"target\": \"%s\",\n  \"seed\": %lu,\n  \"frames\": %zu,\n  \"inputs\": [", target, seed, ticks);
  uint8_t was = 0;
  int first = 1;
  for (size_t i = 0; i < ticks; i += 1) {
    if (pads[i] == was) continue;
    fprintf(f, "%s\n    {\"frame\": %zu, \"set\": \"input.pad\", \"value\": %u}", first ? "" : ",", i, pads[i]);
    was = pads[i], first = 0;
  }
  fprintf(f, "%s],\n  \"rom\": \"sha256:%s\"\n}\n", first ? "" : "\n  ", sha);
  return fclose(f) == 0;
}

static const char* number_after(const char* text, const char* name, const char* end, long long* out) {
  char key[32];
  snprintf(key, sizeof key, "\"%s\"", name);
  const char* p = strstr(text, key);
  if (p == NULL || (end != NULL && p >= end)) return NULL;
  p = strchr(p + strlen(key), ':');
  if (p == NULL) return NULL;
  *out = strtoll(p + 1, NULL, 10);
  return p;
}

// A tape this wrote, or any replay of input.pad: `frames` long, each pad held until the next.
static int read_tape(const char* file) {
  FILE* f = fopen(file, "rb");
  if (f == NULL) return 0;
  char* text = NULL;
  size_t size = 0, got;
  char chunk[65536];
  while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
    text = realloc(text, size + got + 1);
    memcpy(text + size, chunk, got);
    size += got;
  }
  fclose(f);
  if (text == NULL) return 0;
  text[size] = 0;
  const char* inputs = strstr(text, "\"inputs\"");
  const char* open = inputs != NULL ? strchr(inputs, '[') : NULL;
  const char* close = open != NULL ? strchr(open, ']') : NULL;
  long long frames = -1;
  if (strstr(text, "molten-replay@1") == NULL || close == NULL || (number_after(text, "frames", inputs, &frames) == NULL && number_after(close, "frames", NULL, &frames) == NULL) || frames < 0) {
    free(text);
    return 0;
  }
  uint8_t* pads = calloc((size_t)frames + 1, 1);
  uint8_t pad = 0;
  long long from = 0;
  for (const char* p = strchr(open, '{'); p != NULL && p < close; p = strchr(p + 1, '{')) {
    const char* end = strchr(p, '}');
    long long frame = 0, value = 0;
    if (end == NULL || !number_after(p, "frame", end, &frame) || !number_after(p, "value", end, &value)) continue;
    for (; from < frame && from < frames; from += 1) pads[from] = pad;
    pad = (uint8_t)value;
  }
  for (; from < frames; from += 1) pads[from] = pad;
  free(tape);
  tape = pads, tape_len = tape_cap = (size_t)frames;
  if (tape_cap == 0) tape_cap = 1;
  free(text);
  return 1;
}

// `d`: the tape up to the shown tick goes through `molten replay`, whose digest is the one the gate holds it to.
struct Asked {
  long long tick;
  uint8_t* pads;
};

static void* digest(void* p) {
  struct Asked* a = p;
  char line[1024] = "";
  if (molten == NULL || entry == NULL) {
    snprintf(line, sizeof line, "{\"frames\":%lld,\"digest\":null,\"why\":\"molten play was given no --entry, so there's no game to replay\"}", a->tick);
  } else {
    char file[PATH_MAX];
    const char* tmp = getenv("TMPDIR");
    snprintf(file, sizeof file, "%s/sameboy-live-%d-%lld.replay.json", tmp != NULL && *tmp ? tmp : "/tmp", (int)getpid(), a->tick);
    char run[PATH_MAX * 2 + 64];
    snprintf(run, sizeof run, "'%s' replay '%s' --json 2>/dev/null", molten, file);
    FILE* out = write_tape(file, a->pads, (size_t)a->tick, 1) ? popen(run, "r") : NULL;
    char said[1 << 16];
    size_t n = out != NULL ? fread(said, 1, sizeof said - 1, out) : 0;
    said[n] = 0;
    if (out != NULL) pclose(out);
    unlink(file);
    const char* d = strstr(said, "\"digest\"");
    const char* q = d != NULL ? strchr(d + 8, '"') : NULL;
    const char* e = q != NULL ? strchr(q + 1, '"') : NULL;
    long long frames = -1, tick = -1;
    number_after(said, "frames", NULL, &frames);
    number_after(said, "tick", NULL, &tick);
    if (e != NULL) snprintf(line, sizeof line, "{\"frames\":%lld,\"tick\":%lld,\"digest\":\"%.*s\"}", frames, tick, (int)(e - q - 1), q + 1);
    else snprintf(line, sizeof line, "{\"frames\":%lld,\"digest\":null,\"why\":\"molten replay gave no digest\"}", a->tick);
  }
  printf("tick %lld %s\n", a->tick, line);
  fflush(stdout);
  free(a->pads);
  free(a);
  return NULL;
}

static long long now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
}

static void nap(long long ns) {
  struct timespec t = {ns / 1000000000LL, ns % 1000000000LL};
  nanosleep(&t, NULL);
}

int main(int argc, char** argv) {
  for (int i = 1; i < argc; i += 1) {
    const char* s = argv[i];
    const char* v = i + 1 < argc ? argv[i + 1] : NULL;
    if (strcmp(s, "--frames") == 0 && v) frames_path = v, i += 1;
    else if (strcmp(s, "--target") == 0 && v) target = v, i += 1;
    else if (strcmp(s, "--sha256") == 0 && v) sha = v, i += 1;
    else if (strcmp(s, "--seed") == 0 && v) seed = strtoul(v, NULL, 0), i += 1;
    else if (strcmp(s, "--molten") == 0 && v) molten = v, i += 1;
    else if (strcmp(s, "--entry") == 0 && v) entry = v, i += 1;
    else if (s[0] != '-' && rom_path == NULL) rom_path = s;
    else return fprintf(stderr, "sameboy_live: unknown option %s\n", s), 2;
  }
  if (frames_path == NULL || rom_path == NULL) {
    fprintf(stderr, "usage: sameboy_live --frames FILE [--target T] [--sha256 HEX] [--seed N] [--molten MOLTEN --entry ENTRY] ROM\n");
    return 2;
  }
  size_t n = strlen(rom_path);
  cgb = n > 4 && strcasecmp(rom_path + n - 4, ".gbc") == 0;
  snprintf(boot_path, sizeof boot_path, "%s/%s", folder_of_program(), cgb ? "cgb_boot.bin" : "dmg_boot.bin");
  GB_random_set_enabled(false);
  if (!power_on()) return 1;
#ifdef KEEL_LIVE_SDL
  SDL_SetHint(SDL_HINT_APP_NAME, "KEEL");
  if (SDL_Init(SDL_INIT_AUDIO)) {
    const SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, 48000};
    speaker = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (speaker != NULL) SDL_ResumeAudioStreamDevice(speaker);
  }
  if (speaker == NULL) fprintf(stderr, "sameboy_live: no sound: %s\n", SDL_GetError());
#else
  fprintf(stderr, "sameboy_live: built with no SDL3, so it plays no sound\n");
#endif
  pthread_t reader;
  pthread_create(&reader, NULL, read_editor, NULL);
  pthread_detach(reader);

  // Real time is the machine's clock against the wall's: 8 MHz units, as SameBoy counts them.
  long long ran_ns = 0, began = now_ns();
  long long going = -1;  // The tick being gone to, fast.
  int was_running = 0;
  while (!gone) {
    pthread_mutex_lock(&lock);
    const long long to = seek_to;
    seek_to = -1;
    char saving[PATH_MAX], opening[PATH_MAX];
    snprintf(saving, sizeof saving, "%s", save_to);
    snprintf(opening, sizeof opening, "%s", open_from);
    save_to[0] = open_from[0] = 0;
    const int digest_asked = asked;
    asked = 0;
    pthread_mutex_unlock(&lock);
    if (to >= 0) {
      going = to > (long long)tape_len ? (long long)tape_len : to;
      if (going < at || (going == at && !pending)) power_on();
    }
    if (saving[0]) {
      if (write_tape(saving, tape, tape_len, 0)) printf("Saved the tape, %zu ticks, to %s\n", tape_len, saving);
      else printf("Couldn't save the tape to %s\n", saving);
      fflush(stdout);
    }
    if (opening[0]) {
      if (read_tape(opening)) {
        printf("Opened the tape %s, %zu ticks\n", opening, tape_len);
        power_on();
        paused = 1, going = 0;
      } else {
        printf("Couldn't open the tape %s: it isn't a molten-replay@1 of input.pad\n", opening);
      }
      fflush(stdout);
    }
    if (digest_asked) {
      struct Asked* a = malloc(sizeof *a);
      a->tick = at;
      a->pads = malloc(tape_len + 1);
      memcpy(a->pads, tape, tape_len < (size_t)at ? tape_len : (size_t)at);
      pthread_t t;
      pthread_create(&t, NULL, digest, a);
      pthread_detach(t);
    }

    int running = 1;
    if (pending) {
      // The game is about to read its pad: this tick's pad goes in first, from the tape or the keys.
      if (going >= 0 && at == going) going = -1, show();
      int from_tape = going >= 0;
      if (going < 0) {
        pthread_mutex_lock(&lock);
        running = !paused || steps > 0;
        if (paused && steps > 0) steps -= 1, from_tape = at < (long long)tape_len;
        pthread_mutex_unlock(&lock);
      }
      if (running) {
        uint8_t pad = from_tape ? tape[at] : live_pad();
        if (!from_tape) record(pad);
        set_pad(pad);
        at += 1, pending = 0;
      }
    }
    const int live = running && going < 0 && !paused;
#ifdef KEEL_LIVE_SDL
    if (speaker != NULL && silent != !live) {
      silent = !live, heard_count = 0;
      if (silent) SDL_ClearAudioStream(speaker);
    }
#endif
    if (!running) {
      if (was_running) show();
      was_running = 0;
      nap(2000000);
      continue;
    }
    if (!was_running || !live) began = now_ns() - ran_ns;
    was_running = 1;
    if (live && ran_ns > now_ns() - began) {
      nap(1000000);
      continue;
    }
    // A millisecond of the machine, or a tick's start, whichever comes first. Going to a tick doesn't wait for the wall.
    long long cycles = 0;
    while (!pending && cycles < (live ? 8388 : 8388 * 64)) cycles += GB_run(&gb);
    ran_ns += cycles * 1000000000LL / 8388608;
    if (live && now_ns() - began - ran_ns > 100000000LL) began = now_ns() - ran_ns;  // Far behind: catch up, not race.
    if (fresh && going < 0) show();
    fresh = 0;
#ifdef KEEL_LIVE_SDL
    if (speaker != NULL && heard_count > 0) {
      if (SDL_GetAudioStreamQueued(speaker) < 48000 * 4 / 5) SDL_PutAudioStreamData(speaker, heard, (int)(heard_count * sizeof heard[0]));
      heard_count = 0;
    }
#endif
  }
  return 0;
}
