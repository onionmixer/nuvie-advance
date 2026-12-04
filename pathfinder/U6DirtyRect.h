#ifndef __U6DirtyRect_h__
#define __U6DirtyRect_h__

#include <stdint.h>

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
 *  UNKNOWN drawn pixels or stack residue (named stop when E2 would read it) */
namespace U6DirtyRect {

enum { BSS0 = 0, RESET = 1, UNKNOWN = 2 };

inline uint8_t &state() { static uint8_t s = BSS0; return s; }
inline void unknown() { state() = UNKNOWN; }

/* a tile-0 los_range_check path of `length` pixel steps that stopped at step `stop_step` (-1: never stopped) */
inline void undrawn_path(int32_t length, int32_t stop_step)
{
	if(length <= 0) return;                              // the step loop never runs: unchanged
	state() = (stop_step >= 0 && stop_step < length - 1) ? UNKNOWN : RESET;
}

}

#endif
