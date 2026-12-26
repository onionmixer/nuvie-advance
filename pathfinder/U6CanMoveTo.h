#ifndef __U6CanMoveTo_h__
#define __U6CanMoveTo_h__
/* [U6 orig] Pure port of the Ultima VI passability test can_move_to (game.exe 0x25D7F) and the order in
 * which its object iterator (map_objects_first_at 0x19C1A / map_objects_next_at 0x199FF) visits the
 * records on a square. Header-only and free of engine types: nuvie's U6Actor::check_move fills a Query,
 * and the standalone harness tests/engine/u6_can_move_to_harness.cpp feeds the same code with the
 * scenarios of tools/compare/u6_can_move_to_check.py (Python reference model
 * tools/compare/u6_can_move_to_model.py). See docs/plan/26, reverse/notes/movement.md.
 *
 * Items stand on four anchors relative to the destination: 0 (x,y), 1 (x+1,y) double-width objects,
 * 2 (x,y+1) double-height objects, 3 (x+1,y+1) 2x2 objects. Within an anchor the vector order is the
 * original chunk-list order (the item moved or placed last comes first). Record numbers below 0x100
 * are actors (0 = the vehicle actor), 0x100 and up are objects. */
#include <stdint.h>
#include <vector>

namespace U6CanMoveTo {

// [U6 orig] actor_type_index 0x35F9B: obj_n list at 0x3CEA0 (64 words) and movement flags at 0x3D0E2;
// [U6 orig] an obj_n not in the list (an object moving) reads the word before the table, 0x6000.
// [U6 orig] Flags used here: 0x100 flying, 0x200 water, 0x400 ethereal, 0x4000 handles doors.
static const uint16_t TYPE_OBJ[64] = {
    0x16C, 0x1AD, 0x1AB, 0x19A, 0x158, 0x180, 0x164, 0x17D,
    0x165, 0x1AC, 0x1A8, 0x16F, 0x15E, 0x15D, 0x19B, 0x171,
    0x183, 0x181, 0x178, 0x16A, 0x16B, 0x163, 0x160, 0x161,
    0x17E, 0x172, 0x1AE, 0x1AF, 0x176, 0x157, 0x17F, 0x199,
    0x182, 0x17A, 0x17C, 0x062, 0x174, 0x162, 0x167, 0x156,
    0x15B, 0x168, 0x1AA, 0x15A, 0x15C, 0x19C, 0x19D, 0x170,
    0x177, 0x166, 0x169, 0x159, 0x179, 0x16E, 0x173, 0x17B,
    0x175, 0x15F, 0x16D, 0x19E, 0x19F, 0x1A7, 0x184, 0x107,
};
static const uint16_t TYPE_FLAGS[64] = {
    0x1011, 0x2824, 0x2821, 0x6020, 0x2900, 0x6020, 0x2900, 0x6020,
    0x0811, 0x2820, 0x2020, 0x21AB, 0x2000, 0x2000, 0x1108, 0x2108,
    0x6020, 0x6020, 0x6020, 0x2121, 0x2020, 0x1121, 0x148F, 0x0800,
    0x6020, 0x2020, 0x2820, 0x2020, 0x1029, 0x0901, 0x6020, 0x6020,
    0x6020, 0x6020, 0x6020, 0x0025, 0x2100, 0x2000, 0x2800, 0x2844,
    0x0031, 0x0855, 0x2841, 0x0A00, 0x2000, 0x0200, 0x1040, 0x00AF,
    0x1051, 0x2040, 0x2040, 0x0A41, 0x6020, 0x0031, 0x2020, 0x6020,
    0x142B, 0x2000, 0x0031, 0x0200, 0x0200, 0x0100, 0x2000, 0x0800,
};
static const uint16_t DEFAULT_FLAGS = 0x6000;

// plan 114a: ds:17A9, as the last 0x25D7F left it
inline bool &danger_seen() { static bool seen = false; return seen; }

inline int type_index(uint16_t obj_n)
{
    for(int i = 0; i < 64; i++)
        if(TYPE_OBJ[i] == obj_n)
            return i;
    return -1;
}
// plan 113s S3c-6: bits of a type's word written over in the program's memory (0x350E:0242 + 2 * ti; for the life of the program)
struct FlagsOver { uint16_t x[64]; FlagsOver() { for(int i = 0; i < 64; i++) x[i] = 0; } };
inline FlagsOver &flags_over() { static FlagsOver f; return f; }
inline uint16_t type_flags(int ti) { return ti < 0 ? DEFAULT_FLAGS : TYPE_FLAGS[ti] ^ flags_over().x[ti]; }

struct Tiles // tile flag access (original tile numbers)
{
    virtual ~Tiles() {}
    virtual uint8_t flags1(uint16_t tile) = 0;
    virtual uint8_t flags2(uint16_t tile) = 0;
    virtual uint8_t flags3(uint16_t tile) = 0;
    virtual uint16_t obj_tile(uint16_t obj_n, uint8_t frame_n) = 0; // basetile[obj_n] + frame_n
};

struct Mover { int idx; uint16_t obj_n; uint8_t frame_n; int16_t x, y; uint8_t status; uint8_t quality; };
struct Item { int idx; uint16_t obj_n; uint8_t frame_n; uint8_t anchor; uint8_t status; uint8_t move_flags; uint8_t quality; };

struct Query
{
    Mover mover;
    int16_t x, y;           // destination
    uint16_t map_tile;      // original map tile at the destination
    std::vector<Item> items;
    int leader;             // record number of the party leader
    bool quest;             // quest flag (0x1A0 barrier)
    bool avoid_danger;      // global 3F004
    bool swap_ok;           // global 3F002
};

enum Reason { R_END = 0, R_MAP_DANGER, R_QUEST, R_BIG, R_BREAKTHROUGH, R_OBJ_DANGER, R_ACTOR, R_BLOCKED };

struct Result
{
    int result;             // raw word: 0 = no; 0x168 (rot worms) can return 8
    bool danger;            // global 3EFF9: a damaging tile or object was seen
    Reason reason;
    int item;               // index into Query::items of the deciding item, -1 if none
};

/* map_objects_next_at 0x199FF: the destination's own records, then (x+1,y) records whose tile has
 * flags2 0x80, then (x,y+1) records with 0x40 (offset 2 if also 0x80, else 1), then (x+1,y+1) records
 * with 0xC0. DAT_0658 is a global, so it keeps its last value. */
inline void iterate(Tiles &t, const Query &q, std::vector<int> &order, std::vector<uint8_t> &dat)
{
    uint8_t d = 0;
    for(int a = 0; a < 4; a++)
        for(size_t i = 0; i < q.items.size(); i++)
        {
            const Item &it = q.items[i];
            if(it.anchor != a)
                continue;
            if(a > 0)
            {
                uint8_t f2 = t.flags2(t.obj_tile(it.obj_n, it.frame_n));
                if(a == 1) { if(!(f2 & 0x80)) continue; d = 1; }
                else if(a == 2) { if(!(f2 & 0x40)) continue; d = (f2 & 0x80) ? 2 : 1; }
                else { if((f2 & 0xC0) != 0xC0) continue; d = 3; }
            }
            order.push_back((int)i);
            dat.push_back(d);
        }
}

struct Mode // mover properties derived once (0x25D92-0x25E7A)
{
    uint16_t typ, F;
    int ti;
    bool big, flying, boat, water, ethereal, normal;
    Mode(Tiles &t, const Mover &m)
    {
        typ = m.obj_n; ti = type_index(typ); F = type_flags(ti);
        big = (t.flags2(t.obj_tile(m.obj_n, m.frame_n)) & 0xC0) == 0xC0;
        flying = F & 0x100;
        boat = (typ == 0x19E || typ == 0x19F);
        water = (F & 0x200) || boat;
        ethereal = F & 0x400;
        normal = (!water && !flying) || ti == 1;
    }
};

/* One record of the 0x25F21 loop. Returns true when can_move_to returns now (r holds the answer). */
inline bool item_step(Tiles &t, const Query &q, const Mode &md, const Item &o, uint8_t dat, int item_index, Result &r)
{
    const Mover &m = q.mover;
    uint16_t typ = md.typ;
    if(o.idx == m.idx)
        return false;
    uint16_t ot = o.obj_n;
    if(ot == 0x1A0 && !q.quest)
        { r.result = 0; r.reason = R_QUEST; r.item = item_index; return true; }
    if((typ >= 0x1AA || typ == 0x19C) && o.idx >= 0x100 && ot == typ) // body parts of that type (0x25F68)
    {
        uint8_t mf = t.flags1(t.obj_tile(m.obj_n, m.frame_n));
        if(((mf & 0x80) && m.y > q.y) || ((mf & 0x40) && m.x < q.x)
           || ((mf & 0x20) && m.y < q.y) || ((mf & 0x10) && m.x > q.x))
            return false;
    }
    if(typ == 0x162 && (ot == 0xD5 || ot == 0x11A || ot == 0x136)) // mouse: mousehole, bars, portcullis
        { r.result = 1; return false; }
    uint16_t tile = t.obj_tile(ot, o.frame_n) - dat;
    if(md.big && dat == 0 && (t.flags2(tile) & 0xC0))
        { r.result = 0; r.reason = R_BIG; r.item = item_index; return true; }
    uint8_t f3 = t.flags3(tile);
    if(md.normal && (f3 & 4)) // breakthrough
    {
        r.result = 1;
        if(!(f3 & 0x10)) { r.reason = R_BREAKTHROUGH; r.item = item_index; return true; }
    }
    uint8_t f = t.flags1(tile);
    if(f & 8)
    {
        r.danger = danger_seen() = true;
        if(q.avoid_danger) { r.result = 0; r.reason = R_OBJ_DANGER; r.item = item_index; return true; }
    }
    bool cont = true;
    if(typ == 0x19D && ot == 0x19D) // silver serpent: its own next segment
    {
        if((int)o.quality == (int)m.quality + 1) { r.result = 0; cont = false; }
    }
    else if((!md.normal || (f & 2))
            && (!md.water || (!((f & 2) && (f & 1)) && !(f3 & 0x10)))
            && (!md.boat || (!(f & 1) && !(f3 & 0x10)))
            && (!md.flying || (f & 4) || (o.idx < 0x100 && (type_flags(type_index(ot)) & 0x100)))
            && (!md.ethereal || o.idx < 0x100))
    {
        if(m.status & 0x80) // party member
        {
            if(o.idx == q.leader || !q.swap_ok || o.idx >= 0x100 || !(o.status & 0x80)
               || (o.status & 0x16) || (o.move_flags & 0x10))
                { r.result = 0; cont = false; }
            else
                return false; // a member to swap with: nothing else is checked for it
        }
        else if(m.idx < 0x100 && (((ot >= 0x129 && ot <= 0x12C) && o.frame_n < 8) || ot == 0x116 || ot == 0x118)
                && (md.F & 0x4000))
            ; // a door-handling type does not count the door as blocking
        else
            { r.result = 0; cont = false; }
    }
    if(o.idx < 0x100 && o.idx != 0
       && ((ot != 0x164 && ot != 0x162 && ot != 0x157 && ot != 0x167 && ot != 0x165) || ot == typ))
        { r.result = 0; r.reason = R_ACTOR; r.item = item_index; return true; }
    if((f & 4) && (typ == 0x16A || typ == 0x1A8 || typ == 0x19B || typ == 0x1A9))
        { r.result = 0; cont = false; }
    if(!cont)
        { r.reason = R_BLOCKED; r.item = item_index; return true; }
    return false;
}

inline Result can_move_to(Tiles &t, const Query &q)
{
    Result r = { 0, false, R_END, -1 };
    danger_seen() = false;
    Mode md(t, q.mover);
    uint8_t tf1 = t.flags1(q.map_tile);
    if(md.typ == 0x168)
        r.result = tf1 & 8;
    else
    {
        if((md.normal && !(tf1 & 2)) || (md.water && (tf1 & 2) && (tf1 & 1)) || (md.boat && (tf1 & 1))
           || (md.flying && !(tf1 & 4)) || md.ethereal)
            r.result = 1;
        if(tf1 & 8)
        {
            r.danger = danger_seen() = true;
            if(q.avoid_danger) { r.result = 0; r.reason = R_MAP_DANGER; return r; }
        }
    }
    std::vector<int> order; std::vector<uint8_t> dats;
    iterate(t, q, order, dats);
    for(size_t k = 0; k < order.size(); k++)
        if(item_step(t, q, md, q.items[order[k]], dats[k], order[k], r))
            return r;
    return r;
}

/* nuvie checks the actor on the destination separately (Actor::move -> can_be_passed). This runs the
 * same per-record test for that one actor only: true when it would make can_move_to return 0. */
inline bool actor_blocks(Tiles &t, const Mover &mover, const Item &standing, int leader, bool swap_ok, int16_t x, int16_t y)
{
    Query q;
    q.mover = mover; q.x = x; q.y = y; q.map_tile = 0; q.leader = leader;
    q.quest = true; q.avoid_danger = false; q.swap_ok = swap_ok;
    Mode md(t, mover);
    Result r = { 1, false, R_END, -1 };
    const bool seen = danger_seen();
    item_step(t, q, md, standing, 0, 0, r);
    danger_seen() = seen;
    return r.result == 0;
}

} // namespace U6CanMoveTo

#endif /* __U6CanMoveTo_h__ */
