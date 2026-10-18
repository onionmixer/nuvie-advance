#ifndef __U6Key_h__
#define __U6Key_h__
/* [U6 orig] Plan 109: the key / lockpick Use 0x3241E(k) after its target t was chosen (0x17099), shared by
 * U6UseCode::u6_use_key and the Unicorn harness.
 *   u = roster[ds:2C54]; t's name and '\n'; t on the map (flags & 0x18 == 0) and the chosen square (ds:B6AF / B6B1)
 *   more than 1 from u in x or y (abs, not wrapped): "Out of range!"; t not a door 0x129-0x12C or a chest 0x62:
 *   "No effect"; k a lockpick 0x3F and 0x323C4(0x2B401(u)): sound 0x36E85(0xD, 0), "\nKey broke.\n", the count byte 1:
 *   0x1AC65(k), else the count byte - 1 (0 becomes 255), 0x1DF45 when ds:04C0 == 0x92; else k a key 0x40 with t's
 *   quality byte not 0 and equal to k's, or k a lockpick with t's quality byte 0: 0x3224C(t, 1, 0, 0) for the chest,
 *   0x320D4(t, 1, 0, 0) for the door (U6Lockable with A = 1); else "\nNo effect\n". */

namespace U6Key
{

// 0x2B401(a): ds:3316[a], - 3 (at least 1) when cursed (flags 0x40), 1 in a time stop (ds:2C6A) for an actor not in
// the party (status 0x80), 1 asleep (status 4)
inline int dexterity(int dex, int flags, int status, int time_stop)
{
    int d = dex & 0xFF;
    if(flags & 0x40)
    {
        d -= 3;
        if(d < 1)
            d = 1;
    }
    if(time_stop && !(status & 0x80))
        d = 1;
    if(status & 4)
        d = 1;
    return d;
}

// 0x323C4(dex): roll = 0x3B8F9(1, 30); signed, idiv truncates toward 0 as C++ does
inline bool breaks(int roll, int dex)
{
    return roll < (45 - dex) / 2;
}

inline bool lockable(int t)
{
    return (t >= 0x129 && t <= 0x12C) || t == 0x62;
}

inline bool in_range(int ux, int uy, int x, int y)
{
    int dx = x - ux, dy = y - uy;
    return !(dx > 1 || dx < -1 || dy > 1 || dy < -1);
}

// k's type, k's and t's quality bytes: the lock / unlock branch (0x325A5-0x325F7)
inline bool fits(int kt, int kq, int tq)
{
    return (kt == 0x40 && tq != 0 && kq == tq) || (kt == 0x3F && tq == 0);
}

// the count byte after a break that does not delete
inline int count_after(int q)
{
    return (q & 0xFF00) | ((q - 1) & 0xFF);
}

}   // namespace U6Key

#endif
