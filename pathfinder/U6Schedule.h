#ifndef __U6Schedule_h__
#define __U6Schedule_h__
/* [U6 orig] Header-only port of Ultima VI's NPC schedule machinery (game.exe), part 1 (plan 94): the path planner
 * 0x28AA7 with insert 0x287E4, build 0x28369 and reverse 0x28A0D, the cost grid 0x2A0DA with 0x29FD5 and the plate
 * search 0x27E95. It is a line-by-line port of the Python model tools/compare/u6_schedule_model.py (Planner,
 * CostGrid, ObjIter.plate), which was checked against the original machine code under Unicorn (plans 91-92), and it
 * is itself compared with the original by tests/engine/u6_schedule_harness.cpp + tools/compare/u6_schedule_core_check.py.
 * No engine types: objects come from the original object-list model U6ObjList::Mem (record order, cell index and
 * iterators of the original), the rest from State, which points at the original's globals and far tables.
 *
 * Undefined behaviour: where the original would read memory this core does not hold, `uninit` is counted and a
 * fixed value is used (a build that never chose a direction stops with the commands it has; a table index outside
 * tileflag / basetile reads 0; a window-buffer index outside 0..1599 reads 0). A build that does not end in 200000
 * steps counts `runaway` and stops the same way. Everything else (16-bit wrap, signed / unsigned compares, byte
 * truncation) follows the original. */
#include <stdint.h>
#include <string.h>
#include "U6ObjList.h"

namespace U6Schedule {

/* the callees left to the engine: teleport 0x2868C, adopt 0x27FE6, relocate 0x1B26F (reads State::no_damage) */
struct Callbacks
{
    virtual ~Callbacks() {}
    virtual void teleport(int a) = 0;
    virtual void adopt(int a) = 0;
    virtual void relocate(int a, int x, int y, int z) = 0;
};

struct State
{
    U6ObjList::Mem *ol;              // records, chain, cell index ds:D8E7, iterators (ds:0658, 06F4.., 0703.., BDCE..)
    const uint8_t *tf1, *tf2;        // tileflag flags1 ds:B3EB / flags2 ds:8C46 (2048 entries each)
    const uint16_t *base;            // basetile ds:6824 (1024 entries)
    const uint8_t *window;           // ds:8E51: the 40x40 map tiles of the window (1600 bytes)
    uint8_t *wt;                     // far *ds:3544: worktype per actor (256)
    uint8_t *p2f;                    // far *ds:342F: path slot per actor (256)
    uint8_t *path;                   // far *ds:8C42: 8 slots x 32 command bytes
    uint8_t slot_actor[8], slot_cmd[8], slot_step[8];   // ds:2CAA, ds:2CB2, ds:2CBA
    uint8_t g[0x13];                 // ds:EBC4..EBD6 (planner globals, byte image)
    uint16_t tele_budget;            // ds:17A5
    uint16_t search_count;           // ds:17A7
    uint16_t cx, cy, cz;             // ds:2C56 / 2C58 / 2C5A
    uint16_t no_damage;              // ds:06E6
    uint8_t *ws;                     // far *ds:9E39: the planner's whole 64KB segment ...
    uint16_t ws_off;                 // ... and the offset the far pointer holds
    Callbacks *cb;
    int uninit, runaway;
    const char *why;                 // the first place that counted uninit (diagnostics)
};

static inline int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
static inline bool inside(int v) { v = s16(v); return 0 <= v && v <= 0x27; }
static inline int abs16(int v) { v = s16(v); return s16(v < 0 ? -v : v); }

static const int DX4[4] = { 0, 1, 0, -1 };   // [U6 orig] ds:185A: north east south west
static const int DY4[4] = { -1, 0, 1, 0 };   // [U6 orig] ds:185E

class Planner
{
public:
    State &s;
    explicit Planner(State &st) : s(st) {}

    // ---- memory helpers
    void bad(const char *w) { if(!s.uninit && !s.why) s.why = w; s.uninit++; }
    int gb(int off) const { return s.g[off - 0xEBC4]; }
    void gbset(int off, int v) { s.g[off - 0xEBC4] = v & 0xFF; }
    int gw(int off) const { return s.g[off - 0xEBC4] | (s.g[off - 0xEBC4 + 1] << 8); }
    void gwset(int off, int v) { s.g[off - 0xEBC4] = v & 0xFF; s.g[off - 0xEBC4 + 1] = (v >> 8) & 0xFF; }
    int wsb(int i) const { return s.ws[(s.ws_off + i) & 0xFFFF]; }
    void wsset(int i, int v) { s.ws[(s.ws_off + i) & 0xFFFF] = v & 0xFF; }
    int wsw(int i) const { return wsb(i) | (wsb(i + 1) << 8); }
    void wswset(int i, int v) { wsset(i, v); wsset(i + 1, v >> 8); }
    int head(int b) const { return wsw(0x640 + ((b << 1) & 0xFFFF)); }
    void set_head(int b, int v) { wswset(0x640 + ((b << 1) & 0xFFFF), v); }
    int nxt(int n) const { return wsw(0x840 + ((n << 1) & 0xFFFF)); }
    void set_nxt(int n, int v) { wswset(0x840 + ((n << 1) & 0xFFFF), v); }
    static int grid(int y, int x) { return (((y * 40) & 0xFFFF) + x) & 0xFFFF; }

    int pb(int i)                    // far *ds:8C42 + EBC9 * 32 + i
    {
        int k = ((gb(0xEBC9) << 5) & 0xFFFF) + i;
        if(k < 0 || k >= 0x100) { bad("path slot"); return 0; }
        return s.path[k];
    }
    void pbset(int i, int v)
    {
        int k = ((gb(0xEBC9) << 5) & 0xFFFF) + i;
        if(k < 0 || k >= 0x100) { bad("path slot"); return; }
        s.path[k] = v & 0xFF;
    }
    int actor_byte(uint8_t *tab, int a) { if(a < 0 || a > 0xFF) { bad("actor table"); return 0; } return tab[a]; }
    void actor_set(uint8_t *tab, int a, int v) { if(a < 0 || a > 0xFF) { bad("actor table"); return; } tab[a] = v & 0xFF; }
    void slot_set(uint8_t *tab, int e, int v) { if(e < 0 || e > 7) { bad("slot table"); return; } tab[e] = v & 0xFF; }
    int rec_ok(int r) { if(r < 0 || r >= U6ObjList::N) { bad("record"); return 0; } return 1; }
    int f1(int t) { t &= 0xFFFF; if(t >= 0x800) { bad("flags1 index"); return 0; } return s.tf1[t]; }
    int f2(int t) { t &= 0xFFFF; if(t >= 0x800) { bad("flags2 index"); return 0; } return s.tf2[t]; }
    int tile_of(int o)               // basetile[number] + frame (16 bits)
    {
        int w = s.ol->objw[o];
        return (s.base[w & 0x3FF] + (w >> 10)) & 0xFFFF;
    }
    int map_tile(int g)              // ds:8E51 + g
    {
        g &= 0xFFFF;
        if(g >= 1600) { bad("window index"); return 0; }
        return s.window[g];
    }
    void origin(int &ox, int &oy) const
    {
        ox = ((s.cx - 16) & 0xFFFF) & 0x3F8;
        oy = ((s.cy - 16) & 0xFFFF) & 0x3F8;
    }

    // ---- 0x27E95 (z = [bp+6], y = [bp+8], x = [bp+0xA]): 0x77 N / E / S / W of (x, y) -> 1 / 3 / 5 / 7, else 0
    int plate(int z, int y, int x)
    {
        for(int si = 0; si < 8; si += 2)
        {
            int dx = U6ObjList::DS_1A2[si], dy = U6ObjList::DS_1A2[8 + si];   // ds:1A2[si], ds:1AA[si]
            int o = s.ol->first_at(z & 0xFFFF, (y + dy) & 0xFFFF, (x + dx) & 0xFFFF, s.tf2, s.base);
            while(s16(o) >= 0)
            {
                if((s.ol->objw[o] & 0x3FF) == 0x77) break;
                o = s.ol->next_at();
            }
            if(s16(o) >= 0) return si + 1;
        }
        return 0;
    }

    // ---- 0x29FD5 (y = [bp+6], x = [bp+8], tile = [bp+0xA]): one object tile's resistance
    void resist(int y, int x, int t)
    {
        int g = (((y * 0x28) & 0xFFFF) + x) & 0xFFFF;
        int c = wsb((g + 0xC40) & 0xFFFF);
        if(c == 0xFF)
        {
            // [U6 orig] a blocked cell: the MAP tile's water flag and a passable object tile make a bridge (0x2A005);
            // the object tile is read only after the water test (0x2A011-0x2A021)
            if(f1(map_tile(g)) & 1)
            {
                int f = f1(t);
                if(!(f & 2)) wsset((g + 0xC40) & 0xFFFF, ((f >> 4) + 1) & 0xFF);
            }
            return;
        }
        int f = f1(t);
        if(f & 2)
            wsset((g + 0xC40) & 0xFFFF, 0xFF);
        else if(!(f & 4))                                  // [U6 orig] a wall flag leaves the cost (0x2A07E)
        {
            int v = c + (f >> 4);
            wsset((g + 0xC40) & 0xFFFF, v > 0xFF ? 0xFF : v);
        }
    }

    // ---- 0x2A0DA: the 40x40 cost grid at workspace +0xC40 (the actor argument is not read)
    void cost_grid()
    {
        int ox, oy;
        origin(ox, oy);
        for(int r = 0; r < 0x28; r++)
            for(int c = 0; c < 0x28; c++)
            {
                int g = r * 0x28 + c;
                int f = f1(map_tile(g));
                wsset(0xC40 + g, (f & 2) ? 0xFF : ((f >> 4) + 1) & 0xFF);
            }
        s.ol->level = s.cz;                                // [U6 orig] 0x19E9E takes the level from ds:2C5A
        int o = s.ol->area_first((oy + 0x27) & 0xFFFF, (ox + 0x27) & 0xFFFF, oy, ox);
        while(s16(o) >= 0)
        {
            if(!rec_ok(o)) return;
            int di = ((s.ol->w0(o) & 0x3FF) - ox) & 0xFFFF;
            int si = (((s16(s.ol->w1(o)) >> 2) & 0x3FF) - oy) & 0xFFFF;
            int w = s.ol->objw[o], n = w & 0x3FF;
            int t = tile_of(o);
            int ff2 = f2(t);
            int g = (((si * 0x28) & 0xFFFF) + di) & 0xFFFF;
            if(0x129 <= n && n <= 0x12C)                   // [U6 orig] doors: +1 below 8 frames, else blocked
            {
                int c = wsb((g + 0xC40) & 0xFFFF);
                if((w >> 10) < 8 && c < 0xFF) wsset((g + 0xC40) & 0xFFFF, c + 1);
                else wsset((g + 0xC40) & 0xFFFF, 0xFF);
                if(ff2 & 0x40)                             // second tile above (none at y = 0), else left
                {
                    if(si) wsset(((((si - 1) * 0x28) & 0xFFFF) + di + 0xC40) & 0xFFFF, 0xFF);
                }
                else if(di)
                    wsset((g + 0xC3F) & 0xFFFF, 0xFF);
            }
            else if(n == 0x116 || n == 0x118)              // [U6 orig] passthroughs: +1 below 0xFF
            {
                int c = wsb((g + 0xC40) & 0xFFFF);
                if(c < 0xFF) wsset((g + 0xC40) & 0xFFFF, c + 1);
            }
            else if(s16(o) >= 0x100)                       // [U6 orig] actors (records below 0x100) add nothing
            {
                resist(si, di, t);
                if(ff2 & 0x80)
                {
                    if(di) resist(si, (di - 1) & 0xFFFF, (t - 1) & 0xFFFF);
                    if(ff2 & 0x40)
                    {
                        if(si) resist((si - 1) & 0xFFFF, di, (t - 2) & 0xFFFF);
                        if(di && si) resist((si - 1) & 0xFFFF, (di - 1) & 0xFFFF, (t - 3) & 0xFFFF);
                    }
                }
                else if(ff2 & 0x40)
                {
                    if(si) resist((si - 1) & 0xFFFF, di, (t - 1) & 0xFFFF);
                }
            }
            o = s.ol->area_next();
        }
    }

    // ---- 0x28A0D: reverse a path slot (each command's direction turned round)
    void reverse(int slot)
    {
        int base = (slot << 5) & 0xFFFF;
        int di = 0;
        while(di < 0x20 && pidx(base, di) >= 0 && s.path[pidx(base, di)] != 0) di++;
        for(int si = 0; (di + 1) / 2 > si; si++)
        {
            int a = pidx(base, si), b = pidx(base, di - 1 - si);
            if(a < 0 || b < 0) return;
            int t = s.path[a] ^ 2;
            s.path[a] = (s.path[b] ^ 2) & 0xFF;
            s.path[b] = t & 0xFF;
        }
    }
    int pidx(int base, int i) { int k = (base + i) & 0xFFFF; if(k >= 0x100) { bad("path slot"); return -1; } return k; }

    // ---- 0x28AA7 (y = [bp+6], x = [bp+8], actor = [bp+0xA])
    void plan(int y, int x, int a)
    {
        int di = y & 0xFFFF, si = x & 0xFFFF;
        a &= 0xFFFF;
        if(!rec_ok(a)) return;
        int swapped = 0;
        gwset(0xEBCC, 0);
        gwset(0xEBD1, 0xFFFF);
        int ox, oy;
        origin(ox, oy);
        // [U6 orig] the actor's window-relative position is computed once, before a teleport (0x28AEF-0x28B0A)
        int axr = ((s.ol->w0(a) & 0x3FF) - ox) & 0xFFFF;
        int ayr = (((s16(s.ol->w1(a)) >> 2) & 0x3FF) - oy) & 0xFFFF;
        if(s16(si) < 0)                                    // object mode: y is the object number
            gwset(0xEBD3, di);
        else
        {
            si = (si - ox) & 0xFFFF;
            di = (di - oy) & 0xFFFF;
            gwset(0xEBD3, 0xFFFF);
            if(axr == si && ayr == di)
            {
                s.cb->adopt(a);
                return;
            }
            int z = s.ol->Z(a);
            if(!(z == s.cz && inside(axr) && inside(ayr) && inside(si) && inside(di)))
            {
                if(s16(s.tele_budget) >= 3) return;
                s.cb->teleport(a);
                if(actor_byte(s.wt, a) != 0x81) return;
                if(!(inside(axr) && inside(ayr)))
                {
                    int t = si; si = axr; axr = t;
                    t = di; di = ayr; ayr = t;
                    swapped = 1;
                }
                int e;
                if(abs16((si - 20) & 0xFFFF) > abs16((di - 20) & 0xFFFF)) e = s16(si) < 20 ? 3 : 1;
                else e = s16(di) < 20 ? 0 : 2;
                gwset(0xEBD1, e);
            }
        }
        s.search_count = (s.search_count + 1) & 0xFFFF;
        cost_grid();
        for(int i = 0; i < 1600; i++) wsset(i, 0xFF);
        for(int i = 0; i < 256; i++) wswset(0x840 + 2 * i, i + 1);
        for(int i = 0; i < 256; i++) wswset(0x640 + 2 * i, 0xFFFF);
        wswset(0xA3E, 0xFFFF);
        gwset(0xEBCC, 0);
        gwset(0xEBC7, 0);
        gbset(0xEBD0, 0);
        gbset(0xEBC6, 0);
        insert(0, ayr, axr, 0);
        if(gw(0xEBD3) == 0xFFFF && gw(0xEBD1) == 0xFFFF)  // [U6 orig] exact compares (0x28CC7-0x28CE5)
            insert(0x80, di, si, 0);
        while(s16(head(gb(0xEBC6))) >= 0 && gw(0xEBCC) == 0)
        {
            int b = gb(0xEBC6);
            int n = head(b);
            set_head(b, nxt(n));
            int sx = wsb(0xA40 + n), sy = wsb(0xB40 + n);
            set_nxt(n, gw(0xEBC7));
            gwset(0xEBC7, n);
            int v = wsb(grid(sy, sx));
            int tag = v & 0x80, base = v & 0x7F;
            int g = grid(sy, sx);
            // [U6 orig] west, east, north, south; the neighbour's cost is read before insert checks its bounds
            insert(tag, sy, (sx - 1) & 0xFFFF, wsb(g + 0xC3F) + base);
            insert(tag, sy, (sx + 1) & 0xFFFF, wsb(g + 0xC41) + base);
            insert(tag, (sy - 1) & 0xFFFF, sx, wsb(grid((sy - 1) & 0xFFFF, sx) + 0xC40) + base);
            insert(tag, (sy + 1) & 0xFFFF, sx, wsb(grid((sy + 1) & 0xFFFF, sx) + 0xC40) + base);
            if(s16(head(gb(0xEBC6))) < 0)                  // [U6 orig] skip empty buckets up to ds:EBD0
                while(gb(0xEBC6) < gb(0xEBD0) && s16(head(gb(0xEBC6))) < 0)
                    gbset(0xEBC6, gb(0xEBC6) + 1);
        }
        if(gw(0xEBCC))
        {
            if(swapped)                                    // [U6 orig] onto the edge cell, then reverse (0x28E7B-0x28EAC)
            {
                s.no_damage = 0;
                s.cb->relocate(a, (gw(0xEBCA) + ox) & 0xFFFF, (gw(0xEBCE) + oy) & 0xFFFF, s.ol->Z(a));
                s.no_damage = 1;
                reverse(gb(0xEBC9));
            }
            int e9 = gb(0xEBC9);
            actor_set(s.wt, a, 0x83);
            actor_set(s.p2f, a, e9);
            slot_set(s.slot_actor, e9, a);
            slot_set(s.slot_cmd, e9, 0);
            slot_set(s.slot_step, e9, 0);
        }
        else
        {
            int w = actor_byte(s.wt, a);
            if(w == 0x81) actor_set(s.wt, a, 0x86);        // [U6 orig] no path: go to -> given up, object walk -> deferred
            else if(w == 0x82) actor_set(s.wt, a, 0x80);
        }
    }

    // ---- 0x287E4 (tag = [bp+6], y = [bp+8], x = [bp+0xA], cost = [bp+0xC])
    void insert(int tag, int y, int x, int cost)
    {
        tag &= 0xFFFF; y &= 0xFFFF; x &= 0xFFFF; cost &= 0xFFFF;
        if(gw(0xEBCC)) return;
        if(s16(cost) > 0x7F) return;
        if(!(inside(x) && inside(y))) return;
        int c = wsb(grid(y, x));
        if(c != 0xFF && (c & 0x80) != tag)                 // [U6 orig] met the other search
        {
            gwset(0xEBCC, 1);
            build(y, x);
            return;
        }
        int e3 = gw(0xEBD3);
        if(s16(e3) >= 0)                                   // object mode: the object type on this cell
        {
            int ox, oy;
            origin(ox, oy);
            int z = s.cz, qy = (y + oy) & 0xFFFF, qx = (x + ox) & 0xFFFF;
            int o = s.ol->first_at(z, qy, qx, s.tf2, s.base) & 0xFFFF;
            while(s16(o) >= 0)
            {
                int t = s.ol->objw[o] & 0x3FF;
                bool hit = false;
                if(e3 == 0xE4 && t == 0xFC && (plate(z, qy, qx) & 0xFFFF)) hit = true;   // [U6 orig] a chair at a plate
                if(!hit && e3 != 0xE4 && t == e3) hit = true;
                if(hit)
                {
                    gwset(0xEBCC, 1);
                    build(y, x);
                    return;
                }
                o = s.ol->next_at() & 0xFFFF;
            }
        }
        int e1 = gw(0xEBD1);
        if(s16(e1) >= 0)                                   // edge mode: the target edge row or column
        {
            if((x == 0 && e1 == 3) || (x == 0x27 && e1 == 1) || (y == 0 && e1 == 0) || (y == 0x27 && e1 == 2))
            {
                gwset(0xEBCC, 1);
                gwset(0xEBCA, x);
                gwset(0xEBCE, y);
                build(y, x);
                return;
            }
        }
        c = wsb(grid(y, x));
        if(!((c & 0x7F) > s16(cost))) return;
        int n = gw(0xEBC7);
        if(s16(n) < 0) return;                             // [U6 orig] no free node
        if(gb(0xEBD0) < s16(cost)) gbset(0xEBD0, cost);
        gwset(0xEBC7, nxt(n));
        set_nxt(n, head(cost));                            // [U6 orig] equal costs are LIFO (0x2899E-0x289E4)
        wsset(0xA40 + n, x);
        wsset(0xB40 + n, y);
        set_head(cost, n);
        wsset(grid(y, x), cost | tag);
    }

    // ---- 0x28369 (y = [bp+6], x = [bp+8]): downhill from the meeting cell, then on through the other half
    int pick(int cx, int cy, int di, int sel, bool half2)
    {
        int best = 0xFF;
        for(int k = 0; k < 4; k++)
        {
            int nx = (cx + DX4[k]) & 0xFFFF, ny = (cy + DY4[k]) & 0xFFFF;
            if(!(inside(nx) && inside(ny))) continue;
            int v = wsb(grid(ny, nx));
            if(half2 && v < 0x80) continue;
            if(v < best) { best = v; sel = k; }
            else if(v == best && di == k) { best = v; sel = k; }   // [U6 orig] a tie keeps the previous direction
        }
        return sel;                                        // -1: never chosen (the original's uninitialised [bp-0xa])
    }

    void build(int y, int x)
    {
        int cy = y & 0xFFFF, cx = x & 0xFFFF;
        int y0 = cy, x0 = cx;
        int di = 0, n = 0, sel = -1;
        long steps = 0;
        pbset(0, 0);
        while(wsb(grid(cy, cx)) != 0)
        {
            if(++steps > 200000) { s.runaway++; pbset(n, 0); return; }
            sel = pick(cx, cy, di, sel, false);
            if(sel < 0) { bad("build direction"); pbset(n, 0); return; }
            di = sel;
            cx = (cx + DX4[di]) & 0xFFFF;
            cy = (cy + DY4[di]) & 0xFFFF;
            if(n != 0 && (pb(0) & 3) == (di ^ 2))
                pbset(0, pb(0) + 4);
            else
            {
                if(n < 0x1F) n++;                          // [U6 orig] prepending saturates at 31 (0x28465-0x284B6)
                for(int k = n; k > 0; k--) pbset(k, pb(k - 1));
                pbset(0, (di ^ 2) + 4);
            }
        }
        if(s16(gw(0xEBD3)) < 0 && s16(gw(0xEBD1)) < 0)    // [U6 orig] bidirectional: on through the 0x80 half
        {
            cx = x0; cy = y0;
            wsset(grid(cy, cx), 0xFF);
            while(wsb(grid(cy, cx)) > 0x80)
            {
                if(++steps > 200000) { s.runaway++; pbset(n, 0); return; }
                sel = pick(cx, cy, di, sel, true);
                if(sel < 0) { bad("build direction"); pbset(n, 0); return; }
                di = sel;
                cx = (cx + DX4[di]) & 0xFFFF;
                cy = (cy + DY4[di]) & 0xFFFF;
                if(n >= 0x1F) break;                       // [U6 orig] appending stops at 31 (0x285F3-0x285F7)
                if(n != 0 && (pb(n - 1) & 3) == di)
                    pbset(n - 1, pb(n - 1) + 4);
                else
                {
                    pbset(n, di + 4);
                    n++;
                }
            }
        }
        pbset(n, 0);
    }
};

}   // namespace U6Schedule

#endif
