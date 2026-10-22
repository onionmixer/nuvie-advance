#ifndef __U6ExplosionChain_h__
#define __U6ExplosionChain_h__
// [U6 orig] 0x33271, with 0x334B1 first/next queries supplied by the host.
#include "U6ObjList.h"
namespace U6ExplosionChain {
struct Host {
    virtual ~Host() {}
    virtual uint16_t level()=0;
    virtual bool find(uint16_t type,uint16_t z,uint16_t y,uint16_t x,int &record)=0;
    virtual bool word(int record,uint16_t &value)=0;
    virtual bool ignite(int record)=0; // (word & 0x3FF) + 0x400
    virtual bool explode(int record)=0;
    virtual bool erase(int record)=0;
    virtual bool redraw()=0;
    virtual bool dispatch()=0;
    virtual bool blown_up()=0;
};
inline bool locked(Host &h,int r,bool &result)
{
    if(r==-1) { result=true;return true; }
    uint16_t word=0;
    if(!h.word(r,word)) return false;
    result=((word>>10)&12)==12;
    return true;
}
inline bool run(Host &h,uint16_t cy,uint16_t cx)
{
    const uint16_t doors[4]={300,297,298,299};
    for(uint16_t x=(uint16_t)(cx-2);U6ObjList::Mem::s16(x)<=U6ObjList::Mem::s16(cx+2);++x)
        for(uint16_t y=(uint16_t)(cy-2);U6ObjList::Mem::s16(y)<U6ObjList::Mem::s16(cy+2);++y)
        {
            int r=-1;
            if(!h.find(0xDF,h.level(),y,x,r)) return false;
            if(r>=0 && (!h.ignite(r) || !h.redraw() || !h.dispatch() || !h.explode(r))) return false;
            if(!h.find(doors[0],h.level(),y,x,r)) return false;
            for(int i=1;i<4;++i) {
                bool skip=false;
                if(!locked(h,r,skip)) return false;
                if(skip && !h.find(doors[i],h.level(),y,x,r)) return false;
            }
            if(r>=0) {
                bool skip=false;
                if(!locked(h,r,skip)) return false;
                if(!skip && (!h.erase(r) || !h.redraw() || !h.dispatch() || !h.blown_up())) return false;
            }
        }
    return true;
}
}
#endif
