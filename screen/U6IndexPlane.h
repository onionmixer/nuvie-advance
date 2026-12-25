#ifndef __U6IndexPlane_h__
#define __U6IndexPlane_h__

/*
 * [U6 orig] plan 113q: the screen's bytes A000:0000 are palette indices, and a table pointer a free chain's record altered can read
 * them. nuvie's surface holds colours, several indices have the same one (31h / FEh, 0 / 4Fh / CFh ..): the index of every pixel is
 * kept beside the surface as the drawing functions of Screen write it. An index counts only while the surface still holds the value
 * written with it - what another way draws (SDL blits, blending) is "not known". Classic U6 at 320x200 only.
 */

#include <vector>
#include <map>
#include <deque>

class U6IndexPlane
{
public:
    enum { W = 320, H = 200 };
    struct Cell { short i; uint32 raw; };
    struct Saved { int w, h; std::vector<Cell> c; };

    U6IndexPlane() : cells(W * H) { for(size_t k = 0; k < cells.size(); k++) { cells[k].i = -1; cells[k].raw = 0; } }

    void put(int x, int y, int i, uint32 raw)
    {
        if(x < 0 || y < 0 || x >= W || y >= H) return;
        Cell &c = cells[y * W + x]; c.i = (short)i; c.raw = raw;
    }
    int get(int x, int y, uint32 raw) const
    {
        if(x < 0 || y < 0 || x >= W || y >= H) return -1;
        const Cell &c = cells[y * W + x]; return c.raw == raw ? c.i : -1;
    }
    // an area copied off the screen (copy_area): the last few, for restore_area; a surface made of indices: for its blit
    void save(const void *key, int x, int y, int w, int h)
    {
        Saved s; s.w = w; s.h = h; s.c.resize((size_t)w * h);
        for(int r = 0; r < h; r++) for(int k = 0; k < w; k++)
        {
            const int px = x + k, py = y + r;
            if(px >= 0 && py >= 0 && px < W && py < H) s.c[(size_t)r * w + k] = cells[py * W + px]; else { s.c[(size_t)r * w + k].i = -1; s.c[(size_t)r * w + k].raw = 0; }
        }
        keep(copies, copy_order, key, s, 8);
    }
    void surface(const void *key, Saved &s) { keep(surfaces, surface_order, key, s, 256); }
    const Saved *copied(const void *key) const { std::map<const void *, Saved>::const_iterator i = copies.find(key); return i == copies.end() ? 0 : &i->second; }
    const Saved *made(const void *key) const { std::map<const void *, Saved>::const_iterator i = surfaces.find(key); return i == surfaces.end() ? 0 : &i->second; }

private:
    static void keep(std::map<const void *, Saved> &m, std::deque<const void *> &order, const void *key, Saved &s, size_t most)
    {
        if(!m.count(key)) { order.push_back(key); if(order.size() > most) { m.erase(order.front()); order.pop_front(); } }
        Saved &d = m[key]; d.w = s.w; d.h = s.h; d.c.swap(s.c);
    }
    std::vector<Cell> cells;
    std::map<const void *, Saved> copies, surfaces;
    std::deque<const void *> copy_order, surface_order;
};

#endif /* __U6IndexPlane_h__ */
