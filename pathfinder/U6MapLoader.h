#ifndef U6_MAP_LOADER_H
#define U6_MAP_LOADER_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// [U6 orig] 17F17 / 18B37 (plan 109i-42 section 104).
// Raw process state only. The 18C09 terrain cache and native display are separate.
namespace U6MapLoader {

inline int32_t signed_word(uint16_t value)
{
	return value < 0x8000 ? int32_t(value) : int32_t(value) - 0x10000;
}

inline int32_t sar_word(uint16_t value, unsigned count)
{
	int32_t n = signed_word(value), unit = int32_t(1) << count;
	return n < 0 ? -((-n + unit - 1) / unit) : n / unit;
}

struct Source
{
	virtual ~Source() {}
	virtual void begin() = 0; // open MAP at file position zero
	// seek=false is DOS read_block's signed high-word<0 convention: keep file position.
	// Write exactly the returned prefix, which is at most count bytes.
	virtual size_t read(uint32_t offset, bool seek, uint8_t *out, size_t count) = 0;
	virtual void end() = 0;
	virtual void lookup(uint16_t) {} // plan 113s S3c-2c: 18B56 is about to run (the level)
	// Default original 01C6=1 policy: report FFFF/5, then continue after a short read.
	virtual void short_read() = 0;
};

struct State
{
	uint8_t table[0x600];
	uint16_t level, slots[4];
	// Not an original variable. Increment on every nonempty prefix write, even if bytes match.
	uint64_t revision;

	State() : level(0xFFFF), revision(0)
	{
		memset(table, 0, sizeof(table));
		for(unsigned i = 0; i < 4; ++i) slots[i] = 0xFFFF;
	}

	void read_block(Source &source, uint32_t offset, unsigned start, size_t count)
	{
		bool seek = (offset & 0x80000000u) == 0;
		size_t got = source.read(offset, seek, table + start, count);
		if(got) ++revision;
		if(got != count) source.short_read();
	}

	void load(Source &source, uint16_t z, uint16_t y, uint16_t x)
	{
		// Direct 17F17 arguments are signed words. Only 18B37 masks coordinates first.
		uint16_t want = uint16_t(sar_word(x, 7) + (uint16_t(sar_word(y, 4)) & 0x38));
		if(z == level)
		{
			if(z != 0) return;
			for(unsigned i = 0; i < 4; ++i) if(slots[i] == want) return;
		}
		if(z == 0)
		{
			uint16_t block = want, old = slots[0];
			if(signed_word(old) >= 0)
			{
				unsigned dx = uint16_t(want - old) & 7, dy = uint16_t(want - old) & 0x38;
				if(dx < 2 || dx > 4)
				{
					block = old;
					if(dx > 4) block = uint16_t((old & 0x38) + ((old + dx) & 7));
				}
				else block = uint16_t((old & 0x38) + ((old + dx - 1) & 7));
				if(dy < 9 || dy > 0x27)
				{
					if(dy > 0x20) block = uint16_t((block & 7) + ((block + dy) & 0x38));
				}
				else block = uint16_t((block & 7) + ((block + dy - 1) & 0x38));
			}
			if(block != old)
			{
				slots[0] = block;
				slots[1] = uint16_t((block + 1) & 0x3F);
				slots[2] = uint16_t((block + 8) & 0x3F);
				slots[3] = uint16_t((block + 9) & 0x3F);
				source.begin();
				for(unsigned i = 0; i < 4; ++i)
					read_block(source, uint32_t(signed_word(slots[i]) * 0x180), i * 0x180, 0x180);
				source.end();
			}
			level = 0;
		}
		else
		{
			source.begin();
			uint16_t product = uint16_t(uint32_t(z) * 0x600);
			read_block(source, uint32_t(signed_word(product) + 0x5A00), 0, 0x600);
			source.end();
			level = z;
			for(unsigned i = 0; i < 4; ++i) slots[i] = 0xFFFF;
		}
	}

	uint16_t chunk(Source &source, uint16_t z, uint16_t y, uint16_t x)
	{
		x &= 0x3FF; y &= 0x3FF;
		load(source, z, y, x);
		source.lookup(z);
		unsigned index;
		if(z == 0)
		{
			uint16_t block = uint16_t((x >> 7) + ((y >> 4) & 0x38));
			unsigned base = (uint16_t(block - slots[0]) & 1) ? 0x100 : 0;
			if(uint16_t(block - slots[0]) & 8) base += 0x200;
			index = ((x >> 3) & 0xF) + base + (y & 0x78) * 2;
		}
		else index = ((x >> 3) & 0x1F) + (y & 0xF8) * 4;
		unsigned p = index + index / 2;
		uint16_t word = uint16_t(table[p] | uint16_t(table[p + 1]) << 8);
		return (x & 8) ? uint16_t(sar_word(word, 4)) : uint16_t(word & 0xFFF);
	}
};
}
#endif
