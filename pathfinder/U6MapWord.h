#ifndef U6_MAP_WORD_H
#define U6_MAP_WORD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// [U6 orig] plan 109i-42 §93: 0x17F95..0x17FA5 reads MAP at 0x5400 for word level FFFF.
// 0x18B37 selects 32x32 chunk numbers; CHUNKS holds 8x8 bytes per chunk.
namespace U6MapWord {
inline bool decode(const uint8_t *table, size_t table_size, const uint8_t *chunks,
                   size_t chunk_size, uint8_t *tiles)
{
	if(!table || table_size < 0x600 || !chunks || !tiles)
		return false;
	unsigned ids[1024];
	for(unsigned i = 0; i < 1024; i++)
	{
		unsigned p = i * 3 / 2;
		unsigned word = table[p] | (unsigned(table[p + 1]) << 8);
		// 0x18BEA uses SAR for the odd entry: negative chunk numbers need the original memory image.
		if((i & 1) && (word & 0x8000))
			return false;
		ids[i] = (i & 1) ? word >> 4 : word & 0xFFF;
		if(size_t(ids[i]) * 64 + 64 > chunk_size)
			return false;
	}
	for(unsigned i = 0; i < 1024; i++)
		for(unsigned y = 0; y < 8; y++)
			memcpy(tiles + ((i / 32) * 8 + y) * 256 + (i % 32) * 8,
			       chunks + ids[i] * 64 + y * 8, 8);
	return true;
}
}
#endif
