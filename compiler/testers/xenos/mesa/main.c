/* xenos-disasm vs|ps FILE: disassembles a file of little-endian microcode dwords with Mesa's a2xx disassembler. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disasm.h"

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  FILE *f = fopen(argv[2], "rb");
  if (!f) return 2;
  static uint32_t words[4096];
  size_t n = fread(words, 4, 4096, f);
  fclose(f);
  disasm_a2xx_set_debug(PRINT_RAW);
  return disasm_a2xx(words, (int)n, 0, strcmp(argv[1], "vs") == 0 ? MESA_SHADER_VERTEX : MESA_SHADER_FRAGMENT);
}
