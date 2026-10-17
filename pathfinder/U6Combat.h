#ifndef __U6Combat_h__
#define __U6Combat_h__
/* [U6 orig] Plan 99: what one attack spends, on the original object list model (U6ObjList.h).
 * ranged_effect = the weapon jump table of ranged_projectile 0x2BB89 (0x2BD86-0x2C0D1, cs:0DB3, 11 cases) that runs
 * after the projectile and before the damage 0x2CD10 (attack_with_weapon 0x2D13D calls 0x2BB89 at 0x2D609 only):
 *   bows 0x29 / 0x36 and crossbows 0x2A / 0x32: the first direct child arrow 0x37 / bolt 0x38 (0x19FA2(-1, t, A)) loses
 *     n = 3 (triple crossbow) or 1 from its count byte, or is deleted when the count byte is <= n
 *   spear / throwing axe / dagger 0x24-0x26, when the output square is not next to the attacker: the first direct child
 *     of that type in state exactly 0x10 (else the weapon record itself) is deleted when ds:EC9E is an actor, deleted on
 *     deep water / void tiles 0xFC-0xFF with no record there, otherwise relocated to (EBFE, EC00) and flagged 1
 *   oil 0x53: 0x1B8B8(1, 0x53, A), a fire field 0x13D (flags 0x20) unless the map tile is water
 *   0x5B: 0x1B8B8(1, 0x5B, A), then 0x21B90(EC9E, A) for an actor
 *   wands 0x4F / 0x50: 0x3B8F9(100, 1) == 37 deletes the weapon, prints "A %s has vanished!" and sets ds:033B
 * then ds:033A for a spending attack by the roster member the status view shows. Every list change is also listed in
 * `acts` (in order), so that the engine can apply the same decision to its objects. */
#include <vector>
#include "U6ObjList.h"

#ifndef U6COMBAT_MUT
#define U6COMBAT_MUT 0   // checker-only wrong variants (tools/compare/u6_schedule_core_check.py --mutants)
#endif

namespace U6Combat
{

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int map_tile(int z, int y, int x) = 0;          // 0x18C09(z, y, x)
    virtual int random(int a, int b) = 0;                   // 0x3B8F9(a, b)
    virtual void sleep(int target, int attacker) = 0;       // 0x21B90(target, attacker)
    virtual void message(int off, int seg, int arg) = 0;    // 0x17C83(off, seg, arg)
    virtual void render() = 0;                              // 0x1CB82
};

enum ActKind { ACT_QTY, ACT_DEL, ACT_RELOC, ACT_TAKE, ACT_CREATE };
struct Act
{
    int kind, r;
    int z, y, x, w;       // ACT_RELOC / ACT_CREATE: where; ACT_CREATE: the object word; ACT_QTY: w = the new word
};

struct State
{
    U6ObjList::Mem *m;
    int z;                // ds:2C5A, the map level the original passes
    int dat033b;          // output: ds:033B
    bool complex;         // a deleted record had children (their spill is not listed): the engine must not follow
    Callbacks *cb;
    std::vector<Act> acts;
    State() : m(0), z(0), dat033b(0), complex(false), cb(0) {}
};

inline int s16(int v) { v &= 0xFFFF; return v >= 0x8000 ? v - 0x10000 : v; }
inline int abs16(int v) { v = s16(v); return v < 0 ? s16(-v) : v; }   // C abs on an int: abs(-32768) stays negative

// 0x1AC65 with the list of what it deleted ('D' events: the record and every child it may have deleted)
inline void del_listed(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    if(r >= 0 && r < U6ObjList::N && m.first_child(r) >= 0)
        s.complex = true;
    size_t e0 = m.events.size();
    m.del(r);
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        { Act a = { ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(a); }
}

// 0x1B8B8(qword, t, par) with its deletions and the record whose count changed
inline int subtract_listed(State &s, int qword, int t, int par)
{
    U6ObjList::Mem &m = *s.m;
    std::vector<int> before;
    for(int c = m.first_child(par); c >= 0 && (m.flags[c] & 0x18); c = m.nxt[c])
        before.push_back(c);
    std::vector<int> qbefore;
    for(size_t i = 0; i < before.size(); i++) qbefore.push_back(m.qty[before[i]]);
    size_t e0 = m.events.size();
    for(size_t i = 0; i < before.size(); i++)
        if(m.first_child(before[i]) >= 0 && (m.objw[before[i]] & 0x3FF) == t) s.complex = true;
    int r = m.subtract(qword, t, par);
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        { Act a = { ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(a); }
    for(size_t i = 0; i < before.size(); i++)
    {
        int c = before[i];
        if(m.objw[c] != 0 && m.qty[c] != qbefore[i])
        { Act a = { ACT_QTY, c, 0, 0, 0, m.qty[c] }; s.acts.push_back(a); }
    }
    return r;
}

// 0x2BD86-0x2C0D1. wr = arg_0 (the weapon record), a = DI (the attacker), oy / ox = *arg_2 / *arg_4 (the projectile's
// output square), ebfe / ec00 = ds:EBFE / ds:EC00 (path 0's last accepted square), ec9e = ds:EC9E. Returns AX (1).
inline int ranged_effect(State &s, int wr, int a, int oy, int ox, int ebfe, int ec00, int ec9e)
{
    U6ObjList::Mem &m = *s.m;
    Callbacks &cb = *s.cb;
    if(wr < 0 || wr >= U6ObjList::N || a < 0 || a >= U6ObjList::N) { m.uninit++; return 1; }
    int t = m.objw[wr] & 0x3FF;                                     // 0x2BB94-0x2BB9D: SI
    bool spent = false;                                             // var_10
    int z = s.z & 0xFFFF;
    if(t == 0x29 || t == 0x2A || t == 0x32 || t == 0x36)           // 0x2BDCF
    {
        int r = m.find_stack(-1, (t == 0x29 || t == 0x36) ? 0x37 : 0x38, a);
        int n = t == 0x32 ? 3 : 1;
#if U6COMBAT_MUT == 1
        n = 1;
#endif
        if(r >= 0)
        {
            int lo = m.qty[r] & 0xFF;
#if U6COMBAT_MUT == 2
            if(lo >= n)
#else
            if(lo > n)
#endif
            {
                m.qty[r] = (m.qty[r] & 0xFF00) | ((lo - n) & 0xFF);   // sub byte: the quality byte stays
                Act q = { ACT_QTY, r, 0, 0, 0, m.qty[r] }; s.acts.push_back(q);
            }
            else
                del_listed(s, r);
            spent = true;
        }
    }
    else if(t >= 0x24 && t <= 0x26)                                 // 0x2BE51
    {
        int dx = abs16(ox - m.X(a)), dy = abs16(oy - m.Y(a));      // the output square, 16-bit as _abs
        if(dx > 1 || dy > 1)
        {
            int r = -1;
            for(int c = m.first_child(a); c >= 0; c = m.next_child(a, c))   // 0x19D00 / 0x19D59
#if U6COMBAT_MUT == 3
                if(((m.flags[c] & 0x18) == 0x10 || (m.flags[c] & 0x18) == 0x18) && (m.objw[c] & 0x3FF) == t) { r = c; break; }
#else
                if((m.flags[c] & 0x18) == 0x10 && (m.objw[c] & 0x3FF) == t) { r = c; break; }
#endif
            if(r < 0)
                r = wr;
            spent = true;
            if(s16(ec9e) >= 0 && s16(ec9e) < 0x100)                 // 0x2BF05: the raw target is an actor
                del_listed(s, r);
            else
            {
                int tile = cb.map_tile(z, ec00, ebfe) & 0xFF;      // 0x2BF2B, mov ah, 0
                int f = m.tf1tab ? m.tf1tab[tile] : 0;
                bool sink = ((f & 1) && (f & 2)) || (tile >= 0xFC && tile <= 0xFF);
#if U6COMBAT_MUT == 4
                sink = (f & 1) != 0;
#endif
                if(sink && m.first_at(z, ec00, ebfe, m.tf2tab, m.bttab) < 0)
                {
                    del_listed(s, r);
                    cb.render();
                }
                else
                {
                    if(m.relocate(r, z, ec00, ebfe) >= 0)            // 0x2BF8B: the result is not looked at
                    { Act rl = { ACT_RELOC, r, m.Z(r), m.Y(r), m.X(r), 0 }; s.acts.push_back(rl); }
                    m.flags[r] |= 1;                                 // 0x2BF93
                    Act tk = { ACT_TAKE, r, 0, 0, 0, 0 }; s.acts.push_back(tk);
                    cb.render();
                }
            }
        }
    }
    else if(t == 0x53)                                              // 0x2BF9B
    {
        spent = true;
        subtract_listed(s, 1, 0x53, a);
        int tile = cb.map_tile(z, ec00, ebfe) & 0xFF;
        int f = m.tf1tab ? m.tf1tab[tile] : 0;
        if(!(f & 1))
        {
            int r = m.create_on_map(z, ec00, ebfe, 0, 0x20, 0x13D);
            if(r >= 0)
            { Act c = { ACT_CREATE, r, m.Z(r), m.Y(r), m.X(r), 0x13D }; s.acts.push_back(c); }
            cb.render();
        }
    }
    else if(t == 0x5B)                                              // 0x2C04C: no var_10
    {
        subtract_listed(s, 1, 0x5B, a);
        if(s16(ec9e) >= 0 && s16(ec9e) < 0x100)
            cb.sleep(ec9e & 0xFFFF, a);
    }
    else if(t == 0x4F || t == 0x50)                                 // 0x2C075
    {
        if(cb.random(100, 1) == 0x25)
        {
            del_listed(s, wr);
            cb.message(0x40E, 0x2D32, 0x1BC8);                       // "A %s has vanished!\n", "wand"
            s.dat033b = 1;
        }
    }
    // 0x2C0A8: a spending attack by the roster member the status view shows redraws it
    if(spent && m.dat04c0 == 0x92)
    {
        int k = m.dat04b3 & 0xFFFF;
        if(k < 16) { if(m.roster[k] == a) m.dat033a = 1; }
        else m.uninit++;
    }
    return 1;
}

// 0x19FA2(-1, t, A) >= 0: attack_with_weapon's ammunition gate (0x2D19A-0x2D1DB)
inline bool has_ammo(U6ObjList::Mem &m, int t, int a) { return m.find_stack(-1, t, a) >= 0; }

// 0x1B9ED(t, par): the units of type t anywhere below par (a 16-bit sum)
inline int count(U6ObjList::Mem &m, int t, int par)
{
    int total = 0;
    for(int r = m.first_child(par); r >= 0 && (m.flags[r] & 0x18) != 0; r = m.nxt[r])
    {
        if(!m.is_desc(par, r))
            break;
        if((m.objw[r] & 0x3FF) == t)
            total = (total + m.units(r)) & 0xFFFF;
    }
    return s16(total);
}

} // namespace U6Combat

#endif /* __U6Combat_h__ */
