#ifndef __U6Death_h__
#define __U6Death_h__
/* [U6 orig] Plan 100: an actor's death on the original object list model (U6ObjList.h).
 *   death_look = 0x2B5A4: the death word from the table ds:1A29 (gargoyle -> dead body 0x153 ...), or the record deleted
 *     for types with flag 0x800 / 0x1000 (0x3D0E2 table, U6CanMoveTo.h), blood 0x152 for flag 0x2000 / 0x187 / 0x188
 *   corpse = 0x1AFFA: a record with the actor's (dead) word, quantity actor << 8 and the actor's flags | 1 (0x20 kept only
 *     for temporary actors 0xE0-0xFF) on its square, its direct children moved in (0x1B59D(8), flag 1, order reversed),
 *     the square's former first record re-put if it is blood, the actor relocated to level 0xF (not deleted)
 *   take_damage = 0x2C2E5's actor branch for an actor outside the party that is not the selected one (the contract of
 *     the comparison): 0x2C20F's status part, the HP compare, the death branch (HP, 9FAB 0x10, A0AB ~2, 0x2B5A4, the
 *     worktype, 0x1AFFA, ds:17B0)
 * Every list change is listed in order (U6Combat::Act plus actor kinds) for the engine. */
#include <utility>
#include <vector>
#include "U6ObjList.h"
#include "U6CanMoveTo.h"
#include "U6Combat.h"

#ifndef U6DEATH_MUT
#define U6DEATH_MUT 0   // checker-only wrong variants (tools/compare/u6_schedule_core_check.py)
#endif

namespace U6Death
{

// ds:1A29: (type, death word) pairs, ended by a negative type
static const uint16_t DEATH_WORDS[23][2] = {
    { 0x1AE, 0x0486 }, { 0x16F, 0x0153 }, { 0x16B, 0x0153 }, { 0x173, 0x0153 }, { 0x172, 0x0553 }, { 0x1A8, 0x0D54 },
    { 0x17C, 0x0953 }, { 0x17B, 0x0953 }, { 0x183, 0x0D53 }, { 0x17A, 0x0D53 }, { 0x17E, 0x1153 }, { 0x180, 0x1553 },
    { 0x179, 0x1553 }, { 0x178, 0x1953 }, { 0x19A, 0x1D53 }, { 0x182, 0x1D53 }, { 0x188, 0x1D53 }, { 0x17D, 0x2153 },
    { 0x181, 0x2153 }, { 0x187, 0x2153 }, { 0x17F, 0x2153 }, { 0x170, 0x2553 }, { 0x16A, 0x0D55 } };

inline int death_word(int t)
{
    for(int i = 0; i < 23; i++)
        if(DEATH_WORDS[i][0] == t)
            return DEATH_WORDS[i][1];
    return -1;
}

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual void dismount(int a) = 0;                      // 0x34C80(a): the horse with a rider (its list effects are not modelled)
    virtual void spawn(int z, int y, int x, int t) = 0;    // 0x363E9(z, y, x, t): the gazer's insects (not modelled)
    virtual void screen(int n) = 0;                        // 0x1297E(n)
    virtual void render() = 0;                             // 0x1CB82
    virtual int random(int a, int b) = 0;                  // 0x3B8F9(a, b)
    virtual void sound(int n) = 0;                         // 0x11FB8(n)
    virtual int other_part(int a) = 0;                     // 0x19613(a)
};

// actor-record kinds next to U6Combat's object kinds
enum { ACT_WORD = 10, ACT_INTO = 11 };   // ACT_WORD: objw[r] = w; ACT_INTO: r into container y (state 8, flag 1)

struct State : public U6Combat::State
{
    uint8_t *hp;          // ds:66E4
    uint8_t *wt;          // the worktypes (far ds:3544)
    uint8_t *move_flags;  // far ds:4D4C
    uint8_t *base_obj;    // far ds:8C30 (words)
    int cx, cy;           // ds:2C56 / ds:2C58
    int d04a5, d04a7, d1968, d2a48, d2c54;   // d2c54: the selected roster slot (input)
    int objw_m1;          // ds:3546: what 0x1AFFA reads as objw[-1] when the actor's square is empty
    Callbacks *dcb;
    std::vector<std::pair<int, int> > bodies;   // plan 105: body records deleted with an actor (record, its type then)
    State() : hp(0), wt(0), move_flags(0), base_obj(0), cx(0), cy(0), d04a5(0), d04a7(0), d1968(0), d2a48(0),
              d2c54(0), objw_m1(0), dcb(0) {}
};

inline int base_word(State &s, int a) { return s.base_obj[2 * a] | (s.base_obj[2 * a + 1] << 8); }

// 0x1AC65 on an actor record: its direct children are spilled onto its square first (listed as relocations, before the
// deletion); a child that does not end up on the map, or deleted body parts, make the list incomplete (complex)
inline void del_actor_listed(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    std::vector<int> kids;
    for(int c = m.first_child(a); c >= 0; c = m.next_child(a, c))
        kids.push_back(c);
    size_t e0 = m.events.size();
    m.del(a);
    for(size_t k = 0; k < kids.size(); k++)
    {
        int c = kids[k];
        if(m.objw[c] == 0 || (m.flags[c] & 0x18) != 0)
            { s.complex = true; continue; }
        U6Combat::Act rl = { U6Combat::ACT_RELOC, c, m.Z(c), m.Y(c), m.X(c), 0 }; s.acts.push_back(rl);
    }
    for(size_t e = e0; e < m.events.size(); e++)
        if(m.events[e].kind == 'D' && !m.events[e].recs.empty())
        {
            int r = m.events[e].recs[0], t = m.events[e].recs.size() > 1 ? m.events[e].recs[1] & 0x3FF : 0;
            if(r != a)
            {
                // [U6 orig] body parts deleted by 0x1A62D / 0x1A17E mode 1 (plan 105: listed for the engine to check
                // against the actor's own body objects); any other record makes the list incomplete
                if(r >= 0x100 && (t == 0x19B || t == 0x1A9 || t == 0x19D || t > 0x1A9))
                    s.bodies.push_back(std::make_pair(r, t));
                else
                    s.complex = true;
            }
            U6Combat::Act d = { U6Combat::ACT_DEL, r, 0, 0, 0, 0 }; s.acts.push_back(d);
        }
}

// ---- 0x2B5A4 (dismounted: the rider branch's 0x34C80 was already made by the caller - plan 108b - and the base word
// save that the rider branch jumps over, 0x2B5DF -> 0x2B60E, is left out)
inline void death_look(State &s, int a, bool dismounted = false)
{
    U6ObjList::Mem &m = *s.m;
    if(a < 0 || a >= 0x100) { m.uninit++; return; }
    int t = m.objw[a] & 0x3FF;
    int sbit = m.astat[a] & 0x10;                                        // 0x2B5BB: captured before anything
    if(t == 0x1AF)
    {
        s.dcb->dismount(a);
        t = m.objw[a] & 0x3FF;
    }
    else if(dismounted)
        ;
    else if(t == 0x19B || t >= 0x1AA || t == 0x19D || t == 0x19C)
    {
        s.base_obj[2 * a] = m.objw[a] & 0xFF;                            // 0x2B5F9-0x2B60B
        s.base_obj[2 * a + 1] = (m.objw[a] >> 8) & 0xFF;
    }
    int i = U6CanMoveTo::type_index(t);
    int F = U6CanMoveTo::type_flags(i);
    int D = death_word(t);
#if U6DEATH_MUT == 1
    if(D >= 0)                                                           // wrong: the 0x1000 flag ignored
#else
    if(D >= 0 && !(F & 0x1000))
#endif
    {
        if(t == 0x1AE)
        {
            if(!sbit)
                goto blood;                                              // 0x2B65E: neither half deleted nor the word set
            // [U6 orig] 0x1AC65(0x19613(a)): the horse's rear (plan 108b: listed as its body for the engine; without
            // a matching rear 0x19613 gives a itself and the actor record goes - not translated)
            int p = s.dcb->other_part(a);
            U6Combat::del_listed(s, p);
            if(p >= 0x100 && p < U6ObjList::N)
                s.bodies.push_back(std::make_pair(p, 0x1AE));
            else
                s.complex = true;
        }
        m.objw[a] = D;
        U6Combat::Act w = { ACT_WORD, a, 0, 0, 0, D }; s.acts.push_back(w);
    }
    else
    {
        if(!sbit)
            goto blood;
        if(i >= 0)
        {
            if(i == 0x15)
                s.dcb->spawn(s.z & 0xFFFF, m.Y(a), m.X(a), 0x157);       // the gazer's insects
#if U6DEATH_MUT == 2
            if(F & 0x1000)
#else
            if((F & 0x800) || (F & 0x1000))
#endif
            {
                del_actor_listed(s, a);
                if(F & 0x1000)
                {
                    int dx = U6Combat::abs16(m.X(a) - s.cx), dy = U6Combat::abs16(m.Y(a) - s.cy);
                    if(dx <= 5 && dy <= 5)
                    {
                        s.dcb->screen(1); s.dcb->render(); s.d2a48 = 1; s.dcb->screen(1);
                    }
                }
            }
        }
        if(t == 0x177)
            m.slime();                                                   // 0x1A081
        if(t == 0x19B)
            del_actor_listed(s, a);
    }
blood:
    if(sbit && ((i >= 0 && (F & 0x2000)) || t == 0x187 || t == 0x188))
    {
        int b = m.create_on_map(s.z & 0xFFFF, m.Y(a), m.X(a), 0, 0x20, 0x152);
        if(b >= 0)
        {
            int r = s.dcb->random(2, 0);                                  // only after a record was found
#if U6DEATH_MUT == 3
            r = 0;
#endif
            m.objw[b] = ((r << 10) + (m.objw[b] & 0x3FF)) & 0xFFFF;
            U6Combat::Act c = { U6Combat::ACT_CREATE, b, m.Z(b), m.Y(b), m.X(b), m.objw[b] }; s.acts.push_back(c);
        }
    }
    m.dat17b0 = 1;                                                       // 0x2B819, always
}

// ---- 0x1AFFA: the corpse record, or -1
inline int corpse(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    if(a < 0)
        return -1;
    if(a >= 0x100) { m.uninit++; return -1; }
    if(m.objw[a] == 0)
        return -1;
    int x = m.X(a), y = m.Y(a), z = m.Z(a);
    int f0 = m.first_at(z, y, x, m.tf2tab, m.bttab);                     // before the corpse exists
    m.dat065a = 1;
    int c = m.create_on_map(z, y, x, (a << 8) & 0xFFFF, (m.flags[a] | 1) & 0xFF, m.objw[a]);
    if(c >= 0)
    {
#if U6DEATH_MUT == 4
        if(a < 0x100)
#else
        if(a < 0xE0)
#endif
            m.flags[c] &= 0xDF;                                          // a fixed actor's corpse is not temporary
        U6Combat::Act cr = { U6Combat::ACT_CREATE, c, m.Z(c), m.Y(c), m.X(c), m.objw[c] }; s.acts.push_back(cr);
        for(int guard = 0;; guard++)
        {
            int k = m.first_child(a);
            if(k < 0)
                break;
            if(m.into_container(8, c, k) < 0 || guard > U6ObjList::N)
                { m.hang++; break; }                                     // the original loops for ever
            m.flags[k] |= 1;
            U6Combat::Act in = { ACT_INTO, k, 0, c, 0, 0 }; s.acts.push_back(in);
        }
        int w = f0 >= 0 ? m.objw[f0] : s.objw_m1;                       // 0x1B0D0: objw[-1] is ds:3546
        if((w & 0x3FF) == 0x152)
        {
            if(m.relocate(f0, z, y, x) >= 0)
            { U6Combat::Act rb = { U6Combat::ACT_RELOC, f0, m.Z(f0), m.Y(f0), m.X(f0), 0 }; s.acts.push_back(rb); }
        }
        if(m.relocate(a, 0xF, y, x) >= 0)
        { U6Combat::Act ra = { U6Combat::ACT_RELOC, a, m.Z(a), m.Y(a), m.X(a), 0 }; s.acts.push_back(ra); }
    }
    m.dat065a = 0;
    return c;
}

// ---- 0x2C2E5 for an actor outside the party that is not the selected roster member (the comparison's contract);
// returns AX except the experience (0 here)
inline int take_damage(State &s, int dmg, int a)
{
    U6ObjList::Mem &m = *s.m;
    if(U6Combat::s16(dmg) < 0 || (m.objw[a] & 0x3FF) == 0x1A7)
        return 0;
    int save = s.d04a5;
    s.d04a5 = 1;
    if(a >= 0x100) { m.uninit++; s.d04a5 = save; return 0; }   // objects: not in the contract
    int t = m.objw[a] & 0x3FF;                                           // 0x2C2FF: the type before the wake-up below
    // 0x2C20F with ds:1968 == 0 (the contract): only the sleeping actor's wake-up
    if(s.d1968 != 0) m.uninit++;
    if(m.astat[a] & 4)
    {
        m.astat[a] &= 0xFB;
        m.objw[a] = base_word(s, a);
        m.dat17b0 = 1;
    }
    s.d1968 = 1;
    int i = U6CanMoveTo::type_index(t);
    if(i == 0x1F)
        s.hp[a] = 0xFF;                                                  // Lord British
    else if(t == 0x19E || t == 0x19F)
        m.uninit++;                                                      // skiff / raft: not in the contract
    else if(U6Combat::s16(dmg) < s.hp[a])
    {
        s.hp[a] = (s.hp[a] - dmg) & 0xFF;
        if(s.wt[a] == 9) s.wt[a] = 8;
        if(i == 0x30) m.uninit++;                                        // the slime's division: not in the contract
    }
    else
    {
        if(s.d04a7 == a)
            s.d04a7 = 0xFFFF;
        if(t == 0x19C)
            m.uninit++;                                                  // the ship: not in the contract
        else if(s.hp[a] != 0)
        {
            if((m.astat[a] & 0x60) == 0)
                s.dcb->sound(5);
            s.hp[a] = 0;
            m.astat[a] |= 0x10;
            m.flags[a] &= 0xFD;
            death_look(s, a);
            s.wt[a] = 0;
            if(m.astat[a] & 0x80) m.uninit++;                            // a party member: not in the contract
            corpse(s, a);
            m.dat17b0 = 1;
        }
        int k = s.d2c54 & 0xFFFF;                                        // 0x2C545: the selected member's handling
        if(k >= 16 || m.roster[k] == a) m.uninit++;                      // (0x2A8DA) is not in the contract
    }
    if(m.astat[a] & 0x80) m.uninit++;
    s.d04a5 = save;
    return 0;
}

} // namespace U6Death

#endif /* __U6Death_h__ */
