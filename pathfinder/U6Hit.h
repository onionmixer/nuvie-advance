#ifndef __U6Hit_h__
#define __U6Hit_h__
/* [U6 orig] 0x2C20F, actor records only (plan 109i-2).
 * The display phase precedes MF/wake. A live caller must read the numeric actor
 * slot's current word/status/saved word again after display, then call finish.
 * These phases do not move records or synthesise an idle / schedule update. */
#include <stdint.h>

namespace U6Hit
{
struct State
{
    int actor, x, y, cx, cy;
    uint16_t word, saved, show, pending;
    uint8_t status, mf;
    bool wrote_word;
    State() : actor(0), x(0), y(0), cx(0), cy(0), word(0), saved(0), show(1), pending(0),
              status(0), mf(0), wrote_word(false) {}
};

struct Callbacks
{
    virtual ~Callbacks() {}
    virtual void render() = 0;
    virtual void tile(int mode, int y, int x, int t) = 0;
    virtual void screen(int n) = 0;
    virtual void wait(int a, int b) = 0;
};

inline int signed16(int n)
{
    int v = n & 0xFFFF;
    return v < 0x8000 ? v : v - 0x10000;
}

inline void display(State &s, Callbacks &cb)
{
    if(!s.show)
        return;
    int dx = signed16((s.x & 0x3FF) - s.cx + 5);
    int dy = signed16((s.y & 0x3FF) - s.cy + 5);
    if(dx >= 0 && dx < 11 && dy >= 0 && dy < 11)
    {
        cb.render(); cb.tile(1, dy, dx, 0x101); cb.screen(1); cb.wait(0, 4); cb.render();
        s.pending = 1;
    }
}

inline void finish(State &s)
{
    s.wrote_word = false;
    if(s.show && s.actor < 0x100)
        s.mf |= 8; // 0x2C2A2: outside the rectangle gate, independent of Z
    if(s.status & 4)
    {
        s.status &= 0xFB;
        s.word = s.saved; // full word, including zero / a different type / arbitrary frame
        s.wrote_word = true;
        s.pending = 1;
    }
    s.show = 1;
}
}
#endif
