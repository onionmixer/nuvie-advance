#ifndef __U6Door_h__
#define __U6Door_h__
/* [U6 orig] Plan 109b: the NPC door helper 0x27D71(a, flag) and the passthrough 0x35482(r) on the original object list
 * model (U6ObjList.h).
 *   0x27D71: nothing unless a's type has an index (0x35F9B) with type flag 0x4000 and a is not in the party (status
 *   0x80). Then the records at a's square (0x19C1A on a's own level, 0x199FF) are walked: the first door 0x129-0x12C
 *   takes the frame flag * 4 + (frame & 3) and the walk ends (0x18F86 redraws); a passthrough 0x116 / 0x118 is used by
 *   0x35482 with ds:04A5 = 0 (no text) and the walk goes on - 0x199FF has kept the next record in ds:06F4, and a
 *   closing passthrough's 0x19C1A has replaced the walk by its destination square's (the model's iterator does both).
 *   0x35482(r): frame 0 opens - relocated north (0x116) / west (0x118) on ds:2C5A's level, frame | 2; any other frame
 *   closes - the first record at the square south / east (0x19C1A) being an actor (0 <= record < 0x100) blocks it
 *   ("Not now!"), else relocated there with frame & 1. The relocation's result is not checked. */
#include <vector>
#include <utility>
#include "U6ObjList.h"
#include "U6CanMoveTo.h"

namespace U6Door
{

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual void say(int msg) { (void)msg; }     // 0x17C83(ds:msg) - it prints nothing while ds:04A5 == 0
    virtual void redraw() {}                     // 0x18F86
    virtual void relocated(int record, int result) { (void)record; (void)result; } // observe the actual 1B26F return
};

struct State
{
    U6ObjList::Mem *m;
    int cz;                         // ds:2C5A
    int d04a5;                      // ds:04A5 (0x27D71 sets 0 around 0x35482, then 1)
    std::vector<int> changed;       // records whose word or square changed, in order
    std::vector<std::pair<int,int> > relocations; // record / actual 1B26F return; a failure still changes frame/text
    bool undefined;
    int first_record;               // last close query, observed separately from native collision helpers
    Callbacks *cb;
    State() : m(0), cz(0), d04a5(1), undefined(false), first_record(-1), cb(0) {}
};

// 0x35482(r)
inline void passthrough(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    int t = m.objw[r] & 0x3FF, f = m.objw[r] >> 10, x = m.X(r), y = m.Y(r);
    if(f == 0)
    {
        int moved = t == 0x116 ? m.relocate(r, s.cz, y - 1, x) : m.relocate(r, s.cz, y, x - 1);
        s.relocations.push_back(std::make_pair(r,moved));
        if(s.cb) s.cb->relocated(r,moved);
        m.objw[r] = (t + ((f | 2) << 10)) & 0xFFFF;
        s.changed.push_back(r);
        if(s.cb) s.cb->say(0x27E0);                      // "\nOpen the passthrough.\n"
        return;
    }
    int nx = t == 0x116 ? x : x + 1, ny = t == 0x116 ? y + 1 : y;
    int first = m.first_at(s.cz, ny, nx, m.tf2tab, m.bttab);
    s.first_record = first;
    if(first != -1 && first < 0x100)
    {
        if(s.cb) s.cb->say(0x27A4);                      // "\nNot now!\n"
        return;
    }
    int moved = m.relocate(r, s.cz, ny, nx);
    s.relocations.push_back(std::make_pair(r,moved));
    if(s.cb) s.cb->relocated(r,moved);
    m.objw[r] = (t + ((f & 1) << 10)) & 0xFFFF;
    s.changed.push_back(r);
    if(s.cb) s.cb->say(0x27F8);                          // "\nClose the passthrough.\n"
}

// 0x27D71(a, flag)
inline void npc_door(State &s, int a, int flag)
{
    U6ObjList::Mem &m = *s.m;
    if(a < 0 || a >= 0x100) { s.undefined = true; return; }
    int ti = U6CanMoveTo::type_index(m.objw[a] & 0x3FF);
    if(ti < 0 || !(U6CanMoveTo::type_flags(ti) & 0x4000) || (m.astat[a] & 0x80))
        return;
    int z = m.pos[3 * a + 2] >> 4;                       // ds:682A >> 4
    for(int r = m.first_at(z, m.Y(a), m.X(a), m.tf2tab, m.bttab); r >= 0; r = m.next_at())
    {
        int t = m.objw[r] & 0x3FF;
        if(t >= 0x129 && t <= 0x12C)
        {
            int f = m.objw[r] >> 10;
            m.objw[r] = ((((flag << 2) + (f & 3)) << 10) + t) & 0xFFFF;
            s.changed.push_back(r);
            if(s.cb) s.cb->redraw();
            return;
        }
        if(t == 0x116 || t == 0x118)
        {
            s.d04a5 = 0;
            passthrough(s, r);
            s.d04a5 = 1;
        }
    }
}

}   // namespace U6Door

#endif
