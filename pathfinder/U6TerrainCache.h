#ifndef U6_TERRAIN_CACHE_H
#define U6_TERRAIN_CACHE_H

#include "U6MapLoader.h"

// [U6 orig] 17E4F / 1836D / 18C09 and the terrain part of 18146.
// Actor/list repair, cleanup, eggs and moongates remain caller responsibilities.
namespace U6TerrainCache {

struct Source : U6MapLoader::Source
{
	// cursor belongs to the State, including when that State is a trial copy.
	// Apply the optional seek, write only the returned prefix, and advance cursor.
	virtual size_t read_chunks(uint32_t offset, bool seek, uint32_t &cursor,
		uint8_t *out, size_t count) = 0;
};

struct State
{
	struct Origin { uint16_t x, y; };
	U6MapLoader::State map;
	uint16_t ids[16], ranks[16];
	uint8_t chunks[16][64], tiles[40 * 40];
	bool chunks_open;
	uint32_t chunks_cursor;
	uint16_t origin_x, origin_y, mask, offset_x, offset_y;
	uint16_t previous_x, previous_y, previous_z;

	State() : chunks_open(false), chunks_cursor(0), origin_x(0), origin_y(0),
		mask(0x3FF), offset_x(12), offset_y(12),
		previous_x(0xFFFF), previous_y(0xFFFF), previous_z(0xFFFF)
	{
		// BSS before the explicit 1836D initialization.
		memset(ids, 0, sizeof(ids)); memset(ranks, 0, sizeof(ranks));
		memset(chunks, 0, sizeof(chunks)); memset(tiles, 0, sizeof(tiles));
	}

	void open_chunks() { chunks_open = true; chunks_cursor = 0; }
	void close_chunks() { chunks_open = false; }
	void reset_chunks()
	{
		for(unsigned i = 0; i < 16; ++i) { ids[i] = 0xFFFF; ranks[i] = uint16_t(i); }
	}
	void invalidate()
	{
		previous_x = previous_y = previous_z = 0xFFFF;
	}

	unsigned get_chunk(Source &source, uint16_t id)
	{
		if(!chunks_open) return 0;
		unsigned victim = 0, slot = 16;
		for(unsigned i = 0; i < 16; ++i)
		{
			if(ids[i] == id) { slot = i; break; }
			if(U6MapLoader::signed_word(ranks[victim]) < U6MapLoader::signed_word(ranks[i])) victim = i;
		}
		if(slot == 16)
		{
			slot = victim;
			ids[slot] = id;
			uint32_t offset = uint32_t(U6MapLoader::signed_word(id) * 64);
			size_t got = source.read_chunks(offset, (offset & 0x80000000u) == 0,
				chunks_cursor, chunks[slot], sizeof(chunks[slot]));
			if(got != sizeof(chunks[slot])) source.short_read();
		}
		for(unsigned i = 0; i < 16; ++i)
			if(U6MapLoader::signed_word(ranks[i]) < U6MapLoader::signed_word(ranks[slot]))
				ranks[i] = uint16_t(ranks[i] + 1);
		ranks[slot] = 0;
		return slot;
	}

	uint8_t tile(Source &source, uint16_t z, uint16_t y, uint16_t x)
	{
		x &= mask; y &= mask;
		unsigned dx = uint16_t(x - origin_x) & mask, dy = uint16_t(y - origin_y) & mask;
		if(dx < 40 && dy < 40) return tiles[dy * 40 + dx];
		unsigned slot = get_chunk(source, map.chunk(source, z, y, x));
		return chunks[slot][(y & 7) * 8 + (x & 7)];
	}

	bool prepare(uint16_t z, uint16_t y, uint16_t x)
	{
		origin_x = uint16_t(x - 16) & 0x3F8;
		origin_y = uint16_t(y - 16) & 0x3F8;
		offset_x = uint16_t(x - origin_x - 5) & 0x1F;
		offset_y = uint16_t(y - origin_y - 5) & 0x1F;
		mask = z == 0 ? 0x3FF : 0xFF;
		return origin_x != previous_x || origin_y != previous_y || z != previous_z;
	}

	// Capture after actor/list repair, immediately before cleanup (1829A..182B5).
	Origin capture_origin() const { Origin saved = {origin_x, origin_y}; return saved; }

	// Cleanup may change the current origin; 182BA uses the saved DI/local values.
	// Call after cleanup when prepare returned true, then run eggs.
	void refill(Source &source, uint16_t z, Origin saved)
	{
		previous_x = saved.x; previous_y = saved.y; previous_z = z;
		for(unsigned x = 0; x < 40; x += 8)
			for(unsigned y = 0; y < 40; y += 8)
			{
				uint16_t id = map.chunk(source, z, uint16_t(previous_y + y) & 0x3FF,
					uint16_t(previous_x + x) & 0x3FF);
				unsigned slot = get_chunk(source, id);
				for(unsigned row = 0; row < 8; ++row)
					memcpy(tiles + (y + row) * 40 + x, chunks[slot] + row * 8, 8);
			}
	}
};
}
#endif
