#ifndef __U6Idle_h__
#define __U6Idle_h__
/* [U6 orig] Header-only port of Ultima VI's idle animation 0x12023 (game.exe FUN_11fb_0073, called by 0x12C6C while
 * ds:0340 is set; plan 102c). With no time stop (ds:2C6A == 0): ds:0338 + 1 and the tile animation (driver calls,
 * done by nuvie's TileManager - here a callback), then, when ds:033E is set, every actor record 0..0xFF on the
 * current level within 5 squares of ds:2C56 / ds:2C58 (plain subtraction and abs 0x3C3BC, no map wrap) that is not
 * paralysed / asleep / dead (status & 0x16) gets its type's idle rule: word frames, the movement flags' bit 7, the
 * hydra's 0x1A9 parts, the dragon's parts (0x1A5B1) and a two-tile creature's other half (0x19613); no position
 * changes. ds:033E = 0, then the redraw 0x1CB82 when a rule asked for it. Every random draw is 0x3B8F9 in the
 * original order. Compared with the original machine code under Unicorn by tests/engine/u6_schedule_harness.cpp and
 * tools/compare/u6_schedule_core_check.py. No engine types. */
#include <stdint.h>
#include <vector>
#include "U6ObjList.h"
#include "U6Facing.h"

namespace U6Idle {

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int random(int a, int b) = 0;  // 0x3B8F9(a, b): unsigned min(a, b)..max(a, b)
    virtual void driver3f() {}             // 0x1209E: lcall [ds:ECB8] with offset 0x3F on an even ds:0338
    virtual bool part_kept() { return false; }   // 0x12858's jump (plan 113s S3c-2); true: it is altered, stop here
    virtual bool flip_kept() { return false; }   // 0x1285A (plan 113s S3c-4); true: si + 1, no picture asked for, the interrupts off
    virtual bool other_ends() { return false; }  // 0x12888 (S3c-4); true: the original ended there
    virtual void redraw() = 0;             // 0x128D6: 0x1CB82 (legacy_E5F2)
};

struct Write { int r, by; };               // a record word written, and the actor whose rule wrote it

struct State
{
    U6ObjList::Mem *ol;
    U6Facing::Facing *face;                // other_part 0x19613, and its tables (flags2, basetile) for the iterator
    uint8_t *move_flags;                   // far *ds:4D4C (256)
    const uint8_t *status;                 // ds:9FAB (256)
    const uint8_t *wt;                     // far *ds:3544 worktypes (256)
    uint8_t time_stop;                     // ds:2C6A
    uint16_t d0338, d033e;                 // ds:0338 animation count, ds:033E idle enable
    int cx, cy, cz;                        // ds:2C56, ds:2C58, ds:2C5A
    Callbacks *cb;
    std::vector<Write> writes;
    int uninit;
};

#ifndef U6IDLE_MUT
#define U6IDLE_MUT 0                       // deliberately wrong variants for the checker's self-test (plan 102c), never in the engine
#endif

static inline int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
static inline int abs16(int v) { v = s16(v); return s16(v < 0 ? -v : v); }   // 0x3C3BC

inline void idle(State &s)
{
    U6ObjList::Mem &m = *s.ol;
    if(s.time_stop)                        // [U6 orig] 0x1202B: no work, ds:033E kept
        return;
    s.d0338 = (s.d0338 + 1) & 0xFFFF;      // 0x12035 (the tile loop of ds:B41F entries is nuvie's TileManager)
    if(!(s.d0338 & 1))
        s.cb->driver3f();
    int redraw = 0;
    for(int a = 0; a < 0x100; a++)
    {
        if(m.objw[a] == 0) continue;
        if(m.Z(a) != s.cz) continue;
        if(abs16(m.X(a) - s.cx) >= ((U6IDLE_MUT == 3) ? 7 : 6)) continue;
        if(abs16(m.Y(a) - s.cy) >= 6) continue;
        int t = m.objw[a] & 0x3FF;
        if(s.d033e == 0) continue;
        if(s.status[a] & 0x16) continue;
        int si = m.objw[a] >> 10;
        int b8 = si & 0xFC;
        uint8_t &mf = s.move_flags[a];
        int c, f;
        if(t >= 0x178 && t <= 0x19A && t != 0x184)
        {
            if(t == 0x187)
            {
                if(s.cb->random(3, 0) == 0) goto L21d2;
                if(s.cb->random(0xF, 0) != 0) goto L289b;
                m.objw[a] = 0x181; s.writes.push_back(Write{a, a});
                si = 0; b8 = 8;
                goto L2543;
            }
            if(t == 0x188)
            {
                if(s.cb->random(1, 0) != 0) goto L21d2;
                goto L289b;
            }
            if(t == 0x17F)
            {
                si &= 3;
                if(s.cb->random(1, 0) == 0) goto L289b;
                if(si >= 3) goto L289b;
                goto L21ff;
            }
            switch(si & 3)
            {
            case 0:
                if(s.cb->random(0x1F, 0) == 0) { si = 1; redraw = 1; }
                break;
            case 1:
                if(s.cb->random(0x3F, 0) == 0) { si = s.cb->random(2, 0); redraw = 1; }
                break;
            case 2:
                if(s.cb->random(0x1F, 0) == 0) { si = 1; redraw = 1; }
                break;
            }
            // 0x1226C
            if(t != 0x181) goto L289b;
            if(s.wt[a] != 0x94) goto L289b;
            if(s.cb->random(0xF, 0) != 0) goto L289b;
            m.objw[a] = 0x187; s.writes.push_back(Write{a, a});
            si = 0; b8 = 0;
            goto L2543;
        }
        if(t == 0x16B)                     // 3 frames a direction
        {
            b8 = si - si % 3;
            si = si % 3;
            if(si == 1)
            {
                if(s.cb->random(0x3F, 0) != 0) goto L289b;
                goto L24c2;
            }
            if(s.cb->random(0x1F, 0) != 0) goto L289b;
            si = 1;
            goto L2543;
        }
        if(t == 0x16A)                     // 12 frames a direction: 3 / 7 / 11
        {
            b8 = si - si % 12;
            si = si % 12;
            if(si == 3) { if(s.cb->random(0x1F, 0) == 0) { si = 7; redraw = 1; } }
            else if(si == 7)
            {
                if(s.cb->random(0x3F, 0) == 0)
                {
                    int r = s.cb->random(1, 0);
                    si = ((r != 0) != (U6IDLE_MUT == 1)) ? 3 : 0xB;
                    redraw = 1;
                }
            }
            else if(si == 0xB) { if(s.cb->random(0x1F, 0) == 0) { si = 7; redraw = 1; } }
            b8 = b8 + si;
            si = 0;
            goto L289b;
        }
        if(t >= 0x16F && t <= 0x174) goto L23a9;
        if(t == 0x158 || t == 0x16C)
        {
            if(s.cb->random(1, 0) == 0) goto L289b;
            if(mf & 0x80)
            {
                si++;
                if(si >= 3) { si = 3; mf &= 0x7F; }
            }
            else
            {
                si--;
                if(si <= 0) { si = 0; mf |= 0x80; }
            }
            goto L2543;
        }
        if(t == 0x163 || t == 0x15B || t == 0x168)
        {
            if(s.cb->random(1, 0) == 0) goto L289b;
            si++;
            if(si > 3) goto L2449;
            goto L2543;
        }
        if(t == 0x157 || t == 0x160 || t == 0x161)
        {
            if(t != 0x157 && s.cb->random(1, 0) == 0) goto L289b;
            si = s.cb->random(3, 0);
            goto L2543;
        }
        if(t == 0x175 || t == 0x159)
        {
            if(s.cb->random(1, 0) == 0) goto L289b;
            if(s.cb->random(0xF, 0) != 0) goto L24c2;
            goto L2540;
        }
        if(t == 0x165)
        {
            if(si == 0) goto L289b;
            if(s.cb->random(1, 0) == 0) goto L289b;
            if(mf & 0x80) si--; else si++;
            if(si > 3) { si = 2; mf |= 0x80; }
            if(si >= 1) goto L2543;
            si = 2;
            mf &= 0x7F;
            goto L2543;
        }
        if(t == 0x164)                     // the bird
        {
            if(si >= 3) goto L289b;
            if(s.cb->random(0x1F, 0) == 0) goto L2540;
            if(s.cb->random(1, 0) == 0) goto L289b;
            goto L21ff;
        }
        if(t == 0x16D) goto L23a9;
        if(t == 0x176)                     // the hydra: its eight 0x1A9 parts (frame >> 2 = the part's direction)
        {
            int x = m.X(a), y = m.Y(a);
            for(int k = 0; k < 8; k++)
            {
                c = m.first_at(s.cz, (U6ObjList::DS_1A2[8 + k] + y) & 0xFFFF, (U6ObjList::DS_1A2[k] + x) & 0xFFFF,
                               s.face->s.tf2, s.face->s.base);
                while(s16(c) >= 0)
                {
                    if((m.objw[c] & 0x3FF) == 0x1A9 && ((m.objw[c] >> 10) >> 2) == k)
                    {
                        if(s.cb->random(1, 0) != 0)
                        {
                            f = m.objw[c] >> 10;
                            int nf = (f & 0x1C) + ((f + ((U6IDLE_MUT == 4) ? 2 : 1)) & 3);
                            m.objw[c] = ((m.objw[c] & 0x3FF) + (nf << 10)) & 0xFFFF;
                            s.writes.push_back(Write{c, a});
                            redraw = 1;
                        }
                        break;
                    }
                    c = m.next_at();
                }
            }
            si = m.objw[a] >> 10;
            if(s.cb->random(1, 0) == 0) goto L289b;
            if(si == 0) mf |= 0x80;
            else if(si < 3 && s.cb->random(4, 0) == 0) mf |= 0x80;
            if(si == 3) mf &= 0x7F;
            else if(si > 0 && s.cb->random(4, 0) == 0) mf &= 0x7F;
            if(mf & 0x80) si++; else si--;
            goto L2543;
        }
        if(t == 0x19B)                     // the dragon: the four parts found by the head's frame (0x1A5B1)
        {
            if(s.cb->random(1, 0) != 0) { si ^= 1; redraw = 1; }
            int x = m.X(a), y = m.Y(a);
            for(int k = 0; k < 8; k += 2)
            {
                c = m.dragon_find(m.objw[a] >> 10, k, s.cz, y, x);
                if(s16(c) < 0) continue;
                f = m.objw[c] >> 10;
                if(f >= 0x18)
                {
                    m.objw[c] = ((m.objw[c] & 0x3FF) + (((f & 0x38) | (si & 7)) << 10)) & 0xFFFF;   // no redraw request
                    s.writes.push_back(Write{c, a});
                    if(U6IDLE_MUT == 2) redraw = 1;
                }
                else if(s.cb->random(7, 0) == 0)
                {
                    m.objw[c] = ((m.objw[c] & 0x3FF) + ((f ^ 1) << 10)) & 0xFFFF;
                    s.writes.push_back(Write{c, a});
                    redraw = 1;
                }
            }
            goto L289b;
        }
        if(t == 0x15C || t == 0x15D || t == 0x15E || t == 0x156 || t == 0x166 || t == 0x169 || t >= 0x1AA ||
           t == 0x15F || t == 0x15A || (t >= 0x16F && t <= 0x174))   // 2 frames a direction (0x16F-0x174 unreachable here)
        {
            if(s.cb->random(7, 0) != 0) goto L289b;
            if(t == 0x1AC && s.cb->random(3, 0) != 0) { if(s.cb->part_kept()) return; goto L289b; }
            if(s.cb->flip_kept()) si += 1;               // plan 113s S3c-4: 0x1285A altered: no picture asked for, the interrupts off
            else { si ^= 1; redraw = 1; }
            c = s.face->other_part(a);
            if(s16(c) >= 0)
            {
                if(s.cb->other_ends()) return;           // plan 113s S3c-4: 0x12888
                m.objw[c] = ((m.objw[c] & 0x3FF) + (((m.objw[c] >> 10) ^ 1) << 10)) & 0xFFFF;
                s.writes.push_back(Write{c, a});
            }
        }
        goto L289b;
    L23a9:
        if(s.cb->random(7, 0) != 0) goto L289b;
    L21d2:
        si ^= 1;
        goto L2543;
    L21ff:
        si++;
        if(si > 2) goto L2449;
        goto L2543;
    L2449:
        si = 0;
        goto L2543;
    L24c2:
        si = s.cb->random(2, 0);
        goto L2543;
    L2540:
        si = 3;
    L2543:
        redraw = 1;
    L289b:
        si = ((si & 3) + b8) & 0xFFFF;
        m.objw[a] = ((m.objw[a] & 0x3FF) + ((si << 10) & 0xFFFF)) & 0xFFFF;
        s.writes.push_back(Write{a, a});
    }
    s.d033e = 0;                           // 0x128CA
    if(redraw)
        s.cb->redraw();
}

}   // namespace U6Idle

#endif
