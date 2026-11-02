/* Stand-in for Mesa's freedreno disasm.h and shader stage enum: just what disasm-a2xx.c needs to build alone. */
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
typedef enum { MESA_SHADER_VERTEX = 0, MESA_SHADER_FRAGMENT = 4 } mesa_shader_stage;
enum debug_t { PRINT_RAW = 0x1, PRINT_VERBOSE = 0x2 };
int disasm_a2xx(const uint32_t *dwords, int sizedwords, int level, mesa_shader_stage type);
void disasm_a2xx_set_debug(enum debug_t debug);
