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

inline void sprite(U6ObjList::Mem &m, U6Layer::Mem &v, uint16_t row, uint16_t col, uint16_t attr, uint16_t tile)
{
    U6Layer::sprite(v, row, col, attr, tile);
    cache_in(m, v.ds);
}
inline void insert(U6ObjList::Mem &m, U6Layer::Mem &v, uint16_t mode, uint16_t row, uint16_t col, uint16_t word)
{
    U6Layer::insert(v, mode, row, col, word);
    cache_in(m, v.ds);
}

// 0x1CB82: cx / cy = ds:2C56 / ds:2C58 (the view image keeps the same words)
inline U6Render::Scan render(U6ObjList::Mem &m, U6Render::State &s, const uint8_t *mf, U6Render::Host &host, U6Layer::Mem &v)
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
                m.objw[r] = t + (m.actor_at(m.Y(r) + 1, m.X(r), 0) >= 0 ? 0x400 : 0);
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
                            cache_in(m, ds);
                        }
                    }
                }
                uint16_t l = ds[(uint16_t)(lit + 0xACAB)];
                if(l < 4 && l > 0)
                    insert(m, v, 3, row, col, (uint16_t)(0x1BC + l));
            }
    }
    if(s.selection == 1) s.selection = 0;
    U6Render::finish(s, out, host);
    return out;
}

} // namespace U6View

#endif /* __U6View_h__ */
