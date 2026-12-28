#ifndef __U6Resurrect_h__
#define __U6Resurrect_h__
/* [U6 orig] Header-only port of Ultima VI's resurrection from a corpse (plan 103a): 0x1B112 (an actor back at its
 * corpse's top-level square, the corpse's direct children into its inventory, the corpse deleted) and 0x22B02 (a party
 * member: 0x1B112, status / HP 1 / base word / magic 0x2B549 / experience by karma, the first free square of rings 1-4
 * around it by can_move_to, back into the party 0x1EF66) and the routine 0x1890C around them (plan 103b: every dead
 * party member from its corpse in actor order, the party's status / HP / movement points, the temporary guards deleted,
 * the castle teleport and the time skip as callbacks). On the original object-list model (U6ObjList::Mem) with an
 * ordered list of what changed for the engine. Compared with the original machine code under Unicorn by
 * tests/engine/u6_schedule_harness.cpp and tools/compare/u6_schedule_core_check.py. No engine types. */
#include <stdint.h>
#include <set>
#include <vector>
#include "U6ObjList.h"
#include "U6Combat.h"
#include "U6Death.h"

namespace U6Resurrect {

#ifndef U6RES_MUT
#define U6RES_MUT 0                    // deliberately wrong variants for the checker's self-test (plan 103a), never in the engine
#endif

enum { ACT_GIVE = 12 };                // ACT_GIVE: record r into actor y's inventory with location state w (0x10 / 0x18)

struct Callbacks
{
    virtual ~Callbacks() {}
    // 0x25D7F(y, x, a) - pushed a, x, y; here (a, x, y) as the harness's other can_move callbacks (16-bit x, y unmasked)
    virtual int can_move(int a, int x, int y) = 0;
};

struct State : public U6Death::State
{
    uint8_t *mp;                       // ds:9AF5 magic points (bytes)
    uint8_t *xp;                       // ds:9BF5 experience (words, little-endian)
    const uint8_t *intel;              // ds:3433 intelligence
    uint8_t *w9e35;                    // far ds:9E35
    uint8_t *roster;                   // ds:3533 (16): roster slot k = ds:3533 + k
    int party_n;                       // ds:8E50
    int karma;                         // ds:2C52
    Callbacks *rcb;
    // plan 109 §438: the corpse search took an actor record (its own corpse word, representation A): the original unlinks
    // it (0x1AC65) and the revive's 0x1B26F then finds no predecessor (0x1AB25 stops at -1, 0x1B38A returns -1) - that
    // failure is expected, not a record outside the chain
    int actor_corpse, expected_pf; bool actor_corpse_deleted;
    bool hold_join; int held;          // plan 112d: revive's 0x1EF66 left to the caller (held = the actor, -1 none)
    std::set<int> c_corpses;           // plan 109 §457 / plan 131 U10: the contained corpses (one a member killed aboard) whose 0x1AC65 found no predecessor (left linked, word 0)
    State() : mp(0), xp(0), intel(0), w9e35(0), roster(0), party_n(0), karma(0), rcb(0), actor_corpse(-1), expected_pf(0), actor_corpse_deleted(false), hold_join(false), held(-1) {}
};

// ---- 0x2B549(a): an actor's maximum magic points by its word's type (the result is stored as a byte by the callers)
inline int max_mp(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    int t = m.objw[a] & 0x3FF, v = 0;
    if(t == 0x19A) v = s.intel[a] << 1;
    if(t == 0x17A) v = s.intel[a];
    else if(t == 0x179 || t == 0x182) v = s.intel[a] >> 1;
    return v;
}

// a relocated actor whose word is one of these types would run the relocation's body / serpent / slime helpers or
// 0x165's word change - not listed (the corpse words 0x153 / 0x162 never are)
inline void check_plain(State &s, int a)
{
    int t = s.m->objw[a] & 0x3FF;
    if(t == 0x176 || t == 0x19B || t == 0x19C || t > 0x1A9 || t == 0x19D || t == 0x177 || t == 0x165)
        { s.complex = true; if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST resurrection complex: actor %d's word %04x\n", a, s.m->objw[a]); }
}

// ---- 0x1B112(corpse) (pushed: corpse); returns the actor number (0xFFFF for a negative corpse)
inline int raise(State &s, int corpse)
{
    U6ObjList::Mem &m = *s.m;
    if(U6Combat::s16(corpse) < 0)
        return 0xFFFF;
    if(corpse >= U6ObjList::N) { m.uninit++; return 0xFFFF; }
    m.dat065a = 1;
    int a = (m.qty[corpse] >> 8) & 0xFF;                               // ds:4EE5 + 2 * corpse
    int top = corpse;
    for(int guard = 0; m.flags[top] & 0x18; guard++)                    // 0x1B145-0x1B157: up the parent words
    {
        top = m.w0(top);
        if(top >= U6ObjList::N || guard > U6ObjList::N) { m.uninit++; m.dat065a = 0; return a; }
    }
    check_plain(s, a);
    // 0x1B159-0x1B196: 0x1B26F(Z, Y, X, a) pushed a, X, Y, Z = relocate(r a, z, y, x); its result is not looked at
    const int pfr = m.pred_fail;
    if(m.relocate(a, m.Z(top), m.Y(top), m.X(top)) >= 0)
    { U6Combat::Act rl = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(rl); }
    else if(m.pred_fail == pfr + 1) m.pred_fail = pfr;                   // plan 112t: no record leads to it (cut out of the list): it stays, nothing written
    for(int guard = 0;; guard++)                                        // 0x1B1C9 / 0x1B19D: 0x19D00, then 0x1B59D
    {
        int c = m.first_child(corpse);
        if(c < 0)
            break;
        int st = ((m.objw[c] & 0x3FF) == 0x4C) ? ((U6RES_MUT == 1) ? 0x10 : 0x18) : 0x10;   // the amulet of submission
        // 0x1B59D(state, par, r) pushed r, a, state = into_container(state, par a, r c)
        if(m.into_container(st, a, c) < 0 || guard > U6ObjList::N)
            { m.hang++; break; }                                         // the original loops for ever
        U6Combat::Act g = { ACT_GIVE, c, 0, a, 0, st }; s.acts.push_back(g);
    }
    size_t e0 = m.events.size();
    const bool contained = (m.flags[corpse] & 0x18) != 0;
    const int pfd = m.pred_fail;
    if(!m.del(corpse))                                                  // 0x1B1D6: 0x1AC65(corpse)
        m.hang++;
    else if(corpse == s.actor_corpse)
        s.actor_corpse_deleted = true;
    else if(contained && m.pred_fail == pfd + 1 && m.last_pred < 0 && !s.c_corpses.count(corpse))
    {
        // [U6 orig] plan 109 §457: a contained corpse (representation C) - 0x1AB25 from its parent word follows the next
        // links to a negative one and returns -1 (1AB25:16-19, no read past the list); 0x1AC65 writes word 0 and unlinks
        // nothing: the record stays linked (defined)
        s.expected_pf++;
        s.c_corpses.insert(corpse);
    }
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        {
            if(m.events[e].recs[0] != corpse)
                { s.complex = true; if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST resurrection complex: corpse %d's delete removed record %d\n", corpse, m.events[e].recs[0]); }
            U6Combat::Act d = { U6Combat::ACT_DEL, m.events[e].recs[0], 0, 0, 0, 0 }; s.acts.push_back(d);
        }
    m.dat065a = 0;
    return a;
}

// ---- 0x1EF66(a): into the party (the name copy 0x1ED50 / 0x3C1F1 / 0x3C20E / 0x3CD7A into ds:3236 is not modelled);
// returns 0, or 1 / 2 when refused
inline int party_add(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    if(s.d2c54 == s.party_n) return 1;                                  // the vehicle slot is selected
    if(s.party_n == 8) return 2;
    s.party_n++;
    s.roster[s.party_n - 1] = a & 0xFF;                                 // ds:3532[8E50]
    m.astat[a] |= 0x80;
    if((m.astat[a] & 0x60) == 0)
        m.astat[a] = (m.astat[a] & 0x9F) | 0x40;
    s.wt[a] = 1;
    s.w9e35[a] = 3;
    if((m.objw[a] & 0x3FF) == 0x188)
    {
        m.objw[a] = ((m.objw[a] & 0xFC00) + 0x182) & 0xFFFF;
        U6Combat::Act w = { U6Death::ACT_WORD, a, 0, 0, 0, m.objw[a] }; s.acts.push_back(w);
    }
    return 0;
}

// ---- 0x22B02(corpse) (pushed: corpse)
inline void revive(State &s, int corpse)
{
    U6ObjList::Mem &m = *s.m;
    int a = raise(s, corpse);
    if(U6Combat::s16(a) < 0) { m.uninit++; return; }                    // the original writes ds:9FAA, 66E3, objw[-1]
    m.astat[a] &= 0xEF;
    s.hp[a] = 1;
    m.objw[a] = U6Death::base_word(s, a);
    { U6Combat::Act w = { U6Death::ACT_WORD, a, 0, 0, 0, m.objw[a] }; s.acts.push_back(w); }
    s.mp[a] = max_mp(s, a) & 0xFF;
    m.astat[a] &= 0xE0;
    if(s.karma < ((U6RES_MUT == 2) ? 0x63 : 0x62))                      // 0x22B47: unsigned byte compare
    {
        long xp = s.xp[2 * a] | (s.xp[2 * a + 1] << 8);                 // zero-extended word, 0x107F3 / 0x10B4A
        long v = xp * s.karma / 100;
        s.xp[2 * a] = v & 0xFF;
        s.xp[2 * a + 1] = (v >> 8) & 0xFF;
    }
    check_plain(s, a);
    bool found = false;
    int fx = 0, fy = 0;
    for(int r = 1; r < 5 && !found; r++)                                 // 0x22B80-0x22CC3
        for(int i = 0; i < 2 * r + 1 && !found; i++)
        {
            int cx[4], cy[4];
            int X = m.X(a), Y = m.Y(a);
            cx[0] = X - r + i; cy[0] = Y - r;
            cx[1] = X - r;     cy[1] = Y - r + i;
            cx[2] = X + r - i; cy[2] = Y + r;
            cx[3] = X + r;     cy[3] = Y + r - i;
            if(U6RES_MUT == 3) { int tx = cx[0], ty = cy[0]; cx[0] = cx[1]; cy[0] = cy[1]; cx[1] = tx; cy[1] = ty; }
            for(int k = 0; k < 4 && !found; k++)
            {
                int x = cx[k], y = cy[k];
                if(U6RES_MUT == 5) { x &= 0x3FF; y &= 0x3FF; }
                if(s.rcb->can_move(a, x & 0xFFFF, y & 0xFFFF))
                    { found = true; fx = x; fy = y; }
            }
        }
    if(!found) { fx = m.X(a); fy = m.Y(a); }                            // 0x22CC6-0x22CF7
    int z = (U6RES_MUT == 4) ? m.Z(a) : s.z;                            // ds:2C5A, not the corpse's level
    // 0x1B26F(ds:2C5A, y, x, a) pushed a, x, y, z
    const int pfb = m.pred_fail;
    if(m.relocate(a, z, fy & 0xFFFF, fx & 0xFFFF) >= 0)
    { U6Combat::Act rl = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(rl); }
    else if(a == s.actor_corpse && s.actor_corpse_deleted && m.pred_fail == pfb + 1)
        s.expected_pf++;                                                 // plan 109 §438: unlinked by its own 0x1AC65
    if(m.astat[a] & 0x80)                                                // 0x22CFC: its result is not looked at
    {
        if(s.hold_join) s.held = a;                                      // plan 112d: after the landing square's 0x12F9B
        else party_add(s, a);
    }
}

// ---- 0x1890C (plan 103b): the resurrection routine after the Avatar's death (0x2A86A) and of the Help spell (0x25653)

struct PartyCallbacks
{
    virtual ~PartyCallbacks() {}
    virtual void party_mode() = 0;                       // 0x13B62
    virtual void party_reset() = 0;                      // 0x2B1AC
    virtual void teleport(int mode, int z, int y, int x) = 0;   // 0x18668(mode, z, y, x) pushed x, y, z, mode
    virtual int advance(int minutes) = 0;                // 0x13305(minutes); returns the hour ds:2C4D after it
    virtual void pass() = 0;                             // 0x2A3BA, one schedule pass
    virtual void render() = 0;                           // 0x1CB82
    virtual void sound(int a, int b) = 0;                // 0x36E85(a, b)
    virtual void f12c6c() = 0;                           // 0x12C6C
    virtual void f377c8() = 0;                           // 0x377C8
};

struct PartyState : public State
{
    const uint8_t *dex;                // ds:3316
    uint8_t *mpts;                     // ds:8D4A movement points
    const uint8_t *level;              // far ds:8E4C
    uint8_t *timers;                   // ds:2C5C (16)
    uint8_t *hit_actors;               // ds:EC1E (64 words)
    int b6b3, d17a1, d2a48, hour;      // ds:B6B3 (the last corpse found), ds:17A1, ds:2A48, ds:2C4D
    PartyCallbacks *pcb;
    bool no_end;                       // plan 112t: 0x1890C's search never ends
    bool tail;                         // plan 113l: the raises and the roster loop are done (U6ObjListBridge::resurrect_past)
    PartyState() : no_end(false), tail(false), dex(0), mpts(0), level(0), timers(0), hit_actors(0), b6b3(0), d17a1(0), d2a48(0), hour(0), pcb(0) {}
};

// ---- 0x2B519(a): maximum hit points = level * 30, at least 1, at most 0xFF
inline int max_hp(PartyState &s, int a)
{
    int v = s.level[a] * 30;
    if(v == 0 && U6RES_MUT != 8) v = 1;
    if(v > 0xFF) v = 0xFF;
    return v;
}

// ---- 0x1897B-0x189D0: the Avatar from the corpse r
inline void raise_avatar(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    raise(s, r);
    m.astat[1] &= 0xEF;
    m.objw[1] = U6Death::base_word(s, 1);
    { U6Combat::Act w = { U6Death::ACT_WORD, 1, 0, 0, 0, m.objw[1] }; s.acts.push_back(w); }
    s.mp[1] = s.intel[1];                                // ds:9AF6 = ds:3434
    m.astat[1] &= 0xE0;
    if(s.karma < 0x62)
    {
        long xp = s.xp[2] | (s.xp[3] << 8);
        long v = xp * s.karma / 100;
        s.xp[2] = v & 0xFF;
        s.xp[3] = (v >> 8) & 0xFF;
    }
}

inline void resurrect_party(PartyState &s)
{
    U6ObjList::Mem &m = *s.m;
    int pf0 = m.pred_fail;
    s.d2c54 = 0xFF;                                                      // 0x18914: 0x1EF66 must not refuse
    for(int a = 0; a < 0xE0 && !s.tail; a++)                              // 0x18919-0x18A0C
    {
        if((m.astat[a] & 0x80) && (m.astat[a] & 0x10))
        {
            int r = m.nxt[0x100], guard = 0;                             // ds:BFDA: the head of the whole chain
            for(; r >= 0; r = m.nxt[r])                                  // every record, contained ones too
            {
                if(++guard > U6ObjList::N) { s.no_end = true; return; }  // plan 112t: a ring without the corpse
                if(r >= U6ObjList::N) { m.uninit++; r = -1; break; }
                int t = m.objw[r] & 0x3FF;
                if((t == 0x153 || (t == 0x162 && U6RES_MUT != 6)) && ((m.qty[r] >> 8) & 0xFF) == a)
                    break;
            }
            if(r >= 0)
            {
                if(r < 0x100)                                            // an actor record's word and quantity matched
                {
                    if(s.actor_corpse >= 0 || r != a) { s.complex = true; if(getenv("U6_OBJLIST_TRACE")) fprintf(stderr, "U6OBJLIST resurrection complex: actor record %d matched as a corpse\n", r); }
                    else s.actor_corpse = r;                             // plan 109 §438: the member's own record
                }
                s.b6b3 = r;
                if(a == 1)                                               // 0x1897B-0x189D0: the Avatar
                    raise_avatar(s, r);
                else
                {
                    m.dat06e6 = 0;                                       // 0x189D2
                    revive(s, r);
                }
            }
        }
        if(U6RES_MUT == 7 && !((m.astat[a] & 0x80) && (m.astat[a] & 0x10)))
            continue;
        if(s.wt[a] == 0x9B)                                              // 0x189F7: every fixed actor
            s.wt[a] = 0x81;
    }
    for(int k = 0; k < s.party_n && !s.tail; k++)                        // 0x18A0F-0x18A6C: party_n may have grown
    {
        int d = s.roster[k];
        if(m.astat[d] & 4)
        {
            m.astat[d] &= 0xFB;
            m.objw[d] = U6Death::base_word(s, d);
            U6Combat::Act w = { U6Death::ACT_WORD, d, 0, 0, 0, m.objw[d] }; s.acts.push_back(w);
        }
        m.astat[d] = (m.astat[d] & 0x9F) | 0x40;
        m.flags[d] &= 0xB9;
        m.astat[d] &= 0xE1;
        s.hp[d] = max_hp(s, d) & 0xFF;
        s.mpts[d] = s.dex[d];
    }
    for(int a = (U6RES_MUT == 9) ? 0xE1 : 0xE0; a < 0x100; a++)          // 0x18A6E-0x18A8E: the temporary guards
        if((m.objw[a] & 0x3FF) == 0x17E)
            U6Death::del_actor_listed(s, a);
    for(int k = 0; k < 16; k++)
        s.timers[k] = 0;
    for(int k = 0; k < 0x80; k++)
        s.hit_actors[k] = 0xFF;
    s.pcb->party_mode();
    s.pcb->party_reset();
    s.pcb->teleport(0, 0, 0x160, 0x133);                                 // Lord British's castle
    s.d17a1 = 1;                                                         // 0x18ACD-0x18AFF
    for(;;)
    {
        int h = s.hour & 0xFF;
        if(!(h < 8 || (h > 11 && h < ((U6RES_MUT == 10) ? 15 : 14)) || h > 17))
            break;
        s.hour = s.pcb->advance(15);
        s.pcb->pass();
    }
    s.d17a1 = 0;
    s.d2a48 = 1;
    s.pcb->render();
    s.pcb->sound(0, 0x15);
    s.pcb->f12c6c();
    s.pcb->f377c8();
    m.dat033a = 1;
    m.dat06e6 = 1;
    if(m.pred_fail != pf0 + s.expected_pf)                               // a record outside the chain: 0x1AB25 runs
        m.uninit++;                                                      // past the list (not real data)
    else if(s.expected_pf)
        m.pred_fail = pf0;                                               // plan 109 §438: the expected failure only
}

}   // namespace U6Resurrect

#endif
