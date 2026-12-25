#ifndef __U6View_h__
#define __U6View_h__
/* [U6 orig] plan 109i-27: the whole object render pass 0x1CB82 - the gameplay part of U6Render (selection, musician,
 * nearest-four list, the 0x7B frame) and the view part: the layer queue reset (E5E0 free chain, E567 heads), every
 * shown record's sprite through 0x1CAAA (U6Layer), the lens squares 0x18A / 0x18C, the wall pass (a wall square
 * whose east or south neighbour is not lit gives its list back to the free chain) and the light tiles 0x1BC + L.
 * Records, the window iterator and actor_at come from the shadow model (U6ObjList::Mem, the authority for object
 * bytes); the view arrays live in a 64 KB image of DS (U6Layer::Mem, the authority for view bytes). The model's cell
 * index is written into the image at D8E7 for the pass and every view write that lands there (D7F5 + 242 = D8E7:
 * a lens tile at row 10, column 11) goes straight back to the model, as the original iterator would read it.
 * Not connected to the engine (plan 109i-27). */
#include <stdint.h>
#include "U6ObjList.h"
#include "U6Render.h"
#include "U6Layer.h"
#include "U6Flood.h"

namespace U6View
{

inline void cache_out(U6ObjList::Mem &m, uint8_t *ds)
{
    for(int i = 0; i < 1600; i++)
        U6Layer::ww(ds, (uint16_t)(0xD8E7 + 2 * i), (uint16_t)m.cache[i]);
}
inline void cache_in(U6ObjList::Mem &m, const uint8_t *ds)
{
    for(int i = 0; i < 1600; i++)
        m.cache[i] = U6ObjList::Mem::s16(U6Layer::rw(ds, (uint16_t)(0xD8E7 + 2 * i)));
}

// a view write can land in the model's cell index (D8E7) only for a square past row / column 10 (plan 109i-29a: the
// other writes - E5E0, D5DC, E567 heads and D7F5 inside the 11x11 or before it - never reach it)
inline bool may_alias(uint16_t row, uint16_t col) { return (int16_t)row > 10 || (int16_t)col > 10; }
inline void sprite(U6ObjList::Mem &m, U6Layer::Mem &v, uint16_t row, uint16_t col, uint16_t attr, uint16_t tile)
{
    U6Layer::sprite(v, row, col, attr, tile);
    if(may_alias(row, col)) cache_in(m, v.ds);
}
inline void insert(U6ObjList::Mem &m, U6Layer::Mem &v, uint16_t mode, uint16_t row, uint16_t col, uint16_t word)
{
    U6Layer::insert(v, mode, row, col, word);
    if(may_alias(row, col)) cache_in(m, v.ds);
}

// 0x1CB82: cx / cy = ds:2C56 / ds:2C58 (the view image keeps the same words)
// finish: the final RNG step (0x3B8F9) - a caller that commits the 0x7B words first passes false and runs
// U6Render::finish itself afterwards (plan 109i-29a)
inline U6Render::Scan render(U6ObjList::Mem &m, U6Render::State &s, const uint8_t *mf, U6Render::Host &host, U6Layer::Mem &v,
                             bool finish = true)
{
    uint8_t *ds = v.ds;
    uint16_t cx = U6Layer::rw(ds, 0x2C56), cy = U6Layer::rw(ds, 0x2C58);
    U6Render::Scan out;
    s.list.clear();                                                  // 0x3733E
    for(int i = 0; i < 0x100; i++)
        ds[(uint16_t)(0xE5E0 + i)] = (uint8_t)(i + 1);
    for(int i = 0; i < 121; i++)
        ds[(uint16_t)(0xE567 + i)] = 0;
    cache_out(m, ds);
    int r = m.area_first(U6ObjList::Mem::s16(cy + 6), U6ObjList::Mem::s16(cx + 6),
                         U6ObjList::Mem::s16(cy - 5), U6ObjList::Mem::s16(cx - 5));
    while(r >= 0)
    {
        uint16_t t = m.objw[r] & 0x3FF;
        if(s.selection == 1 && (t == 0x133 || t == 0xAB)) s.selection = (uint16_t)r;
        if(t == 0x188) out.musician = 1;
        int dx = U6Render::abs16(m.X(r) - cx), dy = U6Render::abs16(m.Y(r) - cy);
        s.list.add((uint16_t)(dx > dy ? dx : dy), t);                 // 0x2AFFB / 0x3725B
        bool shown = !(m.flags[r] & 2) || (r < 0x100 && (m.astat[r] & 0x80));
        if(shown && (r >= 0x100 || !(mf[r] & 0x10)))
        {
            if(t == 0x7B && (m.objw[r] >> 10) < 2)
            {
                m.objw[r] = t + (m.actor_at(m.Y(s.mirror_alt ? m.X(r) : r) + 1, m.X(r), 0) >= 0 ? 0x400 : 0);
                out.writes.push_back(r);
            }
            uint16_t tile = (uint16_t)(U6Layer::far_w(v, 0x6824, (uint16_t)((m.objw[r] & 0x3FF) << 1)) + (m.objw[r] >> 10));
            uint16_t attr = 0;
            if((m.flags[r] & 2) && (int16_t)t < 0x1AA) attr = 0x800;
            if(r < 0x100)
            {
                if(m.astat[r] & 1) attr = 0x1000;
                if(m.flags[r] & 0x40) attr = 0x1800;
            }
            uint16_t col = (uint16_t)(m.X(r) - cx + 5), row = (uint16_t)(m.Y(r) - cy + 5);
            if(attr != 0)
                sprite(m, v, row, col, attr, tile);
            if(!(m.flags[r] & 2))
                sprite(m, v, row, col, 0, tile);
            if(t == 0x18A && (uint16_t)(col + cx) == 0x39E && (uint16_t)(row + cy) == 0x358 && m.Z(r) == 0 && (int16_t)row < 0xB)
            {
                if(col != 0) insert(m, v, 1, row, (uint16_t)(col + 1), 0x1BA);
                if((int16_t)col < 0xA) insert(m, v, 1, row, (uint16_t)(col - 1), 0x1BB);
            }
            else if(t == 0x18C && (uint16_t)(col + cx) == 0x3A2 && (uint16_t)(row + cy) == 0x358 && m.Z(r) == 0 && (int16_t)row < 0xB)
            {
                if(col != 0) insert(m, v, 1, row, (uint16_t)(col + 1), 0x1B8);
                if((int16_t)col < 0xA) insert(m, v, 1, row, (uint16_t)(col - 1), 0x1B9);
            }
        }
        r = m.area_next();
    }
    if(U6Layer::rw(ds, 0x5E8) == 0)
    {
        uint16_t ox = U6Layer::rw(ds, 0x5E4), oy = U6Layer::rw(ds, 0x5E6);
        for(uint16_t col = 0; col < 0xB; col++)
            for(uint16_t row = 0; row < 0xB; row++)
            {
                uint16_t w = U6Layer::rw(ds, (uint16_t)((uint16_t)(row * 0x16) + (uint16_t)(col << 1) + 0xD7F5));
                uint16_t lit = (uint16_t)((uint16_t)((uint16_t)(row + oy) * 0x28) + col + ox);
                if(U6Layer::far_b(v, 0xB3EB, w) & 4)
                {
                    bool keep = (ds[(uint16_t)(lit + 0x94B6)] & 0x80)
                                && (ds[(uint16_t)((uint16_t)((uint16_t)(row + oy + 1) * 0x28) + col + ox + 0x94B5)] & 0x80);
                    if(!keep)
                    {
                        uint16_t h = (uint16_t)((uint16_t)(row * 0xB) + col + 0xE567);
                        uint16_t n = ds[h];
                        if(n != 0)
                        {
                            ds[h] = 0;
                            uint16_t tail = n;
                            while(ds[(uint16_t)(tail + 0xE5E0)] != 0)
                                tail = ds[(uint16_t)(tail + 0xE5E0)];
                            ds[(uint16_t)(tail + 0xE5E0)] = ds[0xE5E0];
                            ds[0xE5E0] = (uint8_t)n;
                        }
                    }
                }
                uint16_t l = ds[(uint16_t)(lit + 0xACAB)];
                if(l < 4 && l > 0)
                    insert(m, v, 3, row, col, (uint16_t)(0x1BC + l));
            }
    }
    if(s.selection == 1) s.selection = 0;
    if(finish)
        U6Render::finish(s, out, host);
    return out;
}

// [U6 orig] plan 109i-29b: 0x13959..0x13A05, the turn's light level ds:2C55 - dark (0) for the calendar / eclipse case
// (day 1 of every third month, timer 15), outside the hours 5..19 (unsigned byte) or on the levels 1..4 (signed word);
// else 7 but for the dawn (hour 5: minute / 10 + 1) and the dusk (hour 19: (59 - minute) / 10 + 1); then below 4
// (signed byte) a lit torch kept this turn or the light spell (timer 0) gives 4. The caller runs 0x18F86 when it
// differs from the old (sign-extended) value.
inline uint8_t light_level(uint8_t minute, uint8_t hour, uint8_t day, uint8_t month, uint16_t level, uint8_t eclipse,
                           uint8_t light_timer, bool torch)
{
    bool dark = (day == 1 && (month % 3) == 0) || eclipse != 0;
    uint8_t l;
    if(dark || hour < 5 || hour > 0x13 || ((int16_t)level > 0 && (int16_t)level < 5))
        l = 0;
    else if(hour == 5)
        l = (uint8_t)(minute / 10 + 1);
    else if(hour == 0x13)
        l = (uint8_t)((int16_t)(0x3B - minute) / 10 + 1);
    else
        l = 7;
    if((int8_t)l < 4 && (torch || light_timer != 0))
        l = 4;
    return l;
}

// [U6 orig] plan 109i-30: 0x1EE03(a), an actor's availability - aboard (byte 2C54 == byte 8E50) a party member
// (astat & 0x80) always is; else its square must lie strictly within the centre 2C56 / 2C58 +-5 (signed word
// compares, no level / existence test) and the last view shows it: the drawn-object byte E567[row * 11 + col] or
// the 11x11 tile word D7F5 (signed >= 0x200, or any word but 0xFF / 0x1BC). x / y are the record's position
// fields (X & 0x3FF, (word >> 2) & 0x3FF); v is the view DS image.
inline bool available(bool aboard, uint8_t astat, uint16_t x, uint16_t y, uint16_t cx, uint16_t cy, const uint8_t *v)
{
    if(aboard && (astat & 0x80))
        return true;
    x &= 0x3FF; y &= 0x3FF;
    uint16_t lx = (uint16_t)(cx - 5), ly = (uint16_t)(cy - 5);
    if(!((int16_t)x > (int16_t)lx && (int16_t)x < (int16_t)(uint16_t)(cx + 5)
         && (int16_t)y > (int16_t)ly && (int16_t)y < (int16_t)(uint16_t)(cy + 5)))
        return false;
    uint16_t col = (uint16_t)(x - lx), row = (uint16_t)(y - ly);
    if(v[(uint16_t)(0xE567 + (uint16_t)(row * 11) + col)] != 0)
        return true;
    int16_t w = (int16_t)U6Layer::rw(v, (uint16_t)(0xD7F5 + (uint16_t)(row * 0x16) + (uint16_t)(col * 2)));
    if(w >= 0x200)
        return true;
    return w != 0xFF && w != 0x1BC;
}

// [U6 orig] plan 109i-28: 0x18F86, the view update - the sight / light flags of the window's records, the light
// floods (0x18DB1), the 11x11 terrain words with the wall edges, then 0x1CB82. Records through the model (the window
// iterator, X / Y / objw), everything else in the view image (94B5 flags, ACAB light, 8E51 terrain, D7F5, the FIFO).
inline U6Render::Scan frame(U6ObjList::Mem &m, U6Render::State &s, const uint8_t *mf, U6Render::Host &host, U6Layer::Mem &v,
                            bool finish = true)
{
    uint8_t *ds = v.ds;
    uint16_t ox5 = U6Layer::rw(ds, 0x5E4), oy5 = U6Layer::rw(ds, 0x5E6);
    if(U6Layer::rw(ds, 0x5E8) != 0)
    {
        for(uint16_t row = 0; row < 0xB; row++)
            for(uint16_t col = 0; col < 0xB; col++)
                U6Layer::ww(ds, (uint16_t)((uint16_t)(row * 0x16) + (uint16_t)(col << 1) + 0xD7F5),
                            ds[(uint16_t)((uint16_t)((uint16_t)(row + oy5) * 0x28) + col + ox5 + 0x8E51)]);
        for(uint16_t y = 8; y < 0x20; y++)
            for(uint16_t x = 8; x < 0x20; x++)
                ds[(uint16_t)((uint16_t)(y * 0x28) + x + 0xACAB)] = 4;
        return render(m, s, mf, host, v, finish);
    }
    {
        uint16_t si = 0x95FD, li = 0xADF3;
        for(int y = 8; y < 0x20; y++)
        {
            for(int x = 8; x < 0x20; x++)
                { ds[li] = 0; ds[si] = 0; li++; si++; }
            si = (uint16_t)(si + 0x10); li = (uint16_t)(li + 0x10);
        }
    }
    uint16_t ox = (uint16_t)((U6Layer::rw(ds, 0x2C56) - 0x10) & 0xFFF8), oy = (uint16_t)((U6Layer::rw(ds, 0x2C58) - 0x10) & 0xFFF8);
    for(int r = m.area_first(U6ObjList::Mem::s16(oy + 0x1F), U6ObjList::Mem::s16(ox + 0x1F),
                             U6ObjList::Mem::s16(oy + 8), U6ObjList::Mem::s16(ox + 8)); r >= 0; r = m.area_next())
    {
        uint16_t dx = (uint16_t)(m.X(r) - ox), dy = (uint16_t)(m.Y(r) - oy);
        uint16_t si = (uint16_t)((uint16_t)(dy * 0x28) + dx + 0x94B5);
        uint16_t tile = (uint16_t)(U6Layer::far_w(v, 0x6824, (uint16_t)((m.objw[r] & 0x3FF) << 1)) + (m.objw[r] >> 10));
        uint8_t f2 = U6Layer::far_b(v, 0x8C46, tile);
        if(f2 & 8) ds[si] |= 0x10;
        else if(f2 & 4) ds[si] |= 0x20;
        else if(U6Layer::far_b(v, 0xB3EF, tile) & 0x20) ds[si] |= 4;
        if(U6Layer::far_b(v, 0x8C46, (uint16_t)(tile - 1)) & 4)
        {
            if((f2 & 0x40) && dy != 0) ds[(uint16_t)(si - 0x28)] |= 0x20;
            if((f2 & 0x80) && dx != 0) ds[(uint16_t)(si - 1)] |= 0x20;
        }
        if(U6Layer::far_b(v, 0xB3EB, tile) & 4)
        {
            ds[si] |= 8;
            if((f2 & 0x40) && dy != 0) ds[(uint16_t)(si - 0x28)] |= 8;
            if((f2 & 0x80) && dx != 0) ds[(uint16_t)(si - 1)] |= 8;
        }
        if(f2 & 3)
        {
            uint8_t l = f2 & 3;
            if((ds[si] & 3) < l) ds[si] = (uint8_t)((ds[si] & 0xFC) | l);
        }
    }
    U6Flood::Mem fm = { ds, v.seg(v.ctx, U6Layer::rw(ds, 0x8C48)) };
    U6Flood::flood(fm, 1, (uint16_t)(int16_t)(int8_t)ds[0x2C55], (uint16_t)(oy5 + 5), (uint16_t)(ox5 + 5));
    if((int8_t)ds[0x2C55] < 7)
    {
        uint16_t si = 0x95FD, tp = 0x8F99;
        for(uint16_t row = 8; row < 0x20; row++)
        {
            for(uint16_t col = 8; col < 0x20; col++)
            {
                if(!(ds[si] & 3) || !(ds[si] & 0x80))
                    { si++; tp++; continue; }
                if(U6Layer::far_b(v, 0xB3EB, ds[tp]) & 4)
                    if(!(ds[(uint16_t)(si + 0x28)] & 0x80) || !(ds[(uint16_t)(si + 0x28)] & 0x80))
                        continue;                                // [U6 orig] 0x192A4: si / tp not advanced
                for(uint16_t x = (uint16_t)(col - 3); (int16_t)x <= (int16_t)(col + 3); x++)
                    for(uint16_t y = (uint16_t)(row - 3); (int16_t)y <= (int16_t)(row + 3); y++)
                        ds[(uint16_t)((uint16_t)(y * 0x28) + x + 0x94B5)] &= 0xBF;
                U6Flood::flood(fm, 0, (uint16_t)((ds[si] & 3) - 4), row, col);
                si++; tp++;
            }
            si = (uint16_t)(si + 0x10); tp = (uint16_t)(tp + 0x10);
        }
    }
    {
        uint16_t dp = 0xD7F5;
        uint16_t base = (uint16_t)((uint16_t)(oy5 * 0x28) + ox5);
        uint16_t lp = (uint16_t)(base + 0xACAB), si = (uint16_t)(base + 0x94B5), tp = (uint16_t)(base + 0x8E51);
        for(uint16_t row = 0; row < 0xB; row++)
        {
            for(uint16_t col = 0; col < 0xB; col++)
            {
                uint16_t w;
                if(!(ds[si] & 0x80)) w = 0xFF;
                else if(ds[lp] == 0) w = 0x1BC;
                else
                {
                    w = ds[tp];
                    if((U6Layer::far_b(v, 0xB3EB, w) & 0xF) == 6)
                    {
                        uint16_t e = (uint16_t)(w & 0xF0);
                        if((int16_t)e < 0x90) e = 0x90;
                        uint16_t mask = 0;
                        if(ds[(uint16_t)(si - 0x28)] & 0x80) mask |= 8;
                        if(ds[(uint16_t)(si + 1)] & 0x80) mask |= 4;
                        if(ds[(uint16_t)(si + 0x28)] & 0x80) mask |= 2;
                        if(ds[(uint16_t)(si - 1)] & 0x80) mask |= 1;
                        if(mask != 0xF)
                        {
                            uint16_t a = (uint16_t)(U6Layer::far_b(v, 0xB3EB, w) >> 4);
                            if(a & 4)
                            {
                                uint8_t n = ds[(uint16_t)(tp - 0x28)], tn = U6Layer::far_b(v, 0xB3EB, n);
                                if(!(ds[(uint16_t)(si - 0x28)] & 8) && !((tn & 0xF & 4) && (tn & 0x20)))
                                    a &= 0xFFF7;
                            }
                            if(a & 2)
                            {
                                uint8_t n = ds[(uint16_t)(tp - 1)], tn = U6Layer::far_b(v, 0xB3EB, n);
                                if(!(ds[(uint16_t)(si - 1)] & 8) && !((tn & 0xF & 4) && (tn & 0x40)))
                                    a &= 0xFFFE;
                            }
                            if(a == 7 || a == 0xB || (int16_t)a > 0xC || a == mask)
                            {
                                a &= mask;
                                if(a == 3 || a == 0xC)
                                    w = (uint16_t)((uint16_t)((int16_t)e >> 3) + ds[(uint16_t)(0x644 + a)] + 0xEE);
                                else
                                    w = (uint16_t)(ds[(uint16_t)(0x644 + a)] + e);
                            }
                        }
                    }
                }
                U6Layer::ww(ds, dp, w);
                dp = (uint16_t)(dp + 2); si++; tp++; lp++;
            }
            si = (uint16_t)(si + 0x1D); tp = (uint16_t)(tp + 0x1D); lp = (uint16_t)(lp + 0x1D);
        }
    }
    return render(m, s, mf, host, v, finish);
}

} // namespace U6View

#endif /* __U6View_h__ */
