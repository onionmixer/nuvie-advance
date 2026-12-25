#ifndef __U6Render_h__
#define __U6Render_h__
// [U6 orig] 0x1CB82: gameplay part of the object render pass (109i-8).
// Nuvie's renderer supplies pixels; this port owns the original queries, words, ambient list and RNG state.
#include <stdint.h>
#include <vector>
#include "U6ObjList.h"

namespace U6Render {

struct List
{
    uint16_t count, type[4], distance[4];
    List() : count(0) { for(int i=0; i<4; ++i) type[i]=distance[i]=0; }
    void clear() { count=0; } // 0x3733E leaves the unused slots alone
    void add(uint16_t d, uint16_t t)
    {
        switch(t)
        {
        case 0x9F: case 0xEA: case 0xEC: case 0xA4: case 0xA5: case 0xC9: case 0x11F:
        case 0x121: case 0x122: case 0x130: case 0x13D: case 0x13F: case 0x133: case 0x188: break;
        default: return;
        }
        int i=0;
        while(i<count && U6ObjList::Mem::s16(distance[i])<=U6ObjList::Mem::s16(d)) ++i;
        if(i>=4) return;
        for(int j=count; j>i; --j) if(j<4) { type[j]=type[j-1]; distance[j]=distance[j-1]; }
        if(count<4) ++count;
        type[i]=t; distance[i]=d;
    }
};

struct State
{
    List list;
    uint16_t selection, musician; // ds:0342 / ds:0654, process lifetime
    uint8_t position, song;       // ds:28BA / ds:28BB, shared with 0x37345
    bool mirror_alt;              // plan 113s S3c-2: 0x1CC9A altered - the y of record X instead of the mirror's
    State() : selection(0), musician(0), position(0), song(0), mirror_alt(false) {}
};

struct Host
{
    virtual ~Host() {}
    virtual int random(uint16_t high, uint16_t low)=0;
};

struct Scan
{
    int musician;
    std::vector<int> writes; // writes belong to this pass, not to an idle actor's body rule
    Scan() : musician(0) {}
};

inline int abs16(int n)
{
    n=U6ObjList::Mem::s16(n);
    return U6ObjList::Mem::s16(n<0 ? -n : n);
}

// Deterministic prefix. The engine validates its binding domain before applying it and calling finish().
inline Scan scan(U6ObjList::Mem &m, State &s, const uint8_t *mf, uint16_t cx, uint16_t cy)
{
    Scan out;
    s.list.clear();
    int r=m.area_first(U6ObjList::Mem::s16(cy+6), U6ObjList::Mem::s16(cx+6),
                       U6ObjList::Mem::s16(cy-5), U6ObjList::Mem::s16(cx-5));
    while(r>=0)
    {
        uint16_t t=m.objw[r]&0x3FF;
        if(s.selection==1 && (t==0x133 || t==0xAB)) s.selection=r;
        if(t==0x188) out.musician=1;
        int dx=abs16(m.X(r)-cx), dy=abs16(m.Y(r)-cy);
        s.list.add((uint16_t)(dx>dy ? dx : dy),t);
        if((!(m.flags[r]&2) || (r<0x100 && (m.astat[r]&0x80)))
           && (r>=0x100 || !(mf[r]&0x10)) && t==0x7B && (m.objw[r]>>10)<2)
        {
            // 0x19FFD starts at actor 1 and compares raw y+1; no map-coordinate wrap.
            m.objw[r]=t+(m.actor_at(m.Y(s.mirror_alt ? m.X(r) : r)+1,m.X(r),0)>=0 ? 0x400 : 0);
            out.writes.push_back(r);
        }
        r=m.area_next();
    }
    if(s.selection==1) s.selection=0; // record 1 does not make the literal sentinel cease to be 1
    return out;
}

inline void finish(State &s, const Scan &out, Host &host)
{
    if(out.musician && !s.musician)
    {
        s.position=0;
        s.song=(uint8_t)host.random(1,0);
    }
    s.musician=out.musician;
}

inline Scan render(U6ObjList::Mem &m, State &s, const uint8_t *mf, uint16_t cx, uint16_t cy, Host &host)
{
    Scan out=scan(m,s,mf,cx,cy);
    finish(s,out,host);
    return out;
}

} // namespace U6Render
#endif
