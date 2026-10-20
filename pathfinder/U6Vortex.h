#ifndef __U6Vortex_h__
#define __U6Vortex_h__
// [U6 orig] Plan 110d-3: vortex cube 0x3563C. The eight frames belong to direct children of ANY type.
#include "U6Switch.h"
namespace U6Vortex
{
struct State : U6Switch::State
{
    int codex;
    State() : codex(-1) {}
};
// Bounded 0x19D59: Mem's normal implementation has no cycle guard inside its scan.
inline int next_child(State &s, int cube, int r)
{
    U6ObjList::Mem &m = *s.m;
    for(int c = m.nxt[r], guard = 0; c >= 0; c = m.nxt[c])
    {
        if(c >= U6ObjList::N || ++guard > U6ObjList::N) { s.undefined = true; return -1; }
        if((m.flags[c] & 0x18) == 0) return -1;
        if(m.w0(c) == (cube & 0xFFFF) && (m.dat0656 == 0 || (m.flags[c] & 0x18) == 0x10 || (m.flags[c] & 0x18) == 8))
            return c;
    }
    return -1;
}
inline bool ready(State &s, int cube, int cx, int cy)
{
    U6ObjList::Mem &m = *s.m;
    if(cube < 0 || cube >= U6ObjList::N || m.nxt[cube] >= U6ObjList::N) { s.undefined = true; return false; }
    unsigned frames = 0;
    int guard = 0;
    for(int c = m.first_child(cube); c >= 0; c = next_child(s, cube, c))
    {
        if(++guard > U6ObjList::N) { s.undefined = true; return false; }
        int f = m.objw[c] >> 10;
        if(f > 8) { s.undefined = true; return false; } // original overwrites saved BP / return address (SS == DS)
        if(f < 8) frames |= 1U << f;                   // frame 8 aliases a local overwritten before its use
    }
    if(s.undefined || frames != 0xFF) return false;
    if(U6Switch::find_at(s, 0x18A, 0, 0x353, 0x399) < 0) return false;
    if(U6Switch::find_at(s, 0x18C, 0, 0x353, 0x39D) < 0) return false;
    s.codex = U6Switch::find_at(s, 0x3B, 0, 0x353, 0x39B);
    if(s.codex < 0) return false;
    return U6Combat::s16(cx - 5) <= 0x39B && U6Combat::s16(cx + 5) >= 0x39B
        && U6Combat::s16(cy - 5) <= 0x353 && U6Combat::s16(cy + 5) >= 0x353;
}
inline bool use(State &s, int cube, int cx, int cy)
{
    if(!ready(s, cube, cx, cy)) return false;
    U6Combat::State d; d.m = s.m;
    U6Combat::del_listed(d, s.codex);
    s.complex = d.complex; s.acts = d.acts;
    return true;                                      // the original ignores delete's return value
}
}
#endif
