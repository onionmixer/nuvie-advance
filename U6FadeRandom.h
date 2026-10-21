#ifndef __U6FadeRandom_h__
#define __U6FadeRandom_h__

#include <stdint.h>

// [U6 orig] 14A6A/149D7: native startup pixels have no corresponding DOS gameplay RNG calls.
// This instance-local output policy never reads or advances the game's random stream.
class U6FadeRandom
{
	uint32_t value;
public:
	explicit U6FadeRandom(uint32_t seed=0x55460001u) : value(seed) {}
	uint32_t next(uint32_t maximum)
	{
		value=value*1664525u+1013904223u;
		return (uint32_t)((uint64_t)value % ((uint64_t)maximum+1));
	}
};

#endif
