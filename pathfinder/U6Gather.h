#ifndef __U6Gather_h__
#define __U6Gather_h__
/* [U6 orig] Plan 107c: the party gathering 0x183B2(mode) with its walking on the original object list model
 * (U6ObjList.h): the walk toward a square 0x29317, the diagonal step 0x291E0, one step 0x29046 (the rules of
 * U6Schedule.h's Walker::step), the walk cost 0x28F67, the movement points 0x26CC4 and the Chebyshev distance 0x2AFFB.
 * ds:17B2 / 17B4 / 17A3 are set and cleared as the original does; can_move_to 0x25D7F, the facing 0x263D4, the NPC door
 * 0x27D71, the random 0x3B8F9, the map tile, the rider dismount 0x34C80 and the window update 0x1838C are callbacks.
 * Random calls are made with the arguments in stack order (the last one pushed first), as the harness's stubs log them.
 * Source argument orders: 0x29317(a, x, y), 0x291E0(a, d1, d2), 0x29046(a, dir, avoid), 0x2AFFB(a, x, y). */
#include "U6ObjList.h"
#include "U6Formation.h"

namespace U6Gather
{

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int can_move(int a, int x, int y) = 0;      // 0x25D7F (reads State::f17b2 / f17b4)
    virtual void face(int a, int dir) = 0;               // 0x263D4 (ends with ds:17A3 = 0)
    virtual void door(int a, int flag) { (void)a; (void)flag; }   // 0x27D71 (a party member: nothing)
    virtual int random(int a, int b) = 0;                // 0x3B8F9, stack order
    virtual int map_tile(int x, int y, int z) = 0;
    virtual void dismount(int a) = 0;                    // 0x34C80
    virtual void update() {}                             // 0x1838C
    virtual bool select() { return true; }               // plan 113s S3c-1: 0x13AF3 (another member is selected); false: stopped
    // plan 113m: ds:3544[a] when the altered pointer makes it a byte this run changes (its copy of the table), else NULL: State::wt
    virtual uint8_t *wt_cell(int a) { (void)a; return 0; }
    virtual void wt_wrote(int a) { (void)a; }
    virtual void render() {}                             // 0x1CB82 / 0x12C6C (and ds:2A48 for mode 1)
    virtual int danger() { return 0; }                   // ds:17A9 as the last can_move left it (plan 107c-2)
    // plan 109i-42 §126: 0x26D19 for a corpser-held member in 0x26F03 - -1 not translated, 0 escaped (MF bit 4 cleared),
    // 1 still held (a hit, mpts 0), 2 refused (nuvie's hit refused: the run ends there, 109i-34)
    virtual int corpser(int a) { (void)a; return -1; }
    virtual bool formation_aborted() { return false; }
};

struct State
{
    U6ObjList::Mem *m;              // also its move_flags / tile damage hooks for the relocations
    const uint8_t *tf1;             // tileflag flags1 (ds:B3EB)
    const uint16_t *base;           // basetile (ds:6824)
    uint8_t *move_flags;            // far ds:4D4C
    uint8_t *mpts;                  // ds:8D4A
    const uint8_t *dex;             // ds:3316
    uint8_t *wt;                    // far ds:3544 (0x13B62 writes it)
    const uint8_t *base_obj;        // far ds:8C30 (words)
    int roster[256], n;             // ds:3533, ds:8E50
    int cx, cy, cz;                 // ds:2C56 / 2C58 / 2C5A
    int f17ab, f17b2, f17b4, f17a3; // ds:17AB / 17B2 / 17B4 / 17A3
    int f2cc2, f2c63, f2c66;        // combat mode, the time-stretch flags 0x26CC4 reads
    int d2a48;                      // ds:2A48 (mode 1)
    int d2c54, d2cc3, d2cc4;        // plan 107c-2: the selected slot, 0x13B62's saved slot / worktype
    uint8_t ebd5[18];               // plan 107c-2: ds:EBD5..: 0x26F03's participant list (the leader first)
    bool formed;                    // a formation ran (ebd5 holds its list)
    bool in_force;                  // plan 109i-42 §84: inside 0x184ED..0x1850D's relocation onto the centre (a marker only)
    bool in_walk;                   // plan 109i-42 §116: inside the round's 0x29317 / 0x18528 0x29046 (a marker only)
    bool undefined;
    bool past16;                    // plan 113l: the run began with more than 16 in the party (a death can take it to 16)
    bool seen[256];                 // plan 113k: every number the roster gave out in this run (n > 16)
    std::vector<int> refused;       // plan 109 §494: records whose 0x1B26F returned -1 here (the original does not test it)
    Callbacks *cb;
    State() : m(0), tf1(0), base(0), move_flags(0), mpts(0), dex(0), wt(0), base_obj(0), n(0), cx(0), cy(0), cz(0),
              f17ab(0), f17b2(0), f17b4(0), f17a3(0), f2cc2(0), f2c63(0), f2c66(0), d2a48(0), d2c54(0), d2cc3(0xFF), d2cc4(0),
              formed(false), in_force(false), in_walk(false), undefined(false), past16(false), cb(0)
    {
        for(int i = 0; i < 256; i++) { roster[i] = 0; seen[i] = false; }
        for(int i = 0; i < 18; i++) ebd5[i] = 0;
    }
};

inline int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
inline int abs_cwd(int v) { v &= 0xFFFF; int sg = (v & 0x8000) ? 0xFFFF : 0; return ((v ^ sg) - sg) & 0xFFFF; }
inline int level(State &s, int r) { return s.m->pos[3 * r + 2] >> 4; }   // ds:682A >> 4 (any record)

// 0x26CC4(a, n)
inline void sub_mpts(State &s, int n, int a)
{
    U6ObjList::Mem &m = *s.m;
    n = s16(n);
    int st = m.astat[a];
    if((m.objw[a] & 0x3FF) == 0x1AF) n >>= 1;
    if(s.f2c66 && (st & 0x80)) n >>= 1;
    else if(s.f2c63 && (st & 0x20)) n = s16(n * 2);
    if(n < 1) n = 1;
    s.mpts[a] = (s.mpts[a] - n) & 0xFF;
}

// [U6 orig] plan 113k: ds:3533[i] as it is now. Past the 21st the roster runs over the records' words (ds:3548..), which a
// turned or dismounted member changes
inline int rost(State &s, int i)
{
    int a = s.roster[i & 0xFF];
    if(i >= 21 && s.n > 16)
        a = s.roster[i & 0xFF] = (s.m->objw[(i - 21) >> 1] >> (((i - 21) & 1) * 8)) & 0xFF;
    s.seen[a & 0xFF] = true;
    return a;
}

inline int tile_of(State &s, int o)
{
    U6ObjList::Mem &m = *s.m;
    return (s.base[m.objw[o] & 0x3FF] + (m.objw[o] >> 10)) & 0xFFFF;
}

inline int f1(State &s, int t)
{
    t &= 0xFFFF;
    if(t >= U6ObjList::tile_limit()) { s.undefined = true; return 0; }
    return s.tf1[t];
}

// [U6 orig] plan 113m: ds:3544[a] as it is now
inline int wt_of(State &s, int a)
{
    uint8_t *p = s.cb ? s.cb->wt_cell(a & 0xFF) : 0;
    return p ? *p : s.wt[a & 0xFF];
}
inline void wt_to(State &s, int a, int v)
{
    uint8_t *p = s.cb ? s.cb->wt_cell(a & 0xFF) : 0;
    (p ? *p : s.wt[a & 0xFF]) = (uint8_t)v;
    if(p) s.cb->wt_wrote(a & 0xFF);
}

// 0x28F67(a): 5 + the square's map and object resistances
inline void walk_cost(State &s, int a)
{
    U6ObjList::Mem &m = *s.m;
    int cost = 5;
    int x = m.X(a), y = m.Y(a), z = m.Z(a);
    int f = f1(s, s.cb->map_tile(x, y, z) & 0xFF);
    if(!(f & 2)) cost += f >> 4;
    int o = m.first_at(z, y, x, m.tf2tab, m.bttab);
    while(s16(o) >= 0)
    {
        f = f1(s, tile_of(s, o));
        if(!(f & 2)) cost += f >> 4;
        o = m.next_at();
    }
    sub_mpts(s, cost, a);
}

// 0x2AFFB(a, x, y)
inline int cheb(State &s, int a, int x, int y)
{
    U6ObjList::Mem &m = *s.m;
    int d1 = (m.X(a) - x) & 0xFFFF, d2 = (m.Y(a) - y) & 0xFFFF;
    if(s16(d1) < 0) d1 = (-s16(d1)) & 0xFFFF;
    if(s16(d2) < 0) d2 = (-s16(d2)) & 0xFFFF;
    return s16(d1) <= s16(d2) ? d2 : d1;
}

// [U6 orig] plan 109 §494: 0x183B2 (:40 / :53 / :79) and its walk 0x29046 / 0x291E0 (0x290F6 / 0x292D9) do not test
// 0x1B26F's result. Its -1 comes before any list / position write (a 0x4C record, the serpent rule, a failed 0x1AB25 -
// U6ObjList.h relocate; the 0x1B29D inventory-view flag dat033a may already be set: kept): the record stays and the
// caller goes on. Only this call's own predecessor miss is taken back (codex: no other diagnostic is erased)
inline void reloc_untested(State &s, int a, int z, int y, int x)
{
    U6ObjList::Mem &m = *s.m;
    const int pf = m.pred_fail;
    if(m.relocate(a, z, y, x) >= 0)
        return;
    if(m.pred_fail == pf || m.pred_fail == pf + 1)
        { m.pred_fail = pf; s.refused.push_back(a); }
    else
        s.undefined = true;
}

inline void moved(State &s, int a, int d)
{
    s.move_flags[a] = (s.move_flags[a] & 0xF8) | d;
    s.f17a3 = 1;
    s.cb->face(a, d);
}

// 0x29046(a, dir, avoid)
inline int step(State &s, int a, int d, int avoid)
{
    U6ObjList::Mem &m = *s.m;
    d &= 7;
    walk_cost(s, a);
    int nx = (m.X(a) + m.dsc(0x1A2 + d)) & 0xFFFF;
    int ny = (m.Y(a) + m.dsc(0x1AA + d)) & 0xFFFF;
    if((m.astat[a] & 0x80) && s.f2cc2)
        if(s16(abs_cwd(s.cx - nx)) > 8 || s16(abs_cwd(s.cy - ny)) > 8)
            return 0;
    s.f17b4 = avoid & 0xFFFF;
    if(!(s.cb->can_move(a, nx, ny) & 0xFFFF)) { s.f17b4 = 0; return 0; }
    s.f17b4 = 0;
    s.cb->door(a, 1);
    reloc_untested(s, a, s.cz, ny, nx);
    moved(s, a, d);
    s.cb->door(a, 0);
    return 1;
}

// 0x291E0(a, d1, d2): d1 the horizontal direction (2 / 6), d2 the vertical one (0 / 4)
inline int diag(State &s, int a, int d1, int d2)
{
    U6ObjList::Mem &m = *s.m;
    if((m.objw[a] & 0x3FF) == 0x19D)
        return 0;
    int d = (d2 == 0 && d1 == 6) ? 7 : (s16(d1 + d2) >> 1);
    walk_cost(s, a);
    int nx = (m.X(a) + m.dsc(0x1A2 + d)) & 0xFFFF;
    int ny = (m.Y(a) + m.dsc(0x1AA + d)) & 0xFFFF;
    s.f17b2 = 1;
    s.f17b4 = 1;
    int ok = s.cb->can_move(a, nx, m.Y(a)) & 0xFFFF;
    if(!ok)
        ok = s.cb->can_move(a, m.X(a), ny) & 0xFFFF;
    s.f17b2 = 0;
    if(ok && (s.cb->can_move(a, nx, ny) & 0xFFFF))
    {
        s.f17b4 = 0;
        s.cb->door(a, 1);
        reloc_untested(s, a, s.cz, ny, nx);
        moved(s, a, d);
        s.cb->door(a, 0);
        return 1;
    }
    s.f17b4 = 0;
    return 0;
}

// 0x29317(a, x, y): 1 when a step was made
inline int walk_to(State &s, int a, int x, int y)
{
    U6ObjList::Mem &m = *s.m;
    int avoid = s.f17ab == 0 ? 1 : 0;
    int dx = s16(x - m.X(a)), dy = s16(y - m.Y(a));
    if((dx == 0 && dy == 0) || wt_of(s, a) == 0xE)
    {
        sub_mpts(s, 5, a);
        return 0;                                        // (ds:17B2 left as it was)
    }
    int h = dx == 0 ? (s.cb->random(1, 0) ? 2 : 6) : (dx < 0 ? 6 : 2);
    int v = dy == 0 ? (s.cb->random(1, 0) ? 0 : 4) : (dy < 0 ? 0 : 4);
    s.f17b2 = 0;
    int adx = s16(abs_cwd(dx)), ady = s16(abs_cwd(dy));
    bool vert;
    if(adx < 4 && ady < 4)
        vert = adx < ady ? true : adx == ady ? s.cb->random(1, 0) != 0 : false;
    else
        vert = s16(s.cb->random((adx + ady) & 0xFFFF, 1)) > adx;
    int first = vert ? v : h, second = vert ? h : v;
    int ret = 1;
    if(!step(s, a, first, avoid) && !diag(s, a, h, v) && !step(s, a, second, avoid)
       && !(s.cb->random(1, 0) == 0 && step(s, a, second ^ 4, 1)))   // 0x294B9 / 0x2950C: random 0 -> the reverse
    {
        walk_cost(s, a);
        ret = 0;
    }
    s.f17b2 = 1;
    return ret;
}

// 0x183B2(mode)
inline void gather(State &s, int mode)
{
    U6ObjList::Mem &m = *s.m;
    for(int i = 0; i < s.n; i++)
        if((m.objw[rost(s, i)] & 0x3FF) == 0x1AF)
            s.cb->dismount(rost(s, i));
    s.cb->update();
    if(mode != 0)
    {
        for(int round = 0; round < 0x1E; round++)
        {
            bool all = true;
            for(int i = 0; i < s.n; i++)
            {
                int si = rost(s, i);
                if(m.astat[si] & 4)
                    m.objw[si] = (s.base_obj[2 * si] | (s.base_obj[2 * si + 1] << 8)) & 0xFFFF;
                m.astat[si] &= 0xF9;
                if(level(s, si) == (s.cz & 0xFFFF) && (m.astat[si] & 0x16) == 0 && (s.move_flags[si] & 0x10) == 0)
                {
                    if(m.X(si) == (s.cx & 0xFFFF) && m.Y(si) == (s.cy & 0xFFFF))
                    {
                        if(mode != 0) s.cb->render();
                        m.dat06e6 = 0;
                        reloc_untested(s, si, 0xF, s.cy, s.cx);
                        m.dat06e6 = 1;
                        if(mode == 1) { s.d2a48 = 1; s.cb->render(); }
                    }
                    else
                    {
                        s.in_walk = true;
                        int w = walk_to(s, si, s.cx, s.cy);
                        s.in_walk = false;
                        if(w)
                            all = false;
                        else if(s16(cheb(s, si, s.cx, s.cy)) < 2)
                        {
                            s.in_force = true;
                            reloc_untested(s, si, s.cz, s.cy, s.cx);
                            s.in_force = false;
                        }
                        else
                        {
                            int d = s.cb->random(3, 0) << 1;   // 0x1851C before 0x18528's 0x29046
                            s.in_walk = true;
                            step(s, si, d, 1);
                            s.in_walk = false;
                        }
                    }
                }
                s.mpts[si] = s.dex[si];
            }
            if(mode != 0) s.cb->render();
            if(all)
                break;
        }
    }
    m.dat06e6 = 0;
    for(int i = 0; i < s.n; i++)
        if(level(s, rost(s, i)) != 0xF)
            reloc_untested(s, rost(s, i), 0xF, s.cy, s.cx);
    m.dat06e6 = 1;
}

// ---- plan 107c-2: the formation 0x26F03(leader, teleport) on the model (U6Formation.h's search with this Env)
struct FormEnv : public U6Formation::Env
{
    State *s;
    std::vector<int> recs;          // the formation members' records (members[0] is the leader)
    int saved;                      // the member's movement points saved after the eligibility tests
    int last_danger;
    bool elig[2][256];              // the eligibility answers per pass and member
    // plan 109i-42 §68: the original's roster cursor [bp-0x26] and each visited member's roster slot (its 5-point
    // deduction re-reads roster[slot], 0x271F7)
    int leader_rec, cur;
    std::vector<int> at;
    void lead(int slot)
    {
        // roster[cur] is the leader: 0x26FBE writes it to ds:EBD5[slot], 0x2701B passes over it (slot unchanged)
        while(cur < s->n && s->roster[cur] == leader_rec)
            { if(slot < 18) s->ebd5[slot] = leader_rec & 0xFF; cur++; }
    }
    void pass_begin(int) { cur = 0; }
    bool skip(int member, int slot)
    {
        lead(slot);
        return cur >= s->n || s->roster[cur] != recs[member];   // died, or the compaction moved it onto a passed slot
    }
    void visit(int member, int slot)
    {
        if(slot < 18) s->ebd5[slot] = recs[member] & 0xFF;     // 0x26FBE
        at[member] = cur++;
    }
    void pass_done(int, int slot) { lead(slot); }
    bool can_move_to(int member, int16_t x, int16_t y)
    {
        int ok = s->cb->can_move(recs[member], x & 0xFFFF, y & 0xFFFF) & 0xFFFF;
        last_danger = s->cb->danger();
        return ok != 0;
    }
    bool is_damaging(int16_t, int16_t) { return last_danger != 0; }   // ds:17A9 of the probe just before (0x2714A)
    bool same_actor(int a, int b) { return recs[a] == recs[b]; }     // plan 109 §373: a member twice in the roster
    bool apply_move(int member, int dir, int16_t nx, int16_t ny)
    {
        U6ObjList::Mem &m = *s->m;
        int a = recs[member];
        // 0x271DD (result not looked at): plan 109 §494 - a refused relocation leaves the member where it was (codex)
        const size_t nref = s->refused.size();
        reloc_untested(*s, a, s->cz, ny & 0xFFFF, nx & 0xFFFF);
        const bool refused = s->refused.size() != nref;
        // a wrapped square: the port's search keeps raw ones; a member the relocation's hazard killed is on level 0xF
        // (0x1AFFA - its coordinates masked), as plan 109i-42 §68
        bool dead = (m.astat[a] & 0x10) && m.Z(a) == 0xF;
        if(!dead && !refused && (m.X(a) != (nx & 0xFFFF) || m.Y(a) != (ny & 0xFFFF))) s->undefined = true;
        s->f17a3 = 1;                                    // 0x271E2
        s->cb->face(a, dir);                             // 0x271ED
        return true;
    }
    void refresh(int member, U6Formation::Member &fm)
    {
        U6ObjList::Mem &m = *s->m;
        int a = recs[member];
        fm.x = (int16_t)m.X(a); fm.y = (int16_t)m.Y(a);
        fm.obj_n = (uint16_t)(m.objw[a] & 0x3FF); fm.frame_n = (uint8_t)(m.objw[a] >> 10);
    }
    void member_done(int member, int)
    {
        int a = recs[member];
        s->mpts[a] = saved & 0xFF;                       // 0x271F0
        // 0x271F7..0x27206: roster[slot] read again - after a death's compaction the next member (or the copied tail,
        // 0x2C4F1) takes the deduction (plan 109i-42 §68)
        int k = at[member];
        sub_mpts(*s, 5, (k >= 0 && k < 256) ? s->roster[k] : 0);
    }
    bool aborted() { return s->cb->formation_aborted(); }
    bool eligible(int member, int pass, const U6Formation::Member &)
    {
        U6ObjList::Mem &m = *s->m;
        int a = recs[member];
        bool ok = true;
        // [U6 orig] 26F03:50-52: the level, WT 1, 0x26D19 == 0 (a corpser-held member's escape roll / hit), status & 0x16,
        // movement flags & 0x10 - in this order
        if(level(*s, a) != (s->cz & 0xFFFF) || wt_of(*s, a) != 1)
            ok = false;
        else
        {
            if(s->move_flags[a] & 0x10)
            {
                int r = s->cb->corpser(a);
                if(r < 0) { s->undefined = true; ok = false; }   // (other formation callers: not translated)
                else if(r != 0) ok = false;
            }
            if(ok && (m.astat[a] & 0x16)) ok = false;
            if(ok && (s->move_flags[a] & 0x10)) ok = false;
        }
        if(ok)
            saved = s->mpts[a];
        if(member < 256) elig[pass & 1][member] = ok;
        return ok;
    }
};

// 0x26DC6(x, y, slot): the member lst[slot] on (x, y) against the participants before it, on the records as they are
inline int contact_past(State &s, const uint8_t *lst, int slot, int16_t x, int16_t y)
{
    U6ObjList::Mem &m = *s.m;
    const bool self_not_mouse = (m.objw[lst[slot]] & 0x3FF) != U6Formation::OBJ_MOUSE;
    int res = 0;
    for(int q = 0; q < slot; q++)
    {
        const int w = m.objw[lst[q]], t = w & 0x3FF;
        const bool m_not_mouse = t != U6Formation::OBJ_MOUSE;
        const int16_t ddx = (int16_t)(m.X(lst[q]) - x), ddy = (int16_t)(m.Y(lst[q]) - y);
        if(ddx == 0 && ddy == 0 && m_not_mouse && self_not_mouse)
            return 0;
        if(ddx > -2 && ddx < 2 && ddy > -2 && ddy < 2)
            res = 1;
        if(t == U6Formation::OBJ_HORSE_WITH_RIDER)
        {
            const int hx = U6Formation::DIR_DX[(w >> 10) & 6], hy = U6Formation::DIR_DY[(w >> 10) & 6];
            if(ddx == hx && ddy == hy && m_not_mouse && self_not_mouse)
                return 0;
            if(ddx - hx > -2 && ddx - hx < 2 && ddy - hy > -2 && ddy - hy < 2)
                res = 1;
        }
    }
    return res;
}

// [U6 orig] plan 113k: 0x26F03 with more than 16 in the party - the roster, the squares, the words and the participant list are
// read afresh everywhere, as the original does (the snapshot below holds for a roster that no record's word lies in)
inline void formation_past(State &s, int leader, int teleport, int dir4)
{
    U6ObjList::Mem &m = *s.m;
    uint8_t lst[260];                                    // ds:EBD5.. (what lies behind its 16 cells is made again every turn)
    const int16_t lx = (int16_t)m.X(leader), ly = (int16_t)m.Y(leader);
    const int ddx = U6Formation::DIR_DX[dir4 & 6], ddy = U6Formation::DIR_DY[dir4 & 6];
    lst[0] = leader & 0xFF;
    for(int pass = 0; pass < 2; pass++)
    {
        int slot = 1;
        for(int i = 0; i < s.n; i++)
        {
            const int a = rost(s, i);
            lst[slot] = a & 0xFF;
            if(slot < 18) s.ebd5[slot] = lst[slot];
            const int16_t tx = (int16_t)(lx - ddx * U6Formation::form_back(slot) - ddy * U6Formation::form_side(slot));
            const int16_t ty = (int16_t)(ly + ddx * U6Formation::form_side(slot) - ddy * U6Formation::form_back(slot));
            if(a == leader || level(s, a) != (s.cz & 0xFFFF) || wt_of(s, a) != 1)
                continue;
            if(s.move_flags[a] & 0x10)
            {
                const int r = s.cb->corpser(a);
                if(r < 0) { s.undefined = true; return; }
                if(s.cb->formation_aborted()) return;
                if(r != 0) continue;
            }
            if((m.astat[a] & 0x16) || (s.move_flags[a] & 0x10))
                continue;
            const int saved = s.mpts[a];
            const int16_t x = (int16_t)m.X(a), y = (int16_t)m.Y(a);
            const int at = contact_past(s, lst, slot, x, y);
            const int32_t dot = (int32_t)(tx - x) * ddx + (int32_t)(ty - y) * ddy;
            if(at == 0 || (pass == 1 && ((teleport && (tx != x || ty != y)) || (!teleport && dot > 0))))
            {
                int best = -1, best_score = 0;
                for(int d = 0; d < 8; d++)
                {
                    const int16_t nx = (int16_t)(x + U6Formation::DIR_DX[d]), ny = (int16_t)(y + U6Formation::DIR_DY[d]);
                    if(!(s.cb->can_move(a, nx & 0xFFFF, ny & 0xFFFF) & 0xFFFF))
                        continue;
                    int score = 0x100;
                    if(s.cb->danger())
                    {
                        if(at != 0) continue;
                        score = 0x80;
                    }
                    if(contact_past(s, lst, slot, nx, ny) != 0) score += 0x100;
                    else if(at != 0) score = 0;
                    score -= abs(nx - tx) + abs(ny - ty);
                    if(score > best_score) { best = d; best_score = score; }
                }
                if(best >= 0)
                {
                    reloc_untested(s, a, s.cz, (y + U6Formation::DIR_DY[best]) & 0xFFFF, (x + U6Formation::DIR_DX[best]) & 0xFFFF);
                    s.f17a3 = 1;
                    s.cb->face(a, best);
                    if(s.cb->formation_aborted()) return;
                }
            }
            s.mpts[a] = saved & 0xFF;
            sub_mpts(s, 5, rost(s, i));
            slot++;
        }
    }
}

// 0x26F03(leader, teleport)
inline void formation(State &s, int leader, int teleport)
{
    U6ObjList::Mem &m = *s.m;
    if((s.d2c54 & 0xFF) == (s.n & 0xFF))
        return;                                          // 0x26F0B: aboard
    int t = m.objw[leader] & 0x3FF;
    int dir4 = ((t >= 0x178 && t <= 0x19A) || t == 0x16B) ? ((m.objw[leader] >> 11) & 6) : (s.move_flags[leader] & 6);
    FormEnv env;
    env.s = &s; env.saved = 0; env.last_danger = 0; env.leader_rec = leader; env.cur = 0;
    s.ebd5[0] = leader & 0xFF;                           // 0x26F1A
    if(s.n > 16) { formation_past(s, leader, teleport, dir4); s.formed = true; return; }
    std::vector<U6Formation::Member> members;
    U6Formation::Member lm = { (int16_t)m.X(leader), (int16_t)m.Y(leader), (uint16_t)t, (uint8_t)(m.objw[leader] >> 10), true };
    members.push_back(lm); env.recs.push_back(leader);
    for(int i = 0; i < s.n; i++)
    {
        int a = s.roster[i];
        if(a == leader)
            continue;
        U6Formation::Member fm = { (int16_t)m.X(a), (int16_t)m.Y(a), (uint16_t)(m.objw[a] & 0x3FF), (uint8_t)(m.objw[a] >> 10), true };
        members.push_back(fm); env.recs.push_back(a);
    }
    for(int p = 0; p < 2; p++) for(int i = 0; i < 256; i++) env.elig[p][i] = false;
    env.at.assign(members.size(), -1);
    U6Formation::run(members, dir4, teleport != 0, env);
    s.formed = true;
    // [U6 orig] ds:EBD5: written during the passes as the original's cursor visits (FormEnv::visit / lead, §68)
}

// 0x13B62: the party mode - worktypes (the leader 2, every uncharmed follower 1), the selection 0x13AE6(0)
inline void party_mode(State &s)
{
    U6ObjList::Mem &m = *s.m;
    int slot = (s.d2cc3 & 0x80) ? 0 : (s.d2cc3 & 0xFF);
    wt_to(s, s.roster[slot], s.d2cc4 & 0xFF);
    s.d2cc4 = wt_of(s, s.roster[0]);
    wt_to(s, s.roster[0], 2);
    for(int i = 1; i < s.n; i++)
        if(!(m.flags[rost(s, i)] & 4))
            wt_to(s, rost(s, i), 1);                     // (past the 16th the selected member's own number may come again)
    if((s.d2c54 & 0xFF) != 0)
    {
        // [U6 orig] plan 109i-42 §49: 0x13AE6(0) (0x13AEE..0x13B4E) - slot 0 selected, the centre = roster[0]'s record
        // (X / Y & 0x3FF, Z), 0x1838C; its 0340 / 033B writes are the engine's set_actor / not translated
        if(!s.cb->select()) return;
        s.d2c54 = 0;
        s.cx = m.X(s.roster[0]); s.cy = m.Y(s.roster[0]); s.cz = m.Z(s.roster[0]);
        s.cb->update();
    }
    s.d2cc3 = 0xFF;
}

// 0x185BE after its first loop (U6Vehicle::leave made it): 06E6 = 1, 0x13B62, five 0x26F03(roster[2C54], 1), mpts = DEX
inline void formation_after(State &s, int mode)
{
    U6ObjList::Mem &m = *s.m;
    m.dat06e6 = 1;
    party_mode(s);
    if(mode == 1) { s.d2a48 = 1; s.cb->render(); }
    for(int k = 0; k < 5; k++)
    {
        formation(s, rost(s, s.d2c54 & 0xFF), 1);
        if(mode != 0) s.cb->render();
    }
    for(int i = 0; i < s.n; i++)
        s.mpts[rost(s, i)] = s.dex[rost(s, i)];
}

}   // namespace U6Gather

#endif
