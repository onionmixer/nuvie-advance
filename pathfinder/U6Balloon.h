#ifndef __U6Balloon_h__
#define __U6Balloon_h__
// [U6 orig] Plan 110d-4: balloon plans 0x33E83. The folded balloon Use 0x34053 is separate.
#include "U6Combat.h"
namespace U6Balloon
{
static const int PARTS[4] = { 0x1A5, 0x1A6, 0x93, 0x11C };
static const int MISSING[4] = { 0x2468, 0x2485, 0x24A0, 0x24B5 };
struct Callbacks
{
    virtual ~Callbacks() {}
    virtual bool available(int a) = 0; // 0x1EE03; the engine's existing command-view predicate
    virtual void missing_part(int i) { (void)i; } // records output order in the machine-code oracle
};
struct State : U6Combat::State
{
    int missing, made, owners[4];
    bool undefined, relocated;
    State() : missing(0), made(-1), undefined(false), relocated(false)
        { for(int i = 0; i < 4; ++i) owners[i] = -1; }
};
inline void plans(State &s, const uint8_t roster[16], int n, int a, int z, Callbacks &cb)
{
    U6ObjList::Mem &m = *s.m;
    if(n < 0 || n > 16) { s.undefined = true; return; }
    for(int i = 0; i < 4; ++i)
    {
        for(int j = 0; j < n; ++j)
            if(cb.available(roster[j]) && m.find_desc(roster[j], PARTS[i], 0) != -1)
                { s.owners[i] = roster[j]; break; }
        if(s.owners[i] < 0) { s.missing |= 1 << i; cb.missing_part(i); }
    }
    if(s.missing) return;
    if(a < 0 || a >= 0x100) { s.undefined = true; return; }
    for(int i = 0; i < 4; ++i)
        U6Combat::del_listed(s, m.find_desc(s.owners[i], PARTS[i], 0)); // re-search after earlier deletions
    int x = m.X(a), y = m.Y(a);
    uint8_t p[3] = { (uint8_t)x, (uint8_t)((x >> 8) | (y << 2)), (uint8_t)((z << 4) | (y >> 6)) };
    s.made = m.create_dispatch(0, 0, 0x1A4, p, 0);
    if(s.made < 0) { s.undefined = true; return; } // original subsequently writes flags[-1]
    m.mark_ok(s.made);
    m.flags[s.made] &= 0xDF;
    U6Combat::Act made = { U6Combat::ACT_CREATE, s.made, m.Z(s.made), m.Y(s.made), m.X(s.made), m.objw[s.made] };
    s.acts.push_back(made);
    s.relocated = m.relocate(a, z, m.Y(a), m.X(a)) >= 0; // original ignores this return, including same-square moves
}
}
#endif
