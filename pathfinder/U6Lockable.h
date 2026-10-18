#ifndef __U6Lockable_h__
#define __U6Lockable_h__
/* [U6 orig] Plan 106: the frame rules of the chest 0x3224C(r, A, B, C) and the door 0x320D4(r, A, B, C). Both print a
 * newline first (0x17A13(10)). Use passes A = B = C = 0 (0x35D1A / 0x35CFF); the key 0x3241E and the lock spells 0x22EB4
 * pass other values (A: lock, B: magic lock, C: unlock magic - not used by nuvie yet).
 *   chest frames: 0 open, 1 closed, 2 locked, 3 magically locked; door frames: 0-3 open, 4-7 closed, 8-11 locked,
 *   12-15 magically locked. A closed chest / door opened by Use first looks for its trap (0x19FA2(r, 0x151, 0x16)):
 *   found -> 0x31F33(r) and no "opened!"; the chest is then searched (0x30031(r, X(r), Y(r))). */

namespace U6Lockable
{

// the messages (ds offsets of the original strings)
enum
{
    MSG_NONE = 0,
    MSG_CLOSED = 0x215F,          // "closed!\n"
    MSG_OPENED = 0x21A3,          // "opened!\n" (not printed when a trap went off)
    MSG_LOCKED = 0x2187,          // "locked!\n"
    MSG_MAGIC = 0x2190,           // "magically locked!\n"
    MSG_UNLOCKED = 0x21AC,        // "unlocked!\n"
    MSG_NO_EFFECT = 0x1D6D,       // "%s\n" with ds:0DE0 -> "No effect"
    MSG_OPEN_DOOR = 0x2168,       // "Can't (Un)lock an opened door\n"
    MSG_LOCKED_DOOR = 0x21B7      // "locked\n"
};

struct Result
{
    int msg;                      // MSG_OPENED stands for "the trap, else opened!"
    int frame;                    // the new frame (the old one when nothing changes)
    bool trap;                    // look for the trap (then MSG_OPENED only without one)
    bool search;                  // the chest's search 0x30031 afterwards
};

inline const char *text(int msg)
{
    switch(msg)
    {
    case MSG_CLOSED: return "closed!\n";
    case MSG_OPENED: return "opened!\n";
    case MSG_LOCKED: return "locked!\n";
    case MSG_MAGIC: return "magically locked!\n";
    case MSG_UNLOCKED: return "unlocked!\n";
    case MSG_NO_EFFECT: return "No effect\n";
    case MSG_OPEN_DOOR: return "Can't (Un)lock an opened door\n";
    case MSG_LOCKED_DOOR: return "locked\n";
    default: return "";
    }
}

// 0x3224C (0x3225D-0x323AF)
inline Result chest(int f, int A, int B, int C)
{
    Result r = { MSG_NO_EFFECT, f, false, false };
    bool zero = A == 0 && B == 0 && C == 0;
    if(f == 0)
    {
        if(zero) { r.msg = MSG_CLOSED; r.frame = 1; }
        return r;
    }
    if(f == 1)
    {
        if(zero) { r.msg = MSG_OPENED; r.frame = 0; r.trap = true; r.search = true; }
        else if(A != 0) { r.msg = MSG_LOCKED; r.frame = 2; }
        else if(B != 0) { r.msg = MSG_MAGIC; r.frame = 3; }
        return r;
    }
    if(f == 2)
    {
        if(A != 0) { r.msg = MSG_UNLOCKED; r.frame = 1; }
        else if(B != 0) { r.msg = MSG_MAGIC; r.frame = 3; }
        return r;
    }
    if(C != 0) { r.msg = MSG_UNLOCKED; r.frame = 1; }
    return r;
}

// 0x320D4 (0x320E5-0x32246)
inline Result door(int f, int A, int B, int C)
{
    Result r = { MSG_NONE, f, false, false };
    if(f < 4)
    {
        if(A == 0 && B == 0 && C == 0) { r.msg = MSG_CLOSED; r.frame = f ^ 4; }
        else r.msg = MSG_OPEN_DOOR;
    }
    else if(f < 8)
    {
        if(A != 0) { r.msg = MSG_LOCKED; r.frame = f ^ 0xC; }
        else if(B != 0) { r.msg = MSG_MAGIC; r.frame = f ^ 8; }
        else { r.msg = MSG_OPENED; r.frame = f ^ 4; r.trap = true; }
    }
    else if(f < 12)
    {
        if(A != 0) { r.msg = MSG_UNLOCKED; r.frame = f ^ 0xC; }
        else if(B != 0) { r.msg = MSG_MAGIC; r.frame = f ^ 4; }
        else r.msg = MSG_LOCKED_DOOR;
    }
    else
    {
        if(C != 0) { r.msg = MSG_UNLOCKED; r.frame = f ^ 8; }
        else r.msg = MSG_MAGIC;
    }
    return r;
}

}   // namespace U6Lockable

#endif
