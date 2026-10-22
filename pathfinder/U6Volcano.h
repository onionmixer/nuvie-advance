#ifndef __U6Volcano_h__
#define __U6Volcano_h__
// [U6 orig] 0x13392 turn request / 0x1312A numeric selection consumer.
#include "U6ObjList.h"
namespace U6Volcano {
struct Host {
    virtual ~Host() {}
    virtual int random(uint16_t high,uint16_t low)=0;
    virtual bool quake(uint16_t magnitude,uint16_t count)=0;
    virtual bool erupt(uint16_t z,uint16_t y,uint16_t x)=0;
};
inline void turn(uint16_t &selection,Host &h)
{
    if(h.random(7,0)==0) selection=1;
}
// Production validates positive record indices before entering this core.
inline bool consume(const U6ObjList::Mem &m,uint16_t &selection,Host &h)
{
    if(U6ObjList::Mem::s16(selection)<=1) return true;
    unsigned r=selection;
    uint16_t type=m.objw[r]&0x3FF;
    if(type==0x133) {
        if(!h.quake(2,10)) return false;
    } else if(type==0xAB) {
        if(h.random(1,0)==0) {
            // Re-read selection after RNG, just as the three coordinate loads do.
            r=selection;
            if(!h.erupt(m.Z(r),m.Y(r),m.X(r))) return false;
        } else if(!h.quake(2,10)) return false;
    }
    selection=0; // also clears a new value written by a successful callback
    return true;
}
}
#endif
