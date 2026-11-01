// What a cut calls, with no machine behind it: enough for a rule-only cut to run on the host and in a bare ROM.
#ifndef MOLTEN_RT_H
#define MOLTEN_RT_H
#include <stdint.h>
#include <string.h>
#ifdef __SDCC
#include <gb/gb.h>
#include <gb/cgb.h>
#endif
#define MOLTEN_QUEUE 8
static uint8_t input_pad;
static uint32_t w_tick;
static void rt_overflow(uint8_t what) { (void)what; }
static void rt_save(const void* from, uint16_t size) { (void)from; (void)size; }
static void rt_draw_begin(void) {}
static void rt_draw_end(void) {}
#define rt_min(a, b) ((a) < (b) ? (a) : (b))
#endif
