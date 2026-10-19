#ifndef __U6Rune_h__
#define __U6Rune_h__
// [U6 orig] Plan 110d-2: rune Use 0x34228 and shrine eggs 0x3419B.
#include "U6Switch.h"
#include <string>

namespace U6Rune
{
enum { WRONG = 0, NONE = 1, DONE = 2 };
// Input has already passed the original ASCII/length editor (0x1737A).
inline int mantra_index(const std::string &text)
{
    const char *words[] = { "AHM", "MU", "RA", "BEH", "CAH", "SUMM", "OM", "LUM" };
    std::string upper(text);
    for(size_t i = 0; i < upper.size(); ++i)
        if(upper[i] >= 'a' && upper[i] <= 'z') upper[i] -= 'a' - 'A';
    for(int i = 0; i < 8; ++i) if(upper == words[i]) return i;
    return -1;
}
struct State : U6Switch::State
{
    int empty_word; // ds:3546, objw[-1]; -1 means unknown to the engine
    State() : empty_word(-1) {}
};
inline void del(State &s, int r)
{
    U6Combat::State d; d.m = s.m;
    U6Combat::del_listed(d, r);
    s.complex = s.complex || d.complex;
    s.acts.insert(s.acts.end(), d.acts.begin(), d.acts.end());
}
inline void clean_eggs(State &s, int y, int x)
{
    U6ObjList::Mem &m = *s.m;
    int guard = 0;
    for(int r = m.area_first(y + 20, x + 20, y - 20, x - 20); r >= 0; r = m.area_next())
    {
        if(++guard > U6ObjList::N) { m.hang++; return; }
        if((m.objw[r] & 0x3FF) != 0x14F) continue;
        int c = m.first_child(r);
        if(c < 0 && s.empty_word < 0) { s.undefined = true; return; }
        int type = (c < 0 ? s.empty_word : m.objw[c]) & 0x3FF;
        if(type != 0x16A && type != 0x16B) continue;
        int children = 0;
        while(c >= 0)
        {
            if(++children > U6ObjList::N) { m.hang++; return; }
            del(s, c);
            if(m.hang || m.pred_fail || m.ub_events || m.uninit) return;
            c = m.first_child(r);
        }
        del(s, r);
        // Deliberately keep the shared area iterator, even if deletion freed its next/stop record.
    }
}
inline int use(State &s, int rune, int spoken, int leader, int z)
{
    if(rune < 0 || rune >= 8 || spoken != rune) return WRONG;
    U6ObjList::Mem &m = *s.m;
    int x = m.X(leader), y = m.Y(leader), result = NONE;
    for(int dx = -1; dx <= 1; ++dx) for(int dy = -1; dy <= 1; ++dy)
    {
        if(dx == 0 && dy == 0) continue;
        int stone = U6Switch::find_at(s, 0x49, z, y + dy, x + dx);
        if(stone < 0 || (m.objw[stone] >> 10) != rune) continue;
        int field = U6Switch::find_at(s, 0x33, z, y + dy, x + dx);
        if(field >= 0) del(s, field);
        clean_eggs(s, m.Y(stone), m.X(stone));
        result = DONE;
        if(s.undefined || m.hang || m.pred_fail || m.ub_events || m.uninit) return result;
        break; // only the inner (y) loop, 0x34387 -> 0x34392
    }
    return result;
}
}
#endif
