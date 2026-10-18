#ifndef __U6Gather_h__
#define __U6Gather_h__
/* [U6 orig] Plan 107c: the party gathering 0x183B2(mode) with its walking on the original object list model
 * (U6ObjList.h): the walk toward a square 0x29317, the diagonal step 0x291E0, one step 0x29046 (the rules of
 * U6Schedule.h's Walker::step), the walk cost 0x28F67, the movement points 0x26CC4 and the Chebyshev distance 0x2AFFB.
 * ds:17B2 / 17B4 / 17A3 are set and cleared as the original does; can_move_to 0x25D7F, the facing 0x263D4, the NPC door
 * 0x27D71, the random 0x3B8F9, the map tile, the rider dismount 0x34C80 and the window update 0x1838C are callbacks.
 * Random calls are made with the arguments in stack order (the last one pushed first), as the harness's stubs log them.
 * Source argument orders: 0x29317(a, x, y), 0x291E0(a, d1, d2), 0x29046(a, dir, avoid), 0x2AFFB(a, x, y). */
#include "U6ObjList.h"

namespace U6Gather
{

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int can_move(int a, int x, int y) = 0;      // 0x25D7F (reads State::f17b2 / f17b4)
    virtual void face(int a, int dir) = 0;               // 0x263D4 (ends with ds:17A3 = 0)
    virtual void door(int a, int flag) { (void)a; (void)flag; }   // 0x27D71 (a party member: nothing)
    virtual int random(int a, int b) = 0;                // 0x3B8F9, stack order
    virtual int map_tile(int x, int y, int z) = 0;
    virtual void dismount(int a) = 0;                    // 0x34C80
    virtual void update() {}                             // 0x1838C
    virtual void render() {}                             // 0x1CB82 / 0x12C6C (and ds:2A48 for mode 1)
};

struct State
{
    U6ObjList::Mem *m;              // also its move_flags / tile damage hooks for the relocations
    const uint8_t *tf1;             // tileflag flags1 (ds:B3EB)
    const uint16_t *base;           // basetile (ds:6824)
    uint8_t *move_flags;            // far ds:4D4C
    uint8_t *mpts;                  // ds:8D4A
    const uint8_t *dex;             // ds:3316
    const uint8_t *wt;              // far ds:3544
    const uint8_t *base_obj;        // far ds:8C30 (words)
    int roster[16], n;              // ds:3533, ds:8E50
    int cx, cy, cz;                 // ds:2C56 / 2C58 / 2C5A
    int f17ab, f17b2, f17b4, f17a3; // ds:17AB / 17B2 / 17B4 / 17A3
    int f2cc2, f2c63, f2c66;        // combat mode, the time-stretch flags 0x26CC4 reads
    int d2a48;                      // ds:2A48 (mode 1)
    bool undefined;
    Callbacks *cb;
    State() : m(0), tf1(0), base(0), move_flags(0), mpts(0), dex(0), wt(0), base_obj(0), n(0), cx(0), cy(0), cz(0),
              f17ab(0), f17b2(0), f17b4(0), f17a3(0), f2cc2(0), f2c63(0), f2c66(0), d2a48(0), undefined(false), cb(0)
    {
        for(int i = 0; i < 16; i++) roster[i] = 0;
    }
};

inline int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
inline int abs_cwd(int v) { v &= 0xFFFF; int sg = (v & 0x8000) ? 0xFFFF : 0; return ((v ^ sg) - sg) & 0xFFFF; }
inline int level(State &s, int r) { return s.m->pos[3 * r + 2] >> 4; }   // ds:682A >> 4 (any record)

// 0x26CC4(a, n)
inline void sub_mpts(State &s, int n, int a)
{
    U6ObjList::Mem &m = *s.m;
    n = s16(n);
    int st = m.astat[a];
    if((m.objw[a] & 0x3FF) == 0x1AF) n >>= 1;
    if(s.f2c66 && (st & 0x80)) n >>= 1;
    else if(s.f2c63 && (st & 0x20)) n = s16(n * 2);
    if(n < 1) n = 1;
    s.mpts[a] = (s.mpts[a] - n) & 0xFF;
}

inline int tile_of(State &s, int o)
{
    U6ObjList::Mem &m = *s.m;
    return (s.base[m.objw[o] & 0x3FF] + (m.objw[o] >> 10)) & 0xFFFF;
}

inline int f1(State &s, int t)
{
    t &= 0xFFFF;
    if(t >= 0x800) { s.undefined = true; return 0; }
    return s.tf1[t];
}

// 0x28F67(a): 5 + the square's map and object resistances
inline void walk_cost(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    int cost = 5;
    int x = m.X(a), y = m.Y(a), z = m.Z(a);
    int f = f1(s, s.cb->map_tile(x, y, z) & 0xFF);
    if(!(f & 2)) cost += f >> 4;
    int o = m.first_at(z, y, x, m.tf2tab, m.bttab);
    while(s16(o) >= 0)
    {
        f = f1(s, tile_of(s, o));
        if(!(f & 2)) cost += f >> 4;
        o = m.next_at();
    }
    sub_mpts(s, cost, a);
}

// 0x2AFFB(a, x, y)
inline int cheb(State &s, int a, int x, int y)
{
    U6ObjList::Mem &m = *s.m;
    int d1 = (m.X(a) - x) & 0xFFFF, d2 = (m.Y(a) - y) & 0xFFFF;
    if(s16(d1) < 0) d1 = (-s16(d1)) & 0xFFFF;
    if(s16(d2) < 0) d2 = (-s16(d2)) & 0xFFFF;
    return s16(d1) <= s16(d2) ? d2 : d1;
}

inline void moved(State &s, int a, int d)
{
    s.move_flags[a] = (s.move_flags[a] & 0xF8) | d;
    s.f17a3 = 1;
    s.cb->face(a, d);
}

// 0x29046(a, dir, avoid)
inline int step(State &s, int a, int d, int avoid)
{
    U6ObjList::Mem &m = *s.m;
    d &= 7;
    walk_cost(s, a);
    int nx = (m.X(a) + m.dsc(0x1A2 + d)) & 0xFFFF;
    int ny = (m.Y(a) + m.dsc(0x1AA + d)) & 0xFFFF;
    if((m.astat[a] & 0x80) && s.f2cc2)
        if(s16(abs_cwd(s.cx - nx)) > 8 || s16(abs_cwd(s.cy - ny)) > 8)
            return 0;
    s.f17b4 = avoid & 0xFFFF;
    if(!(s.cb->can_move(a, nx, ny) & 0xFFFF)) { s.f17b4 = 0; return 0; }
    s.f17b4 = 0;
    s.cb->door(a, 1);
    if(m.relocate(a, s.cz, ny, nx) < 0) s.undefined = true;
    moved(s, a, d);
    s.cb->door(a, 0);
    return 1;
}

// 0x291E0(a, d1, d2): d1 the horizontal direction (2 / 6), d2 the vertical one (0 / 4)
inline int diag(State &s, int a, int d1, int d2)
{
    U6ObjList::Mem &m = *s.m;
    if((m.objw[a] & 0x3FF) == 0x19D)
        return 0;
    int d = (d2 == 0 && d1 == 6) ? 7 : (s16(d1 + d2) >> 1);
    walk_cost(s, a);
    int nx = (m.X(a) + m.dsc(0x1A2 + d)) & 0xFFFF;
    int ny = (m.Y(a) + m.dsc(0x1AA + d)) & 0xFFFF;
    s.f17b2 = 1;
    s.f17b4 = 1;
    int ok = s.cb->can_move(a, nx, m.Y(a)) & 0xFFFF;
    if(!ok)
        ok = s.cb->can_move(a, m.X(a), ny) & 0xFFFF;
    s.f17b2 = 0;
    if(ok && (s.cb->can_move(a, nx, ny) & 0xFFFF))
    {
        s.f17b4 = 0;
        s.cb->door(a, 1);
        if(m.relocate(a, s.cz, ny, nx) < 0) s.undefined = true;
        moved(s, a, d);
        s.cb->door(a, 0);
        return 1;
    }
    s.f17b4 = 0;
    return 0;
}

// 0x29317(a, x, y): 1 when a step was made
inline int walk_to(State &s, int a, int x, int y)
{
    U6ObjList::Mem &m = *s.m;
    int avoid = s.f17ab == 0 ? 1 : 0;
    int dx = s16(x - m.X(a)), dy = s16(y - m.Y(a));
    if((dx == 0 && dy == 0) || s.wt[a] == 0xE)
    {
        sub_mpts(s, 5, a);
        return 0;                                        // (ds:17B2 left as it was)
    }
    int h = dx == 0 ? (s.cb->random(1, 0) ? 2 : 6) : (dx < 0 ? 6 : 2);
    int v = dy == 0 ? (s.cb->random(1, 0) ? 0 : 4) : (dy < 0 ? 0 : 4);
    s.f17b2 = 0;
    int adx = s16(abs_cwd(dx)), ady = s16(abs_cwd(dy));
    bool vert;
    if(adx < 4 && ady < 4)
        vert = adx < ady ? true : adx == ady ? s.cb->random(1, 0) != 0 : false;
    else
        vert = s16(s.cb->random((adx + ady) & 0xFFFF, 1)) > adx;
    int first = vert ? v : h, second = vert ? h : v;
    int ret = 1;
    if(!step(s, a, first, avoid) && !diag(s, a, h, v) && !step(s, a, second, avoid)
       && !(s.cb->random(1, 0) == 0 && step(s, a, second ^ 4, 1)))   // 0x294B9 / 0x2950C: random 0 -> the reverse
    {
        walk_cost(s, a);
        ret = 0;
    }
    s.f17b2 = 1;
    return ret;
}

// 0x183B2(mode)
inline void gather(State &s, int mode)
{
    U6ObjList::Mem &m = *s.m;
    for(int i = 0; i < s.n; i++)
        if((m.objw[s.roster[i]] & 0x3FF) == 0x1AF)
            s.cb->dismount(s.roster[i]);
    s.cb->update();
    if(mode != 0)
    {
        for(int round = 0; round < 0x1E; round++)
        {
            bool all = true;
            for(int i = 0; i < s.n; i++)
            {
                int si = s.roster[i];
                if(m.astat[si] & 4)
                    m.objw[si] = (s.base_obj[2 * si] | (s.base_obj[2 * si + 1] << 8)) & 0xFFFF;
                m.astat[si] &= 0xF9;
                if(level(s, si) == (s.cz & 0xFFFF) && (m.astat[si] & 0x16) == 0 && (s.move_flags[si] & 0x10) == 0)
                {
                    if(m.X(si) == (s.cx & 0xFFFF) && m.Y(si) == (s.cy & 0xFFFF))
                    {
                        if(mode != 0) s.cb->render();
                        m.dat06e6 = 0;
                        if(m.relocate(si, 0xF, s.cy, s.cx) < 0) s.undefined = true;
                        m.dat06e6 = 1;
                        if(mode == 1) { s.d2a48 = 1; s.cb->render(); }
                    }
                    else if(walk_to(s, si, s.cx, s.cy))
                        all = false;
                    else if(s16(cheb(s, si, s.cx, s.cy)) < 2)
                    {
                        if(m.relocate(si, s.cz, s.cy, s.cx) < 0) s.undefined = true;
                    }
                    else
                        step(s, si, s.cb->random(3, 0) << 1, 1);
                }
                s.mpts[si] = s.dex[si];
            }
            if(mode != 0) s.cb->render();
            if(all)
                break;
        }
    }
    m.dat06e6 = 0;
    for(int i = 0; i < s.n; i++)
        if(level(s, s.roster[i]) != 0xF)
            if(m.relocate(s.roster[i], 0xF, s.cy, s.cx) < 0) s.undefined = true;
    m.dat06e6 = 1;
}

}   // namespace U6Gather

#endif
