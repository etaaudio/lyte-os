/* Near-silent music: 1 to 100 steps of 24 bit (under -98 dB), or 1 to 2 steps of 16 bit (about -84 dB). Never 0, and different every time. */
#include <stdint.h>
static inline uint32_t mix(uint32_t x) { x += 0x9e3779b9u; x = (x ^ x >> 16) * 0x85ebca6bu; x = (x ^ x >> 13) * 0xc2b2ae35u; return x ^ x >> 16; }
static inline int32_t tone(uint32_t i, int ch, int bytes) { uint32_t m = mix(i * 2 + (uint32_t)ch); int32_t v = (int32_t)(m >> 8) % (bytes == 3 ? 100 : 2) + 1; return m & 1 ? v : -v; }
