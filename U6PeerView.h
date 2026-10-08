#ifndef __U6PeerView_h__
#define __U6PeerView_h__
/* [U6 orig] Pure parts of the Ultima VI Peer/gem map view (peer_view 0x39866, visibility fill
 * FUN_18c8_0131 0x18DB1 with blocking test FUN_18c8_000b 0x18C8B, colour class of draw_block 0x397A4).
 * Header-only and engine-type free so the same code runs in Effect.cpp (PeerEffect::u6_peer) and in
 * tests/engine/u6_peer_harness.cpp, which tools/compare/u6_peer_check.py compares with the Python
 * model written from the decompiles. docs/plan/21. */
#include <stdint.h>
#include <stdlib.h>
#include <vector>

namespace U6PeerView {

static const int SIZE = 40;
static const uint8_t F2_WINDOW = 0x08, F2_BOUNDARY = 0x04;      // tileflag2 bits
static const uint8_t F1_DAMAGING = 0x08, F1_BLOCKING = 0x02, F1_WATER = 0x01; // tileflag1 bits

struct Flags2Source
{
    virtual ~Flags2Source() {}
    virtual uint8_t flags2_at(int col, int row) = 0; // map tile flags2 of cache cell (col,row)
};

/* 0x18C8B with the visibility mask cleared (as peer_view does): true = the fill may continue past this
 * square. (cx,cy) = the leader's cache cell. */
inline bool can_expand(Flags2Source &src, int cx, int cy, int x, int y)
{
    uint8_t f2 = src.flags2_at(x, y);
    if(f2 & F2_WINDOW)
        return (x == cx && abs(y - cy) <= 1) || (y == cy && abs(x - cx) <= 1);
    if(f2 & F2_BOUNDARY)
        return false;
    return true;
}

/* 0x18DB1 mode 2: vis[y*40+x] gets 0x40 when queued and 0x80 when visited. */
inline void fill(Flags2Source &src, uint8_t *vis, int cx, int cy)
{
    static const int8_t dx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static const int8_t dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    std::vector<uint16_t> queue;
    size_t head = 0;
    struct Q { static void push(uint8_t *v, std::vector<uint16_t> &q, int x, int y) {
        if(x >= 0 && x < SIZE && y >= 0 && y < SIZE && !(v[y*SIZE+x] & 0x40)) { v[y*SIZE+x] |= 0x40; q.push_back((uint16_t)(y*SIZE+x)); } } };
    if(can_expand(src, cx, cy, cx, cy))
        Q::push(vis, queue, cx, cy);
    else
    {
        if(can_expand(src, cx, cy, cx + 1, cy)) Q::push(vis, queue, cx + 1, cy);
        if(can_expand(src, cx, cy, cx, cy + 1)) Q::push(vis, queue, cx, cy + 1);
    }
    while(head < queue.size())
    {
        int x = queue[head] % SIZE, y = queue[head] / SIZE;
        head++;
        vis[y*SIZE+x] |= 0x80;
        if(!can_expand(src, cx, cy, x, y))
            continue;
        for(int d = 0; d < 8; d++)
            Q::push(vis, queue, x + dx[d], y + dy[d]);
    }
}

/* 0x39866:40-55 surface (z 0) edge trimming from the raw cache origin (ox,oy) = ((leader-16)&0x3F8).
 * Ranges are [col0,col1) x [row0,row1). The X branch wins over the Y branches. */
inline void surface_ranges(uint16_t ox, uint16_t oy, int &col0, int &col1, int &row0, int &row1)
{
    col0 = 0; col1 = SIZE; row0 = 0; row1 = SIZE;
    if(ox == 0x3F0) col0 = 8;
    else if(ox == 0x3E0) col1 = 0x20;
    else if(oy >= 0x3F0) row0 = 0x400 - oy;
    else if(oy == 0x3E0 || oy == 0x3E8) row1 = 0x400 - oy;
}

/* 0x397A4 colour class: 3 damaging, 1 water+blocked, 2 blocked, 0 passable (indices into peer_tilemap). */
inline int colour_class(uint8_t flags1)
{
    if(flags1 & F1_DAMAGING) return 3;
    if(flags1 & F1_BLOCKING) return (flags1 & F1_WATER) ? 1 : 2;
    return 0;
}

} // namespace U6PeerView
#endif
