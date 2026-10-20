#ifndef __U6FirstRecord_h__
#define __U6FirstRecord_h__
// [U6 orig] 0x197BA (mode 0), 0x19C1A / 0x199FF on a read-only sequence of map records.
// The caller supplies list order. Native reconstruction cannot recover the DOS order of ties; the active
// bridge uses U6ObjList::Mem instead. Container records can be omitted because both original scans skip them.
#include <stdint.h>
#include <vector>

namespace U6FirstRecord {
struct Record { uint32_t key; int record, tile; };

class Query {
    const std::vector<Record> &records;
    int ox, oy, cache[1600];
    static int signed_word(int v) { v &= 0xFFFF; return v < 0x8000 ? v : v - 0x10000; }
    int head(int y, int x) const
    {
        int ux = x & 0xFFFF, uy = y & 0xFFFF;
        x = signed_word(ux); y = signed_word(uy);
        int dx = (ux - ox) & 0x3FF, dy = (uy - oy) & 0x3FF;
        if(dx < 40 && dy < 40)
        {
            int cell = dy * 40 + dx;
            while(cell < 1599 && cache[cell] == -1) ++cell;
            return cache[cell];
        }
        int b0 = ux & 0xFF, b1 = ((ux >> 8) | (uy << 2)) & 0xFF, b2 = ((uy << 2) >> 8) & 0xFF;
        int last_y = (oy + 39) & 0x3FF, last_x = (ox + 39) & 0x3FF, cur = 0;
        if(last_y < y || (last_y == y && last_x < x))
        {
            int cell = 1599;
            while(cell >= 0 && cache[cell] == -1) --cell;
            if(cell >= 0) cur = cache[cell] + 1;
        }
        for(; cur < (int)records.size(); ++cur)
        {
            uint32_t p = records[cur].key;
            int p2 = (p >> 16) & 0xF, p1 = (p >> 8) & 0xFF;
            if(p2 > b2 || (p2 == b2 && (p1 > b1 || (p1 == b1 && (int)(p & 0xFF) >= b0)))) return cur;
        }
        return -1;
    }
public:
    Query(const std::vector<Record> &r, int origin_x, int origin_y) : records(r), ox(origin_x), oy(origin_y)
    {
        for(int i = 0; i < 1600; ++i) cache[i] = -1;
        for(int i = 0; i < (int)records.size(); ++i)
        {
            uint32_t p = records[i].key;
            int dx = ((int)(p & 0x3FF) - ox) & 0x3FF, dy = ((int)((p >> 10) & 0x3FF) - oy) & 0x3FF;
            if(dx < 40 && dy < 40 && cache[dy * 40 + dx] == -1) cache[dy * 40 + dx] = i;
        }
    }
    template<class Flags> int first(int z, int y, int x, const Flags &flags) const
    {
        if(z != 0) { x &= 0xFF; y &= 0xFF; }
        int cur = head(y,x);
        uint32_t b0 = x & 0xFF, b1 = ((x >> 8) | (y << 2)) & 0xFF, b2 = (((y << 2) >> 8) | (z << 4)) & 0xFF;
        uint32_t key = b0 | (b1 << 8) | (b2 << 16);
        x = key & 0x3FF; y = (key >> 10) & 0x3FF; z = key >> 20;
        uint32_t k1 = (key & 0xFF0000) | (((key & 0xFC00) | (uint32_t)(x + 1)) & 0xFFFF);
        uint32_t k2 = (key & 0xFF) | (((((key >> 8) & 0xF003) | ((uint32_t)((y + 1) * 4) & 0xFFFF)) & 0xFFFF) << 8);
        uint32_t k3 = ((key & 0xFF0000) | ((uint32_t)(x + 1) & 0xFFFF)) & 0xF003FF;
        k3 = (k3 & 0xFF) | (((((k3 >> 8) & 0xFFFF) | ((uint32_t)((y + 1) * 4) & 0xFFFF)) & 0xFFFF) << 8);
        bool second = false;
        while(cur >= 0 && cur < (int)records.size())
        {
            const Record &r = records[cur++];
            if((int)(r.key >> 20) != z) continue;
            if(r.key == key) return r.record;
            if(r.key == k1) { if(flags.flags2(r.tile) & 0x80) return r.record; }
            else if(r.key == k2) { if(flags.flags2(r.tile) & 0x40) return r.record; }
            else if(r.key == k3) { if((flags.flags2(r.tile) & 0xC0) == 0xC0) return r.record; }
            else
            {
                if(second) return -1;
                cur = head(y + 1,x); second = true;
            }
        }
        return -1;
    }
};
template<class Flags> int first(const std::vector<Record> &records, int ox, int oy, int z, int y, int x, const Flags &flags)
{ return Query(records,ox,oy).first(z,y,x,flags); }
}
#endif
