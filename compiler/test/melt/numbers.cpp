#include <cstdint>
#include <vector>
const int OCT = 010;
int u8_plus_literal(uint8_t a) { return a + 1; }
int u8_plus_u8(uint8_t a, uint8_t b) { return a + b; }
bool u8_diff_negative(uint8_t a, uint8_t b) { return a - b < 0; }
int u8_plus_u16(uint8_t a, uint16_t b) { return a + b; }
bool u8_less_u16(uint8_t a, uint16_t b) { return a < b; }
int pick_u8_u16(bool c, uint8_t a, uint16_t b) { return c ? a : b; }
uint32_t u16_times_u16(uint16_t a, uint16_t b) { return a * b; }
uint32_t nibbles(uint8_t a, uint8_t b) { return (a << 4) | b; }
int u16_shift(uint16_t a) { return a << 8; }
double real_of_product(uint8_t a, uint8_t b) { return double(a * b); }
int auto_keeps_u8(uint8_t a) { auto b = a; return b + b; }
unsigned char uchar_cast(int a) { return static_cast<unsigned char>(a); }
unsigned char uchar_add(unsigned char a) { return a + 10; }
int64_t auto_shift() { auto x = 1LL << 40; return x; }
uint64_t u32_times_ull(uint32_t a) { return a * 5ULL; }
uint64_t u32_plus_ull(uint32_t a) { return a + 1ull; }
int64_t i32_times_ll(int a) { return a * 3LL; }
int64_t i32_plus_l(int a) { return a + 1LL; }
int octal() { return 010; }
int octal_sum(int a) { return a + 010; }
int same_sign_mix(int a, unsigned b) { return a < b ? 1 : 0; }
int u32_to_int(uint32_t a) { return a; }
uint8_t u8_wraps_same(uint8_t a) { a += 200; return a; }
double half(int a) { return a / 2.0; }
int trunc_neg(double x) { return int(x); }
uint32_t mul_add_u32(uint32_t a, uint32_t b) { return a * 31u + b; }
int64_t widen_mul(int a, int b) { int64_t c = a * b; return c; }
short short_add(short a, short b) { return a + b; }
unsigned short ushort_neg(unsigned short a) { return -a; }
signed char schar_add(signed char a) { return a + 100; }
long long_mul(long a) { return a * 4294967296L; }
unsigned long ulong_add(unsigned long a) { return a + 1ul; }
int counted(unsigned n) { int s = 0; for (int i = 0; i < n; ++i) s = i - 5 < 0 ? 1 : 2; return s; }
const uint64_t KHEX = 0xFFFF'FFFFULL;
uint64_t masked(uint64_t a) { return a & KHEX; }
