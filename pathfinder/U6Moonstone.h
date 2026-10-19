#ifndef __U6Moonstone_h__
#define __U6Moonstone_h__
/* [U6 orig] Plan 110d-1: bury a moonstone, 0x32AB5. The caller reads the terrain at roster[2C54]'s X/Y and
 * ds:2C5A. On accepted terrain the eight-position table is written, then 0x1B26F moves the stone and reinserts
 * the selected actor at that same square. Even this second, same-square move changes list order / the cache
 * and, with ds:06E6 != 0, the actor's movement flags and the tile-damage callback. */
#include "U6ObjList.h"

namespace U6Moonstone
{
inline bool terrain(int tile) { return (tile >= 1 && tile <= 7) || (tile >= 0x10 && tile <= 0x6F); }

inline bool bury(U6ObjList::Mem &m, int r, int a, int z, uint16_t spots[8][3])
{
    int f = m.objw[r] >> 10;
    if(f >= 8) return false;                            // the original writes outside its eight-entry table
    int x = m.X(a), y = m.Y(a);
    spots[f][0] = x; spots[f][1] = y; spots[f][2] = z;
    int stone = m.relocate(r, z, y, x);                 // 0x32B86
    int actor = m.relocate(a, z, y, x);                 // 0x32B9F (also when the actor is already there)
    return stone >= 0 && actor >= 0;                    // original ignores both results; the bridge preflights them
}
}
#endif
