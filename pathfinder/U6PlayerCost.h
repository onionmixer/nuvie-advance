#ifndef __U6PlayerCost_h__
#define __U6PlayerCost_h__
/* [U6 orig] 27C11..27CCF, after stepping aside and before changing the centre.
 * The caller re-reads roster[selected] and supplies the held direction (DI),
 * even when a diagonal slid onto an axis. The wind is signed ds:2C53.
 * This changes movement points and the live terrain/object query state only.
 * Native Player integration is the next part of plan 109i-42 section 109. */
#include "U6Gather.h"

namespace U6PlayerCost
{
inline void charge(U6Gather::State &s, int a, int dir, int wind)
{
    static const uint8_t ship[8] = { 10, 5, 3, 4, 5, 4, 3, 5 };
    static const uint8_t skiff[8] = { 3, 4, 5, 7, 10, 7, 5, 4 };
    U6ObjList::Mem &m = *s.m;
    int type = m.objw[a] & 0x3FF;
    dir &= 7;
    wind &= 0xFF;
    if(wind & 0x80) wind -= 0x100;
    if(type == 0x19C && wind >= 0)
        U6Gather::sub_mpts(s, ship[(dir - wind) & 7], a);
    else if(type == 0x19E)
    {
        int current = dir;
        int tile = s.cb->map_tile(m.ctr_x, m.ctr_y, m.level) & 0xFF;
        if(tile >= 8 && tile < 16) current = tile - 8;
        U6Gather::sub_mpts(s, skiff[(dir - current) & 7], a);
    }
    else
    {
        if(type != 0x19F && type != 0x1A7)
        {
            U6Gather::walk_cost(s, a);
            if(!m.dsc(0x1A2 + dir) || !m.dsc(0x1AA + dir)) return;
        }
        U6Gather::sub_mpts(s, 5, a);
    }
}
}
#endif
