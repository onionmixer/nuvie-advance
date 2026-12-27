#ifndef __U6FlightPicture_h__
#define __U6FlightPicture_h__

#include <stdint.h>
#include <math.h>
#include <vector>
#include "U6BackBuffer.h"

/* [U6 orig] plan 128: the pictures of 0x37CBD's flying tiles. Its drawn step u (0x3827C..0x38802), on the back buffer 0x1297E(0) drew:
 * every ray one pixel on (0x38197..), its tile turned (0x2B92 a drawn step, outside the window too), the squares under all tiles
 * saved (driver 0x39), the tiles put (0x36), the foreground tiles, the black squares and the border in the rectangle again (0x37BBB,
 * 0x37AA2), the rectangle to the screen (0x45, its x made even / odd), the squares put back. A stopped ray is not drawn; flags & 2
 * leaves its tiles in the buffer, flags & 8 draws every ray in the driver's slot 15, not turned. No game state here. */
namespace U6FlightPicture {

enum { W = U6BackBuffer::W, SIZE = U6BackBuffer::SIZE };

struct Path {
	bool on; int n, fx, fy, cx, cy; int tx[16], ty[16]; int32_t stop[16]; uint16_t tile, flags;
	int16_t left[32];               // flags & 2: what [bp-0x40] (x) and [bp-0x20] (y) hold when it begins: Left
	Path() : on(false), n(0), fx(0), fy(0), cx(0), cy(0), tile(0), flags(0) { for(int i = 0; i < 32; ++i) left[i] = 0; }
	void set(int n_, int fx_, int fy_, const int *tx_, const int *ty_, const int32_t *stop_, uint16_t tile_, uint16_t flags_, int cx_, int cy_)
	{
		on = n_ >= 1 && n_ <= 16 && tile_ != 0; n = n_; fx = fx_; fy = fy_; cx = cx_; cy = cy_; tile = tile_; flags = flags_;
		for(int i = 0; on && i < n; ++i) { tx[i] = tx_[i]; ty[i] = ty_[i]; stop[i] = stop_[i]; }
	}
};

// ds:2A00..2BDB: the directions at 2A63 (128 parts of a turn), the kinds 2B5C, 2B80 first angle, 2B92 turn, 2BA4 / 2BB6 centre, 2BC8 step
inline uint8_t ds(int at)
{
	static const uint8_t d[] = {
		0x52, 0x56, 0x00, 0x55, 0x36, 0x54, 0x4d, 0x55, 0x53, 0x2e, 0x44, 0x52, 0x56, 0x00, 0x55, 0x36,
		0x52, 0x4f, 0x4c, 0x41, 0x4e, 0x44, 0x2e, 0x44, 0x52, 0x56, 0x00, 0x55, 0x36, 0x43, 0x4f, 0x56,
		0x4f, 0x58, 0x2e, 0x44, 0x52, 0x56, 0x00, 0x55, 0x36, 0x49, 0x4e, 0x4e, 0x4f, 0x56, 0x41, 0x2e,
		0x44, 0x52, 0x56, 0x00, 0x1f, 0x2c, 0x2a, 0x2c, 0x34, 0x2c, 0x40, 0x2c, 0x40, 0x2c, 0x13, 0x00,
		0x0d, 0x00, 0x09, 0x00, 0x00, 0xb8, 0x00, 0xb0, 0x00, 0x00, 0x0c, 0x00, 0x0a, 0x00, 0x09, 0x00,
		0x0d, 0x00, 0x0e, 0x00, 0x31, 0x00, 0x48, 0x00, 0x00, 0x00, 0x07, 0x00, 0x30, 0x2e, 0x2d, 0x2b,
		0x28, 0x26, 0x23, 0x20, 0x1d, 0x1a, 0x18, 0x15, 0x13, 0x12, 0x10, 0x0f, 0x32, 0x30, 0x2e, 0x2c,
		0x29, 0x26, 0x23, 0x20, 0x1d, 0x1a, 0x17, 0x14, 0x12, 0x10, 0x0e, 0x0d, 0x34, 0x32, 0x30, 0x2e,
		0x2b, 0x27, 0x24, 0x20, 0x1c, 0x19, 0x15, 0x12, 0x10, 0x0e, 0x0d, 0x0b, 0x35, 0x34, 0x32, 0x30,
		0x2d, 0x29, 0x25, 0x20, 0x1b, 0x17, 0x13, 0x10, 0x0e, 0x0c, 0x0b, 0x09, 0x38, 0x37, 0x35, 0x33,
		0x30, 0x2c, 0x26, 0x20, 0x1a, 0x14, 0x10, 0x0d, 0x0b, 0x09, 0x08, 0x07, 0x3a, 0x3a, 0x39, 0x37,
		0x34, 0x30, 0x29, 0x20, 0x17, 0x10, 0x0c, 0x09, 0x07, 0x06, 0x06, 0x05, 0x3d, 0x3d, 0x3c, 0x3b,
		0x3a, 0x37, 0x30, 0x20, 0x10, 0x09, 0x06, 0x05, 0x04, 0x03, 0x03, 0x03, 0x40, 0x40, 0x40, 0x40,
		0x40, 0x40, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x43, 0x43, 0x44, 0x45,
		0x46, 0x49, 0x50, 0x60, 0x70, 0x77, 0x7a, 0x7b, 0x7c, 0x7d, 0x7d, 0x7d, 0x46, 0x46, 0x47, 0x49,
		0x4c, 0x50, 0x57, 0x60, 0x69, 0x70, 0x74, 0x77, 0x79, 0x7a, 0x7a, 0x7b, 0x48, 0x49, 0x4b, 0x4d,
		0x50, 0x54, 0x5a, 0x60, 0x66, 0x6c, 0x70, 0x73, 0x75, 0x77, 0x78, 0x79, 0x4b, 0x4c, 0x4e, 0x50,
		0x53, 0x57, 0x5b, 0x60, 0x65, 0x69, 0x6d, 0x70, 0x72, 0x74, 0x75, 0x77, 0x4d, 0x4e, 0x50, 0x52,
		0x55, 0x59, 0x5c, 0x60, 0x64, 0x67, 0x6b, 0x6e, 0x70, 0x72, 0x73, 0x75, 0x4e, 0x50, 0x52, 0x54,
		0x57, 0x5a, 0x5d, 0x60, 0x63, 0x66, 0x69, 0x6c, 0x6e, 0x70, 0x72, 0x73, 0x50, 0x52, 0x53, 0x55,
		0x58, 0x5a, 0x5d, 0x60, 0x63, 0x66, 0x68, 0x6b, 0x6d, 0x6e, 0x70, 0x71, 0x51, 0x53, 0x55, 0x57,
		0x59, 0x5b, 0x5d, 0x60, 0x63, 0x65, 0x67, 0x69, 0x6b, 0x6d, 0x6f, 0x70, 0x00, 0x00, 0x23, 0x02,
		0x24, 0x02, 0x25, 0x02, 0x30, 0x02, 0x36, 0x02, 0x37, 0x02, 0x88, 0x01, 0x89, 0x01, 0x35, 0x02,
		0x8a, 0x01, 0x8b, 0x01, 0x8c, 0x01, 0x8d, 0x01, 0x7c, 0x01, 0x7d, 0x01, 0x7e, 0x01, 0x7f, 0x01,
		0x40, 0x10, 0x00, 0x10, 0x00, 0x00, 0x00, 0x20, 0x20, 0x00, 0x20, 0x20, 0x20, 0x20, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x0a, 0x0a, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x0a, 0x0a, 0x0a, 0x0a, 0x7f, 0x75, 0x7f, 0x86, 0x7a, 0x71, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f,
		0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x8b, 0x7f, 0x46, 0x3d, 0x7f, 0x7f, 0x7f,
		0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x7f, 0x06, 0x03, 0x02, 0x02, 0x04, 0x04, 0x04, 0x02,
		0x02, 0x03, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x01
	};
	return at >= 0x2A00 && at < 0x2A00 + (int)sizeof(d) ? d[at - 0x2A00] : 0;
}
inline int kind(uint16_t tile)
{
	for(int i = 0; i < 18; ++i) if((ds(0x2B5C + 2 * i) | ds(0x2B5D + 2 * i) << 8) == tile) return i;
	return 0;
}

/* A trail flight (flags & 2) never stores where its tiles were ([bp-0x40], [bp-0x20]: 0x383A5 is flags 0's), but a stopped ray widens
 * the rectangle by them (0x381CA..0x381EC) - by what the stack held. An explosion 0x38962 after a drawn single flight: that one's frame,
 * its hit table (a word per 8 records, cleared by 0x37CE8, set by 0x385E4) and its last x. After an explosion (a keg's): the same table
 * through a frame 0x24 lower (its words from 14 on, not 2). A wind 0x38A7B: the casting picture's 0x1297E. (runtime/work/128: stk2.py, stk4.py; the last y word of the first kind is
 * older still - 0x22EE in most scenes.) Only a screen that differs from the back buffer shows it: ds:0492's cross. */
struct Left {
	int16_t v[32];
	Left() { for(int i = 0; i < 32; ++i) v[i] = 0; }
	void wind(int cx)
	{
		static const int16_t w[10] = { -1, 0, -350, 1440, 4464, 4, 93, 0, 12, 0 };
		for(int i = 0; i < 5; ++i) { v[i] = w[i]; v[16 + i] = w[5 + i]; }
		v[1] = v[18] = (int16_t)cx;
	}
	void after(const Path &p, const int16_t hits[64])
	{
		int16_t table[32], old[4];
		for(int i = 0; i < 32; ++i) table[i] = 0;
		for(int i = 0; i < 64 && hits[i] >= 0; ++i) if(hits[i] < 0x100) table[hits[i] >> 3] |= (int16_t)(1 << (hits[i] & 7));
		for(int i = 0; i < 4; ++i) old[i] = v[i];
		if(p.flags & 2) {
			static const int16_t w[10] = { 13737, -1, 0, 13737, -1, 0, 13737, -1, -1, 27900 };
			for(int i = 0; i < 18; ++i) v[i] = table[14 + i];
			for(int i = 0; i < 4; ++i) v[18 + i] = old[i];
			for(int i = 0; i < 10; ++i) v[22 + i] = w[i];
			v[24] = v[27] = (int16_t)p.fx;
		} else {
			for(int i = 0; i < 30; ++i) v[i] = table[2 + i];
			v[30] = (int16_t)last_x(p); v[31] = 0x22EE;
		}
	}
	// the first ray's x in the window at its last picture
	static int last_x(const Path &p)
	{
		const int dx = p.tx[0] - p.fx, dy = p.ty[0] - p.fy, gx = dx < 0 ? -1 : 1, gy = dy < 0 ? -1 : 1;
		int a = (dx < 0 ? -dx : dx) * 16, b = (dy < 0 ? -dy : dy) * 16, step = ds(0x2BC8 + kind(p.tile)), last = 0;
		const bool steep = a < b;
		if(steep) { const int s = a; a = b; b = s; }
		int px = p.fx * 16 + 8, py = p.fy * 16 + 8, err = 2 * b - a;
		for(int u = 0; step != 0 && u < a; ++u) {
			const bool hi = err >= 0;
			err += hi ? 2 * (b - a) : 2 * b;
			if(hi || !steep) px += gx;
			if(hi || steep) py += gy;
			const int x = px - (p.cx - 5) * 16, y = py - (p.cy - 5) * 16;
			if(u % step == 0 && x > 7 && x < 0xA8 && y > 7 && y < 0xA8) last = x;
			if(p.stop[0] == u) break;
		}
		return last;
	}
};

// driver 0x33 (0x2779): the 16 x 16 tile (0xFF = nothing) turned by angle / 128 around (a, b) / 16
inline void turn(const uint8_t *in, int angle, uint8_t a, uint8_t b, uint8_t *out)
{
	struct Sine { int8_t v[128]; Sine() { for(int i = 0; i < 128; ++i) v[i] = (int8_t)floor(64 * sin(i * 3.14159265358979323846 / 64) + 0.5); } };
	static const Sine sine;
	const int s = sine.v[angle & 0x7F], c = sine.v[(angle + 0x20) & 0x7F];
	for(int y = -15; y <= 15; y += 2)
		for(int x = -15; x <= 15; x += 2) {
			const unsigned u = (uint16_t)((x * c - y * s + 8 * a) * 2) >> 8, v = (uint16_t)((x * s + y * c + 8 * b) * 2) >> 8;
			*out++ = u < 16 && v < 16 ? in[v * 16 + u] : 0xFF;
		}
}

// 0x37BBB / 0x37AA2: r = ECBC, ECBE, ECC0, ECC2; d: the DS image with the view's lists; flags2: the byte per tile
inline void over(const U6BackBuffer::Tiles &t, const uint8_t *d, const uint8_t *flags2, const int r[4], uint8_t *buf)
{
	using namespace U6BackBuffer;
	for(int col = r[0] >> 4; col <= r[1] >> 4; ++col)
		for(int row = r[2] >> 4; row <= r[3] >> 4; ++row) {
			const int cell = row * 11 + col;
			int guard = 0;
			for(int k = d[0xE567 + cell]; k && guard < 256; ++guard, k = d[0xE5E0 + k]) {
				const uint16_t w = rw(d, (uint16_t)(0xD5DC + 2 * k));
				if(w != 0 && (flags2[w & 0x7FF] & 0x10)) blit(t, buf, row * 16, col * 16, w & 0x7FF);
			}
			const uint16_t floor_word = rw(d, (uint16_t)(0xD7F5 + 2 * cell));
			if(floor_word == 0xFF || floor_word == 0x1BC) blit(t, buf, row * 16, col * 16, 0xFF);
		}
	const bool l = r[0] < 0x10, u = r[2] < 0x10, e = r[1] > 0x9F, b = r[3] > 0x9F;
	if(l && u) blit(t, buf, 0, 0, 0x1B0);
	if(e && u) blit(t, buf, 0, 0xA0, 0x1B2);
	if(l && b) blit(t, buf, 0xA0, 0, 0x1B3);
	if(e && b) blit(t, buf, 0xA0, 0xA0, 0x1B5);
	for(int i = 1; i < 10; ++i) {
		if(u) blit(t, buf, 0, i * 16, 0x1B1);
		if(b) blit(t, buf, 0xA0, i * 16, 0x1B4);
		if(l) blit(t, buf, i * 16, 0, 0x1B6);
		if(e) blit(t, buf, i * 16, 0xA0, 0x1B7);
	}
}

/* every picture in turn: show(u, r, buf) with the rectangle's inclusive x0, x1, y0, y1; false ends it. pixels: the tile, 0xFF = nothing */
template<class Show> void fly(const Path &p, const uint8_t *pixels, const U6BackBuffer::Tiles &t, const uint8_t *d, const uint8_t *flags2,
                              std::vector<uint8_t> &buf, Show show)
{
	struct Ray { int px, py, len, err, lo, hi, xl, xh, yl, yh, x, y, angle; bool at; uint8_t pic[256], under[256]; };
	if(!p.on || buf.size() != (size_t)SIZE) return;
	const int k = kind(p.tile), step = (p.flags & 2) ? 6 : ds(0x2BC8 + k), spin = ds(0x2B92 + k);
	std::vector<Ray> rays(p.n);
	int longest = 0;
	for(int i = 0; i < p.n; ++i) {
		Ray &r = rays[i];
		const int dx = p.tx[i] - p.fx, dy = p.ty[i] - p.fy, gx = dx < 0 ? -1 : 1, gy = dy < 0 ? -1 : 1;
		int a = (dx < 0 ? -dx : dx) * 16, b = (dy < 0 ? -dy : dy) * 16;
		r.xl = r.xh = gx; r.yl = 0; r.yh = gy;
		if(a < b) { const int s = a; a = b; b = s; r.yl = gy; r.xl = 0; }
		r.len = a; r.err = 2 * b - a; r.lo = 2 * b; r.hi = 2 * (b - a);
		r.px = p.fx * 16 + 8; r.py = p.fy * 16 + 8; r.at = false; r.x = r.y = 0;
		r.angle = (p.flags & 8) ? 0 : ds(0x2A63 + (dy + 7) * 16 + dx) - ds(0x2B80 + k);
		if(p.flags & 8) turn(pixels, 0, 0x7F, 0x7F, r.pic);
		else turn(pixels, r.angle, ds(0x2BA4 + k), ds(0x2BB6 + k), r.pic);
		if(r.len > longest) longest = r.len;
	}
	auto put = [&](const Ray &r, const uint8_t *from) {
		for(int i = 0; i < 256; ++i) {
			const int at = (r.y - 8 + (i >> 4)) * W + r.x - 8 + (i & 15);
			if(from[i] != 0xFF && at >= 0 && at < SIZE) buf[at] = from[i];
		}
	};
	auto save = [&](Ray &r) {
		for(int i = 0; i < 256; ++i) {
			const int at = (r.y - 8 + (i >> 4)) * W + r.x - 8 + (i & 15);
			r.under[i] = at >= 0 && at < SIZE ? buf[at] : 0xFF;
		}
	};
	for(int u = 0; u < longest; ++u) {
		int r4[4] = { 0xA8, 7, 0xA8, 7 };
		bool drew = false;
		auto grow = [&](int x, int y) {   // 0x37A0F
			const int x0 = x < 0x10 ? 8 : x - 8, x1 = x < 0xA0 ? x + 8 : 0xA7, y0 = y < 0x10 ? 8 : y - 8, y1 = y < 0xA0 ? y + 8 : 0xA7;
			if(x < 0x10 || x0 < r4[0]) r4[0] = x0;
			if(x >= 0xA0 || x1 > r4[1]) r4[1] = x1;
			if(y < 0x10 || y0 < r4[2]) r4[2] = y0;
			if(y >= 0xA0 || y1 > r4[3]) r4[3] = y1;
		};
		for(int i = 0; i < p.n; ++i) {
			Ray &r = rays[i];
			if(u >= r.len) {
				if(u != 0 && (p.flags & 2)) grow(p.left[i], p.left[16 + i]);
				else if(u != 0 && r.at) grow(r.x, r.y);
				continue;
			}
			const bool hi = r.err >= 0;
			r.err += hi ? r.hi : r.lo; r.px += hi ? r.xh : r.xl; r.py += hi ? r.yh : r.yl;
			if(step != 0 && u % step == 0) {
				const int x = r.px - (p.cx - 5) * 16, y = r.py - (p.cy - 5) * 16;
				if(x > 7 && x < 0xA8 && y > 7 && y < 0xA8) {
					drew = true;
					grow(x, y);
					if(!(p.flags & 2) && u != 0 && r.at) grow(r.x, r.y);
					r.x = x; r.y = y;
					if(p.flags & 2) put(r, r.pic); else r.at = true;
				}
				if(spin != 0) {
					r.angle += spin;
					if(!(p.flags & 10)) turn(pixels, r.angle, ds(0x2BA4 + k), ds(0x2BB6 + k), r.pic);
				}
			}
			if(p.stop[i] == u) { r.len = u; break; }
		}
		if(!drew) continue;
		const bool all = (p.flags & 8) != 0;
		if(!(p.flags & 2)) {
			for(int i = 0; i < p.n; ++i) if(rays[i].at && (all || u < rays[i].len)) save(rays[i]);
			for(int i = 0; i < p.n; ++i) if(rays[i].at && (all || u < rays[i].len)) put(rays[i], rays[i].pic);
		}
		if(r4[0] <= r4[1] && r4[2] <= r4[3]) {
			over(t, d, flags2, r4, &buf[0]);
			const int shown[4] = { r4[0] & ~1, r4[1] | 1, r4[2], r4[3] };
			if(!show(u, shown, buf)) return;
		}
		if(!(p.flags & 2))
			for(int i = 0; i < p.n; ++i) if(rays[i].at && (all || u < rays[i].len)) put(rays[i], rays[i].under);
	}
}

}

#endif
