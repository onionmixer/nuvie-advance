#ifndef __U6SilverHorn_h__
#define __U6SilverHorn_h__
// [U6 orig] 0x3525F: a map-object probe, three perimeter searches, eggs/embryos and immediate 0x366B0 hatches.
#include <stdint.h>
namespace U6SilverHorn
{
enum Result { ABORTED = -1, NOT_NOW, NONE, GENERATED };
struct Host
{
    virtual ~Host() {}
    virtual int actor_word(int actor) = 0;
    virtual int random(int a, int b) = 0;
    virtual int create_map(int quantity, int type, const uint8_t position[3]) = 0;
    virtual int create_in(int parent, int quantity, int flags, int type) = 0;
    virtual bool can_move(int y, int x, int probe) = 0;
    virtual void hatch(int egg) = 0;
    virtual void destroy(int id) = 0;
    virtual void message(int ptr) = 0;
    virtual bool prepare() { return true; } // engine support boundary, before the first allocation
    virtual bool ok() { return true; }
};
inline int word(int n) { return (int16_t)(uint16_t)n; }
inline void candidate(int cx, int cy, int direction, int offset, int &x, int &y)
{
    x = word(cx-6); y = word(cy+offset-6);
    if(direction == 1) { x = word(cx+offset-6); y = word(cy-7); }
    else if(direction == 2) x = word(cx+7);
    else if(direction == 3) { x = word(cx+offset-6); y = word(cy+6); }
}
inline int make(Host &h, int quantity, int type, int z, int y, int x)
{
    // The original ORs y<<2 into the WORD following the x WORD, rather than masking each coordinate first.
    unsigned ux = x & 0xFFFF, uy = y & 0xFFFF;
    uint8_t p[3] = { (uint8_t)ux, (uint8_t)((ux>>8)|(uy<<2)), (uint8_t)((z<<4)|(uy>>6)) };
    return h.create_map(quantity,type,p);
}
struct Probe
{
    Host &host; int id;
    Probe(Host &h, int r) : host(h), id(r) {}
    ~Probe() { if(id >= 0) host.destroy(id); }
    void finish() { if(id >= 0) { host.destroy(id); id = -1; } }
};
inline int use(Host &h, int cx, int cy, int z)
{
    for(int a = 0xE0; a < 0x100; ++a)
        if((h.actor_word(a)&0x3FF) == 0x19D)
        {
            h.message(0x27A4); return NOT_NOW;
        }
    if(!h.ok() || !h.prepare()) return ABORTED;
    int r = make(h,1,0x19D,z,0,0);
    if(r < 0) return ABORTED; // original invalid record is outside the engine's supported input
    Probe probe(h,r);
    if(!h.ok()) return ABORTED;
    int generated = 0;
    static const int dx[6] = { 0,-1,0,-1,1,0 }, dy[6] = { 0,0,1,1,0,-1 };
    for(int i = 0; i < 3; ++i)
        for(int attempt = 0; attempt < 8; ++attempt)
        {
            int direction = h.random(3,0);
            int offset = h.random(10,0), x, y;
            candidate(cx,cy,direction,offset,x,y);
            bool fits = true;
            for(int k = 0; k < 6; ++k)
            {
                if(!h.can_move(word(y+dy[k]),word(x+dx[k]),r)) { fits = false; break; }
                if(!h.ok()) return ABORTED;
            }
            if(!h.ok()) return ABORTED;
            if(!fits) continue;
            int egg = make(h,0x464,0x14F,z,y,x);
            if(egg < 0 || !h.ok()) return ABORTED;
            int length = h.random(8,4);
            if(h.create_in(egg,length|0x800,8,0x19D) < 0 || !h.ok()) return ABORTED;
            h.hatch(egg);
            if(!h.ok()) return ABORTED;
            ++generated; // successful candidate, even when Armageddon or exhausted actor slots stop the hatch
            break;
        }
    probe.finish();
    if(!h.ok()) return ABORTED;
    h.message(generated ? 0x27C1 : 0x27AF);
    return generated ? GENERATED : NONE;
}
}
#endif
