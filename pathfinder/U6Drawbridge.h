#ifndef __U6Drawbridge_h__
#define __U6Drawbridge_h__
// [U6 orig] Plan 110d-7: crank 0x339CD, drawbridge 0x335D7 and helpers 0x334E9/0x33561/0x33586.
#include "U6Switch.h"
namespace U6Drawbridge
{
struct Callbacks
{
    virtual ~Callbacks() {}
    virtual int terrain(int z, int y, int x) = 0; // raw 0x18C09, not passability
    virtual void animation(int flag, int tile) { (void)flag; (void)tile; }
    virtual void refresh() {} // 0x12C6C, including the twenty calls BEFORE the bridge changes
    virtual void blacking() {} // 0x18F86
    virtual void message(int ptr) { (void)ptr; }
};
struct State : U6Switch::State
{
    struct Change { char kind; int r; };
    struct Query { int z, y, x; };
    bool complex, relocation_failed;
    unsigned steps;
    std::vector<int> created, deleted, reinserted;
    std::vector<Change> changes;
    std::vector<Query> queries;
    State() : complex(false), relocation_failed(false), steps(0) {}
};
inline int word(int v) { return (int16_t)(uint16_t)v; }
inline bool tick(State &s)
{
    if(++s.steps > 0x10000) { s.undefined = true; return false; } // a full word cycle: do not turn nontermination into success
    return true;
}
inline bool shore(int t) { return t == 0x10 || t == 0x1C || t == 0x20 || t == 0x2C || t == 0xD6; }
inline int first_other(State &s, int z, int y, int x)
{
    State::Query q = { z,y,x }; s.queries.push_back(q);
    int r = s.m->first_at(z,y,x,s.flags2,s.basetile);
    while(r >= 0 && (s.m->objw[r]&0x3FF) == 0x10D) r = s.m->next_at();
    return r == -1 ? 0 : r; // actor zero is also the original's "none" sentinel
}
inline int find(State &s, int z, int y, int x)
{
    State::Query q = { z,y,x }; s.queries.push_back(q);
    return U6Switch::find_at(s,0x10D,z,y,x);
}
inline int make(State &s, int z, int frame, int y, int x)
{
    State::Query at = { z,y,x }; s.queries.push_back(at);
    // 0x33586 writes the x WORD, then ORs the y WORD<<2 into the following WORD. Keep overlapping edge bits.
    unsigned ux = x & 0xFFFF, uy = y & 0xFFFF;
    uint8_t p[3] = { (uint8_t)ux, (uint8_t)((ux>>8)|(uy<<2)), (uint8_t)((z<<4)|(uy>>6)) };
    int r = s.m->create_dispatch(0,frame,0x10D,p,0);
    // [U6 orig] plan 109i-40d2d: an empty pool - 0x335C9 flags[-1] &= 0xDF is ds:A0AA (actor 0xFF's status), the caller
    // gets -1 and goes on (no part made)
    if(r < 0) { s.m->astat[0xFF] &= 0xDF; s.a0aa_clear = true; return -1; }
    s.m->flags[r] &= 0xDF;
    s.created.push_back(r); // every generation, including a temporary frame7 subsequently deleted
    State::Change c = { 'C',r }; s.changes.push_back(c);
    return r;
}
inline void erase(State &s, int r)
{
    if(r < 0) return;                                    // [U6 orig] 0x1AC70..0x1AC74: 0x1AC65(-1) returns at once
    if(s.m->first_child(r) >= 0) s.complex = true;
    size_t e0 = s.m->events.size();
    s.m->del(r);
    for(size_t e = e0; e < s.m->events.size(); ++e)
        if(s.m->events[e].kind == 'D' && !s.m->events[e].recs.empty())
        {
            int d = s.m->events[e].recs[0]; s.deleted.push_back(d);
            State::Change c = { 'D',d }; s.changes.push_back(c);
        }
}
inline void reinsert(State &s, int z, int y, int x)
{
    int r = first_other(s,z,y,x);
    if(r)
    {
        if(s.m->relocate(r,z,s.m->Y(r),s.m->X(r)) < 0) s.relocation_failed = true; // return ignored by original
        s.reinserted.push_back(r);
        State::Change c = { 'R',r }; s.changes.push_back(c);
    }
}
inline int toggle(State &s, int r, int z, Callbacks &cb)
{
    U6ObjList::Mem &m = *s.m;
    if(r < 0 || r >= U6ObjList::N) { s.undefined = true; return 0; }
    int q = m.qty[r] & 0xFF00, frame = m.objw[r] >> 10, x = m.X(r), y = m.Y(r);
    int c = r, sx = x, sy = y;
    if(frame == 3)
    {
        while(c >= 0)
        {
            while(c >= 0)
            {
                if(!tick(s)) return 0;
                if(first_other(s,z,sy,sx)) return 3;
                sx = word(sx+1); c = find(s,z,sy,sx);
            }
            sx = x; sy = word(sy+1); c = find(s,z,sy,sx);
        }
        c = r; sx = x;
        int n = make(s,z,6,word(y-1),word(x-1));
        if(s.undefined) return 0;
        if(n < 0) m.qty_neg = (m.qty_neg&0xFF)|q;          // 0x336C0: ds:4EE3
        else m.qty[n] = (m.qty[n]&0xFF)|q;
        int last = -1;
        while(c >= 0)
        {
            if(!tick(s)) return 0;
            erase(s,c);
            last = make(s,z,7,word(y-1),sx);
            if(s.undefined) return 0;
            sx = word(sx+1); c = find(s,z,y,sx);
        }
        erase(s,last);
        make(s,z,8,word(y-1),word(sx-1));
        if(s.undefined) return 0;
        sx = x; sy = word(y+1); c = find(s,z,sy,sx);
        while(c >= 0)
        {
            while(c >= 0)
            {
                if(!tick(s)) return 0;
                erase(s,c); sx = word(sx+1); c = find(s,z,sy,sx);
            }
            sx = x; sy = word(sy+1); c = find(s,z,sy,sx);
        }
        cb.blacking(); return 1;
    }
    if(frame != 6) return 0;
    int width = 1;
    while(c >= 0)
    {
        if(!tick(s)) return 0;
        width = word(width+1); sx = word(sx+1); c = find(s,z,y,sx);
    }
    sx = word(x+1); sy = word(y+1);
    while(!shore(cb.terrain(z,sy,sx)))
    {
        if(!tick(s)) return 0;
        for(int i = 0; i < word(width-4); ++i)
        {
            if(first_other(s,z,sy,sx)) return 4;
            sx = word(sx+1);
        }
        sx = word(x+1); sy = word(sy+1);
    }
    c = r; sx = x;
    while(c >= 0)
    {
        if(!tick(s)) return 0;
        erase(s,c); sx = word(sx+1); c = find(s,z,y,sx);
    }
    sx = word(x+1); sy = word(y+1);
    while(!shore(cb.terrain(z,sy,sx)))
    {
        if(!tick(s)) return 0;
        int n = make(s,z,3,sy,sx); sx = word(sx+1);
        if(s.undefined) return 0;
        if(n < 0) m.qty_neg = (m.qty_neg&0xFF)|q;          // 0x33859: ds:4EE3
        else m.qty[n] = (m.qty[n]&0xFF)|q;
        for(int i = 0; i < word(width-4); ++i)
        {
            make(s,z,4,sy,sx); sx = word(sx+1);
            if(s.undefined) return 0;
        }
        make(s,z,5,sy,sx);
        if(s.undefined) return 0;
        sx = word(x+1); sy = word(sy+1);
    }
    make(s,z,0,sy,sx); sx = word(sx+1);
    if(s.undefined) return 0;
    reinsert(s,z,sy,word(sx-1));
    for(int i = 0; i < word(width-4); ++i)
    {
        make(s,z,1,sy,sx); sx = word(sx+1);
        if(s.undefined) return 0;
        reinsert(s,z,sy,word(sx-1));
    }
    make(s,z,2,sy,sx);
    if(s.undefined) return 0;
    reinsert(s,z,sy,sx);
    cb.blacking(); return 2;
}
inline int matching(State &s, int crank)
{
    if(crank < 0 || crank >= U6ObjList::N) { s.undefined = true; return -1; }
    int q = s.m->qty[crank] & 0xFF00;
    int r = s.m->area_first(0x3FF,0x3FF,0,0);
    while(r >= 0 && ((s.m->objw[r]&0x3FF) != 0x10D || (s.m->qty[r]&0xFF00) != q))
    {
        if(!tick(s)) return -1;
        r = s.m->area_next();
    }
    return r;
}
inline int use(State &s, int crank, int z, Callbacks &cb)
{
    int r = matching(s,crank);
    if(r == -1) { cb.message(0x2335); return -1; }
    int flag = (s.m->objw[r]>>10) == 3 ? 2 : 1;
    cb.animation(flag,0x3F1); cb.animation(flag,0x3FC);
    for(int i = 0; i < 20; ++i) cb.refresh();
    int result = toggle(s,r,z,cb);
    static const int msgs[] = { 0x2353,0x2370,0x2388,0x239F,0x23BD };
    cb.message(msgs[result]);
    cb.animation(0,0x3F1); cb.animation(0,0x3FC);
    return result;
}
}
#endif
