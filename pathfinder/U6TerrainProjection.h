#ifndef U6_TERRAIN_PROJECTION_H
#define U6_TERRAIN_PROJECTION_H

#include "U6TerrainCache.h"
#include <algorithm>
#include <vector>

// Read-only 18C09 projections from one process-state snapshot (109i-42 section 112).
// File bytes must remain alive and unchanged for this object's lifetime. Never retain
// the projector across reload. Results own their storage and cannot alias the inputs.
namespace U6TerrainProjection {

class Snapshot
{
	U6TerrainCache::State initial;
	const std::vector<uint8_t> &map_bytes, &chunk_bytes;

	struct Reader : U6TerrainCache::Source
	{
		const std::vector<uint8_t> &map_bytes, &chunk_bytes;
		uint32_t map_cursor;
		Reader(const std::vector<uint8_t> &m, const std::vector<uint8_t> &c)
			: map_bytes(m), chunk_bytes(c), map_cursor(0) {}
		void begin() { map_cursor = 0; }
		static size_t read_bytes(const std::vector<uint8_t> &bytes, uint32_t offset,
			bool seek, uint32_t &cursor, uint8_t *out, size_t count)
		{
			if(seek) cursor = offset;
			size_t got = cursor < bytes.size() ? std::min(count, bytes.size() - cursor) : 0;
			if(got) memcpy(out, &bytes[cursor], got);
			cursor += uint32_t(got);
			return got;
		}
		size_t read(uint32_t offset, bool seek, uint8_t *out, size_t count)
		{ return read_bytes(map_bytes, offset, seek, map_cursor, out, count); }
		size_t read_chunks(uint32_t offset, bool seek, uint32_t &cursor, uint8_t *out, size_t count)
		{ return read_bytes(chunk_bytes, offset, seek, cursor, out, count); }
		void end() {}
		void short_read() {} // 01C6=1: preserve the unread suffix, with no native I/O or effects
	};

public:
	Snapshot(const U6TerrainCache::State &state, const std::vector<uint8_t> &map,
		const std::vector<uint8_t> &chunks) : initial(state), map_bytes(map), chunk_bytes(chunks) {}

	uint8_t tile(uint16_t z, uint16_t y, uint16_t x) const
	{
		// Use the current mask/cache, not a mask reconstructed from the requested z.
		// Each lookup starts from the same LRU, residual bytes and CHUNKS cursor.
		U6TerrainCache::State branch = initial;
		Reader source(map_bytes, chunk_bytes);
		return branch.tile(source, z, y, x);
	}

	// The native non-surface map interface covers [0,255]^2. Scalar tile() retains
	// word coordinates; in a mask3FF snapshot x+256 need not alias x, even at z=F.
	std::vector<uint8_t> atlas(uint16_t z) const
	{
		std::vector<uint8_t> out(256 * 256);
		for(unsigned y = 0; y < 256; ++y)
			for(unsigned x = 0; x < 256; ++x)
				out[y * 256 + x] = tile(z, y, x);
		return out;
	}
};
}
#endif
