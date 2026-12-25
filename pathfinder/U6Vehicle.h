#ifndef __U6Vehicle_h__
#define __U6Vehicle_h__
/* [U6 orig] Plan 107: boarding 0x2722E and leaving 0x274B5(1) a vehicle (ship 0x19C, skiff 0x19E, raft 0x19F, inflated
 * balloon 0x1A7) on the original object list model (U6ObjList.h). Calls are written in the model's order.
 *   board (not aboard): a ship part leads to the ship's centre record (flags1 & 0xF0 of the part's tile -> direction 0 /
 *   2 / 4 / 6, the first 0x19C at the square ds:01A2 / 01AA away); ds:2C56 / 2C58 = its square; the gathering 0x183B2(2)
 *   (riders 0x1AF are dismounted first - not modelled: `rider`; each round every roster actor's status &= 0xF9, a
 *   sleeper's word back from ds:8C30; one on the current level, status & 0x16 == 0, movement flag 0x10 clear goes to
 *   level 0xF on the vehicle square (ds:06E6 = 0) when it stands there, else it would walk - not modelled: `walk`;
 *   then every roster actor not on level 0xF goes there); 0x2C14F(0, roster[0]) copies the leader's record into record
 *   0 (flags, word unless 0x177, quantity word, status), flags[0] &= 0xDD, record 0 is relocated to the vehicle's square
 *   (with the leader's word), takes the vehicle's word and status & 0x9F | 0xC0; the vehicle record becomes gold 0x58
 *   (past 0x1AC65's ship exemption and body helpers) and is deleted; every roster actor goes into record 0's inventory
 *   (0x1B59D(0x10, 0, a)). Boarding while aboard (leave first, then gather after the formation) is not modelled:
 *   `switching`.
 *   leave(1): a record of the vehicle's type with quantity = its HP byte, flags 1, at ds:2C5A / 2C58 / 2C56 (0x1A867),
 *   flags &= 0xDF, word = record 0's; record 0 becomes gold and goes to level 0xE; 0x185BE's first loop puts every roster
 *   actor on the square (ds:06E6 = 0). The formation that follows is the engine's (Party::u6_formation_after_teleport). */
#include <memory>
#include <vector>
#include <utility>
#include "U6ObjList.h"
#include "U6Combat.h"
#include "U6Gather.h"
#include "U6ObjectDamage.h"

namespace U6Vehicle
{

struct State
{
    U6ObjList::Mem *m;
    const uint8_t *flags1;          // tileflag flags1 (ds:B3EB)
    const uint16_t *basetile;
    int n;                          // the party count ds:8E50
    int roster[256];                // ds:3533
    int base_w[0x100];              // ds:8C30: a sleeper's word comes back from here
    uint8_t move_flags[0x100];      // ds:4D4C
    int cx, cy, z;                  // ds:2C56 / 2C58 / 2C5A
    int hp0;                        // record 0's HP (ds:66E4[0]) for leave (plan 109 #12b b2: T's, ds:66E4[T])
    bool leaving = false;           // plan 113o O2b: 0x274B5(1) alone (no boarding follows)
    int sel = 0;                    // plan 109 #12b b2: roster[8E50] - 0x274B5(1)'s T (record 0, or a member in the on-foot alias)
    void (*tile_damage)(void *ctx, int r);   // 0x12F9B after a relocation with ds:06E6 set (the engine's: none)
    void *td_ctx;
    bool walk, rider, switching, undefined;
    U6Gather::State *g;             // plan 107c: the whole 0x183B2(2) with its walking (NULL: the walk and riders stop)
    int left;                       // plan 107c-2: the vehicle object 0x274B5 made (-1 none)
    std::vector<U6Combat::Act> acts;
    std::vector<U6Combat::Act> cargo; // 109g: actual direct-child spills, separately applied inside the vehicle transaction
    std::vector<std::pair<int,int> > cargo_words; // relocation can reset type 165 / refresh all temporary slime frames
    bool left_free;                 // plan 109 free L: L was on the free chain when 0x2722E:65-66 linked it
    int left_kept;                  // plan 109 S4b(c): 0x2722E:44-48's L (the old skiff / raft record kept for :65-66), -1 none
    bool want_pre;                  // plan 109 S4b(a): keep the model just before 0x1AC65(r) (the reused record's cargo check)
    bool spill_word0;               // plan 109 §478: the ghost record 0's spill moves its word-0 children too
    std::shared_ptr<U6ObjList::Mem> pre_erase;
    std::vector<int> refused;       // plan 109 §495: members whose parking 0x1B26F / 0x1B59D's 0x1AB25 found no predecessor
    State() : m(0), flags1(0), basetile(0), n(0), cx(0), cy(0), z(0), hp0(0), tile_damage(0), td_ctx(0), walk(false), rider(false),
              switching(false), undefined(false), g(0), left(-1), left_free(false), left_kept(-1), want_pre(false), spill_word0(false)
    {
        for(int i = 0; i < 256; i++) roster[i] = 0;
        for(int i = 0; i < 0x100; i++) { base_w[i] = 0; move_flags[i] = 0; }
    }
};

// 0x1B26F with ds:06E6 = d06e6 (1: the step side effects 0x1B578 - movement flag bit 3 cleared and the tile damage
// 0x12F9B, which the engine leaves out: a vehicle square does not damage)
inline void reloc(State &s, int r, int z, int y, int x, int d06e6)
{
    U6ObjList::Mem &m = *s.m;
    int k = m.dat06e6;
    uint8_t *mf = m.move_flags;
    void (*td)(void *, int) = m.tile_damage;
    void *tdc = m.tile_damage_ctx;
    m.dat06e6 = d06e6; m.move_flags = s.move_flags; m.tile_damage = s.tile_damage; m.tile_damage_ctx = s.td_ctx;
    if(m.relocate(r, z, y, x) >= 0)
    {
        U6Combat::Act a = { U6Combat::ACT_RELOC, r, m.Z(r), m.Y(r), m.X(r), 0 }; s.acts.push_back(a);
    }
    m.dat06e6 = k; m.move_flags = mf; m.tile_damage = td; m.tile_damage_ctx = tdc;
}

// [U6 orig] plan 109 §495: a member's parking in 0x183B2(2) (183B2.c:40 / :79) - 0x1B26F's -1 is not tested (a record
// without a list predecessor stays where it is); only this call's own predecessor miss is taken back
inline void reloc_member(State &s, int r, int z, int y, int x, int d06e6)
{
    U6ObjList::Mem &m = *s.m;
    const int pf = m.pred_fail;
    const int x0 = m.X(r), y0 = m.Y(r), z0 = m.Z(r), w0 = m.objw[r];
    reloc(s, r, z, y, x, d06e6);
    if(m.pred_fail == pf + 1 && m.X(r) == x0 && m.Y(r) == y0 && m.Z(r) == z0 && m.objw[r] == w0)
        { m.pred_fail = pf; s.refused.push_back(r); }
}

// 0x2722E's ship part search (0x27249-0x27326)
inline int center(State &s, int r)
{
    U6ObjList::Mem &m = *s.m;
    if(r < 0 || (m.objw[r] & 0x3FF) != 0x19C)
        return r;
    int t = s.basetile[m.objw[r] & 0x3FF] + (m.objw[r] >> 10);
    if(t < 0 || t >= U6ObjList::tile_limit()) { s.undefined = true; return -1; }
    int b = s.flags1[t] & 0xF0, d = b == 0x80 ? 0 : b == 0x40 ? 2 : b == 0x20 ? 4 : b == 0x10 ? 6 : -1;
    if(d < 0)
        return r;
    int c = m.first_at(s.z, m.Y(r) + m.dsc(0x1AA + d), m.X(r) + m.dsc(0x1A2 + d), m.tf2tab, m.bttab);
    while(c >= 0 && (m.objw[c] & 0x3FF) != 0x19C)
        c = m.next_at();
    return c;
}

// 0x183B2(2) without its walking branch and the rider dismount
inline void gather(State &s)
{
    U6ObjList::Mem &m = *s.m;
    for(int i = 0; i < s.n; i++)
        if((m.objw[s.roster[i]] & 0x3FF) == 0x1AF) { s.rider = true; return; }
    for(int i = 0; i < s.n; i++)                         // one round: nobody walks
    {
        int u = s.roster[i];
        if(m.astat[u] & 4)
            m.objw[u] = s.base_w[u] & 0xFFFF;
        m.astat[u] &= 0xF9;
        if(m.Z(u) == s.z && (m.astat[u] & 0x16) == 0 && (s.move_flags[u] & 0x10) == 0)
        {
            if(m.X(u) == s.cx && m.Y(u) == s.cy)
                reloc_member(s, u, 0xF, s.cy, s.cx, 0);
            else
                { s.walk = true; return; }
        }
    }
    for(int i = 0; i < s.n; i++)
        if(m.Z(s.roster[i]) != 0xF)
            reloc_member(s, s.roster[i], 0xF, s.cy, s.cx, 0);
}

// [U6 orig] plan 107c-2: 0x274B5(p) whole with 0x185BE's rest (needs g): a record of the vehicle's type at the
// vehicle's square (quantity = HP byte, flags 1); p == 0: the first 0x19E / 0x19F among record 0's direct records
// (0x19D00 / 0x19D59) goes onto the square (*skiff); flags[n] &= 0xDF, word = record 0's, record 0 becomes gold with
// worktype 0 and goes to level 0xE, ds:2C54 = 0, 0x185BE(2): the roster onto the square (06E6 = 0), 0x13B62 and five
// formations 0x26F03. Returns the vehicle object's new record.
inline int leave_full(State &s, int p, int *skiff)
{
    U6ObjList::Mem &m = *s.m;
    if(!s.g) { s.undefined = true; return -1; }
    const int T = s.sel;                                 // [U6 orig] 274B5:11 uVar1 = roster[8E50]
    int n = m.create_on_map(s.z, s.cy, s.cx, s.hp0 & 0xFF, 1, m.objw[T] & 0x3FF);
    if(skiff) *skiff = -1;
    if(p == 0)
        for(int c = m.first_child(0); c >= 0; c = m.next_child(0, c))
            if((m.objw[c] & 0x3FF) == 0x19E || (m.objw[c] & 0x3FF) == 0x19F)
            {
                reloc(s, c, s.z, s.cy, s.cx, m.dat06e6);
                if(skiff) *skiff = c;
                break;
            }
    if(n < 0) { s.undefined = true; return -1; }     // 0x2754C would write flags[-1]
    m.flags[n] &= 0xDF;
    m.objw[n] = m.objw[T];                               // 274B5:25-27 (T's word, frame included)
    s.left = n;
    { U6Combat::Act c = { U6Combat::ACT_CREATE, n, m.Z(n), m.Y(n), m.X(n), m.objw[n] }; s.acts.push_back(c); }
    m.objw[T] = 0x58;                                    // 274B5:28-30: T becomes gold with worktype 0 on level 0xE
    U6Gather::wt_to(*s.g, T, 0);
    reloc(s, T, 0xE, s.cy, s.cx, 1);
    s.g->d2c54 = 0;
    const bool live = s.leaving || s.g->past16;
    if(live)                                             // plan 113o O2b: 0x185C8..0x185E9 as it is - the bytes read live, -1 not tested
    {
        const int k = m.dat06e6;
        m.dat06e6 = 0;
        for(int i = 0; i < s.g->n; i++)
            U6Gather::reloc_untested(*s.g, U6Gather::rost(*s.g, i), s.z, s.cy, s.cx);
        m.dat06e6 = k;
    }
    for(int i = 0; i < s.n && !live; i++)           // 0x185BE's first loop
        reloc(s, s.roster[i], s.z, s.cy, s.cx, 0);
    s.g->cx = s.cx; s.g->cy = s.cy; s.g->cz = s.z;
    s.g->move_flags = s.move_flags;
    U6Gather::formation_after(*s.g, 2);
    if(s.g->undefined) { s.undefined = true; return -1; }
    return n;
}

// 0x2722E(r); aboard (plan 107c-2, needs g): 0x274B5(1) first and its skiff / raft object goes into record 0 at the
// end. Returns the deleted vehicle record (or -1: nothing was done)
inline int board(State &s, int r, bool aboard = false)
{
    U6ObjList::Mem &m = *s.m;
    r = center(s, r);
    if(r < 0)
        return -1;
    int L = -1;
    if(aboard)
    {
        if(!s.g) { s.switching = true; return -1; }
        L = leave_full(s, 1, NULL);
        if(s.undefined) return -1;
        if(L >= 0 && (m.objw[L] & 0x3FF) != 0x19E && (m.objw[L] & 0x3FF) != 0x19F)
            L = -1;
        s.left_kept = L;
    }
    s.cx = m.X(r); s.cy = m.Y(r);
    m.ctr_x = s.cx; m.ctr_y = s.cy;                      // 0x2737F/0x27396: the centre = the vehicle (plan 109i-41a-1b-3)
    if(s.g)
    {
        // [U6 orig] plan 107c: 0x183B2(2) with its walking (U6Gather.h); its movement flags are this state's
        s.g->cx = s.cx; s.g->cy = s.cy; s.g->cz = s.z;
        s.g->move_flags = s.move_flags;
        U6Gather::gather(*s.g, 2);
        if(s.g->undefined)
            { s.undefined = true; return -1; }
    }
    else
    {
        gather(s);
        if(s.walk || s.rider)
            return -1;
    }
    int l = s.roster[0];
    m.flags[0] = m.flags[l];                             // 0x2C14F(0, roster[0])
    if((m.objw[l] & 0x3FF) != 0x177)
        m.objw[0] = m.objw[l];
    m.qty[0] = m.qty[l];
    m.astat[0] = m.astat[l];
    s.move_flags[0] = s.move_flags[l];
    m.flags[0] &= 0xDD;
    // [U6 orig] 0x273CB..0x273D7: record 0 goes to the centre 2C56 / 2C58 / 2C5A - the vehicle's square, unless a selected
    // member's death in the gathering ran 0x13B62 (its 0x13AE6(0): roster[0]'s square, plan 109i-42 §75)
    if(s.g)
        reloc(s, 0, s.g->cz, s.g->cy, s.g->cx, 1);
    else
        reloc(s, 0, s.z, m.Y(r), m.X(r), 1);
    m.objw[0] = m.objw[r];
    m.astat[0] = (m.astat[0] & 0x9F) | 0xC0;
    if(s.g && s.g->past16) U6Gather::wt_to(*s.g, 0, 2);  // plan 113o O2c: 0x2722E:60 - past the 16th the cell can be a byte read below
    m.objw[r] = 0x58;
    uint16_t words[U6ObjList::N]; memcpy(words,m.objw,sizeof(words));
    if(s.want_pre) s.pre_erase.reset(new U6ObjList::Mem(m));
    size_t a0 = s.acts.size();
    if(!U6ObjectDamage::erase(m,r,s.acts,s.spill_word0)) s.undefined = true;
    for(size_t i = a0; i < s.acts.size(); ++i)
        if(s.acts[i].kind == U6Combat::ACT_RELOC)
        {
            U6Combat::Act a = s.acts[i]; a.w = m.objw[a.r]; s.cargo.push_back(a);
        }
        else if(s.acts[i].kind == U6ObjectDamage::ACT_PARENT)
            s.cargo.push_back(s.acts[i]);   // [U6 orig] plan 109 S4b(a): r contained - 0x1B59D(flags[r] & 0x18, r's parent, child); a.w the flags
    for(int i = 0; i < U6ObjList::N; ++i)
        if(i != r && words[i] != m.objw[i]) s.cargo_words.push_back(std::make_pair(i,m.objw[i]));
    // [U6 orig] plan 113o O2: more than 16 - ds:3533[i] as it is at each turn (the 22nd is record 0's word, the vehicle's now); 0x1B59D's
    // -1 (record 0 into itself, a record that holds record 0, 0x4C) is not tested
    const bool past = s.g && s.g->past16;
    for(int i = 0; past && i < s.g->n; i++)
    {
        const int a = U6Gather::rost(*s.g, i), pf = m.pred_fail;
        if(m.into_container(0x10, 0, a) >= 0 && m.pred_fail == pf + 1)
            { m.pred_fail = pf; s.refused.push_back(a); }
    }
    for(int i = 0; i < s.n && !past; i++)
    {
        // [U6 orig] plan 109 §495: 0x1B59D (1B59D.c) does not test 0x1AB25 (0x1665) - a member the gathering left on the map
        // without a list predecessor: next[-1] (ds:BDD8) = next[its tail], the member linked at record 0's head, returned
        const int pf = m.pred_fail;
        if(m.into_container(0x10, 0, s.roster[i]) < 0)
            s.undefined = true;
        else if(m.pred_fail == pf + 1)
            { m.pred_fail = pf; s.refused.push_back(s.roster[i]); }
    }
    if(L >= 0)                                           // 0x27454-0x2745E
    {
        // [U6 orig] plan 109 free L: L's block written out by the resurrection's castle window and L left free -
        // 0x1AB25 finds no predecessor (-1): the original writes next[-1] (ds:BDD8) and links L (with 0x1B220's tail)
        // at record 0's head; the free chain now runs through record 0's inventory
        bool lfree = m.on_free_chain(L);
        int pf = m.pred_fail;
        if(m.into_container(0x10, 0, L) < 0)
            s.undefined = true;
        else if(lfree)
        {
            if(m.pred_fail == pf + 1) m.pred_fail = pf;   // that one expected miss
            else s.undefined = true;
            m.free_link = L; s.left_free = true;
        }
    }
    m.dat17b0 = 1;                                       // 0x274A2: the map is redrawn
    return r;
}

}   // namespace U6Vehicle

#endif
