#ifndef __U6ObjectDamage_h__
#define __U6ObjectDamage_h__
// [U6 orig] 0x2C2E5, ordinary object branch 0x2C7A3..0x2C8B4 (the vine 0x16E branch is separate).
#include "U6Combat.h"

namespace U6ObjectDamage
{
enum { ABORTED = -1, DONE = 0, ACT_PARENT = 30 };

struct Host
{
    virtual ~Host() {}
    virtual int word() = 0;
    virtual int quantity() = 0;
    virtual int context() = 0;                 // ds:04A5
    virtual void context(int value) = 0;
    virtual void hit() = 0;                    // 0x2C20F, including its explicitly supported memory effects
    virtual void quantity(int value) = 0;
    virtual void broken() = 0;                 // 0x1D15C -> "`%s broken!\n", ds:033B = 1
    virtual bool trapped() = 0;                // 0x19FA2(0x16, 0x151, r), direct child
    virtual void trap() = 0;                   // 0x31F33, whose deletion uses the first matching descendant
    virtual void sound() = 0;                  // 0x36E85(0, 0xF)
    virtual void word(int value) = 0;
    virtual void dirty() = 0;                  // ds:17B0 = 1
    virtual void karma(int amount) = 0;        // 0x11FB8(amount)
    virtual void destroy() = 0;                // 0x1AC65; type 0x19C remains intact
    virtual bool prepare() { return true; }    // engine support boundary, before hit/visible effects
    virtual bool ok() { return true; }
};

struct Context
{
    Host &host; int saved;
    Context(Host &h) : host(h), saved(h.context()) { host.context(1); }
    ~Context() { host.context(saved); }
};

inline int damage(Host &h, int amount)
{
    amount = U6Combat::s16(amount);
    int original_type = h.word() & 0x3FF;
    if(amount < 0 || original_type == 0x1A7) return DONE;
    Context context(h);
    if(original_type == 0x16E) return ABORTED; // a separate algorithm, never treated as ordinary breakage
    if(U6ObjList::Mem::stack_class(h.word()) || !(h.quantity() & 0xFF)) return DONE;
    if(!h.ok() || !h.prepare()) return ABORTED;
    h.hit();
    if(!h.ok()) return ABORTED;
    // The original retains the type from before hit, but reads the current word's frame after hit.
    int frame = (h.word() & 0xFFFF) >> 10;
    if((original_type >= 0x129 && original_type <= 0x12C && frame >= 12)
       || (original_type == 0x62 && frame == 3)) return DONE;
    int q = h.quantity() & 0xFFFF;
    if(amount < (q & 0xFF))
    {
        h.quantity((q & 0xFF00) | ((q - amount) & 0xFF));
        return h.ok() ? DONE : ABORTED;
    }
    h.broken();
    if(!h.ok()) return ABORTED;
    if(h.trapped()) h.trap();
    if(!h.ok()) return ABORTED;
    if(original_type == 0x7B)
    {
        h.sound();
        if(!h.ok()) return ABORTED;
        h.word((h.word() & 0x3FF) | 0x800);
        h.dirty();
        h.karma(10);
    }
    else
    {
        h.destroy();
        if(!h.ok()) return ABORTED;
        h.dirty();
    }
    return h.ok() ? DONE : ABORTED;
}

// List the actual 0x1AC65 result. Preserve the direct-child move order and the original destination flags.
// ACT_PARENT: r moves into parent y with full original flags w (state 8/0x10/0x18); no stack or take-bit change.
// plan 109 §478 (codex): word0 - a spilled child with word 0 is moved as any (0x1AC65 -> 0x1B26F); off: not translated
inline bool erase(U6ObjList::Mem &m, int r, std::vector<U6Combat::Act> &acts, bool word0 = false)
{
    std::vector<int> children;
    for(int c = m.nxt[r]; c >= 0 && (m.flags[c] & 0x18) && m.is_desc(r,c); c = m.nxt[c])
        if(m.parent(c) == r) children.push_back(c); // del's first-child loop does not use next_child's ds:0656 filter
    size_t start = m.events.size();
    if(!m.del(r)) return false;
    bool deleted = false;
    for(size_t i = start; i < m.events.size(); ++i)
        if(m.events[i].kind == 'D')
        {
            if(m.events[i].recs.empty() || m.events[i].recs[0] != r) return false;
            deleted = true;
        }
    if(!deleted) return true; // 0x19C: del returns without spilling children or freeing its record
    for(size_t i = 0; i < children.size(); ++i)
    {
        int c = children[i];
        if(m.objw[c] == 0 && !word0) return false;
        if((m.flags[c] & 0x18) == 0)
        {
            U6Combat::Act a = { U6Combat::ACT_RELOC,c,m.Z(c),m.Y(c),m.X(c),0 }; acts.push_back(a);
        }
        else
        {
            U6Combat::Act a = { ACT_PARENT,c,0,m.parent(c),0,m.flags[c] }; acts.push_back(a);
        }
    }
    U6Combat::Act a = { U6Combat::ACT_DEL,r,0,0,0,0 }; acts.push_back(a);
    return true;
}
}
#endif
