#ifndef __U6Switch_h__
#define __U6Switch_h__
/* [U6 orig] Plan 105: the lever 0x33B09 and the switch 0x33D02 on the original object list model (U6ObjList.h).
 *   the used record's frame ^ 1 (0x33B3B / 0x33D34); if its quality (byte ds:4EE5 + 2r) is not 0, every doorway 0x12D
 *   of that quality found by the area iterator 0x19E9E(0x3FF, 0x3FF, 0, 0) / 0x19DCD (the map records of the current
 *   level in memory) gets its barrier: none on the doorway's square (0x334B1, type search by 0x19C1A) -> the lever first
 *   looks for an actor there (0x3352A: the first record below 0x100, actor 0 counting as none) and stops with
 *   "can't close" if one stands there; then 0x1A80C -> 0x1A867 makes the barrier (quantity 0, flags 0, frame: the lever's
 *   portcullis 0x136 is 3 when the doorway's frame has bit 1 (value 2) set, else 1; the switch's electric field 0xAF is
 *   0) and clears its temporary bit; a barrier already there is deleted (0x1AC65). Every change is listed in order
 *   (U6Combat::Act) for the engine. Result: 0 "strange, nothing happened.", 1 "you hear a noise.", 2 (the lever) "can't
 *   close the portcullis.". */
#include <vector>
#include "U6ObjList.h"
#include "U6Combat.h"

namespace U6Switch
{

enum { NOTHING = 0, NOISE = 1, CANT_CLOSE = 2 };
enum { ACT_OBJW = 13 };              // the record's word w (an object's frame / type)

struct State
{
    U6ObjList::Mem *m;
    const uint8_t *flags2;           // tileflag flags2 (0x19C1A)
    const uint16_t *basetile;
    bool undefined;                  // the original would read or write outside its tables
    bool complex;                    // a barrier to delete holds other records (its spill is not listed)
    bool a0aa_clear;                 // plan 109i-40d2c: a creation found the pool empty (ds:A0AA bit 5 cleared)
    std::vector<U6Combat::Act> acts;
    State() : m(0), flags2(0), basetile(0), undefined(false), complex(false), a0aa_clear(false) {}
};

// 0x334B1(type, z, y, x): the first record at (z, y, x) of this type, or -1
inline int find_at(State &s, int type, int z, int y, int x)
{
    U6ObjList::Mem &m = *s.m;
    int r = m.first_at(z, y, x, s.flags2, s.basetile);
    while(r >= 0 && (m.objw[r] & 0x3FF) != type)
        r = m.next_at();
    return r;
}

// 0x3352A(z, y, x): the first actor record at (z, y, x); -1 (and actor 0) give 0
inline int actor_at(State &s, int z, int y, int x)
{
    U6ObjList::Mem &m = *s.m;
    int r = m.first_at(z, y, x, s.flags2, s.basetile);
    while(r >= 0 && r > 0xFF)
        r = m.next_at();
    return r < 0 ? 0 : r;
}

// 0x33B09 (lever = true) / 0x33D02 (lever = false) for record r at the current level z (ds:2C5A)
inline int use(State &s, int r, bool lever, int z)
{
    U6ObjList::Mem &m = *s.m;
    int result = NOTHING;
    m.objw[r] = ((m.objw[r] & 0x3FF) + (((m.objw[r] >> 10) ^ 1) << 10)) & 0xFFFF;
    { U6Combat::Act w = { ACT_OBJW, r, 0, 0, 0, m.objw[r] }; s.acts.push_back(w); }
    int q = (m.qty[r] >> 8) & 0xFF;
    if(q == 0)
        return result;
    int barrier = lever ? 0x136 : 0xAF;
    int guard = 0;
    int c = m.area_first(0x3FF, 0x3FF, 0, 0);
    while(c >= 0)
    {
        while(c >= 0 && ((m.objw[c] & 0x3FF) != 0x12D || ((m.qty[c] >> 8) & 0xFF) != q))
            c = m.area_next();
        if(c < 0)
            break;
        if(++guard > U6ObjList::N) { s.undefined = true; return result; }
        int x = m.X(c), y = m.Y(c);
        int b = find_at(s, barrier, z, y, x);
        if(b == -1)
        {
            if(lever && actor_at(s, z, y, x) != 0)
                return CANT_CLOSE;                                       // 0x33C09: earlier changes stay
            int frame = lever ? (((m.objw[c] >> 10) & 2) ? 3 : 1) : 0;
            int n = m.create_on_map(z, y, x, 0, 0, (frame << 10) | barrier);
            if(n < 0)
            {
                // [U6 orig] plan 109i-40d2c: the pool is empty - 0x33CA0 / 0x33E28 clear bit 5 of flags[-1] = ds:A0AA,
                // actor 0xFF's status byte; no barrier, the walk goes on
                m.astat[0xFF] &= 0xDF;
                s.a0aa_clear = true;
            }
            else
            {
                m.flags[n] &= 0xDF;
                U6Combat::Act cr = { U6Combat::ACT_CREATE, n, m.Z(n), m.Y(n), m.X(n), m.objw[n] }; s.acts.push_back(cr);
            }
        }
        else
        {
            if(m.first_child(b) >= 0) s.complex = true;
            size_t e0 = m.events.size();
            m.del(b);
            for(size_t e = e0; e < m.events.size(); e++)
                if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
                {
                    if(m.events[e].recs[0] != b) s.complex = true;
                    U6Combat::Act d = { U6Combat::ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(d);
                }
        }
        result = NOISE;
        c = m.area_next();
    }
    return result;
}

}   // namespace U6Switch

#endif
