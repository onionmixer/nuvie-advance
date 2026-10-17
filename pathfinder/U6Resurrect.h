#ifndef __U6Resurrect_h__
#define __U6Resurrect_h__
/* [U6 orig] Header-only port of Ultima VI's resurrection from a corpse (plan 103a): 0x1B112 (an actor back at its
 * corpse's top-level square, the corpse's direct children into its inventory, the corpse deleted) and 0x22B02 (a party
 * member: 0x1B112, status / HP 1 / base word / magic 0x2B549 / experience by karma, the first free square of rings 1-4
 * around it by can_move_to, back into the party 0x1EF66). On the original object-list model (U6ObjList::Mem) with an
 * ordered list of what changed for the engine. Compared with the original machine code under Unicorn by
 * tests/engine/u6_schedule_harness.cpp and tools/compare/u6_schedule_core_check.py. No engine types. */
#include <stdint.h>
#include <vector>
#include "U6ObjList.h"
#include "U6Combat.h"
#include "U6Death.h"

namespace U6Resurrect {

#ifndef U6RES_MUT
#define U6RES_MUT 0                    // deliberately wrong variants for the checker's self-test (plan 103a), never in the engine
#endif

enum { ACT_GIVE = 12 };                // ACT_GIVE: record r into actor y's inventory with location state w (0x10 / 0x18)

struct Callbacks
{
    virtual ~Callbacks() {}
    // 0x25D7F(y, x, a) - pushed a, x, y; here (a, x, y) as the harness's other can_move callbacks (16-bit x, y unmasked)
    virtual int can_move(int a, int x, int y) = 0;
};

struct State : public U6Death::State
{
    uint8_t *mp;                       // ds:9AF5 magic points (bytes)
    uint8_t *xp;                       // ds:9BF5 experience (words, little-endian)
    const uint8_t *intel;              // ds:3433 intelligence
    uint8_t *w9e35;                    // far ds:9E35
    uint8_t *roster;                   // ds:3533 (16): roster slot k = ds:3533 + k
    int party_n;                       // ds:8E50
    int karma;                         // ds:2C52
    Callbacks *rcb;
    State() : mp(0), xp(0), intel(0), w9e35(0), roster(0), party_n(0), karma(0), rcb(0) {}
};

// ---- 0x2B549(a): an actor's maximum magic points by its word's type (the result is stored as a byte by the callers)
inline int max_mp(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    int t = m.objw[a] & 0x3FF, v = 0;
    if(t == 0x19A) v = s.intel[a] << 1;
    if(t == 0x17A) v = s.intel[a];
    else if(t == 0x179 || t == 0x182) v = s.intel[a] >> 1;
    return v;
}

// a relocated actor whose word is one of these types would run the relocation's body / serpent / slime helpers or
// 0x165's word change - not listed (the corpse words 0x153 / 0x162 never are)
inline void check_plain(State &s, int a)
{
    int t = s.m->objw[a] & 0x3FF;
    if(t == 0x176 || t == 0x19B || t == 0x19C || t > 0x1A9 || t == 0x19D || t == 0x177 || t == 0x165)
        s.complex = true;
}

// ---- 0x1B112(corpse) (pushed: corpse); returns the actor number (0xFFFF for a negative corpse)
inline int raise(State &s, int corpse)
{
    U6ObjList::Mem &m = *s.m;
    if(U6Combat::s16(corpse) < 0)
        return 0xFFFF;
    if(corpse >= U6ObjList::N) { m.uninit++; return 0xFFFF; }
    m.dat065a = 1;
    int a = (m.qty[corpse] >> 8) & 0xFF;                               // ds:4EE5 + 2 * corpse
    int top = corpse;
    for(int guard = 0; m.flags[top] & 0x18; guard++)                    // 0x1B145-0x1B157: up the parent words
    {
        top = m.w0(top);
        if(top >= U6ObjList::N || guard > U6ObjList::N) { m.uninit++; m.dat065a = 0; return a; }
    }
    check_plain(s, a);
    // 0x1B159-0x1B196: 0x1B26F(Z, Y, X, a) pushed a, X, Y, Z = relocate(r a, z, y, x); its result is not looked at
    if(m.relocate(a, m.Z(top), m.Y(top), m.X(top)) >= 0)
    { U6Combat::Act rl = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(rl); }
    for(int guard = 0;; guard++)                                        // 0x1B1C9 / 0x1B19D: 0x19D00, then 0x1B59D
    {
        int c = m.first_child(corpse);
        if(c < 0)
            break;
        int st = ((m.objw[c] & 0x3FF) == 0x4C) ? ((U6RES_MUT == 1) ? 0x10 : 0x18) : 0x10;   // the amulet of submission
        // 0x1B59D(state, par, r) pushed r, a, state = into_container(state, par a, r c)
        if(m.into_container(st, a, c) < 0 || guard > U6ObjList::N)
            { m.hang++; break; }                                         // the original loops for ever
        U6Combat::Act g = { ACT_GIVE, c, 0, a, 0, st }; s.acts.push_back(g);
    }
    size_t e0 = m.events.size();
    if(!m.del(corpse))                                                  // 0x1B1D6: 0x1AC65(corpse)
        m.hang++;
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        {
            if(m.events[e].recs[0] != corpse) s.complex = true;
            U6Combat::Act d = { U6Combat::ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(d);
        }
    m.dat065a = 0;
    return a;
}

// ---- 0x1EF66(a): into the party (the name copy 0x1ED50 / 0x3C1F1 / 0x3C20E / 0x3CD7A into ds:3236 is not modelled);
// returns 0, or 1 / 2 when refused
inline int party_add(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    if(s.d2c54 == s.party_n) return 1;                                  // the vehicle slot is selected
    if(s.party_n == 8) return 2;
    s.party_n++;
    s.roster[s.party_n - 1] = a & 0xFF;                                 // ds:3532[8E50]
    m.astat[a] |= 0x80;
    if((m.astat[a] & 0x60) == 0)
        m.astat[a] = (m.astat[a] & 0x9F) | 0x40;
    s.wt[a] = 1;
    s.w9e35[a] = 3;
    if((m.objw[a] & 0x3FF) == 0x188)
    {
        m.objw[a] = ((m.objw[a] & 0xFC00) + 0x182) & 0xFFFF;
        U6Combat::Act w = { U6Death::ACT_WORD, a, 0, 0, 0, m.objw[a] }; s.acts.push_back(w);
    }
    return 0;
}

// ---- 0x22B02(corpse) (pushed: corpse)
inline void revive(State &s, int corpse)
{
    U6ObjList::Mem &m = *s.m;
    int a = raise(s, corpse);
    if(U6Combat::s16(a) < 0) { m.uninit++; return; }                    // the original writes ds:9FAA, 66E3, objw[-1]
    m.astat[a] &= 0xEF;
    s.hp[a] = 1;
    m.objw[a] = U6Death::base_word(s, a);
    { U6Combat::Act w = { U6Death::ACT_WORD, a, 0, 0, 0, m.objw[a] }; s.acts.push_back(w); }
    s.mp[a] = max_mp(s, a) & 0xFF;
    m.astat[a] &= 0xE0;
    if(s.karma < ((U6RES_MUT == 2) ? 0x63 : 0x62))                      // 0x22B47: unsigned byte compare
    {
        long xp = s.xp[2 * a] | (s.xp[2 * a + 1] << 8);                 // zero-extended word, 0x107F3 / 0x10B4A
        long v = xp * s.karma / 100;
        s.xp[2 * a] = v & 0xFF;
        s.xp[2 * a + 1] = (v >> 8) & 0xFF;
    }
    check_plain(s, a);
    bool found = false;
    int fx = 0, fy = 0;
    for(int r = 1; r < 5 && !found; r++)                                 // 0x22B80-0x22CC3
        for(int i = 0; i < 2 * r + 1 && !found; i++)
        {
            int cx[4], cy[4];
            int X = m.X(a), Y = m.Y(a);
            cx[0] = X - r + i; cy[0] = Y - r;
            cx[1] = X - r;     cy[1] = Y - r + i;
            cx[2] = X + r - i; cy[2] = Y + r;
            cx[3] = X + r;     cy[3] = Y + r - i;
            if(U6RES_MUT == 3) { int tx = cx[0], ty = cy[0]; cx[0] = cx[1]; cy[0] = cy[1]; cx[1] = tx; cy[1] = ty; }
            for(int k = 0; k < 4 && !found; k++)
            {
                int x = cx[k], y = cy[k];
                if(U6RES_MUT == 5) { x &= 0x3FF; y &= 0x3FF; }
                if(s.rcb->can_move(a, x & 0xFFFF, y & 0xFFFF))
                    { found = true; fx = x; fy = y; }
            }
        }
    if(!found) { fx = m.X(a); fy = m.Y(a); }                            // 0x22CC6-0x22CF7
    int z = (U6RES_MUT == 4) ? m.Z(a) : s.z;                            // ds:2C5A, not the corpse's level
    // 0x1B26F(ds:2C5A, y, x, a) pushed a, x, y, z
    if(m.relocate(a, z, fy & 0xFFFF, fx & 0xFFFF) >= 0)
    { U6Combat::Act rl = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(rl); }
    if(m.astat[a] & 0x80)                                                // 0x22CFC: its result is not looked at
        party_add(s, a);
}

}   // namespace U6Resurrect

#endif
