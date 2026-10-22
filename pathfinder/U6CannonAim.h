#ifndef __U6CannonAim_h__
#define __U6CannonAim_h__
// [U6 orig] 0x330C5 through 0x3316F: first-record aiming prefix, before the range-5 projectile.
#include <stdint.h>
namespace U6CannonAim {
struct Host {
    virtual ~Host() {}
    virtual bool first(uint16_t z, uint16_t y, uint16_t x, int &record)=0;
};
struct Aim { uint16_t x,y,z,distance; };
// Raw DS 0x1d02: frame is a six-bit word field; later bytes intentionally alias adjacent data.
static const uint8_t direction_x[64] = {
    0,1,0,255,255,0,1,0,16,28,32,44,214,224,36,228,
    36,231,36,234,36,238,36,242,36,247,36,250,36,164,3,0,
    2,144,0,36,1,52,3,68,1,0,0,156,3,8,1,112,
    1,148,3,44,0,100,0,60,3,0,0,96,3,135,37,140,
};
// Raw DS 0x1d06: frame is a six-bit word field; later bytes intentionally alias adjacent data.
static const uint8_t direction_y[64] = {
    255,0,1,0,16,28,32,44,214,224,36,228,36,231,36,234,
    36,238,36,242,36,247,36,250,36,164,3,0,2,144,0,36,
    1,52,3,68,1,0,0,156,3,8,1,112,1,148,3,44,
    0,100,0,60,3,0,0,96,3,135,37,140,37,147,37,152,
};
inline int signed_byte(uint8_t n) { return n<128 ? n : (int)n-256; }
inline bool aim(Host &h, uint16_t word, uint16_t x, uint16_t y, uint16_t z, Aim &out)
{
    unsigned frame=word>>10;
    int dx=signed_byte(direction_x[frame]),dy=signed_byte(direction_y[frame]);
    uint16_t step=1;
    for(;step<6;++step) {
        int r=-1;
        if(!h.first(z,(uint16_t)(y+dy*step),(uint16_t)(x+dx*step),r)) return false;
        if(r>=0 && r<0x100) break; // only the FIRST record; actor 0 is included
    }
    out.x=(uint16_t)(x+dx*step);out.y=(uint16_t)(y+dy*step);out.z=z;out.distance=step;
    return true;
}
}
#endif
