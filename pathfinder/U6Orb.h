#ifndef __U6Orb_h__
#define __U6Orb_h__
// [U6 orig] Plan 110d-6: orb helper 0x34E19. The wrapper 0x35DFD requires source flags & 0x18.
#include "U6Switch.h"
namespace U6Orb
{
enum { FAILED = 0, MADE = 1, DENIED = 2 };
struct State : U6Switch::State
{
    int made, result, d04be, d0492, d0495, d2a48, failed_ptr;
    bool relocated;
    State() : made(-1), result(FAILED), d04be(0), d0492(0), d0495(0), d2a48(0), failed_ptr(0x13FA), relocated(false) {}
};
struct Callbacks
{
    virtual ~Callbacks() {}
    virtual void message(int ptr, int arg = 0) { (void)ptr; (void)arg; }
    virtual void pointer_prepare() {} // 0x16125(0), only when ds:0492 != 0
    virtual void select(int &x, int &y) { (void)x; (void)y; } // 0x17099; its AX is ignored
    virtual bool can_move(int r, int x, int y) = 0;
    virtual void blacking() {} // 0x18F86
    virtual void refresh() {} // 0x12C6C
};
inline int signed_word(int v) { return (int16_t)(uint16_t)v; }
inline bool in_range(int cx, int cy, int x, int y)
{
    x = signed_word(x); y = signed_word(y);
    return signed_word(cx-2) <= x && x <= signed_word(cx+2)
        && signed_word(cy-2) <= y && y <= signed_word(cy+2);
}
inline int selector(int cx, int cy, int x, int y)
{
    if(signed_word(y) == signed_word(cy) && signed_word(cx-1) <= signed_word(x) && signed_word(x) <= signed_word(cx+1)) return 0;
    return ((y-cy+2)*5+x-cx+3) & 0xFFFF;
}
inline bool begin(State &s, int talk_flags, Callbacks &cb)
{
    if(!(talk_flags & 0x20)) { cb.message(0x270B); s.result = DENIED; return false; }
    cb.message(0x2731);
    s.d04be = 1;
    if(s.d0492) { cb.pointer_prepare(); s.d0492 = 1; s.d0495 = 7; }
    return true;
}
// Engine input is asynchronous: it performs begin's prompt first, then calls this original continuation.
inline int place(State &s, int cx, int cy, int z, int x, int y, Callbacks &cb)
{
    s.result = FAILED;
    if(!in_range(cx,cy,x,y)) { cb.message(0x1D6D,s.failed_ptr); return s.result; }
    U6ObjList::Mem &m = *s.m;
    uint8_t p[3] = { 0, 0, (uint8_t)(z << 4) };
    s.made = m.create_dispatch((selector(cx,cy,x,y) << 8) & 0xFFFF,1,0x54,p,0);
    if(s.made < 0) { s.undefined = true; return s.result; } // the original passes -1 to can_move
    x = signed_word(x); y = signed_word(y);
    if(cb.can_move(s.made,x,y) && U6Switch::find_at(s,0x12D,z,y,x) == -1 && U6Switch::find_at(s,0x12E,z,y,x) == -1)
    {
        cb.message(0x2739);
        s.relocated = m.relocate(s.made,z,y,x) >= 0; // original ignores the return
        s.d2a48 = 1;
        cb.blacking(); cb.refresh();
        s.result = MADE;
        U6Combat::Act a = { U6Combat::ACT_CREATE,s.made,m.Z(s.made),m.Y(s.made),m.X(s.made),m.objw[s.made] };
        s.acts.push_back(a);
    }
    else
    {
        cb.message(0x1D6D,s.failed_ptr);
        m.del(s.made); // preserve freed record payload and iterator/cache effects; no engine Obj was created
    }
    return s.result;
}
inline void use(State &s, int talk_flags, int cx, int cy, int z, int x, int y, Callbacks &cb)
{
    if(!begin(s,talk_flags,cb)) return;
    cb.select(x,y);
    place(s,cx,cy,z,x,y,cb);
}
}
#endif
