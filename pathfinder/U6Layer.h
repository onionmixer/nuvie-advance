#ifndef __U6Layer_h__
#define __U6Layer_h__
/* [U6 orig] plan 109i-26: the view's layer queue - 0x1C93C (put one tile word on a square of the 11x11 view) and
 * 0x1CAAA (a sprite: its square, then left / up / diagonal for the double-width / double-height tiles) - instruction
 * for instruction over the original's data segment: the 64 KB DS image holds D7F5 (11x11 terrain words), E567 (121
 * list heads), E5E0 (free head at slot 0, then the next byte of every node), D5DC (the node words) and 2C5D
 * (infravision); the far tables come through ds:6824 (basetile), ds:B3EF (tileflag3: the loader 0x11342 reads B3EB,
 * 8C46, B417, B3EF in turn) and ds:8C46 (tileflag2), each read from the segment its far pointer names. 16-bit wrap
 * and signed compares as the machine code; a word read crossing a segment's offset FFFF is outside the supported
 * domain (8086 wraps it, 286+ faults, Unicorn reads on linearly - the original never places these tables there). */
#include <stdint.h>

namespace U6Layer
{

struct Mem
{
    uint8_t *ds;                    // DS:0000..FFFF
    uint8_t *(*seg)(void *, uint16_t); void *ctx;   // a 64 KB segment by its paragraph
};

inline uint16_t rw(const uint8_t *p, uint16_t o) { return (uint16_t)(p[o] | (p[(uint16_t)(o + 1)] << 8)); }
inline void ww(uint8_t *p, uint16_t o, uint16_t v) { p[o] = (uint8_t)v; p[(uint16_t)(o + 1)] = (uint8_t)(v >> 8); }
inline uint8_t far_b(Mem &m, uint16_t ptr, uint16_t add) { return m.seg(m.ctx, rw(m.ds, (uint16_t)(ptr + 2)))[(uint16_t)(rw(m.ds, ptr) + add)]; }
inline uint16_t far_w(Mem &m, uint16_t ptr, uint16_t add)
{
    uint8_t *s = m.seg(m.ctx, rw(m.ds, (uint16_t)(ptr + 2)));
    return rw(s, (uint16_t)(rw(m.ds, ptr) + add));
}

// 0x1C93C(mode = [bp+6], row = [bp+8], col = [bp+0xA], word = [bp+0xC])
inline void insert(Mem &m, uint16_t mode, uint16_t row, uint16_t col, uint16_t word)
{
    uint8_t *ds = m.ds;
    uint16_t di = (uint16_t)(word & 0x7FF);
    if(far_w(m, 0x6824, 0x29E) == di)                   // basetile[0x14F]
        return;
    uint16_t cell = (uint16_t)((uint16_t)(row * 0x16) + (uint16_t)(col << 1) + 0xD7F5);
    uint16_t v = rw(ds, cell);
    if(v == 0xFF)
        return;
    if(v == 0x1BC)
    {
        if(ds[0x2C5D] == 0)
            return;
        if(!(far_b(m, 0xB3EF, di) & 1))
            return;
    }
    if(far_b(m, 0xB3EF, di) & 0x20)
        { ww(ds, cell, word); return; }
    uint16_t n = ds[0xE5E0];
    if(n == 0)
        return;
    ds[0xE5E0] = ds[(uint16_t)(n + 0xE5E0)];
    ww(ds, (uint16_t)((uint16_t)(n << 1) + 0xD5DC), word);
    uint16_t si = (uint16_t)((uint16_t)(row * 0xB) + col + 0xE567);
    if((far_b(m, 0x8C46, di) & 0x10) || mode == 2)
    {
        if(mode & 1)
        {
            if(ds[0x2C5D] != 0 && mode == 3)
            {
                uint16_t keep = si;
                while(ds[si] != 0)
                {
                    uint16_t k = ds[si];
                    uint16_t t = (uint16_t)(rw(ds, (uint16_t)((uint16_t)(k << 1) + 0xD5DC)) & 0x7FF);
                    if(!(far_b(m, 0xB3EF, t) & 1))
                        { keep = (uint16_t)(k + 0xE5E0); break; }
                    si = (uint16_t)(k + 0xE5E0);
                }
                si = keep;
            }
            else
                while(ds[si] != 0)
                    si = (uint16_t)(ds[si] + 0xE5E0);
        }
        else
            while(ds[si] != 0)
            {
                uint16_t k = ds[si];
                uint16_t t = (uint16_t)(rw(ds, (uint16_t)((uint16_t)(k << 1) + 0xD5DC)) & 0x7FF);
                if(far_b(m, 0x8C46, t) & 0x10)
                    break;
                si = (uint16_t)(k + 0xE5E0);
            }
    }
    ds[(uint16_t)(n + 0xE5E0)] = ds[si];
    ds[si] = (uint8_t)n;
}

// 0x1CAAA(row = [bp+6], col = [bp+8], attr = [bp+0xA], tile = [bp+0xC])
inline void sprite(Mem &m, uint16_t row, uint16_t col, uint16_t attr, uint16_t tile)
{
    uint16_t w = (uint16_t)(tile + attr);
    if((int16_t)col < 0xB && (int16_t)row < 0xB)
        insert(m, 0, row, col, w);
    uint16_t f = far_b(m, 0x8C46, tile);
    if(f & 0x80)
    {
        if(col != 0 && (int16_t)row < 0xB)
            insert(m, 1, row, (uint16_t)(col - 1), (uint16_t)(w - 1));
        if(f & 0x40)
        {
            if((int16_t)col < 0xB && row != 0)
                insert(m, 1, (uint16_t)(row - 1), col, (uint16_t)(w - 2));
            if(col != 0 && row != 0)
                insert(m, 1, (uint16_t)(row - 1), (uint16_t)(col - 1), (uint16_t)(w - 3));
        }
    }
    else if((int16_t)col < 0xB && row != 0 && (f & 0x40))
        insert(m, 1, (uint16_t)(row - 1), col, (uint16_t)(w - 1));
}

} // namespace U6Layer

#endif /* __U6Layer_h__ */
