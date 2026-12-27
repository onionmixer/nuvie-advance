#ifndef __U6Search_h__
#define __U6Search_h__
/* [U6 orig] Plan 105: the search 0x30031(y, x, r) on the original object list model (U6ObjList.h), as Look 0x302F7 and
 * the chest's Use 0x3224C call it.
 *   nothing at all unless the selected actor (ds:3533[ds:2C54]) is within 1 of (x, y) (0x30097-0x300BC), r is an
 *   object (0x300C1), r's tile is not damaging (flags1 & 8, 0x300F4) and r is not 0x39 (0x30101); then
 *   "Searching here, you find " and: the secret door 0x14E with an even frame turns odd ("a secret door"); otherwise an
 *   "ignore" tile (flags3 & 0x10) is replaced by the first record covering its square that is neither r, nor ignored,
 *   nor an actor (0x2FFA9; none: record -1, which holds nothing - plan 128), a closed chest / crate / barrel
 *   (0x62 / 0xC0 / 0xBA with a frame) or 0x39 gives nothing (0x2FF63), and else each direct child but 0x150 / 0x151
 *   (0x19D00 / 0x19D59) in turn is relocated to r's square (0x30215: 0x1B26F(ds:2C5A, Y(r), X(r), c)) and the selected
 *   actor is put again on its own square (0x30227), the next child being taken from the start each time. A child the
 *   relocation refuses (the amulet 0x4C) would loop for ever: counted as undefined. The moved records are listed in
 *   order for the message (", " / " and ", 0x30271-0x3029C) and every change in `acts` for the engine. */
#include <vector>
#include "U6ObjList.h"
#include "U6Combat.h"
#include "U6Switch.h"

namespace U6Search
{

struct State
{
    U6ObjList::Mem *m;
    const uint8_t *flags1, *flags2, *flags3;   // tileflag tables (2048 entries each)
    const uint16_t *basetile;
    int leader;                    // the selected roster actor's record
    bool searched;                 // "Searching here, you find " was printed
    bool secret_door;              // "a secret door"
    bool undefined;
    std::vector<int> moved;        // the children put on the map, in order
    std::vector<U6Combat::Act> acts;
    State() : m(0), flags1(0), flags2(0), flags3(0), basetile(0), leader(0), searched(false), secret_door(false),
              undefined(false) {}
};

inline int tile_of(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    int t = s.basetile[m.objw[r] & 0x3FF] + (m.objw[r] >> 10);
    if(t < 0 || t >= U6ObjList::tile_limit()) { s.undefined = true; return 0; }
    return t;
}

// 0x2FF63: a closed chest / crate / barrel, or 0x39
inline bool closed(U6ObjList::Mem &m, int r)
{
    int t = m.objw[r] & 0x3FF, f = m.objw[r] >> 10;
    return ((t == 0x62 || t == 0xC0 || t == 0xBA) && f != 0) || t == 0x39;
}

// 0x2FFA9: the first record covering r's square (0x19C1A / 0x199FF) that is not r, not an "ignore" tile and not an actor
inline int cover(State &s, int r, int z)
{
    U6ObjList::Mem &m = *s.m;
    int c = m.first_at(z, m.Y(r), m.X(r), s.flags2, s.basetile);
    while(c >= 0 && (c == r || (s.flags3[tile_of(s, c)] & 0x10) || c < 0x100))
        c = m.next_at();
    return c;
}

inline int first_shown(U6ObjList::Mem &m, int r)            // 0x19D00 / 0x19D59 skipping 0x150 / 0x151
{
    int c = m.first_child(r);
    while(c >= 0 && ((m.objw[c] & 0x3FF) == 0x150 || (m.objw[c] & 0x3FF) == 0x151))
        c = m.next_child(r, c);
    return c;
}

// 0x2FED1 (plan 106): a found thing's count - stack class (0x1B687 of the type) 4 (gold) its whole quantity word, class 2
// without flag 0x80 its count byte (1 too), printed as "%d " (*n); false: the tile's article instead (0x2FCAE)
inline bool count_word(int t, int flags, int qword, int *n)
{
    int k = U6ObjList::Mem::stack_class(t & 0x3FF);
    if(k == 4) { *n = (int16_t)(qword & 0xFFFF); return true; }
    if(k == 2 && !(flags & 0x80)) { *n = qword & 0xFF; return true; }
    return false;
}

// 0x30031(y, x, r) up to the children loop (plan 109i-11): the actor A and its X / Y are captured here (0x30041-0x30077)
// for every later re-placement. Returns the record whose children are searched (after 0x2FFA9), or -1 (nothing to step:
// not searched, the secret door, a closed container, undefined).
inline int begin(State &s, int y, int x, int r, int z, int *lx, int *ly)
{
    U6ObjList::Mem &m = *s.m;
    int l = s.leader;
    *lx = m.X(l); *ly = m.Y(l);
    if(U6Combat::abs16(x - *lx) >= 2 || U6Combat::abs16(y - *ly) >= 2 || r < 0x100)
        return -1;
    if((s.flags1[tile_of(s, r)] & 8) || (m.objw[r] & 0x3FF) == 0x39)
        return -1;
    s.searched = true;
    if((m.objw[r] & 0x3FF) == 0x14E)
    {
        int f = m.objw[r] >> 10;
        if((f & 1) == 0)
        {
            m.objw[r] = ((m.objw[r] & 0x3FF) + ((f ^ 1) << 10)) & 0xFFFF;
            U6Combat::Act w = { U6Switch::ACT_OBJW, r, 0, 0, 0, m.objw[r] }; s.acts.push_back(w);
            s.secret_door = true;
        }
        return -1;
    }
    if(s.flags3[tile_of(s, r)] & 0x10)
    {
        r = cover(s, r, z);
        // plan 128: none under it (a shadow on the bare floor) - record -1 is read: its type word ds:3546, a segment (54A9 in the
        // reference environment) is no closed thing (0x2FF63), and its first child (0x19D00) next[-1] = ds:BDD8 would need the
        // parent word FFFF (BDD8 itself -1: ds:6825's word, 1E00): no child, "nothing."
        if(r < 0)
        {
            const int c = m.bdd8;
            if(c >= U6ObjList::N || (c >= 0 && (m.flags[c] & 0x18) != 0 && m.parent(c) == -1)) s.undefined = true;
            return -1;
        }
    }
    if(closed(m, r))
        return -1;
    return r;
}

// One pass of the children loop (0x30215-0x30237): the first shown child c of r goes to r's square at the current level
// z, then A is put again on its captured square. Returns c (-1: no child left); *a_moved: A's relocation succeeded
// (0x1B578: only then the movement flag / 0x12F9B step side effects follow).
inline int step(State &s, int r, int z, int lx, int ly, bool *a_moved)
{
    U6ObjList::Mem &m = *s.m;
    int l = s.leader;
    *a_moved = false;
    int c = first_shown(m, r);
    if(c < 0)
        return -1;
    if(m.relocate(c, z, m.Y(r), m.X(r)) < 0) { s.undefined = true; return -1; }   // the original loops for ever
    U6Combat::Act rl = { U6Combat::ACT_RELOC, c, m.Z(c), m.Y(c), m.X(c), 0 }; s.acts.push_back(rl);
    if(m.relocate(l, z, ly, lx) >= 0)
    {
        U6Combat::Act ra = { U6Combat::ACT_RELOC, l, m.Z(l), m.Y(l), m.X(l), 0 }; s.acts.push_back(ra);
        *a_moved = true;
    }
    s.moved.push_back(c);
    return c;
}

// 0x30031(y, x, r) at the current level z (ds:2C5A), all at once (no step side effects between children)
inline void search(State &s, int y, int x, int r, int z)
{
    int lx, ly;
    r = begin(s, y, x, r, z, &lx, &ly);
    if(r < 0)
        return;
    bool a_moved;
    for(int guard = 0; ; guard++)
    {
        if(guard > U6ObjList::N) { s.undefined = true; return; }
        if(step(s, r, z, lx, ly, &a_moved) < 0) return;
    }
}

}   // namespace U6Search

#endif
