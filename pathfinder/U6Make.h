#ifndef __U6Make_h__
#define __U6Make_h__
/* [U6 orig] Plan 110c-1: the Use of a well 0x32CF1, a cow 0x32D77, a butter churn 0x32DFD and a beehive 0x32E63 on
 * the original object list model (U6ObjList.h). A is 0x2F698(ds:2C54): roster[0] aboard, else roster[ds:2C54].
 *   well / cow: r = 0x19FA2(A, 0xB2, 0) (a direct record of quality 0); none: "You need a bucket."; 0x1D998(A), then
 *   strength * 20 < E6F7 + E6F4 + 0x20: "The bucket of water / milk is too heavy for you."; else 0x1AC65(r) and
 *   0x1B701(A, 0xB3 / 0xB4, 1), "Done".
 *   churn: r = 0x19FA2(A, 0xB4, 0); none: "You need some milk."; 0x1AC65(r), 0x1B701(A, 0x60, 1), 0x1B701(A, 0xB2, 1),
 *   "Done" (no weight test).
 *   beehive: r = 0x19FA2(A, 0xB7, 0); none: "You need a honey jar."; word = (word & 0xFC00) + 0xB8 (the record stays
 *   where it is), "Done", 0x1DF45.
 * The weight test's result comes from the caller (the model keeps no weights). */
#include "U6ObjList.h"

namespace U6Make
{

enum Kind { MAKE_WELL = 0, MAKE_COW = 1, MAKE_CHURN = 2, MAKE_BEEHIVE = 3 };
enum Result { MAKE_UNDEFINED = -1, MAKE_NEED = 0, MAKE_HEAVY = 1, MAKE_DONE = 2 };

struct Out
{
    int result;
    int found;                      // the record 0x19FA2 found (-1 none)
    int made[2];                    // the records 0x1B701 made, in creation order
    int nmade;
};

inline int needed(int kind) { return kind == MAKE_CHURN ? 0xB4 : kind == MAKE_BEEHIVE ? 0xB7 : 0xB2; }

inline Out use(U6ObjList::Mem &m, int kind, int a, bool heavy)
{
    Out o = { MAKE_UNDEFINED, -1, { -1, -1 }, 0 };
    int r = m.find_stack(0, needed(kind), a);
    o.found = r;
    if(r < 0)
        { o.result = MAKE_NEED; return o; }
    if(kind == MAKE_BEEHIVE)
    {
        m.objw[r] = (m.objw[r] & 0xFC00) + 0xB8;          // 0x32E93-0x32EA5
        o.result = MAKE_DONE;
        return o;
    }
    if((kind == MAKE_WELL || kind == MAKE_COW) && heavy)
        { o.result = MAKE_HEAVY; return o; }
    if(!m.del(r))
        return o;
    int outs[2] = { kind == MAKE_WELL ? 0xB3 : kind == MAKE_COW ? 0xB4 : 0x60, 0xB2 };
    int n = kind == MAKE_CHURN ? 2 : 1;
    for(int i = 0; i < n; i++)
    {
        int c = m.add_stack(1, outs[i], a);
        // [U6 orig] plan 109i-40d2f: the churn's bucket 0x32E4A is not looked at - an empty pool leaves the butter only, "Done"
        if(c < 0 && kind == MAKE_CHURN && i == 1)
            break;
        if(c < 0)
            return o;
        o.made[o.nmade++] = c;
    }
    o.result = MAKE_DONE;
    return o;
}

// [U6 orig] plan 110c-2: the fishing pole 0x343D6's catch - 0x1A968(A, 1, 0x10, 0x109): ds:033A = 1 when the status
// view shows A's inventory (0x1A970-0x1A986), then a fish record (quantity word 1, flags 0x30) right after A
inline int fish(U6ObjList::Mem &m, int a)
{
    return m.create_1a968(a, 1, 0x10, 0x109);
}

// [U6 orig] plan 110c-3: the shovel / pickaxe 0x34656 after the direction - x / y = ds:2C56 / 2C58 + the direction
// (unmasked), z = ds:2C5A, tile = 0x18C09's terrain byte; r1 = random(0,31) and r2 = random(0,9) are drawn by the caller
// only in the dungeon branch (r2 only when r1 != 0). *made: the record 0x1A80C made (-1 none).
enum DigResult { DIG_UNDEFINED = -1, DIG_HOLE = 0, DIG_FOUNTAIN = 1, DIG_NUGGET = 2, DIG_FAILED = 3, DIG_NO_EFFECT = 4 };

inline bool dig_dungeon(int z, int tile) { return z >= 1 && z <= 4 && tile >= 0x6C && tile <= 0x6F; }

inline int dig(U6ObjList::Mem &m, int x, int y, int z, int tile, const uint8_t *flags2, const uint16_t *basetile, int r1, int r2, int *made)
{
    *made = -1;
    uint8_t p[3];                                       // the packed square as 0x34704-0x34717 builds it
    p[0] = x & 0xFF;
    p[1] = ((x >> 8) & 0xFF) | ((y << 2) & 0xFF);
    p[2] = ((z << 4) & 0xFF) | (((y << 2) >> 8) & 0xFF);
    if(z == 0 && x == 0x2C3 && y == 0x343)              // 0x346DE-0x34757
    {
        bool hole = false;
        for(int r = m.first_at(z, y, x, flags2, basetile); r >= 0; r = m.next_at())   // 0x334B1
            if((m.objw[r] & 0x3FF) == 0x134) { hole = true; break; }
        if(!hole)
        {
            int n = m.create_dispatch(0, 0, 0x134, p, 0);
            if(n < 0)
            {
                // [U6 orig] plan 109i-40d2d: an empty pool - 0x34746 writes the quality 0x13 to qty[-1]'s high byte
                // (ds:4EE3), then "You dig a hole." as usual; no hole
                m.qty_neg = (m.qty_neg & 0x00FF) | 0x1300;
                *made = -1;
                return DIG_HOLE;
            }
            m.qty[n] = (m.qty[n] & 0x00FF) | 0x1300;    // the quality byte 0x13
            *made = n;
            return DIG_HOLE;
        }
    }
    if(!dig_dungeon(z, tile))                           // 0x3475A-0x3477D
        return DIG_NO_EFFECT;
    if(r1 == 0)
    {
        *made = m.create_dispatch(0, 0, 0xEA, p, 0);    // a water fountain
        return DIG_FOUNTAIN;
    }
    if(r2 == 0)
    {
        *made = m.create_dispatch(1, 0, 0x59, p, 0);    // a gold nugget
        return DIG_NUGGET;
    }
    return DIG_FAILED;
}

}   // namespace U6Make

#endif
