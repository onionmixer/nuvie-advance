#ifndef __U6DirtyRect_h__
#define __U6DirtyRect_h__

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <vector>
#include "U6FlightPicture.h"

/* [U6 orig] plan 109 §513 E2c-a: the screen dirty rect ds:ECBC / ECBE / ECC0 / ECC2 as far as nuvie can know it.
 * Only screen_dirty_rect_extend 0x37A0F, projectile_engine 0x37CBD and the Hail Storm effect 0x38C40 write it (IDA
 * xrefs). 37CBD resets it to (A8, 7, A8, 7) on every pixel step and does not reset it after its last one; a drawn ray
 * extends it with pixels, and a ray stopped before the last step extends it, on every later step, with its draw slot:
 * the last drawn position, or for a never-drawn ray (tile 0) uninitialized stack (37CBD .c 138-243). The ambient
 * sound 0x37345 reads these words as its list entries 13..16 when the list count is >= 0x100 (E2); 0 / A8 / 7 are
 * never a sound type.
 *  BSS0    process start: 0, 0, 0, 0 (BSS; the original process keeps the rect across save loads, nuvie start = process
 *          start)
 *  RESET   (A8, 7, A8, 7): a tile-0 (never drawn) path not stopped before its last step
 *  KNOWN   the words of a drawn single-ray flags-0 path (E2c-b1, drawn_rect)
 *  UNKNOWN drawn pixels nuvie does not model or stack residue (named stop when E2 would read it) */
namespace U6DirtyRect {

enum { BSS0 = 0, RESET = 1, UNKNOWN = 2, KNOWN = 3 };

// touches: every access to the state (plan 109 §513 F8b: a storm keeps its own words only when nothing touched it meanwhile)
inline unsigned &touches() { static unsigned t = 0; return t; }
inline uint8_t &state() { static uint8_t s = BSS0; ++touches(); return s; }
inline uint16_t *known_words() { static uint16_t w[4] = { 0, 0, 0, 0 }; return w; }

/* the visual of a drawn los path (E2c-b1): nuvie draws the flight the original's 37CBD call itself draws as a second
 * ProjectileAnim (init.lua projectile); a one-shot token {from, stop} lets exactly that anim keep the state */
struct Token { bool on; uint16_t tile, fx, fy; uint8_t n; uint16_t sx[3], sy[3]; bool shown; };   // n ends (F2c: the triple's n rays)
inline Token &token() { static Token t = { false, 0, 0, 0, 0, { 0, 0, 0 }, { 0, 0, 0 }, false }; return t; }   // shown (plan 128): its pictures were on the screen

inline void unknown() { state() = UNKNOWN; token().on = false; }

/* [U6 orig] plan 109 §513 F1: the drawn flight whose in-flight effects are still to run (U6ObjListBridge::flight_effects):
 * steps = the pixel steps u on which ray 0 drew (37CBD 0x3827C..0x38342: its 36E85(u, 5) sound and, u % 4 == 0, the
 * 0x114D0 palette tick at 0x3866B); drawn false: a tile-0 los (F1b: only 0x1297E(0) and 36E85(0, 0) run) */
// sound: the steps ray 0 drew on (F2b; one ray: = steps). mode: 36E85's sound mode on them (5; flags & 4: 0x10 - F4).
// dispatch: 0x3882F's 0x12C6C (tile != 0, !(flags & 2), !(flags & 8)). Every writer goes through begin() (no stale field).
struct Flight {
	Flight() : on(false), drawn(false), dispatch(false), mode(5), rev(0) {}
	bool on, drawn, dispatch; uint16_t mode; std::vector<int32_t> steps, sound;
	U6FlightPicture::Path path;   // plan 128: what its pictures are made of
	int32_t rev;   // F11: 37CBD flag 1 - ray 0's sound is 36E85(local_256 - u, 5) (0x3831B); 0 = forward
	void begin(bool drawn_, uint16_t flags) {
		on = true; drawn = drawn_; dispatch = drawn_ && !(flags & 2) && !(flags & 8); mode = (flags & 4) ? 0x10 : 5; rev = 0;
		steps.clear(); sound.clear(); path.on = false;
	}
};
inline Flight &flight() { static Flight f; return f; }

/* ECBC / ECBE / ECC0 / ECC2 for BSS0 / RESET / KNOWN (false for UNKNOWN) */
inline bool words(uint16_t out[4])
{
	switch(state()) {
	case BSS0: out[0] = out[1] = out[2] = out[3] = 0; return true;
	case RESET: out[0] = out[2] = 0xA8; out[1] = out[3] = 7; return true;
	case KNOWN: for(int i = 0; i < 4; ++i) out[i] = known_words()[i]; return true;
	default: return false;
	}
}

/* [U6 orig] plan 109 §513 R1: Ready / Unready's class-8 byte E6F9 + N for N 0x5C3..0x5CA writes byte k of ECBC..ECC3 (k = N -
 * 0x5C3): BSS0 / RESET / KNOWN -> KNOWN with that byte (only 37345's E2 reads the residue; 37A0F / 37CBD / 38C40 reset before
 * their reads); UNKNOWN stays (a touch either way) */
inline void write_byte(int k, uint8_t v)
{
	uint16_t w[4];
	if(k < 0 || k > 7 || !words(w)) return;
	uint16_t &x = w[k >> 1];
	x = (k & 1) ? (uint16_t)((x & 0x00FF) | (v << 8)) : (uint16_t)((x & 0xFF00) | v);
	state() = KNOWN;
	for(int i = 0; i < 4; ++i) known_words()[i] = w[i];
}

/* a tile-0 los_range_check path of `length` pixel steps that stopped at step `stop_step` (-1: never stopped) */
inline void undrawn_path(int32_t length, int32_t stop_step)
{
	if(length <= 0) return;                              // the step loop never runs: unchanged
	state() = (stop_step >= 0 && stop_step < length - 1) ? UNKNOWN : RESET;
}

/* [U6 orig] 37A0F screen_dirty_rect_extend(y, x) (Ghidra 37A0F_FUN_3789_017f.c): r = ECBC, ECBE, ECC0, ECC2 */
inline void extend(int16_t r[4], int16_t y, int16_t x)
{
	if(x < 0x10) r[0] = 8; else if(x - 8 < r[0]) r[0] = x - 8;
	if(y < 0x10) r[2] = 8; else if(y - 8 < r[2]) r[2] = y - 8;
	if(x < 0xA0) { if(r[1] < x + 8) r[1] = x + 8; } else r[1] = 0xA7;
	if(y < 0xA0) { if(r[3] < y + 8) r[3] = y + 8; } else r[3] = 0xA7;
}

/* [U6 orig] the draw interval of 37CBD (.c 56-71, flags & 2 == 0): tile's index in ds:2B5C[0x12] (not found: 0) ->
 * ds:2BC8 (python from the image) */
inline int interval(uint16_t tile)
{
	static const uint16_t tiles[18] = { 0, 0x223, 0x224, 0x225, 0x230, 0x236, 0x237, 0x188, 0x189, 0x235, 0x18A, 0x18B,
	                                    0x18C, 0x18D, 0x17C, 0x17D, 0x17E, 0x17F };
	static const uint8_t steps[18] = { 6, 3, 2, 2, 4, 4, 4, 2, 2, 3, 2, 2, 2, 2, 2, 2, 2, 2 };
	for(int i = 0; i < 18; ++i) if(tiles[i] == tile) return steps[i];
	return steps[0];
}

/* [U6 orig] E2c-b1: the rect after a one-ray flags-0 37CBD call with tile != 0 from (fx,fy) to (tx,ty), the window
 * centre (cx,cy) = ds:2C56 / 2C58, the ray stopped at pixel step `stop` (-1: never) (37CBD .c 98-243): every step u <
 * L resets; an active ray steps, and on u % interval == 0 inside 7 < sx, sy < 0xA8 extends the new position, then (u != 0)
 * its draw slot, which becomes the new position; it may then stop (len = u); an inactive ray (u > its stop) extends its
 * slot when u != 0. A slot never written is stack residue. Returns 0: L = 0 (unchanged), 1: out = the words, 2: residue. */
inline int drawn_rect(int fx, int fy, int tx, int ty, uint16_t tile, int cx, int cy, int32_t stop, uint16_t out[4],
                      std::vector<int32_t> *steps = 0)
{
	int32_t dx = (tx - fx) * 16, dy = (ty - fy) * 16;
	const int32_t sgx = dx < 0 ? -1 : 1, sgy = dy < 0 ? -1 : 1;
	if(dx < 0) dx = -dx;
	if(dy < 0) dy = -dy;
	int32_t x_lo = sgx, x_hi = sgx, y_lo = 0, y_hi = sgy;
	if(dx < dy) { int32_t t = dx; dx = dy; dy = t; y_lo = y_hi; x_hi = x_lo; x_lo = 0; }
	const int32_t L = dx;
	if(L == 0) return 0;
	int32_t err = 2 * dy - dx, px = fx * 16 + 8, py = fy * 16 + 8;
	const int k = interval(tile), ox = (cx - 5) * 16, oy = (cy - 5) * 16;
	bool have_slot = false, residue = false;
	int16_t slot_x = 0, slot_y = 0, r[4] = { 0, 0, 0, 0 };
	for(int32_t u = 0; u < L; ++u) {
		r[0] = r[2] = 0xA8; r[1] = r[3] = 7; residue = false;
		if(stop < 0 || u <= stop) {
			const bool hi = err >= 0;
			err += hi ? 2 * (dy - dx) : 2 * dy;
			px += hi ? x_hi : x_lo;
			py += hi ? y_hi : y_lo;
			if(k != 0 && u % k == 0) {
				const int16_t sx = (int16_t)(px - ox), sy = (int16_t)(py - oy);
				if(sx > 7 && sx < 0xA8 && sy > 7 && sy < 0xA8) {
					extend(r, sy, sx);
					if(steps) steps->push_back(u);   // F1: the ray draws on this step
					if(u != 0) { if(have_slot) extend(r, slot_y, slot_x); else residue = true; }
					slot_x = sx; slot_y = sy; have_slot = true;
				}
			}
		} else if(u != 0) {
			if(have_slot) extend(r, slot_y, slot_x); else residue = true;
		}
	}
	if(residue) return 2;
	for(int i = 0; i < 4; ++i) out[i] = (uint16_t)r[i];
	return 1;
}

/* [U6 orig] plan 109 §513 F2b: 37CBD's joint step loop for n rays (flags 0, tile != 0; capstone 0x38197-0x3880F): L = the
 * longest ray; every u < L resets the rect, then the rays in order: an active one (u < len[r]) steps, on u % interval == 0
 * inside 8..0xA7 extends its new position and (u != 0) its slot (never written: residue), the slot becoming the new
 * position; at its stop step len[r] = u and the ray loop BREAKS (0x38642 -> 0x3866B: later rays skip this u). An inactive
 * ray (u >= len[r]) extends its slot when u != 0. any: the steps some ray drew on (palette tick 0x3867B); ray0: the steps
 * ray 0 drew on (36E85(u, 5), 0x38300-0x3833D). tx / ty: the rays' ends as lines() steps them; stop[r]: -1 or its step.
 * trail (F4, flags & 2): interval 6 (0x37D89), and the draw path extends only the new position and draws directly
 * (0x38354 -> 0x383B6: the slot is never extended or written - 0x383A3 / 0x383B4 are its only writes), so an inactive ray
 * extends stack residue. */
inline int drawn_rays(int n, int fx, int fy, const int *tx, const int *ty, uint16_t tile, int cx, int cy, const int32_t *stop,
                      uint16_t out[4], std::vector<int32_t> *any, std::vector<int32_t> *ray0, bool trail = false)
{
	struct Ray { int32_t dx, dy, x_lo, x_hi, y_lo, y_hi, err, px, py, len; bool have_slot; int16_t slot_x, slot_y; } rays[16];
	if(n < 1 || n > 16) return 2;
	int32_t L = 0;
	for(int i = 0; i < n; ++i) {
		Ray &r = rays[i];
		int32_t dx = (tx[i] - fx) * 16, dy = (ty[i] - fy) * 16;
		const int32_t sgx = dx < 0 ? -1 : 1, sgy = dy < 0 ? -1 : 1;
		if(dx < 0) dx = -dx;
		if(dy < 0) dy = -dy;
		r.x_lo = sgx; r.x_hi = sgx; r.y_lo = 0; r.y_hi = sgy;
		if(dx < dy) { int32_t t = dx; dx = dy; dy = t; r.y_lo = r.y_hi; r.x_hi = r.x_lo; r.x_lo = 0; }
		r.dx = dx; r.dy = dy; r.err = 2 * dy - dx; r.px = fx * 16 + 8; r.py = fy * 16 + 8; r.len = dx;
		r.have_slot = false; r.slot_x = r.slot_y = 0;
		if(dx > L) L = dx;
	}
	if(L == 0) return 0;
	const int k = trail ? 6 : interval(tile), ox = (cx - 5) * 16, oy = (cy - 5) * 16;
	bool residue = false;
	int16_t rc[4] = { 0, 0, 0, 0 };
	for(int32_t u = 0; u < L; ++u) {
		rc[0] = rc[2] = 0xA8; rc[1] = rc[3] = 7; residue = false;
		bool drew = false;
		for(int i = 0; i < n; ++i) {
			Ray &r = rays[i];
			if(u < r.len) {
				const bool hi = r.err >= 0;
				r.err += hi ? 2 * (r.dy - r.dx) : 2 * r.dy;
				r.px += hi ? r.x_hi : r.x_lo;
				r.py += hi ? r.y_hi : r.y_lo;
				if(k != 0 && u % k == 0) {
					const int16_t sx = (int16_t)(r.px - ox), sy = (int16_t)(r.py - oy);
					if(sx > 7 && sx < 0xA8 && sy > 7 && sy < 0xA8) {
						if(!drew && i == 0 && ray0) ray0->push_back(u);
						drew = true;
						extend(rc, sy, sx);
						if(!trail) {
							if(u != 0) { if(r.have_slot) extend(rc, r.slot_y, r.slot_x); else residue = true; }
							r.slot_x = sx; r.slot_y = sy; r.have_slot = true;
						}
					}
				}
				if(stop[i] == u) { r.len = u; break; }
			} else if(u != 0) {
				if(r.have_slot) extend(rc, r.slot_y, r.slot_x); else residue = true;
			}
		}
		if(drew && any) any->push_back(u);
	}
	if(residue) return 2;
	for(int i = 0; i < 4; ++i) out[i] = (uint16_t)rc[i];
	return 1;
}

/* a drawn (tile != 0) los path: KNOWN / UNKNOWN / unchanged, and the token for its visual */
inline void drawn_path(int fx, int fy, int tx, int ty, int stop_x, int stop_y, uint16_t tile, int cx, int cy,
                       int32_t stop_step)
{
	uint16_t w[4];
	Flight &f = flight(); f.begin(true, 0);   // F1: 36E85(0, 0) and 0x12C6C run even when L = 0
	switch(drawn_rect(fx, fy, tx, ty, tile, cx, cy, stop_step, w, &f.steps)) {
	case 0: break;
	case 1: state() = KNOWN; for(int i = 0; i < 4; ++i) known_words()[i] = w[i]; break;
	default: state() = UNKNOWN; break;
	}
	f.sound = f.steps;
	f.path.set(1, fx, fy, &tx, &ty, &stop_step, tile, 0, cx, cy);
	Token &t = token(); t.on = true; t.shown = false; t.tile = tile; t.fx = (uint16_t)fx; t.fy = (uint16_t)fy; t.n = 1;
	t.sx[0] = (uint16_t)stop_x; t.sy[0] = (uint16_t)stop_y;
}

/* [U6 orig] plan 109 §513 F2c: the visual of a drawn n-ray flight (the triple crossbow, U6ObjListBridge::attack_flight) */
inline void rays_token(uint16_t tile, uint16_t fx, uint16_t fy, int n, const uint16_t *ex, const uint16_t *ey)
{
	Token &t = token(); t.on = n >= 1 && n <= 3; t.shown = false; t.tile = tile; t.fx = fx; t.fy = fy; t.n = (uint8_t)n;
	for(int i = 0; i < n && i < 3; ++i) { t.sx[i] = ex[i]; t.sy[i] = ey[i]; }
}

/* true: the flight whose pictures were shown already (plan 128) - nothing to draw.
 * a ProjectileAnim of `tile` from (fx,fy) to `count` targets: the modelled flight's own visual (the same tile, start and
 * ends in order) keeps the state, anything else is a drawing 37CBD-like nuvie does not model -> UNKNOWN */
inline bool projectile_visual(uint16_t tile, uint16_t fx, uint16_t fy, int count, const uint16_t *tx, const uint16_t *ty)
{
	Token &t = token();
	bool same = t.on && count == t.n && t.tile == tile && t.fx == fx && t.fy == fy;
	for(int i = 0; same && i < count; ++i) same = t.sx[i] == tx[i] && t.sy[i] == ty[i];
	if(getenv("U6_EFFECTS_TRACE")) fprintf(stderr, "U6DIRTY visual tile 0x%x targets %d %s\n", (unsigned)tile, count, same ? "kept" : "unknown");
	if(same) { t.on = false; return t.shown; }
	unknown();
	return false;
}

}

#endif
