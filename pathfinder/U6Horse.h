#ifndef __U6Horse_h__
#define __U6Horse_h__
/* [U6 orig] Plan 108: mounting 0x34B93 / 0x34AC1(p = 1) and dismounting 0x34C80 a horse on the original object list
 * model (U6ObjList.h). Calls in the model's order.
 *   mount(a, h): h's word becomes framed gold (past 0x1AC65's body helper: the horse's body record stays on the map)
 *   and h is deleted; a is relocated to h's square with its own word, then takes f << 10 | 0x1AF (f = h's frame); the
 *   first record at the square behind (x - dx[f & 6], y - dy[f & 6], ds:01A2 / 01AA) - whatever it is - takes type 0x1AF
 *   keeping its frame.
 *   dismount(a): d = a's frame & 6 before the change; a takes 0x19533(base type, movement flags & 7) << 10 | base type;
 *   the first 0x1AF behind (by d) is deleted ("Rear horse???" when none); 0x363E9(0x1AE, 0, 0, z) makes a horse at
 *   0,0 (frame 6, its body east at 1,0 with frame 14, temporary bit cleared); the first of the 3x3 squares around a (x
 *   outer, y inner, the centre left out) where 0x25D7F lets the horse stand gets it (relocated, the body follows);
 *   none: "No room!" and the horse is deleted. */
#include <vector>
#include "U6ObjList.h"
#include "U6Combat.h"

namespace U6Horse
{

// 0x19533(type, dir8): an actor's frame for a direction
inline int frame_of(int t, int d)
{
    if(t == 0xFC || t == 0xDD || t == 0x162 || t == 0x167 || t == 0x184)
        return d >> 1;
    if(t == 0x15C || t == 0x15D || t == 0x15E || t == 0x15F || t == 0x166 || t == 0x169 || t >= 0x1AA || t == 0x19D
       || (t >= 0x16F && t <= 0x174) || t == 0x156 || t == 0x15A || t == 0x188)
        return d;
    if(t == 0x16A)
        return d * 6 + 7;
    if(t == 0x1A8)
        return d * 4 + 3;
    if(t == 0x16B)
        return (d >> 1) + d + 1;
    if((t >= 0x178 && t <= 0x183) || t == 0x199 || t == 0x19A)
        return d * 2 + 1;
    return 0;
}

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual bool can_move(int a, int x, int y) = 0;      // 0x25D7F(a, x, y)
    virtual void say(int) {}                             // 0x17C83(msg): ds:26FB "Rear horse???", ds:24D5 "No room!"
};

struct State
{
    U6ObjList::Mem *m;
    int z;                          // ds:2C5A
    bool undefined;                 // the original would read outside its tables
    bool rear_missing;              // dismount: "Rear horse???"
    bool no_room;                   // dismount: "No room!"
    bool ring = false;              // plan 112r: the search behind the rider never ends (a ring of records)
    bool no_slot = false;           // dismount: no free actor record - 0x363E9 gives -1 and 0x34C80 goes on with it (plan 112n)
    int body;                       // mount: the record that became the rider's back; dismount: the deleted back
    int horse, horse_body;          // dismount: the new horse and its body record (-1 none)
    int hx, hy;                     // dismount: the horse's square
    std::vector<U6Combat::Act> acts;
    bool omon = false;
    State() : m(0), z(0), undefined(false), rear_missing(false), no_room(false), body(-1), horse(-1), horse_body(-1),
              hx(-1), hy(-1) {}
};

inline void del_listed(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    size_t e0 = m.events.size();
    if(m.first_child(r) >= 0)
        s.undefined = true;                              // (a spill is not listed)
    m.del(r);
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        {
            U6Combat::Act d = { U6Combat::ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(d);
        }
}

// 0x34B93 after its checks + 0x34AC1(a, x, y, f, 1)
inline void mount(State &s, int a, int h)
{
    U6ObjList::Mem &m = *s.m;
    int x = m.X(h), y = m.Y(h), f = m.objw[h] >> 10;
    m.objw[h] = ((m.objw[h] & 0xFC00) + 0x58) & 0xFFFF;
    del_listed(s, h);
    if(m.relocate(a, s.z, y, x) < 0) { s.undefined = true; return; }
    { U6Combat::Act r = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(r); }
    m.objw[a] = ((f << 10) | 0x1AF) & 0xFFFF;
    m.ctr_x = x; m.ctr_y = y;                            // 0x34AF0/0x34AF4: the centre = the horse's square (plan 109i-41a)
    int d = f & 6;
    int b = m.first_at(s.z, y - m.dsc(0x1AA + d), x - m.dsc(0x1A2 + d), m.tf2tab, m.bttab);
    if(b < 0) { s.undefined = true; return; }            // 0x34B40 writes objw[-1]
    m.objw[b] = ((m.objw[b] & 0xFC00) | 0x1AF) & 0xFFFF;
    s.body = b;
}

// 0x34AC1(a, x, y, f, p = 0) from the conversation opcode 0x9C (0x208A1, plan 109i-21): a is relocated to (x, y) with
// its own word, takes f << 10 | 0x1AF, and a new back record is made by 0x1A80C(0, f + 8, 0x1AF, pos3, 0) on the square
// behind - pos3 packed as 0x34B46..0x34B59 does it (z << 4 in byte 2, x as a word at byte 0, y << 2 OR'ed over the
// word at byte 1)
inline void mount_converse(State &s, int a, int f, int y, int x)
{
    U6ObjList::Mem &m = *s.m;
    if(m.relocate(a, s.z, y, x) < 0) { s.undefined = true; return; }
    { U6Combat::Act r = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(r); }
    m.objw[a] = ((f << 10) | 0x1AF) & 0xFFFF;
    m.ctr_x = x; m.ctr_y = y;                            // 0x34AF0/0x34AF4: the centre = the arguments (plan 109i-41a)
    int d = f & 6;
    int rx = (x - m.dsc(0x1A2 + d)) & 0xFFFF, ry = ((y - m.dsc(0x1AA + d)) << 2) & 0xFFFF;
    uint8_t p[3] = { (uint8_t)(rx & 0xFF), (uint8_t)((rx >> 8) | (ry & 0xFF)), (uint8_t)(((s.z << 4) | (ry >> 8)) & 0xFF) };
    int b = m.create_dispatch(0, f + 8, 0x1AF, p, 0);
    if(b < 0) { s.undefined = true; return; }
    s.body = b;
}

// 0x34D31-0x34D5A: the first 0x1AF on the square behind; *ring: the walk goes round for ever
inline int rear_at(U6ObjList::Mem &m, int z, int y, int x, bool *ring)
{
    m.it_bound = 2 * U6ObjList::N + 1; m.it_ring = false;
    int b = m.first_at(z, y, x, m.tf2tab, m.bttab), n = 0;
    while(b >= 0 && (m.objw[b] & 0x3FF) != 0x1AF && ++n <= 2 * U6ObjList::N)
        b = m.next_at();
    *ring = m.it_ring || n > 2 * U6ObjList::N;
    m.it_bound = 0; m.it_ring = false;
    return *ring ? -1 : b;
}

// 0x34C80(a); w: a's new word (0x19533 of its base type and direction)
inline void dismount(State &s, int a, int w, Callbacks &cb)
{
    U6ObjList::Mem &m = *s.m;
    int x = m.X(a), y = m.Y(a), d = (m.objw[a] >> 10) & 6;
    m.objw[a] = w & 0xFFFF;
    int b = rear_at(m, s.z, y - m.dsc(0x1AA + d), x - m.dsc(0x1A2 + d), &s.ring);
    if(s.ring) { s.undefined = true; return; }
    if(b >= 0) { s.body = b; del_listed(s, b); }
    else { s.rear_missing = true; cb.say(0x26FB); }
    if(m.actor_free_n != 0 && m.actor_free >= 0x100) { s.omon = true; return; }   // plan 112r: the horse is made of an object record (U6ObjListBridge::omon_dismount)
    int h = m.create_actor(s.z, 0, 0, 0x1AE | (6 << 10));   // 0x363E9: 0x1AA00, then frame 6 (0x36538-0x36546)
    if(h < 0)
    {
        // [U6 orig] plan 112n: 0x1AA00 has no free record - 0x363E9 returns its -1 (0x3641A), no body record either. 0x34C80 does
        // not test it: 0x25D7F reads the mover's word at ds:3546 (Callbacks::can_move with -1); on the first square that is
        // free 0x1B26F(-1) returns at once, with none "No room!" is said and 0x1AC65(-1) returns at once
        if(m.actor_free_n != 0 || m.uninit) { s.undefined = true; return; }
        s.no_slot = true;
        for(int k = 0; k < 9; k++)
            if(k != 4 && cb.can_move(-1, x + k / 3 - 1, y + k % 3 - 1)) return;
        s.no_room = true;
        cb.say(0x24D5);
        return;
    }
    s.horse = h;
    int hb = m.create_on_map(s.z, 0, 1, 0, 1, 0x1AE | (14 << 10));   // 0x36573-0x3658C
    if(hb < 0) { s.undefined = true; return; }           // (nuvie always makes the body object)
    m.flags[hb] &= 0xDF;
    s.horse_body = hb;
    for(int i = 0; i < 3; i++)
        for(int j = 0; j < 3; j++)
        {
            if(i == 1 && j == 1)
                continue;
            int nx = x + i - 1, ny = y + j - 1;
            if(cb.can_move(h, nx, ny))
            {
                if(m.relocate(h, s.z, ny, nx) < 0) { s.undefined = true; return; }
                s.hx = m.X(h); s.hy = m.Y(h);
                return;
            }
        }
    s.no_room = true;
    cb.say(0x24D5);
    del_listed(s, h);
}

}   // namespace U6Horse

#endif
