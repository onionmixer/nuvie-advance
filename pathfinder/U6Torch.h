#ifndef __U6Torch_h__
#define __U6Torch_h__
/* [U6 orig] Plan 110b: the torch Use 0x32661(r) on the original object list model (U6ObjList.h).
 *   lit (flags & 0x80): 0x1AC65(r), '\n', "A torch burned out.\n" - wherever it is.
 *   both cached hands ds:E6E8 / ds:E6EE of the viewed member (roster[ds:04B3]) nonzero: "No free hand to hold the
 *   torch." - nothing changes (also for a torch on the map or an already readied one).
 *   count byte > 1: one is split off - on the map 0x1A80C(quality << 8 | 1, r's frame, 0x5A, r's X / Y on the current
 *   level ds:2C5A, state 0); anywhere else 0x1A968(roster[04B3], 1, 0x18, 0x5A) (quality 0, frame 0, readied, no
 *   hand and no 0x1D998); r's count byte - 1. Otherwise r itself.
 *   a record in state 0x10 / 0x08 goes into the first free cached hand, state 0x18 (its parent unchanged), 0x1D998
 *   (weights only).
 *   lit: flags |= 0x80, word = type + 0x400 (frame 1), count byte 0xC8; then 0x13305(0), "Torch is lit.",
 *   0x1DF45 when ds:04C0 == 0x92 (not modelled: screen / time). */
#include "U6ObjList.h"

namespace U6Torch
{

enum Kind { TORCH_UNDEFINED = -1, TORCH_OUT = 0, TORCH_NO_HAND = 1, TORCH_LIT = 2 };

struct Result
{
    int kind;
    int lit;                        // the record lit (r or the new one)
    int made;                       // the new record (-1 none)
    int hand;                       // the cached hand it went into: 2 (E6E8), 5 (E6EE), 0 none
};

// e6e8 / e6ee: the cached hands (0 empty); viewed: roster[ds:04B3]; z: ds:2C5A
inline Result use(U6ObjList::Mem &m, int r, uint16_t &e6e8, uint16_t &e6ee, int viewed, int z)
{
    Result res = { TORCH_UNDEFINED, -1, -1, 0 };
    int q = m.qty[r] & 0xFF;                                // 0x32669-0x3267B
    if(m.flags[r] & 0x80)                                   // 0x3267E-0x326A3
    {
        if(!m.del(r))
            return res;
        res.kind = TORCH_OUT;
        return res;
    }
    if(e6e8 != 0 && e6ee != 0)                              // 0x326A6-0x326C0
    {
        res.kind = TORCH_NO_HAND;
        return res;
    }
    int si = r;
    if(q > 1)                                               // 0x326C3-0x3278A
    {
        if((m.flags[r] & 0x18) == 0)
        {
            uint8_t p[3];
            int x = m.X(r), y = m.Y(r);
            p[0] = x & 0xFF;
            p[1] = ((x >> 8) & 0xFF) | ((y << 2) & 0xFF);
            p[2] = ((z << 4) & 0xFF) | (((y << 2) >> 8) & 0xFF);
            si = m.create_dispatch(((m.qty[r] >> 8) << 8) | 1, m.objw[r] >> 10, 0x5A, p, m.flags[r] & 0x18);
        }
        else
        {
            // [U6 orig] 0x1A970-0x1A986: ds:033A = 1 when the status view shows the parent's inventory
            if(m.dat04c0 == 0x92 && (m.dat04b3 & 0xFFFF) < 16 && m.roster[m.dat04b3 & 0xFFFF] == viewed)
                m.dat033a = 1;
            si = m.create_in(viewed, 1, 0x18, 0x5A);
        }
        if(si < 0)
            return res;                                     // the original goes on with -1
        res.made = si;
        m.qty[r] = (m.qty[r] & 0xFF00) | ((q - 1) & 0xFF);
    }
    int st = m.flags[si] & 0x18;                            // 0x3278D-0x327D8
    if(st == 0x10 || st == 8)
    {
        if(e6e8 == 0) { e6e8 = si; res.hand = 2; }
        else { e6ee = si; res.hand = 5; }
        m.flags[si] = (m.flags[si] & 0xE7) | 0x18;
    }
    m.flags[si] |= 0x80;                                    // 0x327DD-0x32802
    m.objw[si] = (m.objw[si] & 0x3FF) + 0x400;
    m.qty[si] = (m.qty[si] & 0xFF00) | 0xC8;
    res.kind = TORCH_LIT;
    res.lit = si;
    return res;
}

}   // namespace U6Torch

#endif
