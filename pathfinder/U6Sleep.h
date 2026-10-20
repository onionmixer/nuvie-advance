#ifndef __U6Sleep_h__
#define __U6Sleep_h__
/* [U6 orig] 0x2B5A4 with the captured dead bit clear (plan 109i-2).
 * The caller sets asleep and dismounts a rider first. This is the appearance
 * part, not the sleep spell, death, body deletion, blood or resurrection. */
#include "U6Death.h"

namespace U6Sleep
{
inline bool saves_word(int t, bool dismounted)
{
    return !dismounted && (t == 0x19B || t == 0x19C || t == 0x19D || t >= 0x1AA);
}

struct Result
{
    uint16_t word, saved;
    bool wrote_word, wrote_saved;
    int pending;
};

// Input is the word after any 0x34C80 dismount; that branch skips the saved-word store.
inline Result appearance(uint16_t word, uint16_t saved, bool dismounted = false)
{
    int t = word & 0x3FF;
    Result r = { word, saved, false, false, 1 };
    if(saves_word(t, dismounted))
    {
        r.saved = word;
        r.wrote_saved = true;
    }
    int d = U6Death::death_word(t);
    int flags = U6CanMoveTo::type_flags(U6CanMoveTo::type_index(t));
    if(d >= 0 && !(flags & 0x1000) && t != 0x1AE)
    {
        r.word = (uint16_t)d;
        r.wrote_word = true;
    }
    return r;
}
}
#endif
