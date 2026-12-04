#ifndef __U6HailStorm_h__
#define __U6HailStorm_h__

#include <stdint.h>

/* [U6 orig] plan 109 §513 F8a: Hail Storm 0x38C40 (from 0x24DCF) as a step machine - one step() is one iteration of its
 * while loop (n != 0 || moving):
 *  1. the first slot whose current x is negative (the scan stops there); n != 0, a slot and R(0, 7) == 0: end x =
 *     R(1, 0x1E) + x * 16 + R(1, 0x1E) - 0x17, end y likewise with y, current = end - 0x32 (both); n--
 *  2. moving = 0; ++phase > 3: the three draw passes and the rect words (not modelled here: plan §513 F8b), phase = 0
 *  3. per slot 0..5 with current x >= 0: x and y += 1; both at the end -> free, v = R(400, 500), every record < 0x100 among
 *     the objects at (end x >> 4, end y >> 4) hit (ds:1968 = 0, 0x2C2E5(a, 1)) and v = FFFF when any; else moving = 1
 *  4. 36E85(v, 7) (v = 0 at the top of each iteration)
 * begin(): n = R(10, 0x1E) and every slot -1. The 0x12C6C after the loop is the caller's. */
namespace U6HailStorm {

struct Host {
	virtual ~Host() {}
	virtual int random(int a, int b) = 0;                       // 0x3B8F9: min(a, b)..max(a, b)
	virtual bool hits(int tx, int ty, bool &hit) = 0;          // every record < 0x100 at the square; false: refused / cancelled
	virtual bool sound(uint16_t v) = 0;                        // 36E85(v, 7); false: refused
	virtual void view(int &vx, int &vy) = 0;                   // ds:2C56 / 2C58 now
};

/* the 16-bit SHL by 4 (wrapping; no signed shift) */
inline int16_t shl4(int v) { return (int16_t)(uint16_t)((uint16_t)v << 4); }

/* [U6 orig] 0x37A0F(y, x) on r = ECBC, ECBE, ECC0, ECC2 (as U6DirtyRect::extend) */
inline void extend(int16_t r[4], int16_t y, int16_t x)
{
	if(x < 0x10) r[0] = 8; else if(x - 8 < r[0]) r[0] = (int16_t)(x - 8);
	if(y < 0x10) r[2] = 8; else if(y - 8 < r[2]) r[2] = (int16_t)(y - 8);
	if(x < 0xA0) { if(r[1] < x + 8) r[1] = (int16_t)(x + 8); } else r[1] = 0xA7;
	if(y < 0xA0) { if(r[3] < y + 8) r[3] = (int16_t)(y + 8); } else r[3] = 0xA7;
}

struct State {
	int16_t cx[6], cy[6], ex[6], ey[6];
	int16_t n;
	int16_t r[4];                                              // F8b: ECBC, ECBE, ECC0, ECC2
	int phase;
	bool moving, done;

	State() : n(0), phase(0), moving(false), done(true), px(0), py(0) { for(int i = 0; i < 6; ++i) cx[i] = cy[i] = ex[i] = ey[i] = -1; reset(); }
	void reset() { r[0] = r[2] = 0xA8; r[1] = r[3] = 7; }
	// a pass over the active slots inside 0xF < x, y < 0x98 (view-relative pixels): 0x37A0F(y, x) for each
	void pass(Host &h)
	{
		for(int i = 0; i < 6; ++i) {
			if(cx[i] < 0) continue;
			int vx, vy; h.view(vx, vy);
			const int16_t x = (int16_t)(cx[i] - shl4(vx - 5)), y = (int16_t)(cy[i] - shl4(vy - 5));
			if(x > 0xF && x < 0x98 && y > 0xF && y < 0x98) extend(r, y, x);
		}
	}

	void begin(Host &h)
	{
		for(int i = 0; i < 6; ++i) cx[i] = cy[i] = ex[i] = ey[i] = -1;
		phase = 0; moving = false; reset();
		n = (int16_t)h.random(0x1E, 10);
		done = false;
	}

	/* F8b: one hit's draw (0x39041..0x390FB) - di / [bp-0xC] become pixels + 8 before the clip test, so a second record on
	 * the square starts from them; the host calls it after each record < 0x100's hit */
	int16_t px, py;
	void hit_drawn(Host &h)
	{
		int vx, vy; h.view(vx, vy);
		px = (int16_t)(shl4((int16_t)(px - (int16_t)(vx - 5))) + 8);
		py = (int16_t)(shl4((int16_t)(py - (int16_t)(vy - 5))) + 8);
		if(px >= 8 && px < 0xA8 && py >= 8 && py < 0xA8) extend(r, py, px);
	}

	// false: refused (the storm stops there)
	bool step(Host &h, int x, int y)
	{
		if(done) return true;
		if(n == 0 && !moving) { done = true; return true; }
		uint16_t v = 0;
		int i = 0;
		while(i < 6 && cx[i] >= 0) ++i;
		if(n != 0 && i < 6) {
			if(h.random(7, 0) == 0) {
				int a = h.random(0x1E, 1) + x * 16;
				int b = h.random(0x1E, 1);
				ex[i] = (int16_t)(a + b - 0x17);
				a = h.random(0x1E, 1) + y * 16;
				b = h.random(0x1E, 1);
				ey[i] = (int16_t)(a + b - 0x17);
				cx[i] = (int16_t)(ex[i] - 0x32);
				cy[i] = (int16_t)(ey[i] - 0x32);
				--n;
			}
		}
		moving = false;
		if(++phase > 3) {            // F8b: restore pass, draw pass, (blit), reset, draw pass (0x38DC2..0x38F67)
			pass(h); pass(h); reset(); pass(h);
			phase = 0;
		}
		for(i = 0; i < 6; ++i) {
			if(cx[i] < 0) continue;
			++cx[i]; ++cy[i];
			if(ex[i] == cx[i] && ey[i] == cy[i]) {
				cx[i] = -1;
				v = (uint16_t)h.random(500, 400);
				bool hit = false;
				px = (int16_t)(ex[i] >> 4); py = (int16_t)(ey[i] >> 4);   // sar, as 0x38C40's >> 4 on a signed word
				if(!h.hits(px, py, hit)) return false;
				if(hit) v = 0xFFFF;
			} else
				moving = true;
		}
		if(!h.sound(v)) return false;
		if(n == 0 && !moving) done = true;
		return true;
	}
};

}

#endif
