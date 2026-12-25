#ifndef __U6Facing_h__
#define __U6Facing_h__
/* [U6 orig] Header-only port of Ultima VI's actor facing / frame update 0x263D4 (game.exe; called with a direction
 * 0..7 after a step and to face a target), with the blocked-square test 0x26348 and the "other body part" search
 * 0x19613 (plan 97). Walk phases (movement flag bit 7), the seated frames on a chair 0xFC / throne 0x147, the
 * two-tile creatures (0x1AA..), the ship 0x19C (the sea serpent is 0x15A) and the dragon 0x19B body parts are all
 * handled here, the body parts through the original object-list model (U6ObjList::Mem: iterators, relocate 0x1B26F,
 * dragon_find 0x1A5B1). Compared with the original machine code under Unicorn by tests/engine/u6_schedule_harness.cpp and
 * tools/compare/u6_schedule_core_check.py. No engine types. */
#include <stdint.h>
#include "U6ObjList.h"

namespace U6Facing {

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int map_tile(int x, int y, int z) = 0;   // 0x18C09: the map tile number at (x, y, z)
    virtual int random(int a, int b) = 0;           // 0x3B8F9(a, b): unsigned min(a, b)..max(a, b)
    // The Player host commits 1B578's native damage before face writes its final frame.
    // Other callers retain their explicit Mem hooks and the original relocation result.
    virtual int relocate(U6ObjList::Mem &m, int r, int z, int y, int x) { return m.relocate(r, z, y, x); }
};

struct State
{
    U6ObjList::Mem *ol;              // records, iterators, relocate (its tables set with set_tables)
    const uint8_t *tf1, *tf2;        // tileflag flags1 ds:B3EB / flags2 ds:8C46 (2048 entries each)
    const uint16_t *base;            // basetile ds:6824 (1024 entries)
    uint8_t *move_flags;             // far *ds:4D4C (256)
    const uint8_t *status;           // ds:9FAB (256)
    uint16_t *f17a3;                 // ds:17A3: the actor has just stepped (set by 0x29046, cleared here)
    uint8_t *f033c;                  // ds:033C
    int cz;                          // ds:2C5A
    Callbacks *cb;
    int uninit;
};

// [U6 orig] plan 113m M4: ds:1A2..2A9 as it is now, for a frame past the 16th of a two-tile type (its direction deltas are read behind the
// tables: a party member whose word the roster's or the names' bytes were pulled over); NULL: not known (uninit)
inline const uint8_t *(*&ds_past())() { static const uint8_t *(*f)() = 0; return f; }

static inline int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
#ifndef U6FACING_MUT
#define U6FACING_MUT 0               // deliberately wrong variants for the checker's self-test (plan 97), never in the engine
#endif
static const uint8_t DS_17DE[4] = { 0x20, 0x10, 0x80, 0x40 };   // [U6 orig] ds:17DE: ship link bits

class Facing
{
public:
    State &s;
    explicit Facing(State &st) : s(st) {}

    int past(int i) { if(!ds_past() || i >= 0x108) { s.uninit++; return 0; } return (int8_t)ds_past()()[i]; }
    int dx(int d) { d &= 0xFFFF; if(d >= 16) return past(d); return U6ObjList::DS_1A2[d]; }   // ds:1A2 + d
    int dy(int d) { d &= 0xFFFF; if(d + 8 >= 16) return past(d + 8); return U6ObjList::DS_1A2[8 + d]; }   // ds:1AA + d
    bool rec(int r) { if(r < 0 || r >= U6ObjList::N) { s.uninit++; return false; } return true; }
    int num(int r) { return s.ol->objw[r] & 0x3FF; }
    int frame(int r) { return s.ol->objw[r] >> 10; }
    void set_frame(int r, int f) { s.ol->objw[r] = (num(r) + ((f << 10) & 0xFFFF)) & 0xFFFF; }
    int f1(int t)                                         // (behind flags1's 800h bytes lies flags2, as in TILEFLAG)
    { t &= 0xFFFF; if(t >= U6ObjList::tile_limit() && (!ds_past() || t >= 0x1000)) { s.uninit++; return 0; } return s.tf1[t]; }
    int tile(int r) { return (s.base[num(r)] + frame(r)) & 0xFFFF; }
    int mf(int a) { if(a < 0 || a > 0xFF) { s.uninit++; return 0; } return s.move_flags[a]; }
    void set_mf(int a, int v) { if(a < 0 || a > 0xFF) { s.uninit++; return; } s.move_flags[a] = v & 0xFF; }

    // ---- 0x262DE: 1 when the actor is outside the map-buffer window
    int out_window(int a)
    {
        U6ObjList::Mem &m = *s.ol;
        if(m.Z(a) != s.cz) return 1;
        if(s16(((m.X(a) - m.bbc8) & 0xFFFF) & m.coord_mask) > 0x27) return 1;
        if(s16(((m.Y(a) - m.bbca) & 0xFFFF) & m.coord_mask) > 0x27) return 1;
        return 0;
    }

    // the direction resolver repeated through 0x263D4: an even direction is taken, an odd (diagonal) one keeps the
    // current facing unless it is not adjacent to either component
    static int resolve(int di, int dir)
    {
        dir = s16(dir);
        if(!(dir & 1)) return dir >> 1;
        if(((((dir >> 1) - di) + 1) & 3) > 1) return (di + 2) & 3;
        return di;
    }

    // ---- 0x26348 (y = [bp+6], x = [bp+8]): 1 when the square blocks (map tile or a blocking object)
    int blocked(int y, int x)
    {
        U6ObjList::Mem &m = *s.ol;
        if(f1(s.cb->map_tile(x & 0xFFFF, y & 0xFFFF, s.cz) & 0xFF) & 2) return 1;
        int o = m.first_at(s.cz, y & 0xFFFF, x & 0xFFFF, s.tf2, s.base);
        while(s16(o) >= 0)
        {
            if(!(o < 0x100 && (s.status[o] & 0x80)))      // [U6 orig] party members do not block
            {
                // [U6 orig] the part tile of a double-size object (0658 from the iterator)
                if(f1((s.base[num(o)] + frame(o) - m.dat0658) & 0xFFFF) & 2) return 1;
            }
            o = m.next_at();
        }
        return 0;
    }

    // ---- 0x19613 (a): the other body part of a two-tile creature, the head of a silver serpent part, else a itself
    int other_part(int a)
    {
        U6ObjList::Mem &m = *s.ol;
        if(s16(a) < 0) return 0xFFFF;
        if(!rec(a)) return a;
        int res = a;
        int t = num(a);
        if(t >= 0x1AA || t == 0x19B || t == 0x19C)
        {
            int x = m.X(a), y = m.Y(a), want;
            int f = f1(tile(a)) & 0xF0;
            if(f == 0x80) { y--; want = 0x20; }
            else if(f == 0x40) { x++; want = 0x10; }
            else if(f == 0x20) { y++; want = 0x80; }
            else if(f == 0x10) { x--; want = 0x40; }
            else return a;
            int o = m.first_at(s.cz, y & 0xFFFF, x & 0xFFFF, s.tf2, s.base);
            while(s16(o) >= 0)
            {
                if(num(o) == t && (f1(tile(o)) & want)) { res = o; break; }
                o = m.next_at();
            }
            return res;
        }
        if(t == 0x19D && a >= 0x100)
        {
            int h = m.qty[a] & 0xFF;                     // [U6 orig] ds:4EE4 low byte: the serpent's head
            if(num(h) == 0x19D) res = h;
        }
        return res;
    }

    // ---- 0x263D4 (dir = [bp+6], a = [bp+8])
    void face(int dir, int a)
    {
        U6ObjList::Mem &m = *s.ol;
        dir &= 0xFFFF;
        if(!rec(a)) { *s.f17a3 = 0; return; }
        int sit = 0, n = 0, o = -1;
        if(out_window(a) == 0)
        {
            o = m.first_at(m.Z(a), m.Y(a), m.X(a), s.tf2, s.base);
            while(s16(o) >= 0)
            {
                n = num(o);
                if(n == 0xFC || (n == 0x147 && ((frame(o) - m.dat0658) & 0xFFFF) == 2)) { sit = 1; break; }
                o = m.next_at();
            }
        }
        int t = num(a);
        int f = frame(a);
        int di, si;
        if((t >= 0x178 && t <= 0x183) || (t >= 0x199 && t <= 0x19A))          // people: 4 frames a direction
        {
            if(sit)
            {
                si = (U6FACING_MUT == 1) ? 2 : 3;
                di = (n == 0xFC) ? frame(o) : 2;          // [U6 orig] the chair's frame is the seated direction
            }
            else
            {
                di = resolve(f >> 2, dir);
                switch(f & 3)
                {
                case 0: set_mf(a, mf(a) & 0x7F); si = 1; break;
                case 1: si = (mf(a) & 0x80) ? 0 : 2; break;
                case 2: set_mf(a, mf(a) | 0x80); si = 1; break;
                default: si = 1; break;
                }
            }
            set_frame(a, di * 4 + si);
        }
        else if(t == 0x16A)                                // 12 frames a direction
        {
            di = resolve(f / 12, dir);
            switch(f % 12)
            {
            case 3: set_mf(a, mf(a) & 0x7F); si = 7; break;
            case 7: si = (mf(a) & 0x80) ? 3 : 11; break;
            case 11: set_mf(a, mf(a) | 0x80); si = 7; break;
            default: si = 7; break;
            }
            set_frame(a, di * 12 + si);
        }
        else if(t == 0x164)
            set_frame(a, s.cb->random(2, 0));
        else if(t == 0x16B)                                // 3 frames a direction
        {
            di = resolve(f / 3, dir);
            switch(f % 3)
            {
            case 0: set_mf(a, mf(a) & 0x7F); si = 1; break;
            case 1: si = (mf(a) & 0x80) ? 0 : 2; break;
            default: set_mf(a, mf(a) | 0x80); si = 1; break;
            }
            set_frame(a, di * 3 + si);
        }
        else if(t == 0x15C || t == 0x15D || t == 0x15E || t == 0x156 || t == 0x166 || t == 0x169 || t >= 0x1AA ||
                t == 0x15F || t == 0x15A || (t >= 0x16F && t <= 0x174) || t == 0x188)   // 2 frames a direction
        {
            di = f >> 1;
            si = f;
            if(!(t >= 0x1AA && *s.f17a3 == 0))
            {
                if(dir & 1)                                // [U6 orig] a diagonal step against a wall turns to the free side
                {
                    int x = m.X(a), y = m.Y(a);
                    if(U6FACING_MUT == 2)
                    {
                        if(blocked(y, (x - dx(dir)) & 0xFFFF)) dir = (dir + 1) & 4;
                        else if(blocked((y - dy(dir)) & 0xFFFF, x)) dir = (dir & 4) + 2;
                    }
                    else if(blocked((y - dy(dir)) & 0xFFFF, x)) dir = (dir & 4) + 2;
                    else if(blocked(y, (x - dx(dir)) & 0xFFFF)) dir = (dir + 1) & 4;
                }
                di = resolve(di, dir);
                si = (si & 1) ? 0 : 1;
            }
            si = di * 2 + (si & 1);
            if(t >= 0x1AA && *s.f17a3)                     // [U6 orig] the other half follows (a itself when none)
            {
                int p = other_part(a);
                if(s16(p) >= 0)
                {
                    if(frame(p) & 8) set_frame(p, (si & 7) + 8);
                    else set_frame(p, (si & 7) ^ 4);
                    s.cb->relocate(m, p, s.cz, (m.Y(a) - dy(di * 2)) & 0xFFFF, (m.X(a) - dx(di * 2)) & 0xFFFF);
                }
            }
            set_frame(a, si);
        }
        else if(t == 0x19C && *s.f17a3)                    // ship: the parts in front and behind
        {
            di = resolve((f & 6) >> 1, dir);
            si = di * 2 + 9;
            int x = m.X(a), y = m.Y(a);
            int d2 = (m.objw[a] >> 10) & 6;                // [U6 orig] overwrites the dir argument (0x2690F-0x2691F)
            int c = m.first_at(s.cz, (y + dy(d2)) & 0xFFFF, (x + dx(d2)) & 0xFFFF, s.tf2, s.base);
            while(s16(c) >= 0)
            {
                if(c >= 0x100 && num(c) == 0x19C && frame(c) < 8 && (f1(tile(c)) & DS_17DE[d2 >> 1]))
                {
                    set_frame(c, si - ((U6FACING_MUT == 4) ? 7 : 8));
                    s.cb->relocate(m, c, s.cz, (y + dy(di * 2)) & 0xFFFF, (x + dx(di * 2)) & 0xFFFF);
                    break;
                }
                c = m.next_at();
            }
            c = m.first_at(s.cz, (y - dy(d2)) & 0xFFFF, (x - dx(d2)) & 0xFFFF, s.tf2, s.base);
            while(s16(c) >= 0)
            {
                if(c >= 0x100 && num(c) == 0x19C && frame(c) > 15 && (f1(tile(c)) & DS_17DE[(d2 >> 1) ^ 2]))
                {
                    set_frame(c, si + 8);
                    s.cb->relocate(m, c, s.cz, (y - dy(di * 2)) & 0xFFFF, (x - dx(di * 2)) & 0xFFFF);
                    break;
                }
                c = m.next_at();
            }
            set_frame(a, si);
        }
        else if(t == 0x162 || t == 0x167 || t == 0x19E || t == 0x184)          // 1 frame a direction
            set_frame(a, resolve(f, dir));
        else if(t == 0x1A8)
        {
            di = resolve(f >> 3, dir);
            set_frame(a, di * 8 + ((f & 4) ? 3 : 7));
            if(out_window(a) == 0) *s.f033c = s.cb->random(4, 2) & 0xFF;
        }
        else if(t == 0x19B && f < 8)                       // dragon: the four parts take ds:17CE frames
        {
            int x = m.X(a), y = m.Y(a);
            for(int k = 0; k < 4; k++)
            {
                int p = m.dragon_find(f, k * 2, s.cz, y, x);
                if(s16(p) >= 0) set_frame(p, U6ObjList::DS_17CE[(dir & 6) * 2 + k]);
            }
            set_frame(a, dir & 6);
        }
        if(U6FACING_MUT != 3) *s.f17a3 = 0;                // [U6 orig] 0x26CB6
    }
};

}   // namespace U6Facing

#endif
