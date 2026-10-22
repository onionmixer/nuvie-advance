#ifndef __U6Flood_h__
#define __U6Flood_h__
/* [U6 orig] plan 109i-25: the sight / light flood 0x18DB1 with its helpers 0x18D4F (enqueue) and 0x18C8B (whether
 * a square lets the flood go on), instruction for instruction over the original's data segment: the caller hands a
 * 64 KB image of DS (every global is read and written where the original keeps it - ds:BDCC, the FIFO 062A / 062B
 * and BBCC / BCCC, the flags 94B5, the light ACAB, the terrain 8E51, the view offsets 05E4 / 05E6, the tables 05EA /
 * 062C / 0634 / 063C read live, so an index past a table reads the bytes after it) and the 64 KB segment the far
 * pointer ds:8C46 (tileflag2) points into. 16-bit wrap and signedness as the machine code (CBW / CWD, jg / jl). */
#include <stdint.h>

namespace U6Flood
{

struct Mem
{
    uint8_t *ds;        // DS:0000..FFFF
    uint8_t *tf2seg;    // the segment of the far pointer ds:8C46 (offset at ds:8C46)
};

inline uint16_t rw(const Mem &m, uint16_t o) { return (uint16_t)(m.ds[o] | (m.ds[(uint16_t)(o + 1)] << 8)); }
inline void ww(Mem &m, uint16_t o, uint16_t v) { m.ds[o] = (uint8_t)v; m.ds[(uint16_t)(o + 1)] = (uint8_t)(v >> 8); }
inline uint16_t abs16(uint16_t v) { uint16_t s = (v & 0x8000) ? 0xFFFF : 0; return (uint16_t)((v ^ s) - s); }   // CWD / XOR / SUB

// 0x18C8B(y = [bp+6], x = [bp+8]): the square at ds:BDCC (not the arguments); the arguments only for the window rule
inline int can_expand(Mem &m, uint16_t y, uint16_t x)
{
    uint16_t bdcc = rw(m, 0xBDCC);
    uint8_t t = m.ds[(uint16_t)(bdcc - 0x71AF)];         // ds:8E51 terrain
    uint8_t f = m.ds[(uint16_t)(bdcc - 0x6B4B)];         // ds:94B5 flags
    if(f & 0x20)
        return 0;                                        // 0x18CA4 -> 0x18D12
    uint8_t tf = m.tf2seg[(uint16_t)(rw(m, 0x8C46) + t)];
    if((tf & 8) || (f & 0x10))
    {
        uint16_t cx = (uint16_t)(rw(m, 0x5E4) + 5), cy = (uint16_t)(rw(m, 0x5E6) + 5);
        if(cx == x && (int16_t)abs16((uint16_t)(cy - y)) < 2)
            return 1;
        if(cy == y && (int16_t)abs16((uint16_t)(cx - x)) < 2)
            return 1;
        return 0;
    }
    if(!(f & 4) && (tf & 4))
        return 0;
    return 1;
}

// 0x18D4F(y = [bp+6], x = [bp+8])
inline void enqueue(Mem &m, uint16_t y, uint16_t x)
{
    if((int16_t)x < 0 || (int16_t)x >= 0x28 || (int16_t)y < 0 || (int16_t)y >= 0x28)
        return;
    uint8_t head = m.ds[0x62A];
    m.ds[(uint16_t)(0xBBCC + head)] = (uint8_t)x;
    m.ds[(uint16_t)(0xBCCC + head)] = (uint8_t)y;
    m.ds[0x62A] = (uint8_t)(head + 1);
    if(m.ds[0x62A] == m.ds[0x62B])
        { m.ds[0x62A] = (uint8_t)(m.ds[0x62A] - 1); return; }   // full: the coordinates stay written, no 0x40
    m.ds[(uint16_t)((uint16_t)(y * 0x28) + x - 0x6B4B)] |= 0x40;
}

// 0x18DB1(mode = [bp+6], r = [bp+8], y0 = [bp+0xA], x0 = [bp+0xC])
inline void flood(Mem &m, uint16_t mode, uint16_t r, uint16_t y0, uint16_t x0)
{
    uint16_t a = (uint16_t)(y0 << 3);
    ww(m, 0xBDCC, a);
    a = (uint16_t)(a << 2);
    ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + a));
    ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + x0));
    if(can_expand(m, y0, x0))
        enqueue(m, y0, x0);
    else
    {
        ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + 1));
        if(can_expand(m, y0, (uint16_t)(x0 + 1)))
            enqueue(m, y0, (uint16_t)(x0 + 1));
        ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + 0x27));
        if(can_expand(m, (uint16_t)(y0 + 1), x0))
            enqueue(m, (uint16_t)(y0 + 1), x0);
    }
    while(m.ds[0x62A] != m.ds[0x62B])
    {
        uint8_t tail = m.ds[0x62B];
        uint16_t si = m.ds[(uint16_t)(0xBBCC + tail)];
        uint16_t di = m.ds[(uint16_t)(0xBCCC + tail)];
        m.ds[0x62B] = (uint8_t)(tail + 1);
        a = (uint16_t)(di << 3);
        ww(m, 0xBDCC, a);
        a = (uint16_t)(a << 2);
        ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + a));
        ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + si));
        uint16_t bx = (uint16_t)((uint16_t)(abs16((uint16_t)(si - x0)) << 3) + abs16((uint16_t)(di - y0)));
        uint16_t d = (uint16_t)(int16_t)(int8_t)m.ds[(uint16_t)(bx + 0x5EA)];         // CBW
        int16_t v = (int16_t)(uint16_t)((uint16_t)(4 - d) + r);
        if(v < 0) v = 0;
        else if(v > 4) v = 4;
        uint16_t bdcc = rw(m, 0xBDCC);
        m.ds[(uint16_t)(bdcc - 0x5355)] = (uint8_t)(m.ds[(uint16_t)(bdcc - 0x5355)] + (uint8_t)v);   // ds:ACAB light
        if(mode != 0)
            m.ds[(uint16_t)(bdcc - 0x6B4B)] |= 0x80;
        if(!can_expand(m, di, si))
            continue;
        for(int k = 0; k < 8; k++)
        {
            si = (uint16_t)(si + (int16_t)(int8_t)m.ds[(uint16_t)(0x62C + k)]);
            di = (uint16_t)(di + (int16_t)(int8_t)m.ds[(uint16_t)(0x634 + k)]);
            ww(m, 0xBDCC, (uint16_t)(rw(m, 0xBDCC) + (int16_t)(int8_t)m.ds[(uint16_t)(0x63C + k)]));
            if(m.ds[(uint16_t)(rw(m, 0xBDCC) - 0x6B4B)] & 0x40)
                continue;
            if(mode == 1)
            {
                int16_t ox = (int16_t)rw(m, 0x5E4), oy = (int16_t)rw(m, 0x5E6);
                if((int16_t)(ox - 1) > (int16_t)si || (int16_t)(ox + 0xB) < (int16_t)si
                   || (int16_t)(oy - 1) > (int16_t)di || (int16_t)(oy + 0xB) < (int16_t)di)
                    continue;
            }
            else if(mode != 2)
            {
                uint16_t b2 = (uint16_t)((uint16_t)(abs16((uint16_t)(si - x0)) << 3) + abs16((uint16_t)(di - y0)));
                int16_t d2 = (int16_t)(int8_t)m.ds[(uint16_t)(b2 + 0x5EA)];
                if(d2 > (int16_t)(uint16_t)(r + 3))
                    continue;
            }
            enqueue(m, di, si);
        }
    }
}

} // namespace U6Flood

#endif /* __U6Flood_h__ */
