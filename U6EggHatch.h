#ifndef __U6EggHatch_h__
#define __U6EggHatch_h__
/* [U6 orig] Egg hatching as the original does it: 0x366B0 (FUN_35f5_0760) with the placement helper 0x2B2CC
 * (FUN_2aff_02dc). Engine independent: everything that touches the world goes through Host, so the same code is
 * run by EggManager and by tests/engine/u6_egghatch_harness.cpp, which replays the original machine code's calls
 * recorded in Unicorn (tools/compare/u6_egghatch_check.py) and compares the call sequence. See docs/plan/28 §10. */
#include <stdint.h>
#include <vector>

namespace U6EggHatch {

struct Embryo { int type; int qty; int quality; bool flag40; };   // the egg's children in ORIGINAL list order
struct Egg { int x, y, z; int qty; int quality; uint8_t flags; std::vector<Embryo> embryos; };

struct Host
{
    virtual ~Host() {}
    virtual int rnd(int a, int b) = 0;                                   // 0x3B8F9: [min(a,b), max(a,b)]
    virtual int create_object(int z, int y, int x, int qword, int flags, int objw) = 0;   // 0x1A867, -1 = none
    virtual int create_monster(int z, int y, int x, int type_and_flag) = 0;              // 0x363E9 (bit 0x8000)
    virtual void destroy(int id) = 0;                                    // 0x1AC65
    virtual bool has_children(int id) = 0;                               // contents / inventory (0x19D00 finds one)
    virtual bool can_move_to(int y, int x, int id) = 0;                  // 0x25D7F
    virtual void relocate(int z, int y, int x, int id) = 0;              // 0x1B26F (result ignored, as 0x2B2CC)
    virtual void position(int id, int &x, int &y, int &z) = 0;
    virtual int objw(int id) = 0;                                        // obj_n | frame << 10
    virtual void set_objw(int id, int objw) = 0;
    virtual void clear_temporary(int id) = 0;                            // flags &= ~0x20
    virtual void set_quality(int id, int q) = 0;                         // high byte of the quantity word
    virtual int alignment_bits(int id) = 0;                              // actor status & 0x60
    virtual void set_alignment_bits(int id, int bits) = 0;            // status = (status & 0x9F) | bits
    virtual void set_worktype(int id, int wt) = 0;                       // ds:3544 and ds:9E35
    virtual void set_direction_bits(int id, int d) = 0;                  // 4D4C low 3 bits
    virtual void double_stats(int id) = 0;                               // STR, DEX, INT << 1 (bytes)
    // [U6 orig] the placement's 0x1B26F -> 0x12F9B -> 0x12CCD on swamp (tiles 2-5) looks for readied swamp boots with
    // 0x19FA2(-1, 0x1C, actor): an actor with children rewrites the embryo iterator ds:06FB/06FD (plan 109i-42 §114-j)
    virtual bool placement_iterator_lost(int id) = 0;
    // plan 112r: 0x366B0 reads the egg and its embryos from the records each time: a monster made of an object record can have
    // written over them. embryo: the next one (0x19D00 / 0x19D59), false = none; now: the egg and the embryo as they are now
    virtual bool embryo(size_t e, const Egg &egg, Embryo &em) { if(e >= egg.embryos.size()) return false; em = egg.embryos[e]; return true; }
    virtual void now(Egg &, Embryo &) {}
    virtual int record(int id) { return id; }                            // plan 112r: the original's record number
};

struct Context
{
    int hour;
    bool armageddon;        // ds:033D
    bool teleport;          // ds:28A0
    int leader_x, leader_y;
    bool gargoyle_rule;     // a party member is a gargoyle (0x16A/0x16B), or actor 1 has an amulet 0x4C child
};

static const int8_t DX[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };              // ds:01A2
static const int8_t DY[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };              // ds:01AA
static const int8_t SERPENT_FRAME[4] = { 13, 10, 11, 12 };               // ds:28A9 body
static const int8_t SERPENT_TAIL[4] = { 1, 3, 5, 7 };                    // ds:28AD tail
static const int8_t SERPENT_DX[4] = { 0, -1, -1, 0 };                    // ds:28B1
static const int8_t SERPENT_DY[4] = { 1, 1, 0, 0 };                      // ds:28B5

/* 0x1B687 stack class != 0 */
inline bool stackable(int type)
{
    static const int t[21] = { 0x5A, 0x3F, 0x4D, 0x37, 0x38, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x151,
                               0x80, 0x81, 0x53, 0x14F, 0x59, 0x5B, 0x5C };   // ds:0765
    if(type == 0x58) return true;
    for(int i = 0; i < 21; i++) if(t[i] == type) return true;
    return false;
}

/* 0x2B2CC */
inline bool place(Host &h, const Context &c, bool exclude_leader, int id)
{
    int x, y, z;
    h.position(id, x, y, z);
    for(int k = 0; k < 8; k++)
    {
        int a = h.rnd(4, 1); int b = h.rnd(4, 1);
        int nx = a + b + x - 5;
        a = h.rnd(4, 1); b = h.rnd(4, 1);
        int ny = a + b + y - 5;
        if((!exclude_leader || nx < c.leader_x - 5 || c.leader_x + 5 < nx || ny < c.leader_y - 5 || c.leader_y + 5 < ny)
           && h.can_move_to(ny, nx, id))
        {
            h.relocate(z, ny, nx, id);
            return true;
        }
    }
    return false;
}

/* 0x366B0. Returns false when the call is rejected before anything happens (Armageddon / time of day);
 * egg.flags gets |= 0x42 otherwise. evil_spawned: an evil actor hatched from a non-temporary egg (the warning). */
inline bool hatch(Host &h, const Context &c, Egg &egg, bool &evil_spawned)
{
    evil_spawned = false;
    if(c.armageddon) return false;
    if(egg.quality / 10 == 1 && !(5 < c.hour && c.hour < 0x13)) return false;
    if(egg.quality / 10 == 2 && !(c.hour < 6 || 0x12 < c.hour)) return false;
    uint8_t flags0 = egg.flags;
    bool exclude = (flags0 & 0x20) == 0 && !c.teleport;
    int wt = 0;                                                    // cVar2
    if((egg.flags & 0x40) == 0)
    {
        int align = ((egg.quality % 10) - 1) * 0x20;
        if(h.rnd(100, 1) <= egg.qty)
        {
            bool first = true;
            /* The embryos are walked with the global child iterator 0x19D00/0x19D59 (ds:06FB/06FD). 0x1AC65 spills
             * a deleted record's children with the same iterator, so deleting something that has children (a
             * placed-and-failed monster with equipment) leaves the iterator on map records: the current embryo
             * is finished, the remaining embryos are never hatched (original behaviour, seen in Unicorn). */
            bool iterator_lost = false;
            for(size_t e = 0; !iterator_lost; e++)
            {
                Embryo em;
                if(!h.embryo(e, egg, em)) break;
                h.now(egg, em);
                int t = em.type;
                int tflag = em.flag40 ? (t | 0x8000) : t;
                int n = em.qty;
                if(egg.qty != 100) n = h.rnd(n, 1);
                if(t == 0x19D) n = 1;
                if((t == 0x16B || t == 0x16A) && c.gargoyle_rule) wt = 0x0C;
                for(int i = 0; i < n; i++)
                {
                    int id;
                    h.now(egg, em);
                    if(t < 0x156 && t != 0x62)
                        id = h.create_object(egg.z, egg.y, egg.x, stackable(t) ? 1 : 0, 1, t);
                    else
                    {
                        id = h.create_monster(egg.z, egg.y, egg.x, tflag);
                        if(id >= 0)
                        {
                            h.now(egg, em);
                            if(egg.quality % 10 != 0) h.set_alignment_bits(id, align & 0xFF);
                            if((h.alignment_bits(id) & 0x20) && (egg.flags & 0x20) == 0) evil_spawned = true;
                        }
                    }
                    if(id < 0) continue;
                    if(first) first = false;
                    else if(!place(h, c, exclude, id))
                    {
                        if(h.has_children(id)) iterator_lost = true;
                        h.destroy(id);                                  // the original goes on with the record anyway
                    }
                    else if(id < 0x100 && h.placement_iterator_lost(id))
                        iterator_lost = true;                           // 06FB = -1: this embryo's count still runs
                    if(t == 0x19D)
                    {
                        h.set_objw(id, h.objw(id) & 0x3FF);
                        int ctr = 0;
                        h.set_quality(id, ctr); ctr++;
                        int hx, hy, hz; h.position(id, hx, hy, hz);
                        int prev = -1;
                        h.now(egg, em);
                        for(int k = 0; k <= em.qty; k++)
                        {
                            int seq = ctr; ctr++;
                            int s = h.create_object(egg.z, SERPENT_DY[k & 3] + hy, SERPENT_DX[k & 3] + hx, (seq << 8) | h.record(id), 1,
                                                    (SERPENT_FRAME[k & 3] * 0x400 + 0x19D) & 0xFFFF);
                            if(s < 0)
                            {
                                if(k == 0) { if(h.has_children(id)) iterator_lost = true; h.destroy(id); }
                                else h.set_objw(prev, (h.objw(prev) & 0x3FF) + SERPENT_TAIL[(k - 1) & 3] * 0x400);
                                break;
                            }
                            h.clear_temporary(s);
                            h.now(egg, em);
                            if(em.qty == k) h.set_objw(s, (h.objw(s) & 0x3FF) + SERPENT_TAIL[k & 3] * 0x400);
                            prev = s;
                        }
                    }
                    else if(t == 0x16D)
                    {
                        h.set_objw(id, h.objw(id) & 0x3FF);
                        int hx, hy, hz; h.position(id, hx, hy, hz);
                        for(int d = 0; d < 8; d += 2)
                        {
                            int v = h.create_monster(egg.z, DY[d] + hy, DX[d] + hx, 0x16E);
                            if(v >= 0)
                            {
                                h.set_direction_bits(v, d);
                                h.set_objw(v, (h.objw(v) & 0x3FF) + ((d & 2) == 0 ? 0x400 : 0));
                                h.set_alignment_bits(v, h.alignment_bits(id));
                                h.set_worktype(v, 0x0D);
                            }
                        }
                    }
                    if(id < 0x100)
                    {
                        h.now(egg, em);
                        if(wt == 0) wt = em.quality;
                        h.set_worktype(id, wt);
                        if(wt == 0x0F) h.set_direction_bits(id, 2);
                        else if(wt == 0x10) h.set_direction_bits(id, 0);
                        if((t == 0x16B || t == 0x16A) && wt == 6) h.double_stats(id);
                    }
                }
            }
        }
    }
    egg.flags |= 0x42;
    return true;
}

} // namespace U6EggHatch

#endif /* __U6EggHatch_h__ */
