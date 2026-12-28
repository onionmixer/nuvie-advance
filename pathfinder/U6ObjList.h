#ifndef __U6ObjList_h__
#define __U6ObjList_h__
/* [U6 orig] Model of Ultima VI's object memory manager - the global linked list of object/actor records
 * whose order decides how can_move_to (0x25D7F, U6CanMoveTo.h) visits a square. Header-only, no engine types.
 * It is a line-by-line port of tools/compare/u6_objlist_model.py, which was checked against the real game
 * (dosbox-x dumps after loading the save: identical next table) and against the original machine code run in
 * Unicorn (tools/compare/u6_objlist_unicorn.py: thousands of random relocations, container moves, creations,
 * deletions and travels with window/cache changes - no mismatch). See docs/plan/28.
 *
 * Original state (ds = 0x3D85): next ds:BDDA (record 0x100 = sentinel, next[0x100] = first record), flags ds:A0AB
 * (& 0x18: 0 map, 8 container, 0x10 inventory, 0x18 readied; 0x20 temporary), position ds:6828 (3 bytes: map
 * x = w0 & 0x3FF, y = (w1 >> 2) & 0x3FF, z = b2 >> 4; contained: w0 = parent record), obj word ds:3548
 * (obj_n | frame << 10), qty ds:4EE4, 40x40 head cache ds:D8E7 at origin ds:BBC8/BBCA, free lists (actors
 * ds:BDD6/E6E2, objects ds:D5DA/E6E0), superchunk window ds:06E8/06F0/06F2, temporary-block flags ds:065C,
 * far scratch buffer (0xC00 x 8-byte records + 0xC00-word ordinal table). */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <map>
#include <vector>

#include "U6TerrainCache.h"

namespace U6ObjList {

// plan 112s: the tile numbers the flag tables answer: 2048, or the segment's 65536 while ds:6824 / B3EB / B3EF lead elsewhere
inline int &tile_limit() { static int n = 0x800; return n; }

static const int N = 0xC00;
static const int SENTINEL = 0x100;

struct Rec8 { uint8_t b[8]; };

/* Static data-segment tables read by the body helpers (bytes of game.exe's initial data segment; checked against
 * the exe and against a running game's memory by tools/compare/u6_objlist_unicorn.py / u6_objlist_check.py). */
static const int8_t DS_1A2[16] = { 0, 1, 1, 1, 0, -1, -1, -1,  -1, -1, 0, 1, 1, 1, 0, -1 };  // ds:01A2 dx[8], ds:01AA dy[8]
static const uint8_t DS_747[23] = { 0x7F, 0x00, 0xBF, 0x00, 0xDF, 0x00, 0xEF,              // ds:0747..
                                    0x00, 0x07, 0x05, 0x0C, 0x03, 0x09, 0x0B, 0x00,        // ds:074E..: tail frames
                                    0x01, 0x0D, 0x08, 0x00, 0x0A, 0x00, 0x00, 0x00 };
static const uint8_t DS_75E[8] = { 0x80, 0x00, 0x40, 0x00, 0x20, 0x00, 0x10, 0x5A };       // ds:075E
static const uint16_t DS_765[21] = { 0x5A, 0x3F, 0x4D, 0x37, 0x38, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x151, 0x80, 0x81, 0x53, 0x14F, 0x59, 0x5B, 0x5C };   // ds:0765 stackables (0x1B687)
static const uint16_t DS_7DD[33] = { 0x220, 0x221, 0x223, 0x224, 0x225, 0x226, 0x227, 0x22A, 0x22F, 0x230, 0x238, 0x254, 0x256, 0x255, 0x259, 0x262, 0x263, 0x264, 0x270, 0x271, 0x272, 0x273, 0x274, 0x275, 0x279, 0x27D, 0x27E, 0x27F, 0x280, 0x281, 0x2A2, 0x2A3, 0x2B9 };   // ds:07DD slot-2 tiles (0x1D766)
static const uint8_t DS_17CE[16] = { 0x08, 0x20, 0x10, 0x18, 0x1A, 0x0A, 0x22, 0x12,
                                     0x14, 0x1C, 0x0C, 0x24, 0x26, 0x16, 0x1E, 0x0E };      // ds:17CE dragon parts

/* 0x1D766: the readied slot class of a tile (basetile[type] + frame): 0 head, 1 neck, 2 weapon hand, 4 body, 5 other
 * hand, 7 feet, 8 two-handed, 9 ring, 0xFFFF not readiable. Shared by the model and U6Actor (plan 28 24). */
inline int slot_of_tile(int t)
{
    if(t == 0x21A || t == 0x21B) return 7;
    if(t == 600 || (0x37C < t && t < 0x380)) return 9;
    if(t == 0x219 || (0x24F < t && t < 0x253) || t == 0x217 || t == 0x101) return 1;
    if(!(t < 0x200 || 0x207 < t)) return 0;
    if(!(t < 0x210 || 0x216 < t) || t == 0x218 || t == 0x219 || t == 0x28C || t == 0x28E || t == 0x29D || t == 599) return 4;
    if(t == 0x228 || t == 0x229 || t == 0x231 || t == 0x235 || (0x22A < t && t < 0x22F)) return 8;
    if(!((t < 0x208 || 0x20F < t) && t != 0x222)) return 5;
    for(int i = 0; i < 0x21; i++) if(DS_7DD[i] == t) return 2;
    return 0xFFFF;
}

/* [U6 orig] plan 109i-42 §153: 0x1DA30's slot loop (1DA30_FUN_1d25_07e0.c:19-58) - the readied direct children, in chain
 * order, as (id, tile) fill the shown actor's cache E6E4[0..7], overwriting: a two-handed one (class 8) goes to slot 2
 * and marks slot 5 with 1; class 2 with slot 2 taken goes to 5, class 5 with slot 5 taken (or marked) to 2, a ring (9)
 * to 3, else 6. A record a later one overwrites stays readied without a slot. ids are the caller's, never 0 or 1; the
 * original writes a not-readiable class (0xFFFF) to E6E4[-1] (ds:E6E2) - that record gets no slot here. */
inline void rebuild_slots(const std::vector<std::pair<int, int> > &items, int cache[8])
{
    for(int k = 0; k < 8; k++) cache[k] = 0;
    for(size_t i = 0; i < items.size(); i++)
    {
        int s = slot_of_tile(items[i].second);
        if(s == 8) { s = 2; cache[5] = 1; }
        else if(s == 2 && cache[2] != 0) s = 5;
        else if(s == 5 && cache[5] != 0) s = 2;
        else if(s == 9) s = cache[3] == 0 ? 3 : 6;
        if(s >= 0 && s < 8)
            cache[s] = items[i].first;
    }
}

/* What the list did, in order, for the engine bridge: blocks merged in (file ordinal k -> record recs[k]), blocks
 * written out (ordinal k <- record recs[k]) and records freed. */
struct Event { char kind; int blk; std::vector<int> recs; int free0; int total; Event() : kind(0), blk(-1), free0(-1), total(-1) {} };   // L: free count before the read, records in the file

/* Supplies the original OBJBLK records of a block: blk < 0x40 surface superchunk (objblk<x><y>), blk 0x40..0x44
 * dungeon levels 1..5. Returns false when there is no such file. */
struct BlockSource
{
    virtual ~BlockSource() {}
    virtual bool read_block(int blk, std::vector<Rec8> &out) = 0;
};

class Mem
{
public:
    int16_t nxt[N];
    uint8_t flags[N];
    uint8_t pos[3 * N];
    uint16_t objw[N];
    uint16_t qty[N];
    int16_t cache[1600];
    int16_t bdd8;                    // ds:BDD8 = next[-1]
    int free_link;                   // plan 109 free L: a free record 0x1B59D linked into record 0 (the free chain runs there), -1 none
    int free_collide;                // plan 109 free L: an allocation reached that record (not translated past it)
    int recut;                       // plan 109 F4c-1: records a read wrote that its merge left outside the main list
    int merge_hang;                  // plan 109 free L F4-2: 0x1C098's merge (called by 0x1C2AF) never ends (a list cycle through the junction)
    int inv_hang;                    // plan 109 free L F4-2: the merge ended with a cycle - 0x1BFE7 never ends
    mutable int tail_cycle;          // plan 109 F4-2: tail() met a cycle of contained records (more than N steps)
    // plan 109 F4a-1a: a map create (0x1A867) took L - front: its splice closed a cycle through record 0; back: it cut the
    // records between L's old next and i4 out of the main list (dropped: not reachable, not free)
    int f4a_front, f4a_back, f4a_dropped_actors, f4a_dropped_objs, f4a_first, f4a_last;
    std::vector<char> dropped;
    int f4c_taken;                   // plan 109 F4c-2a: a map create handed out this cut actor record (a party member aboard)
    int f4d_taken;                   // plan 109 F4c-2d: the last cut object record a map create handed out (-1: none)
    // [U6 orig] plan 112r: block reads that took records of the main list and ended (0x1BFE7 cuts the cycle the merge left where an entry's
    // owner is off the list): the main list before the first, the actor records among them, how many
    std::vector<char> shared_live; std::vector<int> live_reads; int shared_reads = 0;
    std::vector<int> f4c_reads;      // plan 109 F4c-1: the cut actor records block reads handed out (the bridge takes them)
    // plan 109 §481 (codex): inside the schedule pass a relocation of a cut record (dropped, not reachable) whose 0x1AB25
    // finds no predecessor is the original's stationary result (0x1B392 returns -1 before any write; the callers go on) -
    // counted here, not as pred_fail; every other miss stays pred_fail
    bool reloc_cut_ok = false;
    std::vector<int> reloc_cut_miss;
    std::vector<int> reloc_cut_only;  // plan 109 §489 (codex): when not empty, only these records' misses are accepted
    // plan 109 §493: a deletion (0x1AC65) of a cut record (dropped, not reachable) whose 0x1AB25 finds no predecessor is the
    // original's defined result - the word 0, the record left linked (§414 / §448) - counted here, not as pred_fail
    bool del_cut_ok = false;
    mutable int pred_fail_rec = -1;   // (measurement: the last record whose predecessor search failed)
    int pred_miss_kept = -1;          // (measurement: record * 4 + kind - 1 del, 2 relocate, 3 into_container - of a counted miss)
    std::vector<int> del_cut_miss;
    // plan 112i: 0x333BB deletes by number - this record's missing predecessor is its defined result; pred_bound: a trial's
    // predecessor walk round a cycle is counted (the original never ends)
    int del_off = -1;
    bool pred_bound = false;
    mutable int pred_cycle = 0;
    static void (*&pred_endless())(int r) { static void (*f)(int) = 0; return f; }   // plan 113s S2: the same walk outside a bounded trial (never returns)
    mutable int head_hang = 0;       // plan 112h E: 0x197BA's walk from the last cached head went round a list cycle
    int area_hang;                   // plan 109 F4a-1a: 0x19DCD's walk went round a list cycle (more than 2N steps from 0x19E9E)
    long long a_steps;
    std::vector<int> alloc_log;      // plan 109 F4a/F4c stage 1: (ordinal or -1 for a create, record, kind) past the junction:
                                     // kind 0 free, 1 L, 2 a live actor record, 3 a live object record (F4d), 4 the chain's end (-1)
    // plan 109 §404 (F4e, a save's trial copy only: f4e_model): 0x1C098 takes "record -1" when the free chain has ended with
    // records still counted (1C0E6-1C17A, the old head in si): next[-1] is ds:BDD8 (bdd8), flags[-1] ds:A0AA = astat[255],
    // pos[-1] ds:6825..6827 (m1_pos), objw[-1] ds:3546 = the segment word of the worktype table's far pointer (m1_objw),
    // qty[-1] ds:4EE2 = the last word of the screen row table ds:4D54 (m1_qty). The read goes on from next[-1].
    // m1_parent_reads: a later read through a parent word -1 (0x1BE84 / 0x1B1EE read those cells): not modelled
    bool f4e_model = false;
    int m1_taken = 0, m1_objw = 0, m1_qty = 0;
    mutable int m1_parent_reads = 0;
    uint8_t m1_pos[3] = { 0, 0, 0 };
    int free_end;                    // plan 109 F4e: the free chain ended with free records counted (the original writes DS words
                                     // the model does not hold) - refused
    uint16_t qty_neg;                // ds:4EE2 = qty[-1] (plan 109i-40d2d: drawbridge / shovel write its high byte 4EE3)
    int bbc8, bbca;                  // cache origin
    int actor_free, actor_free_n, obj_free, obj_free_n;
    bool e6e2_written = false;       // plan 109 §513 C2a-3b: the slot cache wrote E6E4[-1] = ds:E6E2 (actor_free_n is then no length)
    int actor_free_len() const       // the actor free chain's length (bounded: a corrupted chain stops at 0x100 steps)
    {
        int n = 0;
        for(int a = actor_free; a >= 0 && a < 0x100 && n < 0x100; a = nxt[a]) n++;
        return n;
    }
    int slots[4], win_origin, win_level;
    int coord_mask;
    int prev_cache[3];
    U6TerrainCache::State terrain;   // process MAP/chunk state and current terrain cache, copied with Mem
    bool terrain_attached;          // a source-free legacy refresh requires a fresh attach/refill
    int tmp_flag[0x45];
    std::map<int, std::vector<Rec8> > tmp_files;
    uint8_t scratch[0x7800];
    // [U6 orig] plan 109i-42 §265 (S7e stage 2a): 0x1BA62's parent search reads es:[9E39 + 0x6000 + 2j] with a 16-bit
    // offset (9E39 = seg:0000), so a search past ordinal 0 walks the whole 64KB segment: [0, 0x7800) = scratch (the
    // 0x7900 buffer is the 176x176 map back buffer between operations, 1297E), [0x7800, 0x10000) = win_hi (the buffer's
    // tail and the allocations after it, §264). Every write-out operation starts with all of it unknown; its own
    // writes / reads are known; win_fill (§265 test, 2b / 2c later) may supply the rest.
    uint8_t win_hi[0x8800];
    uint8_t win_known[0x10000];
    void (*win_fill)(struct Mem &, void *);
    void *win_fill_ctx;
    int writer_hang, writer_undecided;           // the search found no match in a fully known window / met unknown memory
    int b3_residue;                              // §283: 0x1BA62's unwritten [bp-4] for this write-out (-1: not decided)
    bool walk_window;                            // §290: the window change comes from an on-foot step (0x2787E -> 0x1838C)
    int last_pred;                               // §290: the last 0x1AC65's 0x1AB25 result ([bp-2]), -2 none
    int walk_b3_used;                            // §290: the residue the last walk write-out used (-1 none; tests)
    int veh_b3;                                  // plan 109 F4c-1 A: a skiff step's write-out residue (-1: not decided)
    int na_tile;                                 // the last candidate tile next_at computed (0x199FF:0x19AFA [bp-8])
    std::vector<std::pair<int, int> > writer_log; // record, the found j (16 bits) or 0x10000 hang / 0x10001 undecided
    std::vector<int> reader_log;     // plan 109 S7e 3a: (record, j, offset, T, kind 0 found / 1 unknown / 2 outside) per odd ordinal
    int reader_unknown, reader_outside;
    mutable int reader_cycle;        // plan 109 S7e 3a: 0x1BE84 followed a parent cycle (the original hangs) / an outside parent
    mutable int reader_oob = 0;      // plan 109 §390: of those, the outside parents (other memory read: not a hang)
    bool win_keep;                   // plan 109 S7e 3a: the save's re-read keeps the writer's bytes (no second win_begin)
    std::vector<int> writer_unknown_o;            // §268: for each undecided search, the window offset of the unknown word
    int ub_events;                   // parent searches that left the ordinal table (original undefined behaviour)
    int last_spilled;
    // iterator state (0x19C1A / 0x199FF)
    int it_cur, it_second, dat0658;
    int it_bound = 0;                                    // plan 112q: > 0: next_at's skips left before it counts as a ring (it_ring; set by a caller that asks)
    bool it_ring = false;
    uint32_t it_key;
    const uint8_t *it_flags2;        // tileflag flags2 (2048 entries)
    const uint16_t *it_base;         // basetile per obj_n (1024 entries)
    // tables and state read by the body helpers
    const uint8_t *tf1tab, *tf2tab;  // tileflag1 / tileflag2 (2048 entries each, ds:B3EB / ds:8C46)
    const uint16_t *bttab;           // basetile (ds:6824)
    int level;                       // ds:2C5A current level
    uint8_t astat[0x100];            // ds:9FAB actor status (slime rule)
    mutable int uninit;              // the original would read an uninitialised local / a byte outside the known tables
    int hang;                        // 0x1AC65 met a child it cannot spill (0x1B26F / 0x1B59D refuse it): the original never returns
    mutable int pred_fail;           // 0x1AB25 found no predecessor: the list order is broken (seen at the map seam)
    int a_cur, a_stop, a_box[4];     // area iterator 0x19E9E/0x19DCD
    int dat0656;                     // ds:0656: the stack search skips readied records
    int dat065a;                     // ds:065A: 0x1B59D accepts an amulet (set by death 0x1AFFA / resurrection 0x1B112)
    // 0x1B26F side effects (plan 97); the defaults leave them off, as the engine bridge expects
    int dat04c0, dat04b3;            // ds:04C0 (0x92: the status view shows an inventory), ds:04B3 (its roster slot)
    uint8_t roster[16];              // ds:3533 party roster
    int ctr_x, ctr_y;                // ds:2C56 / 2C58 map centre
    int dat06e6;                     // ds:06E6: a moved actor's step side effects (movement flag bit 3, tile damage)
    uint8_t *move_flags;             // far *ds:4D4C (256 actors), used when dat06e6 != 0
    int last_in = -1, last_out = -1; // plan 114a: the block 0x1C2AF / 0x1C566 read last (ds:0718), the one 0x1C88A renamed last (ds:072A, 0740)
    int pend0;                       // plan 131 U8: ds:17B0 before the last 0x18361
    int dat033a, dat17b0;            // outputs: ds:033A (redraw the status view), word ds:17B0 (redraw the map)
    void (*tile_damage)(void *ctx, int r);   // 0x12F9B actor tile damage
    void *tile_damage_ctx;
    // plan 109i-42 §193: when set, each successful relocate puts its record here (a head before the body it pulls);
    // set only around one call by its owner and cleared at once (a copy or assignment of Mem copies the pointer)
    std::vector<int> *reloc_log;
    std::vector<Event> events;

    Mem() { memset(nxt, 0, sizeof(nxt)); memset(flags, 0, sizeof(flags)); memset(pos, 0, sizeof(pos));
            memset(objw, 0, sizeof(objw)); memset(qty, 0, sizeof(qty)); for(int i = 0; i < 1600; i++) cache[i] = -1;
            head_hang = 0; bdd8 = 0; free_link = -1; free_collide = 0; recut = 0; shared_live.clear(); live_reads.clear(); shared_reads = 0; merge_hang = 0; inv_hang = 0; tail_cycle = 0; free_end = 0; f4a_front = f4a_back = f4a_dropped_actors = f4a_dropped_objs = 0; f4a_first = f4a_last = -1; dropped.clear(); f4c_taken = -1; f4d_taken = -1; f4c_reads.clear(); taken.clear(); area_hang = 0; a_steps = 0; reader_unknown = reader_outside = 0; reader_cycle = 0; win_keep = false; qty_neg = 0; bbc8 = bbca = 0; coord_mask = 0x3FF; prev_cache[0] = prev_cache[1] = prev_cache[2] = -1;
            terrain_attached = false;
            memset(tmp_flag, 0, sizeof(tmp_flag)); memset(scratch, 0, sizeof(scratch)); ub_events = 0; last_spilled = -1;
            memset(win_hi, 0, sizeof(win_hi)); memset(win_known, 0, sizeof(win_known)); win_fill = 0; win_fill_ctx = 0; writer_hang = writer_undecided = 0; b3_residue = -1; walk_window = false; last_pred = -2; walk_b3_used = -1; veh_b3 = -1; na_tile = -1;
            it_cur = -1; it_second = 0; dat0658 = 0; it_key = 0; it_flags2 = 0; it_base = 0;
            tf1tab = tf2tab = 0; bttab = 0; level = 0; memset(astat, 0, sizeof(astat)); uninit = 0; pred_fail = 0; hang = 0; dat0656 = 0; dat065a = 0;
            dat04c0 = dat04b3 = 0; memset(roster, 0, sizeof(roster)); ctr_x = ctr_y = 0; dat06e6 = 0; move_flags = 0;
            dat033a = dat17b0 = pend0 = 0; tile_damage = 0; tile_damage_ctx = 0; reloc_log = 0;
            a_cur = a_stop = -1; a_box[0] = a_box[1] = a_box[2] = a_box[3] = 0; init_lists(); }

    void set_tables(const uint8_t *tileflag1, const uint8_t *tileflag2, const uint16_t *basetile)
    { tf1tab = tileflag1; tf2tab = tileflag2; bttab = basetile; }
    int dsc(int off)                 // signed byte of the known ds tables; anything else is outside the model
    {
        if(off >= 0x1A2 && off < 0x1B2) return DS_1A2[off - 0x1A2];
        uninit++; return 0;
    }
    int dsb(int off)
    {
        if(off >= 0x747 && off < 0x75E) return DS_747[off - 0x747];
        if(off >= 0x75E && off < 0x766) return DS_75E[off - 0x75E];
        if(off >= 0x17CE && off < 0x17DE) return DS_17CE[off - 0x17CE];
        uninit++; return 0;
    }
    int tf1(int r) const
    {
        if(!tf1tab || !bttab) return 0;
        int t = (bttab[objw[r] & 0x3FF] + (objw[r] >> 10)) & 0xFFFF;
        return (t >= 0 && t < tile_limit()) ? tf1tab[t] : 0;
    }

    static int s16(int v) { v &= 0xFFFF; return (v & 0x8000) ? v - 0x10000 : v; }
    int w0(int r) const { return pos[3 * r] | pos[3 * r + 1] << 8; }
    int w1(int r) const { return pos[3 * r + 1] | pos[3 * r + 2] << 8; }
    int X(int r) const { return w0(r) & 0x3FF; }
    int Y(int r) const { return (s16(w1(r)) >> 2) & 0x3FF; }
    int Z(int r) const { return pos[3 * r + 2] >> 4; }
    int parent(int r) const { return s16(w0(r)); }
    void set_w0(int r, int v) { pos[3 * r] = v & 0xFF; pos[3 * r + 1] = (v >> 8) & 0xFF; }
    void set_map_pos(int r, int z, int y, int x)
    {
        pos[3 * r + 2] = (z << 4) & 0xFF;
        set_w0(r, x);
        int w = w1(r) | (y << 2);
        pos[3 * r + 1] = w & 0xFF; pos[3 * r + 2] = (w >> 8) & 0xFF;
    }

    // ---- 0x1CFDD
    void init_lists()
    {
        for(int i = 0; i < 0xBFF; i++) nxt[i] = i + 1;
        nxt[0xBFF] = -1; nxt[0xFF] = -1;
        actor_free = 0xE0; actor_free_n = 0x20;
        obj_free = 0x101; obj_free_n = 0xAFF;
        nxt[SENTINEL] = -1;
        for(int i = 0; i < 4; i++) slots[i] = -1;
        win_level = -1; win_origin = -1;
    }

    // ---- 0x1B1EE
    // plan 112o: a ring of parent words (a thing made of L in a bag inside L) without p on it - the original never ends: counted
    mutable int desc_ring = 0;
    mutable const char *ring_site = NULL;                // plan 112p: the original's walk that never ends (NULL: 0x1B1EE)
    void ring(const char *site) const { desc_ring++; if(!ring_site) ring_site = site; }
    // [U6 orig] plan 112p: a creation past the junction overwrites whatever record is at the free chain's head - what it was
    // (alloc_kind: 1 L, 2 / 3 a live actor / object record, 5 a cut one) and the parent word it had (-1: on the map), for the binder
    struct Taken { int kind, parent; };
    std::map<int, Taken> taken;
    std::vector<char> taken_live;                        // plan 112q: the main list before the last such creation
    int taken_kind(int r) const { std::map<int, Taken>::const_iterator i = taken.find(r); return i == taken.end() ? 0 : i->second.kind; }
    void take(int i, int kind)
    {
        if(kind < 1 || kind == 4) { taken.erase(i); return; }
        Taken t = { kind, (flags[i] & 0x18) ? parent(i) : -1 };
        taken[i] = t;
        taken_live = live_set();
        if(kind == 5)
        {
            if(dropped.empty()) dropped.assign(N, 0);    // (plan 113i: cut_actor)
            dropped[i] = 0;
            if(i < 0x100) { if(f4a_dropped_actors > 0) f4a_dropped_actors--; }
            else if(f4a_dropped_objs > 0) f4a_dropped_objs--;
        }
        if(i < 0x100) f4c_taken = i;
        else if(kind == 5) f4d_taken = i;
    }
    // after the splice (nxt[i] = nxt[place], nxt[place] = i; the old predecessor still leads to i): a record of the main list closes a
    // cycle or cuts out what was between; a cut one behind a cut place stays outside (it is in the square cache / its parent's walk)
    void took(int i, int kind, const std::vector<int> &before)
    {
        if(kind == 1 || kind == 2 || kind == 3)
        {
            if(main_cycle()) f4a_front++;
            else { f4a_back++; mark_cut(before); }
        }
        else if(kind == 5 && !reachable(i)) { dropped[i] = 1; if(i < 0x100) f4a_dropped_actors++; else f4a_dropped_objs++; }
    }
    int is_desc(int p, int r) const
    {
        for(int n = 0;; n++)
        {
            if(r < 0 || r >= N) { m1_parent_reads++; return 0; }   // plan 109 §404: a parent word outside the records
            if((flags[r] & 0x18) == 0) return 0;
            r = parent(r);
            if(r == p) return 1;
            if(n > N) { desc_ring++; return 0; }
        }
    }
    // plan 112o: the same question asked by the bridge itself, not one of the original's walks: nothing is counted
    bool below(int p, int r) const
    {
        for(int n = 0; n <= N && r >= 0 && r < N && (flags[r] & 0x18); n++) { r = parent(r); if(r == p) return true; }
        return false;
    }

    // ---- 0x1BE84
    // plan 109 S7e 3a: one parent walk of 0x1BE84 - a cycle (the original never ends) or a parent outside the records
    // (the original reads other memory) is not modelled: counted, the walk stops
    int up_contained(int i) const
    {
        for(int n = 0; i >= 0 && i < N && (flags[i] & 0x18) == 8; n++)
        {
            if(n > N) { reader_cycle++; return i; }
            i = parent(i);
        }
        if(i < 0 || i >= N) { reader_cycle++; reader_oob++; return 0; }
        return i;
    }
    int cmp(int p1, int p2) const
    {
        if(p2 == -1) return 1;
        int i1 = p2;
        if(p1 != -1)
        {
            i1 = up_contained(i1);
            int i2 = p1;
            i2 = up_contained(i2);
            if((flags[i1] & 0x18) == 0 || (flags[p1] & 0x18) != 0)
            {
                if((flags[i2] & 0x18) == 0 || (flags[p2] & 0x18) != 0)
                {
                    if(flags[i1] & 0x10) { i1 = parent(i1); if(i1 < 0 || i1 >= N) { reader_cycle++; reader_oob++; i1 = 0; } }
                    if(flags[i2] & 0x10) { i2 = parent(i2); if(i2 < 0 || i2 >= N) { reader_cycle++; reader_oob++; i2 = 0; } }
                    int d = Y(i1) - Y(i2);
                    if(d == 0) d = X(i1) - X(i2);
                    if(d == 0) d = Z(i2) - Z(i1);
                    if(i1 != i2) return d;
                    if((flags[i1] & 0x18) == 0) return -1;
                    if((flags[i2] & 0x18) != 0) return d;
                    return 1;
                }
                return 1;
            }
        }
        return -1;
    }

    // ---- 0x197BA
    int head_tent(int mode, int y, int x) const
    {
        // [U6 orig] x / y are 16-bit words: the key is packed from them unsigned and they are compared signed
        // (0x19865 / 0x19883 jle / jl, 0x198F2-0x19911 jl / jge), so 0xFFFF counts as -1 (plan 94)
        int ux = x & 0xFFFF, uy = y & 0xFFFF;
        x = s16(ux); y = s16(uy);
        int u1 = (ux - bbc8) & 0x3FF, u2 = (uy - bbca) & 0x3FF;
        if(u1 < 0x28 && u2 < 0x28)
        {
            int i5 = u2 * 0x28 + u1, i4 = i5;
            if(mode == 0)
            {
                i4 = cache[i5];
                if(i4 < 0)
                {
                    while(i5 < 0x63F && cache[i5] == -1) i5++;
                    i4 = cache[i5];
                }
                if(i4 >= N) { uninit++; return -1; }     // plan 113s S2: a cell written through an altered pointer: no record's number
                return i4;
            }
            for(;;) { i4--; if(i4 < 0 || cache[i4] != -1) break; }
            while(i5 < 0x63F && cache[i5] == -1) i5++;
            i4 = (i4 < 0) ? SENTINEL : cache[i4];
            if(i4 < 0 || i4 >= N) { uninit++; return SENTINEL; }   // plan 113s S2: a cell written through an altered pointer (FFxx): the words before the table
            int round = 0;
            for(;;)
            {
                int i3;
                for(;;)
                {
                    i3 = i4;
                    i4 = nxt[i3];
                    if(i4 < 0) return i3;
                    if(i4 == cache[i5]) return i3;
                    if((flags[i4] & 0x18) == 0) break;
                }
                int u = Y(i4);
                if(y < u) return i3;
                if(u == y && X(i4) >= x) return i3;
                if(++round > 2 * N) { head_hang++; return i3; }   // plan 112r: a list cycle here too - it never ends
            }
        }
        int b12 = ux & 0xFF, b11 = ((ux >> 8) | (uy << 2)) & 0xFF, b10 = ((uy << 2) >> 8) & 0xFF;
        int lim_y = (bbca + 0x27) & 0x3FF, lim_x = (bbc8 + 0x27) & 0x3FF;
        int cur = SENTINEL;
        if(lim_y < y || (lim_y == y && lim_x < x))
        {
            int i4 = 0x63F;
            while(i4 >= 0 && cache[i4] == -1) i4--;
            if(i4 >= 0) cur = cache[i4];
            if(cur < 0 || cur >= N) { uninit++; return SENTINEL; }   // (as above)
        }
        int e = nxt[cur];
        int steps = 0;
        while(e >= 0)
        {
            // [U6 orig] plan 112h E: 197BA's loop ends only at a later square or -1 - round a cycle below it, never
            if(++steps > 2 * N) { head_hang++; break; }
            if((flags[e] & 0x18) == 0)
            {
                int bb2 = pos[3 * e + 2] & 0xF;
                if(bb2 > b10) break;
                if(bb2 == b10)
                {
                    int bb1 = pos[3 * e + 1];
                    if(bb1 > b11) break;
                    if(bb1 == b11 && pos[3 * e] >= b12) break;
                }
            }
            cur = e;
            e = nxt[e];
        }
        if(mode == 0) cur = nxt[cur];
        return cur;
    }

    // ---- 0x1B220
    int tail(int p) const
    {
        if(p < 0) return -1;
        int i3 = p, res = p, n = 0;
        while(nxt[i3] >= 0 && (flags[nxt[i3]] & 0x18) != 0)
        {
            if(++n > N) { tail_cycle++; return res; }   // plan 109 F4-2: only a cycle walks more than N records
            i3 = nxt[i3];
            if(is_desc(p, i3)) res = i3;
        }
        return res;
    }

    // ---- 0x1AB25
    int pred(int r) const
    {
        int i = ((flags[r] & 0x18) == 0) ? head_tent(1, Y(r), X(r)) : parent(r);
        int n = 0;
        while(i >= 0 && nxt[i] != r)
        {
            if(++n > N)
            {   // more steps than records: a cycle without r
                if(pred_bound || !pred_endless()) { pred_cycle++; return -1; }
                pred_endless()(r);
            }
            i = nxt[i];
        }
        if(i < 0) { pred_fail++; pred_fail_rec = r; }
        return i;
    }

    // ---- 0x1AB95
    void cache_update(int new_head, int removed, int z, int y, int x)
    {
        if((flags[removed] & 0x18) != 0) return;
        int m = (z == 0) ? 0x3FF : 0xFF;
        int u2 = (x - bbc8) & m, u1 = (y - bbca) & m;
        if(u2 < 0x28 && u1 < 0x28 && cache[u1 * 0x28 + u2] == removed)
        {
            // [U6 orig] after a failed predecessor search the new head is next[-1] (ds:BDD8): any word - the original
            // reads its flags wherever that lands (undefined; counted, not read here)
            if(new_head >= N) { uninit++; return; }
            if(new_head >= 0 && (flags[new_head] & 0x18) == 0 && (X(new_head) != x || Y(new_head) != y))
                cache[u1 * 0x28 + u2] = -1;
            else
                cache[u1 * 0x28 + u2] = new_head;
        }
    }

    // ---- 0x1C38C
    void cache_rebuild()
    {
        for(int i = 0; i < 1600; i++) cache[i] = -1;
        int n = 0;
        for(int r = nxt[SENTINEL]; r >= 0; r = nxt[r])
        {
            if(++n > N) { inv_hang++; return; }          // plan 112r: a cycle - this walk never ends
            if((flags[r] & 0x18) == 0)
            {
                int u3 = (X(r) - bbc8) & 0x3FF, u1 = (Y(r) - bbca) & 0x3FF;
                if(u3 < 0x28 && u1 < 0x28 && cache[u1 * 0x28 + u3] == -1) cache[u1 * 0x28 + u3] = r;
            }
        }
    }

    // ---- 0x1D03D
    void insert_actors()
    {
        int local_4 = SENTINEL;
        for(int i = 0; i < 0x100; i++)
        {
            unlinked[i] = objw[i] == 0 && i > 0 && i < 0xE0;
            if(objw[i] == 0) { if(i > 0xDF) local_4 = i; continue; }
            if(i > 0xDF)
            {
                if(local_4 == SENTINEL) actor_free = i + 1; else nxt[local_4] = i + 1;
                actor_free_n--;
            }
            int c = SENTINEL;
            while(nxt[c] >= 0) { if(cmp(i, nxt[c]) >= 0) break; c = nxt[c]; }
            nxt[i] = nxt[c]; nxt[c] = i;
        }
    }

    uint8_t wbyte(int o) const { return o < 0x7800 ? scratch[o] : win_hi[o - 0x7800]; }
    void wset(int o, uint8_t v) { if(o < 0x7800) scratch[o] = v; else win_hi[o - 0x7800] = v; win_known[o] = 1; }
    void win_begin() { memset(win_known, 0, sizeof(win_known)); if(win_fill) win_fill(*this, win_fill_ctx); }   // writer_log: cleared by its reader
    void put_table(int k, int v) { int o = 0x6000 + 2 * k; wset(o, v & 0xFF); wset(o + 1, (v >> 8) & 0xFF); }

    // ---- 0x1C098
    std::vector<int> load_merge(const std::vector<Rec8> &records)
    {
        int count = (int)records.size();
        for(int k = 0; k < count && 8 * k + 8 <= 0x6000; k++) for(int i = 0; i < 8; i++) wset(8 * k + i, records[k].b[i]);
        std::vector<int> table(count > 0 ? count : 1, 0);
        std::vector<char> live(free_link >= 0 ? N : 0, 0);  // plan 109 free L F4-0: the live records before this read
        if(free_link >= 0)
            for(int i = nxt[SENTINEL], n = 0; i >= 0 && i < N && n <= N; i = nxt[i], n++) live[i] = 1;
        int k = 0;
        for(;;)
        {
            int i4 = obj_free;
            // (plan 109 §404: the chain's end written through a table entry -1 lands on ds:BDD8 - 1C0DD / 1C1DB)
            if(count <= k) { if(k == count && count > 0) { if(table[k - 1] >= 0) nxt[table[k - 1]] = -1; else bdd8 = -1; } break; }
            if(obj_free_n == 0)
            {
                table[k] = -1; put_table(k, -1);
                if(k != 0) { if(table[k - 1] >= 0) nxt[table[k - 1]] = -1; else bdd8 = -1; }
                count = k;
                break;
            }
            if(free_link >= 0)
            {
                // plan 109 F4a/F4c stage 1: what this ordinal receives; F4e: the chain's end with records counted
                int kind = alloc_kind(obj_free, &live);
                const bool walked = kind == 5 && (dropped.empty() || !dropped[obj_free]);
                // (an ordinary free record this read has just written is none; one it passes again after such a take is handed out again)
                if(walked && std::find(table.begin(), table.begin() + k, obj_free) != table.begin() + k && std::find(live_reads.begin(), live_reads.end(), obj_free) == live_reads.end()
                   && std::find(f4c_reads.begin(), f4c_reads.end(), obj_free) == f4c_reads.end()) kind = 0;
                alloc_log.push_back(k); alloc_log.push_back(obj_free); alloc_log.push_back(kind);
                // plan 109 F4a-1d / F4c-1: a cut object record (kind 5, >= 0x100) is read into as the original does; a cut
                // actor record (a party member aboard) once - the member becomes this ordinal's object (the bridge's B)
                // (L itself, kind 1, is overwritten too - the chain can pass it several times: every such ordinal aliases L)
                if(kind == 2 || kind == 3)
                {
                    shared_reads++; if(shared_live.empty()) shared_live = live;
                    if(kind == 2) live_reads.push_back(obj_free);
                }
                if(kind == 5 && walked) live_reads.push_back(obj_free);   // plan 113i: that actor is the entry now, as a live one's
                else if(kind == 5 && obj_free >= 0x100) dropped[obj_free] = 0;
                else if(kind == 5) { dropped[obj_free] = 0; f4c_reads.push_back(obj_free); }
            }
            if(obj_free == -1 && f4e_model)
            {
                // [U6 orig] plan 109 §404: record -1 (see m1_*) - the entry goes into the DS cells before the tables, the
                // free head becomes ds:BDD8's word, the read goes on
                m1_taken++;
                table[k] = -1; put_table(k, -1);
                obj_free = s16(bdd8);
                obj_free_n--;
                const uint8_t *rec = records[k].b;
                astat[0xFF] = rec[0];
                m1_pos[0] = rec[1]; m1_pos[1] = rec[2]; m1_pos[2] = rec[3];
                m1_objw = rec[4] | rec[5] << 8;
                m1_qty = rec[6] | rec[7] << 8;
                if((astat[0xFF] & 0x18) == 8)
                {
                    const int ord = m1_pos[0] | m1_pos[1] << 8;     // 1C17E-1C1B1 on ds:6825
                    int T;
                    if(ord < k) T = table[ord];
                    else
                    {
                        const int j = s16(ord);
                        bool known = false;
                        T = table_word(j, known);
                        if(!known) { ub_events++; reader_unknown++; T = -1; }
                    }
                    m1_pos[0] = T & 0xFF; m1_pos[1] = (T >> 8) & 0xFF;
                }
                k++;
                continue;
            }
            if(obj_free < 0 || obj_free >= N)
            {
                free_end++; uninit++;                    // the original's next[-1] / payload writes land in DS words not modelled
                table[k] = -1; put_table(k, -1);
                if(k != 0) nxt[table[k - 1]] = -1;
                count = k;
                break;
            }
            table[k] = obj_free; put_table(k, obj_free);
            obj_free_n--;
            obj_free = nxt[obj_free];
            const uint8_t *rec = records[k].b;
            flags[i4] = rec[0];
            pos[3 * i4] = rec[1]; pos[3 * i4 + 1] = rec[2]; pos[3 * i4 + 2] = rec[3];
            objw[i4] = rec[4] | rec[5] << 8;
            qty[i4] = rec[6] | rec[7] << 8;
            if((flags[i4] & 0x18) == 8)
            {
                int ord = w0(i4);                     // a parent ordinal; out of range only after the writer's search
                if(ord < k) set_w0(i4, table[ord]);
                else
                {
                    // [U6 orig] plan 109 S7e 3a: 0x1C17E-0x1C1B1 read the parent word at (0x6000 + 2j) & 0xFFFF of the
                    // buffer (after table[k] is written: j == k gives the record itself) - known bytes only
                    int j = s16(ord), o = (0x6000 + 2 * j) & 0xFFFF;
                    bool known = false;
                    int T = table_word(j, known);
                    int kind = !known ? 1 : (T < 0 || T >= N) ? 2 : 0;
                    reader_log.push_back(i4); reader_log.push_back(j); reader_log.push_back(o); reader_log.push_back(T); reader_log.push_back(kind);
                    if(kind == 0) set_w0(i4, T);
                    else { ub_events++; if(kind == 1) reader_unknown++; else reader_outside++; set_w0(i4, -1); }
                }
            }
            k++;
        }
        if(count == 0) return std::vector<int>();
        std::vector<int> loaded(table.begin(), table.begin() + count);
        for(size_t q = 0; !shared_live.empty() && q < loaded.size(); q++) if(loaded[q] >= 0) shared_live[loaded[q]] = 1;   // (plan 112r: 0x1BFE7 can cut these too)
        int i4 = table[0];
        long long steps = 0;                             // plan 109 free L F4-2: a cycle makes 0x1C2AF run for ever
        for(;;)
        {
            int i5 = SENTINEL, i6 = i4; bool b3 = false;
            for(;;)
            {
                if(i5 < 0 || i6 < 0) { remark_cut(loaded); return loaded; }
                if(++steps > (long long)N * N) { merge_hang++; return loaded; }
                int r = cmp(i6, nxt[i5]);
                if(r < 0) { i5 = nxt[i5]; i4 = i6; }
                else
                {
                    int i2 = nxt[i5];
                    nxt[i5] = i6;
                    for(int w = 0;; w++)
                    {
                        if(nxt[i6] < 0 || cmp(nxt[i6], i2) < 1) break;
                        if(cmp(nxt[i6], i6) > 0) { b3 = true; break; }
                        if(w > N) { merge_hang++; return loaded; }
                        i6 = nxt[i6];
                    }
                    i4 = nxt[i6];
                    nxt[i6] = i2;
                    i5 = i2;
                    if(b3) break;
                }
                i6 = i4;
                // plan 109 F4e: i5 == -1 here (i5 = i2 at the end of a run) reads next[-1] = ds:BDD8 as the original
                if(i5 == -1) { if(bdd8 < 0) { bdd8 = i4; i5 = -1; } }
                else if(nxt[i5] < 0) { nxt[i5] = i4; i5 = -1; }
            }
        }
    }

    // plan 109 F4c-1: past the free L junction a read's records (taken from the free chain, which runs into L) can stay
    // outside the main list after the merge - the same cut state as F4a-1b's (their chain runs into L, nxt[0x100] does not
    // reach them): marked again (load_merge cleared the mark of a cut record it read, :470); bookkeeping only (alloc_kind
    // 5, the bridge's frame / parking), object records only
    void remark_cut(const std::vector<int> &loaded)
    {
        if(free_link < 0) return;
        const std::vector<char> lv = live_set();
        int added = 0;
        for(size_t q = 0; q < loaded.size(); q++)
        {
            const int r = loaded[q];
            if(r < 0x100 || r >= N || lv[r]) continue;
            if(dropped.empty()) dropped.assign(N, 0);
            if(!dropped[r]) { dropped[r] = 1; added++; }
        }
        if(!added) return;
        recut += added;
        int n = 0;
        for(int r = 0x100; r < N; r++) if(dropped[r]) n++;
        f4a_dropped_objs = n;
    }

    // ---- 0x1BFE7
    void fix_inventory()
    {
        int c = SENTINEL;
        long long steps = 0;                             // plan 109 F4-2 (codex): cmp(L, L) == -1 lets the merge end with a cycle
        while(nxt[c] >= 0)
        {
            if(++steps > (long long)N * N) { inv_hang++; return; }
            int i1 = nxt[c];
            if(flags[i1] & 0x10)
            {
                int owner = parent(i1);
                if(owner < 0 || owner >= N) { uninit++; return; }   // plan 112r: next[owner] is another word of the data segment (0x1C01F, 0x1C066 writes it)
                int i2 = nxt[owner];
                while(i2 >= 0 && (flags[i2] & 0x18) != 0 && i2 != i1)
                {
                    if(++steps > (long long)N * N) { inv_hang++; return; }
                    i2 = nxt[i2];
                }
                if(i2 != i1)
                {
                    const int tc = tail_cycle;
                    int t1 = tail(i1), t3 = tail(owner);
                    if(tail_cycle != tc) { inv_hang++; return; }
                    nxt[c] = nxt[t1]; nxt[t1] = nxt[t3]; nxt[t3] = i1;
                    i1 = c;
                }
            }
            c = i1;
        }
    }

    // ---- blocks
    bool block_records(BlockSource &src, int blk, std::vector<Rec8> &out)
    {
        out.clear();
        if(tmp_flag[blk]) { std::map<int, std::vector<Rec8> >::iterator it = tmp_files.find(blk); if(it != tmp_files.end()) out = it->second; return true; }
        if(!src.read_block(blk, out)) return false;
        if(out.size() > 0xC00) out.resize(0xC00);
        return true;
    }
    void load_block(BlockSource &src, int blk)
    {
        std::vector<Rec8> recs;
        last_in = blk;
        if(block_records(src, blk, recs) && !recs.empty()) { Event e; e.kind = 'L'; e.blk = blk; e.free0 = obj_free_n; e.total = (int)recs.size(); e.recs = load_merge(recs); events.push_back(e); }
    }

    int table_word(int j, bool &known) const
    {
        const int o = (0x6000 + 2 * j) & 0xFFFF;                 // even: o + 1 <= 0xFFFF
        known = win_known[o] && win_known[o + 1];
        return s16(wbyte(o) | wbyte(o + 1) << 8);
    }

    // ---- 0x1BA62
    bool serialise(int k, int r, std::vector<Rec8> &out)
    {
        uint8_t f = flags[r];
        if(f & 0x18)
        {
            if(parent(r) < 0x100) { if((f & 0x18) == 8) flags[r] = (f & 0xE7) | 0x10; }
            else flags[r] = (f & 0xE7) | 8;
        }
        Rec8 rec;
        rec.b[0] = flags[r];
        rec.b[1] = pos[3 * r]; rec.b[2] = pos[3 * r + 1]; rec.b[3] = pos[3 * r + 2];
        rec.b[4] = objw[r] & 0xFF; rec.b[5] = objw[r] >> 8;
        rec.b[6] = qty[r] & 0xFF; rec.b[7] = qty[r] >> 8;
        if(8 * k + 8 <= 0x6000) for(int i = 0; i < 8; i++) wset(8 * k + i, rec.b[i]);   // 1BA62 writes the entry before the search
        if((flags[r] & 0x18) == 8)
        {
            int j = k, n = 0; bool kn = false;
            for(;;)
            {
                const int w = table_word(j, kn);
                if(!kn) { writer_undecided++; writer_log.push_back(std::make_pair(r, 0x10001)); writer_unknown_o.push_back((0x6000 + 2 * j) & 0xFFFF); return false; }
                if(w == parent(r)) break;
                j = s16(j - 1);
                if(++n > 0x8000) { writer_hang++; writer_log.push_back(std::make_pair(r, 0x10000)); return false; }   // every word read: 0x1BB34 never ends
            }
            rec.b[1] = j & 0xFF; rec.b[2] = (j >> 8) & 0xFF;   // byte 3: an uninitialised stack byte in the original
            // byte 3 in the buffer: the low byte of [bp-4] (1BB5B copies 3 bytes from bp-6); 1BA62 never writes [bp-4] and
            // 1BD48 calls nothing else between its calls, so it is the stack's leftover - 0 in the measured Save (dosbox
            // run3: all 26 contained entries, and SS:FF90 = 0). The file's byte 3 is left as before (recorded, §265)
            // §283 (§266 measured): with the residue decided, the file and the buffer get it (dosbox run4 / Unicorn pre3c-d)
            if(b3_residue >= 0) rec.b[3] = b3_residue & 0xFF;
            if(8 * k + 8 <= 0x6000) { wset(8 * k + 1, rec.b[1]); wset(8 * k + 2, rec.b[2]); wset(8 * k + 3, b3_residue >= 0 ? b3_residue & 0xFF : 0); }
            writer_log.push_back(std::make_pair(r, j & 0xFFFF));
        }
        out.push_back(rec);
        objw[r] = 0;
        return true;
    }

    // ---- 0x1BD48 / 0x1C473 (blk = level + 0x3F for dungeons)
    void unload(int blk)
    {
        int di = 0; std::vector<Rec8> out; Event ev; ev.kind = 'U'; ev.blk = blk;
        int prev = SENTINEL, si = nxt[SENTINEL];
        while(di < 0xC00 && si >= 0)
        {
            bool hit;
            if((flags[si] & 0x18) != 0) hit = false;
            else if(blk < 0x40)
                hit = Z(si) == 0 && (w0(si) & 0x380) == (blk & 7) << 7 && ((s16(w1(si)) >> 2) & 0x380) == (blk & 0x38) << 4;
            else
                hit = Z(si) == blk - 0x3F;
            if(!hit) { prev = si; si = nxt[si]; continue; }
            if(si < 0x100) prev = si;
            else { put_table(di, si); if(!serialise(di, si, out)) { uninit++; if(writer_hang) return; } ev.recs.push_back(si); di++; obj_free_n++; }   // §276: a hang stops here
            int var6;
            for(;;)
            {
                var6 = si;
                si = nxt[si];
                if(si >= 0 && (flags[si] & 0x18) != 0)
                {
                    if(di < 0xC00) { put_table(di, si); if(!serialise(di, si, out)) { uninit++; if(writer_hang) return; } ev.recs.push_back(si); di++; }
                    obj_free_n++;
                    continue;
                }
                break;
            }
            nxt[var6] = obj_free;
            obj_free = nxt[prev];
            nxt[prev] = si;
        }
        tmp_files[blk] = out;
        tmp_flag[blk] = 1;
        events.push_back(ev);
    }

    bool on_free(int r) const
    {
        for(int i = obj_free, n = 0; i >= 0 && i < N && n < obj_free_n; i = nxt[i], n++) if(i == r) return true;
        return false;
    }
    // ---- 0x1AE6A
    bool outside(int r, int z, int y, int x) const
    {
        return X(r) < x - 0x14 || x + 0x14 <= X(r) || Y(r) < y - 0x14 || y + 0x14 <= Y(r) || Z(r) != z;
    }
    void cleanup(int z, int y, int x)
    {
        y &= coord_mask; x &= coord_mask;
        for(int i = 0xE0; i < 0x100; i++)
            if(objw[i] != 0 && outside(i, z, y, x) && (flags[i] & 0x20)) del(i);
        int r = nxt[SENTINEL];
        while(r >= 0)
        {
            int nx = nxt[r];
            if((flags[r] & 0x18) == 0 && outside(r, z, y, x))
            {
                if((flags[r] & 0x20) == 0 && objw[r] != 0)
                {
                    if((objw[r] & 0x3FF) == 0x14F && (flags[r] & 0x40)) flags[r] &= 0xBF;
                }
                else
                {
                    // [U6 orig] plan 112j: nx was read before the deletion - behind a serpent's / large body's head it can be
                    // its own part, by now on the free chain: the walk goes on along that chain, and 0x1AC65 on a record of
                    // word 0 there finds no predecessor (0x1AB25 -1) and links nothing: defined, not a broken order
                    // (plan 112k: a written-out container there spills its things - 0x1B26F of a child starts at the container and finds it)
                    const bool gone = r >= 0x100 && objw[r] == 0 && on_free(r);
                    const int pf = pred_fail, pk = pred_miss_kept, hh = head_hang;
                    last_spilled = -1;
                    del(r);
                    // plan 113s S3c-5: so is a record of the main list whose bytes were altered - its place there is not its square's,
                    // 0x197BA starts behind it: word 0, but it stays on the list (1ADCF) and the next cleanup deletes it again
                    if(last_pred < 0 && pred_fail == pf + 1 && pred_fail_rec == r && head_hang == hh
                       && (gone || (r >= 0x100 && reachable(r)))) { pred_fail = pf; pred_miss_kept = pk; }
                    if(last_spilled >= 0) nx = last_spilled;
                }
            }
            r = nx;
        }
    }

    // ---- 0x19D00
    int first_child(int r) const
    {
        int c = nxt[r];
        if(c >= 0 && (flags[c] & 0x18) != 0 && parent(c) == r) return c;
        return -1;
    }

    // [U6 orig] plan 113o O5: ds:3533[ds:04B3], the member whose inventory the status view shows; past the 16th the bytes behind the
    // roster: ds:3543, the worktype pointer (past_slot, the bridge's), the records' words. -1: not known
    static int (*&past_slot())(int) { static int (*f)(int) = NULL; return f; }
    int b3_who() const
    {
        const int k = dat04b3 & 0xFFFF;
        if(k < 16) return roster[k];
        if(k >= 21 && k < 256) return (objw[(k - 21) >> 1] >> (((k - 21) & 1) * 8)) & 0xFF;
        return k < 21 && past_slot() ? past_slot()(k) : -1;
    }
    // ---- 0x1AC65
    bool del(int r)
    {
        if(r < 0) return true;
        last_spilled = -1;
        // [U6 orig] 0x1AC7D-0x1AC9A (plan 99): deleting a record inside the inventory the status view shows makes
        // that view redraw - before the 0x19C return
        if(dat04c0 == 0x92)
        {
            const int k = b3_who();
            if(k >= 0) { if(is_desc(k, r)) dat033a = 1; }
            else uninit++;
        }
        int t = objw[r] & 0x3FF;
        if(t == 0x19C) return true;
        if(r < 0x100)
        {
            const size_t e0 = events.size();
            if(t == 0x176 || t == 0x19C || t > 0x1A9 || t == 0x19B) body(1, Y(r), X(r), r);
            else if(t == 0x19D) serpent(1, Y(r), X(r), r);
            for(size_t e = e0; e < events.size(); e++) if(events[e].kind == 'D') events[e].blk = r;   // plan 112k: a part of r
        }
        if((flags[r] & 0x18) != 0) cut_note(r);
        for(;;)
        {
            int c = first_child(r);
            if(c < 0) break;
            last_spilled = c;
            int moved = (flags[r] & 0x18) == 0 ? relocate(c, Z(r), Y(r), X(r)) : into_container(flags[r] & 0x18, parent(r), c);
            if(moved < 0) { hang++; return false; }   // the original loops for ever here (a child it cannot move, e.g. 0x4C)
            if(free_link >= 0 && r < 0x100 && t == 0 && (flags[r] & 0x18) == 0)
            {   // [U6 orig] plan 113i: 0x1AE6A's walk runs on through the actor free chain: a deleted actor's record a block read gave things
                Event f; f.kind = 'F'; f.blk = r; f.recs.push_back(c); f.recs.push_back(X(r)); f.recs.push_back(Y(r)); f.recs.push_back(Z(r)); events.push_back(f);
            }
        }
        objw[r] = 0;
        int i1 = pred(r);
        if(i1 < 0 && del_cut_ok && r >= 0 && r < N && !dropped.empty() && dropped[r] && !reachable(r) && pred_fail > 0)
            { pred_fail--; del_cut_miss.push_back(r); }
        else if(i1 < 0 && r == del_off && pred_fail > 0) pred_fail--;   // plan 112i
        else if(i1 < 0 && pred_fail > 0 && ((t != 0 && off_chain(r)) || free_miss(r))) pred_fail--;   // plan 112e / 113h (word 0: 0x1AE6A's walk comes to the free records on the main list)
        else if(i1 < 0) pred_miss_kept = r * 4 + 1;
        last_pred = i1;                                  // §290: 0x1ADCA mov [bp-2], ax
        if(i1 >= 0)
        {
            nxt[i1] = nxt[r];
            if(r < 0x100) { nxt[r] = actor_free; actor_free = r; actor_free_n++; }
            else { nxt[r] = obj_free; obj_free = r; obj_free_n++; }
        }
        cache_update(i1 >= 0 ? nxt[i1] : bdd8, r, Z(r), Y(r), X(r));   // next[-1] is ds:BDD8
        Event e; e.kind = 'D'; e.blk = -1; e.recs.push_back(r); e.recs.push_back(t); events.push_back(e);   // record, its type
        if(t == 0x177) slime();
        return true;
    }

    // ---- 0x2F7E3: r and every record after it in the chain that is in a container / inventory and below r
    //      (0x1B1EE) carry flag 0x01 (ok to take); used by cmd_get on the selected record, even a deleted one
    bool ok_all(int r) const
    {
        if(r < 0 || !(flags[r] & 1)) return false;
        for(int s = nxt[r]; s >= 0 && (flags[s] & 0x18) && is_desc(r, s); s = nxt[s])
            if(!(flags[s] & 1)) return false;
        return true;
    }
    // ---- 0x2F82E: the same walk, setting flag 0x01
    // [U6 orig] plan 109i-40d2a: 0x2F82E(-1) after a failed creation - flags[-1] is ds:A0AA (actor 0xFF's status byte),
    // next[-1] is ds:BDD8; the walk marks while the record is held / contained and 0x1B1EE(si, -1) holds. Returns the
    // records it marked.
    std::vector<int> mark_neg()
    {
        std::vector<int> out;
        astat[0xFF] |= 1;
        for(int s = bdd8; s >= 0 && s < N && (flags[s] & 0x18) && is_desc(-1, s); s = nxt[s])
            { flags[s] |= 1; out.push_back(s); }
        return out;
    }
    void mark_ok(int r)
    {
        if(r < 0) return;
        flags[r] |= 1;
        int n = 0;
        for(int s = nxt[r]; s >= 0 && (flags[s] & 0x18) && is_desc(r, s); s = nxt[s])
        {
            flags[s] |= 1;
            if(++n > N) { ring("0x2F82E"); return; }     // plan 112p: a thing made inside itself
        }
    }

    // plan 109 F4a/F4c stage 1: the kind of the record the allocator hands out past the junction (before it is overwritten)
    int alloc_kind(int r, const std::vector<char> *live) const
    {
        if(r < 0 || r >= N) return 4;
        if(r == free_link && (dropped.empty() || !dropped[r])) return objw[r] != 0 || reachable(r) ? 1 : 0;   // (plan 112f R5: 0: deleted since, an ordinary free one)
        if(!dropped.empty() && dropped[r]) return 5;    // plan 109 F4a-1a: cut out of the main list by the L create (back)
        bool lv = live ? (*live)[r] != 0 : reachable(r);
        if(lv) return r < 0x100 ? 2 : 3;
        if(cut_actor(r)) return 5;
        return 0;
    }
    // [U6 orig] plan 113i: an actor's record with a word that no list holds, without a mark: 0x1B26F puts a walking actor behind the
    // square cache's record - a cut one: the actor (and its things) leaves the main list too
    bool cut_actor(int r) const { return free_link >= 0 && r >= 1 && r < 0x100 && objw[r] != 0 && !reachable(r) && !actor_on_free(r); }
    // plan 109 free L F4-0: r is reachable from the main list's head (a live record, actors included) - the allocator
    // 0x197A3 checks only the free count, so after the junction it hands out live records
    // plan 109 S7e restore: the records in the main list (free records may keep stale payload after a load, 0x1CFDD)
    std::vector<char> live_set() const
    {
        std::vector<char> v(N, 0);
        for(int i = nxt[SENTINEL], n = 0; i >= 0 && i < N && n <= N; i = nxt[i], n++) v[i] = 1;
        return v;
    }
    bool reachable(int r) const
    {
        int i = nxt[SENTINEL];
        for(int n = 0; i >= 0 && i < N && n <= N; n++) { if(i == r) return true; i = nxt[i]; }
        return false;
    }
    // plan 109 free L: r is on the free chain (obj_free -> nxt)
    bool on_free_chain(int r) const
    {
        int i = obj_free;
        for(int n = 0; i >= 0 && n < N; n++) { if(i == r) return true; i = nxt[i]; }
        return false;
    }

    // ---- 0x1B59D
    int into_container(int state, int par, int r)
    {
        if(r < 0 || par < 0) return -1;
        if((objw[r] & 0x3FF) == 0x4C && dat065a == 0) return -1;   // amulet only while 0x1AFFA / 0x1B112 set ds:065A
        if(r == par || is_desc(r, par)) return -1;
        cut_note(r);
        int i1 = pred(r), i2 = tail(r);
        if(i1 < 0) pred_miss_kept = r * 4 + 3;
        if(i1 < 0) bdd8 = nxt[i2]; else nxt[i1] = nxt[i2];
        nxt[i2] = nxt[par];
        nxt[par] = r;
        cache_update(i1 < 0 ? bdd8 : nxt[i1], r, Z(r), Y(r), X(r));
        flags[r] = (flags[r] & 0xE7) | state;
        set_w0(r, par);
        return r;
    }

    // ---- 0x1A867 / 0x1A968 / 0x1AA00
    int create_on_map(int z, int y, int x, int q, int fl, int ow)
    {
        int m = (z == 0) ? 0x3FF : 0xFF; x &= m; y &= m;
        if(obj_free_n < 1) return -1;
        int kind_taken = -1;
        if(free_link >= 0)
        {
            const int kind = alloc_kind(obj_free, NULL);
            kind_taken = kind;
            alloc_log.push_back(-1); alloc_log.push_back(obj_free); alloc_log.push_back(kind);
            // plan 109 F4c-2a / 2d / F4d: a cut actor record or a cut object record is handed out as the original does
            // (below) - a cut object's children keep its number as their parent but stay cut (the new object's walk
            // follows its new next, not them)
            // (plan 109 §407: every cut actor record is handed out as the first was - the original knows no "once")
            if(kind == 4) { free_end++; uninit++; return -1; }
        }
        int i = obj_free, i4 = head_tent(1, y, x);
        // [U6 orig] plan 109 F4a-1a: 0x1A867 splices L after i4 (1A867:34-35: nxt[L] = nxt[i4], nxt[i4] = L) while L stays
        // where it was in the main list - i4 before L or L itself closes a cycle (codex), i4 after L cuts the records between
        // [U6 orig] plan 109 §456 / 112p: a live record (kind 3, 2: an actor's) - 0x1A867 splices it the same way (1A867:23-34: the
        // free head advances, the payload, nxt[i] = nxt[i4], nxt[i4] = i; no unlink from its old predecessor): the same cycle /
        // cut follows, also with an insertion point outside the main list (a head inside a cut: what follows it comes back)
        std::vector<int> before;
        if(kind_taken >= 1 && kind_taken <= 3) chain(before);
        take(i, kind_taken);
        obj_free = nxt[obj_free]; obj_free_n--;
        flags[i] = fl | 0x20; set_map_pos(i, z, y, x); objw[i] = ow; qty[i] = q;
        nxt[i] = nxt[i4]; nxt[i4] = i;
        // [U6 orig] 0x1A867 writes the object's flags / position / word / quantity into record i, an actor's too (its actor arrays
        // stay), and splices it in as a map record: its old children (nxt[i] before) stay where they were
        took(i, kind_taken, before);
        int u2 = (x - bbc8) & 0x3FF, u5 = (y - bbca) & 0x3FF;
        if(u2 < 0x28 && u5 < 0x28) cache[u5 * 0x28 + u2] = i;
        return i;
    }
    // the main list was `before` (chain()) and has been spliced again without a cycle: what it lost is marked
    void mark_cut(const std::vector<int> &before)
    {
        std::vector<int> after; chain(after);
        std::vector<char> in(N, 0);
        for(size_t q = 0; q < after.size(); q++) if(after[q] >= 0 && after[q] < N) in[after[q]] = 1;
        // plan 109 §407: a later take of L - the records an earlier take cut and nothing re-linked are still outside
        // the main list (0x1A867 changes only next[L] and next[i4]): their marks stay; the counts are recounted
        std::vector<char> old; old.swap(dropped);
        dropped.assign(N, 0);
        if((int)old.size() == N)
            for(int r = 0; r < N; r++) if(old[r] && !in[r]) dropped[r] = old[r];
        f4a_first = -1;
        for(size_t q = 0; q < before.size(); q++)
            if(before[q] >= 0 && before[q] < N && !in[before[q]])
            {
                dropped[before[q]] = 1;
                if(f4a_first < 0) f4a_first = before[q];
                f4a_last = before[q];
            }
        f4a_dropped_actors = f4a_dropped_objs = 0;
        for(int r = 0; r < N; r++) if(dropped[r]) { if(r < 0x100) f4a_dropped_actors++; else f4a_dropped_objs++; }
    }
    // plan 112o: the marks after steps that spliced records of the main list without unlinking them (a cut actor's death): what the
    // main list reaches is in it again, what it lost (live0) and record extra are out of it; an old mark stays (2: no object)
    void remark(const std::vector<char> &live0, int extra)
    {
        if(dropped.empty()) dropped.assign(N, 0);
        const std::vector<char> l = live_set();
        f4a_dropped_actors = f4a_dropped_objs = 0;
        for(int r = 0; r < N; r++)
        {
            if(l[r]) dropped[r] = 0;
            else if(!dropped[r] && objw[r] != 0 && (live0[r] || r == extra)) dropped[r] = 1;
            if(dropped[r]) { if(r < 0x100) f4a_dropped_actors++; else f4a_dropped_objs++; }
        }
    }
    // [U6 orig] plan 113i: a thing in an actor's record (never an actor) is about to be unlinked from its holder's run. Made while the
    // record was in use, it has a second predecessor, which leads to it still: what followed it there leaves the main list. The list
    // before that, for the marks (U6ObjListBridge::a_settle, remark)
    std::vector<char> cut_live0;
    void cut_note(int r) { if(free_link >= 0 && r >= 0 && r < 0x100 && cut_live0.empty()) cut_live0 = live_set(); }
    bool main_cycle() const                              // the main list never ends
    {
        int i = nxt[SENTINEL], n = 0;
        while(i >= 0 && i < N && n <= N) { i = nxt[i]; n++; }
        return n > N;
    }
    // [U6 orig] plan 112n: the caller of create_in handles a record 0x1A968 takes over: L (in the main list) or a cut object record
    bool in_l_ok = false;
    int create_in(int par, int q, int fl, int ow)
    {
        if(obj_free_n < 1) return -1;
        int kind = 0;
        if(free_link >= 0)
        {
            kind = alloc_kind(obj_free, NULL);
            alloc_log.push_back(-1); alloc_log.push_back(obj_free); alloc_log.push_back(kind);
            if(!in_l_ok && (kind == 1 || kind == 2 || kind == 3 || (kind == 5 && (dropped.empty() || dropped[obj_free] != 2)))) free_collide++;   // plan 109 free L F4-0 (5: F4a-1a)
            if(kind == 4) { free_end++; uninit++; return -1; }
        }
        int i = obj_free;
        // [U6 orig] plan 109 F4c-1 / 112p: 0x1A968 overwrites the record i, whatever it is (a cut or live one, an actor's, the
        // parent's own); nxt[i] = nxt[par] below leaves its old children where they were in the chain
        std::vector<int> before;
        if(kind >= 1 && kind <= 3) chain(before);
        take(i, kind);
        obj_free = nxt[obj_free]; obj_free_n--;
        flags[i] = (ow == 0x18C) ? fl : (fl | 0x20);
        set_w0(i, par); objw[i] = ow; qty[i] = q;
        nxt[i] = nxt[par]; nxt[par] = i;
        // [U6 orig] plan 112n: 0x1A968 does not unlink a record of the main list from its old place either (as 0x1A867, F4a-1a): its
        // old predecessor still leads to it, it to the parent's old next. A parent at or before it: a cycle; behind it: the records
        // from its old next to the parent are cut out, it stays in the main list under a parent that is not
        took(i, kind, before);
        return i;
    }
    // [U6 orig] 0x1A968 (plan 110c-4): 0x1A970-0x1A986 set ds:033A when the status view (ds:04C0 == 0x92) shows the
    // parent's inventory (roster[ds:04B3] == par), before the allocation; then create_in
    int create_1a968(int par, int q, int fl, int ow)
    {
        if(dat04c0 == 0x92)
        {
            const int k = b3_who();
            if(k >= 0) { if(k == (par & 0xFFFF)) dat033a = 1; }
            else uninit++;
        }
        return create_in(par, q, fl, ow);
    }
    bool omon = false;                                   // plan 112r: the head may be an object record
    int create_actor(int z, int y, int x, int ow)
    {
        int m = (z == 0) ? 0x3FF : 0xFF; x &= m; y &= m;
        if(actor_free_n == 0 || actor_free < 0) return -1; // [U6 orig] 1AA00.c 21-24: E6E2 != 0 and the head BDD6 >= 0 (C2a-3b)
        if(actor_free >= 0x100 && !omon) { uninit++; return -1; }   // plan 112f R3b / 112r: an object record as an actor (U6ObjListBridge::omon_make)
        int i = actor_free, i3 = head_tent(1, y, x);
        // [U6 orig] plan 112q: past the junction the head can be a record in use or a cut one - 0x1AA00 looks at the count and the
        // head's sign only (1AA00:20-39), the splice is 0x1A867's; the next head is next[i] before it
        const int kind = free_link >= 0 ? alloc_kind(i, NULL) : 0;
        std::vector<int> before;
        if(kind >= 1 && kind <= 3) chain(before);
        take(i, kind);
        actor_free = nxt[actor_free]; actor_free_n--;
        flags[i] = 0x21; set_map_pos(i, z, y, x); objw[i] = ow; qty[i] = 1;
        if(i < 0x100) astat[i] = 0;                      // [U6 orig] 0x1AA5B: the status byte ds:9FAB (plan 106; past the table: omon_record)
        nxt[i] = nxt[i3]; nxt[i3] = i;
        took(i, kind, before);
        int u2 = (x - bbc8) & 0x3FF, u4 = (y - bbca) & 0x3FF;
        if(u2 < 0x28 && u4 < 0x28) cache[u4 * 0x28 + u2] = i;
        return i;
    }

    // [U6 orig] plan 112e: after Armageddon the schedule pass writes the word of a record that stays on the actor free chain
    // (0x27FE6 after a failed 0x1B26F). 0x1AB25 finds no predecessor for it on the map chain and returns -1 (defined): its
    // relocation writes nothing, its deletion (0x1AC65) clears the word and leaves the links. Set by the bridge
    bool ghost_ok = false;
    // [U6 orig] plan 112m: 0x1D03D links no record whose word is 0. The start save's record 189 has a schedule all the same: 0x27FE6
    // gives it the sleeper's word 0x92 on its bed - a record with a word off the map chain, as those above
    bool unlinked[0x100] = {};
    bool off_chain(int r) const { return r >= 0 && r < 0x100 && ((ghost_ok && actor_on_free(r)) || unlinked[r]) && !reachable(r); }   // (plan 112r: past the junction the actor free chain can run through the main list)
    // [U6 orig] plan 113h: a deleted actor's record that was a thing leaves the main list running into the actor free chain, and what
    // followed it is on no list - but still in the square cache. 0x197BA starts below the window at the cache's last record: from
    // there 0x1AB25 meets no record of the main list any more and returns -1, for a record the main list does reach as well
    bool free_miss(int r) const { return ghost_ok && actor_on_free(r); }
    bool actor_on_free(int r) const
    {
        if(r < 0 || r >= 0x100) return false;
        int a = actor_free;
        for(int n = 0; a >= 0 && a < N && n <= N; a = nxt[a], n++) if(a == r) return true;
        return false;
    }

    // ---- 0x1B26F
    int relocate(int r, int z, int y, int x)
    {
        if(r < 0) return -1;
        // [U6 orig] 0x1B281: moving a record inside the inventory the status view shows makes that view redraw
        if(dat04c0 == 0x92)
        {
            const int k = b3_who();
            if(k >= 0) { if(is_desc(k, r)) dat033a = 1; }
            else uninit++;
        }
        int t = objw[r] & 0x3FF;
        if(t == 0x4C) return -1;
        int dx = X(r) - x, dy = Y(r) - y;              // before masking, as in the original
        if(t == 0x19D && r < 0x100)
        {
            int f = objw[r] >> 10;
            if(!((dx == 0 || dy == 0) && (dx != 0 || dy != 0) && abs(dx) < 2 && abs(dy) < 2
                 && (dsc(0x1A2 + f) != dx || dsc(0x1AA + f) != dy)))
                return -1;
        }
        int m = (z == 0) ? 0x3FF : 0xFF; x &= m; y &= m;
        int oz = Z(r), oy = Y(r), ox = X(r);
        int i3 = pred(r);
        if(i3 < 0)
        {
            if(reloc_cut_ok && r >= 0 && r < N && !dropped.empty() && dropped[r] && !reachable(r) && pred_fail > 0
               && (reloc_cut_only.empty() || std::find(reloc_cut_only.begin(), reloc_cut_only.end(), r) != reloc_cut_only.end()))
                { pred_fail--; reloc_cut_miss.push_back(r); }
            else if(pred_fail > 0 && (off_chain(r) || free_miss(r))) pred_fail--;   // plan 112e / 113h
            else pred_miss_kept = r * 4 + 2;
            return -1;
        }
        // [U6 orig] 0x1B39C: the old or the new square within 5 of the map centre makes the map redraw (signed)
        {
            int lx = s16(ctr_x - 5), hx = s16(ctr_x + 5), ly = s16(ctr_y - 5), hy = s16(ctr_y + 5);
            if((lx <= ox && ox <= hx && ly <= oy && oy <= hy) || (lx <= x && x <= hx && ly <= y && y <= hy))
                dat17b0 = 1;
        }
        if((flags[r] & 0x18) != 0) cut_note(r);
        int i7 = tail(r);
        nxt[i3] = nxt[i7];
        cache_update(nxt[i3], r, oz, oy, ox);
        i3 = head_tent(1, y, x);
        nxt[i7] = nxt[i3]; nxt[i3] = r;
        flags[r] &= 0xE7;
        set_map_pos(r, z, y, x);
        int u6 = (x - bbc8) & 0x3FF, u8 = (y - bbca) & 0x3FF;
        if(u6 < 0x28 && u8 < 0x28) cache[u8 * 0x28 + u6] = r;
        if(reloc_log) reloc_log->push_back(r);         // plan 109i-42 §193: before 0x1A62D moves the body (0x1B52E)
        if(t == 0x177) slime();
        else if(t == 0x19D && r < 0x100) serpent(0, oy, ox, r);
        else if(r < 0x100 && (t == 0x176 || t == 0x19B || t == 0x19C || t > 0x1A9)) body(0, oy, ox, r);
        else if(t == 0x165) objw[r] &= 0x3FF;
        // [U6 orig] 0x1B578: a moved actor gets its step side effects unless ds:06E6 is 0 (teleports)
        if(r < 0x100 && dat06e6)
        {
            if(move_flags) move_flags[r] &= 0xF7;
            else uninit++;
            if(tile_damage) tile_damage(tile_damage_ctx, r);
        }
        return r;
    }

    // ---- 0x1A62D: large bodies (mode 0: follow the head that came from (y, x); mode 1: delete)
    void body(int mode, int y, int x, int r)
    {
        int hx = X(r), hy = Y(r), hz = Z(r);
        int b1 = tf1(r);
        int la = objw[r] & 0x3FF;
        if(la == 0x176) la = 0x1A9;
        int l4 = (la == 0x19B) ? (((objw[r] >> 10) & 6) >> 1) : 0;
        for(int d = 0; d < 8; d++)
        {
            if(!(la == 0x1A9 || ((d & 1) == 0 && (b1 & dsb(0x75E + d)) != 0))) continue;
            int c;
            if(la == 0x19B) c = dragon_find(l4 << 1, d, hz, y, x);
            else
            {
                c = first_at(hz, dsc(0x1AA + d) + y, dsc(0x1A2 + d) + x, tf2tab, bttab);
                while(c >= 0 && (c < 0x100 || (objw[c] & 0x3FF) != la ||
                      ((la != 0x1A9 || (objw[c] >> 12) != d) && (la == 0x1A9 || (tf1(c) & dsb(0x75E + (d ^ 4))) == 0))))
                    c = next_at();
            }
            if(c >= 0)
            {
                if(mode == 0) relocate(c, hz, dsc(0x1AA + d) + hy, dsc(0x1A2 + d) + hx);
                else del(c);
            }
        }
    }

    // ---- 0x1A5B1
    int dragon_find(int p1, int d, int z, int y, int x)
    {
        int want = dsb(0x17CE + (d >> 1) + (p1 & 6) * 2);
        int c = first_at(z, dsc(0x1AA + d) + y, dsc(0x1A2 + d) + x, tf2tab, bttab);
        while(c >= 0)
        {
            if((objw[c] & 0x3FF) == 0x19B && ((objw[c] >> 10) & 0x3E) == want) return c;
            c = next_at();
        }
        return -1;
    }

    static int dir4(int b, int keep)
    {
        if(b & 0x80) return 4;
        if(b & 0x40) return 6;
        if(b & 0x20) return 0;
        if(b & 0x10) return 2;
        return keep;
    }

    // ---- 0x1A17E: silver serpent chain (mode 0: the head came from (y, x); mode 1: delete)
    void serpent(int mode, int y, int x, int r)
    {
        int l10 = r, le = r, l1c = x, l1a = y;
        int b1 = tf1(r), lc = b1;
        int la = dir4(b1, -1);
        if(la < 0) { uninit++; la = 0; }
        int l8 = la;
        int u3 = X(r), u4 = Y(r), bz = Z(r);
        if(x < u3) { l8 = 2; lc |= 0x40; }
        else if(u3 < x) { l8 = 6; lc |= 0x10; }
        else if(y < u4) { l8 = 4; lc |= 0x20; }
        else if(u4 < y) { l8 = 0; lc |= 0x80; }
        objw[r] = ((objw[r] & 0x3FF) + l8 * 0x400) & 0xFFFF;
        int l12 = (qty[r] >> 8) + 1;
        int l4 = -1;
        for(;;)
        {
            int c = first_at(bz, l1a - dsc(0x1AA + la), l1c - dsc(0x1A2 + la), tf2tab, bttab);
            while(c >= 0)
            {
                if(c > 0xFF && (objw[c] & 0x3FF) == 0x19D && (qty[c] >> 8) == l12 && (qty[c] & 0xFF) == r)
                {
                    le = l10;
                    l4 = objw[c] >> 10;
                    l12++;
                    qty[c] = (qty[c] & 0xFF) | ((l12 & 0xFF) << 8);
                    l1c = X(c); l1a = Y(c);
                    la = dir4(tf1(c) & dsb(0x747 + la), la);
                    l10 = c;
                    if(mode != 0) del(c);
                    break;
                }
                c = next_at();
            }
            if(l4 < 0 && c >= 0) uninit++;
            if(c < 0 || ((l4 < 0 ? 0 : l4) & 0xF) < 8)
            {
                if(mode == 0)
                {
                    if(le != r)
                    {
                        int d = dir4(tf1(le) & dsb(0x747 + (((objw[l10] >> 10) & 0xF) ^ 5)), -1);
                        int add = d == 4 ? 0x400 : d == 6 ? 0xC00 : d == 0 ? 0x1400 : d == 2 ? 0x1C00 : -1;
                        if(add >= 0) objw[le] = (objw[le] & 0x3FF) + add;
                    }
                    if(l10 != r)
                    {
                        if(le == r) objw[l10] = ((objw[l10] & 0x3FF) + ((objw[r] >> 10) + 1) * 0x400) & 0xFFFF;
                        else objw[l10] = ((objw[l10] & 0x3FF) + dsb(0x74E + (lc >> 4)) * 0x400) & 0xFFFF;
                        relocate(l10, bz, y, x);
                        qty[l10] = (qty[l10] & 0xFF) | ((((qty[r] >> 8) + 1) & 0xFF) << 8);
                    }
                }
                return;
            }
        }
    }

    // ---- stacks (plan 28 2b)
    static int stack_class(int w)                       // 0x1B687: the full word (a framed record is class 0)
    {
        if(w == 0x58) return 4;
        for(int i = 0; i < 21; i++) if(DS_765[i] == w) return 2;
        return 0;
    }
    int units(int r) const                              // 0x1B6BD
    {
        int c = stack_class(objw[r]);
        return c == 4 ? qty[r] : c == 2 ? (qty[r] & 0xFF) : 1;
    }
    int slot(int r) const                               // 0x1D766
    {
        if(!bttab) return 0xFFFF;
        return slot_of_tile(bttab[objw[r] & 0x3FF] + (objw[r] >> 10));
    }
    int find_stack(int quality, int t, int par)         // 0x19FA2 + 0x19EF7 (quality < 0: any)
    {
        if(par < 0) return -1;
        int c = nxt[par];
        if(!(c >= 0 && (flags[c] & 0x18) != 0 && w0(c) == (par & 0xFFFF))) return -1;
        int res = -1, cur = c, n = 0;
        for(;;)
        {
            if(++n > N) { ring("0x19EF7"); return -1; }  // plan 112p: an actor's record inside itself
            if(cur < 0 || res >= 0 || (flags[cur] & 0x18) == 0) return res;
            if(w0(cur) == (par & 0xFFFF) && (objw[cur] & 0x3FF) == t && (quality < 0 || (qty[cur] >> 8) == quality)
               && (dat0656 == 0 || (flags[cur] & 0x18) == 0x10 || (flags[cur] & 0x18) == 8))
                res = cur;
            cur = nxt[cur];
        }
    }
    // ---- 0x21B03(par, t, q): the first record after par, while it is in a container / inventory and below par (0x1B1EE),
    //      of type t and quality q (0: any) - a trap 0x151 / 0x16 inside a bag of the chest counts (plan 106)
    int find_desc(int par, int t, int q)
    {
        if(par < 0 || par >= N) { uninit++; return -1; }
        for(int si = nxt[par], guard = 0; si >= 0; si = nxt[si])
        {
            if(si >= N || ++guard > N) { uninit++; return -1; }
            if((flags[si] & 0x18) == 0)
                return -1;
            int p = si, below = 0;                       // 0x1B1EE(par, si)
            for(int k = 0; (flags[p] & 0x18) != 0; k++)
            {
                p = parent(p);
                if(p < 0 || p >= N || k > N) { uninit++; return -1; }
                if(p == par) { below = 1; break; }
            }
            if(!below)
                return -1;
            if((objw[si] & 0x3FF) == t && (q == 0 || (qty[si] >> 8) == q))
                return si;
        }
        return -1;
    }
    int next_child(int par, int r) const { return child_from(par, nxt[r]); }   // 0x19D59 after first_child
    int child_from(int par, int c) const                 // 0x19D59 with ds:06FB = c
    {
        for(; c >= 0; c = nxt[c])
        {
            if((flags[c] & 0x18) == 0) return -1;
            // [U6 orig] 0x19D86-0x19DAB (plan 99): with ds:0656 set only unreadied records (0x10 / 0x08) count
            if(w0(c) == (par & 0xFFFF) && (dat0656 == 0 || (flags[c] & 0x18) == 0x10 || (flags[c] & 0x18) == 8)) return c;
        }
        return -1;
    }
    int add_stack(int qword, int t, int par)            // 0x1B701
    {
        if(par < 0) return -1;
        int q = s16(qword) >> 8, n = qword & 0xFF;
        int cls = stack_class(t), state, r = -2;
        if(par < 0x100)
        {
            state = 0x10;
            if(t == 0x4C)
            {
                state = 0x18;
                for(r = first_child(par); r >= 0; r = next_child(par, r))
                    if((flags[r] & 0x18) == 0x18 && slot(r) == 1) { flags[r] = (flags[r] & 0xE7) | 0x10; break; }
            }
        }
        else state = 8;
        if(cls == 4)
        {
            r = find_stack(-1, t, par);
            if(r < 0) r = create_1a968(par, 0, state | 1, t);
            if(r >= 0) qty[r] = (qty[r] + qword) & 0xFFFF;
        }
        else if(cls == 2)
        {
            dat0656 = 1;
            r = find_stack(q >= 0 ? (q & 0xFF) : q, t, par);
            dat0656 = 0;
            while(n != 0)
            {
                if(r < 0) r = create_1a968(par, (q & 0xFF) << 8, state | 1, t);
                if(r < 0) return r;
                int lo = qty[r] & 0xFF;
                if(lo + n < 0x91) { qty[r] = (qty[r] & 0xFF00) | ((lo + n) & 0xFF); n = 0; }
                else { n -= 0x90 - lo; qty[r] = (qty[r] & 0xFF00) | 0x90; r = -1; }
            }
        }
        else
        {
            for(int k = 0; k < n; k++)
            {
                r = create_1a968(par, (q & 0xFF) << 8, state | 1, t);
                if(r < 0) break;
            }
        }
        if(r == -2) { uninit++; r = -1; }
        return r;
    }
    int subtract(int qword, int t, int par)             // 0x1B8B8
    {
        if(par < 0) return -1;
        int q = s16(qword) >> 8, cls = stack_class(t);   // sar: a quality >= 0x80 is negative and never equals the stored byte
        int need = cls == 4 ? qword : (qword & 0xFF);
        int r = first_child(par);
        bool changed = false;
        int steps = 0;
        for(;;)
        {
            for(;;)
            {
                if(++steps > N) { ring("0x1B8B8"); return -1; }   // plan 112p: an actor's record inside itself
                if(r < 0 || (flags[r] & 0x18) == 0 || !is_desc(par, r)) { subtract_033a(changed, par); return r; }
                if((objw[r] & 0x3FF) == t && (cls == 4 || q == 0 || (qty[r] >> 8) == q)) break;
                r = nxt[r];
            }
            int u = units(r);
            if(s16(need) < s16(u)) break;   // 0x1B944 jl: signed 16-bit (a gold word >= 0x8000 is negative)
            need = (need - u) & 0xFFFF;
            int nx = nxt[r];
            del(r);
            changed = true;
            r = nx;
        }
        if(cls == 4) qty[r] = (qty[r] - need) & 0xFFFF;
        else if(cls == 2) qty[r] = (qty[r] & 0xFF00) | (((qty[r] & 0xFF) - need) & 0xFF);
        subtract_033a(true, par);
        return r;
    }
    // [U6 orig] 0x1B9C1-0x1B9DE (plan 99): after a change, the owner being the roster member the status view shows
    // (a plain comparison, not 0x1B1EE) makes that view redraw
    void subtract_033a(bool changed, int par)
    {
        if(!changed || dat04c0 != 0x92) return;
        const int k = b3_who();
        if(k >= 0) { if(k == (par & 0xFFFF)) dat033a = 1; }
        else uninit++;
    }
    int create_dispatch(int qword, int frame, int t, const uint8_t pos3[3], int fl)   // 0x1A80C
    {
        if((fl & 0x18) == 0)
        {
            int x = pos3[0] | (pos3[1] & 3) << 8, y = ((pos3[1] | pos3[2] << 8) >> 2) & 0x3FF, z = pos3[2] >> 4;
            return create_on_map(z, y, x, qword, fl, (frame << 10) | t);
        }
        return create_1a968(pos3[0] | pos3[1] << 8, qword, fl, (frame << 10) | t);
    }

    // ---- 0x19FFD
    int actor_at(int y, int x, int start) const
    {
        for(int i = start < 1 ? 1 : start; i < 0x100; i++)
            if(objw[i] != 0 && (astat[i] & 0x10) == 0 && X(i) == x && Y(i) == y && Z(i) == level) return i;
        return -1;
    }

    // ---- 0x1A081 (slime frames; payload only)
    void slime()
    {
        for(int i = 0xE0; i < 0x100; i++)
        {
            if((objw[i] & 0x3FF) != 0x177 || (astat[i] & 0x10) != 0) continue;
            int ux = X(i), uy = Y(i), bits = 0, bit = 1;
            for(int d = 0; d < 8; d += 2)
            {
                int x3 = dsc(0x1A2 + d) + ux, y4 = dsc(0x1AA + d) + uy;
                for(int a = actor_at(y4, x3, 0xE0); a >= 0; a = actor_at(y4, x3, a + 1))
                    if((objw[a] & 0x3FF) == 0x177 && (astat[a] & 0x10) == 0) { bits |= bit; break; }
                bit <<= 1;
            }
            objw[i] = ((objw[i] & 0x3FF) + bits * 0x400) & 0xFFFF;
        }
    }

    // ---- 0x19E9E / 0x19DCD (writes ds:BDD8 = level)
    int area_first(int y2, int x2, int y1, int x1)
    {
        if(x1 < 0) x1 = 0;
        if(y1 < 0) y1 = 0;
        a_box[0] = x1; a_box[1] = y1; a_box[2] = x2; a_box[3] = y2;
        bdd8 = level;
        a_cur = head_tent(0, y1, x1);
        a_stop = head_tent(0, y2, x2 + 1);
        a_steps = 0;                                     // plan 109 F4a-1a
        return area_next();
    }
    int area_next()
    {
        int res = -1;
        if(a_cur >= 0)
        {
            while(a_cur != a_stop && a_cur >= 0 && res < 0)
            {
                // [U6 orig] plan 109 F4a-1a: 19DCD:12 ends only at its end head or -1 - round a cycle it never does
                // (the caller's loop with it); a walk from 0x19E9E covers the list at most once
                if(++a_steps > 2LL * N) { area_hang++; a_stop = -1; a_cur = -1; return -1; }
                int c = a_cur;
                if((flags[c] & 0x18) == 0)
                {
                    int u3 = w0(c) & coord_mask & 0x3FF, u1 = (s16(w1(c)) >> 2) & coord_mask & 0x3FF;
                    if(a_box[0] <= u3 && u3 <= a_box[2] && a_box[1] <= u1 && u1 <= a_box[3] && Z(c) == bdd8) res = c;
                }
                a_cur = nxt[c];
            }
            if(a_cur == a_stop) { a_stop = -1; a_cur = -1; }
        }
        return res;
    }

    // ---- 0x19C67
    int find_type(int y, int x, int t) const
    {
        int i = head_tent(0, y, x);
        while(i >= 0)
        {
            if((flags[i] & 0x18) != 0) { i = nxt[i]; continue; }
            if(!(X(i) == x && Y(i) == y)) return -1;
            if(Z(i) == level && (objw[i] & 0x3FF) == t) return i;
            i = nxt[i];
        }
        return -1;
    }

    // ---- 0x131CA (list part): spots = 8 x (x, y, z) from ds:2C74, show = moon phases (ds:0517 < 0xF || ds:0519 < 0xF)
    bool moongates(const int spots[8][3], bool show)
    {
        bool changed = false;
        for(int i = 0; i < 8; i++)
        {
            int x = spots[i][0], y = spots[i][1], z = spots[i][2];
            if(z == level && bbc8 <= x && x < bbc8 + 0x28 && bbca <= y && y < bbca + 0x28)
            {
                int f = find_type(y, x, 0x55);
                if(show) { if(f < 0) { create_on_map(z, y, x, 0, 0, 0x455); changed = true; } }
                else if(f >= 0) { del(f); changed = true; }
            }
        }
        return changed;
    }

    int it_f2(int tile)
    {
        if(!it_base) return 0;
        tile &= 0xFFFF;
        if(tile >= 0 && tile < tile_limit()) return it_flags2[tile];
        uninit++;
        return 0;
    }

    // ---- 0x19C1A / 0x199FF
    int first_at(int z, int y, int x, const uint8_t *flags2, const uint16_t *basetile)
    {
        if(z != 0) { x &= 0xFF; y &= 0xFF; }
        it_second = 0; dat0658 = 0;
        it_cur = head_tent(0, y, x);
        uint32_t b0 = x & 0xFF, b1 = ((x >> 8) | (y << 2)) & 0xFF, b2 = (((y << 2) >> 8) | (z << 4)) & 0xFF;
        it_key = b0 | b1 << 8 | b2 << 16;
        it_flags2 = flags2; it_base = basetile;
        return next_at();
    }
    int next_at()
    {
        uint32_t kw = it_key;
        int x = kw & 0x3FF, y = (kw >> 10) & 0x3FF, z = kw >> 20;
        uint32_t k1 = (kw & 0xFF0000) | (((kw & 0xFC00) | (uint32_t)(x + 1)) & 0xFFFF);
        uint32_t k2 = (kw & 0xFF) | (((((kw >> 8) & 0xF003) | ((uint32_t)((y + 1) * 4) & 0xFFFF)) & 0xFFFF) << 8);
        uint32_t k3 = ((kw & 0xFF0000) | ((uint32_t)(x + 1) & 0xFFFF)) & 0xF003FF;
        k3 = (k3 & 0xFF) | (((((k3 >> 8) & 0xFFFF) | ((uint32_t)((y + 1) * 4) & 0xFFFF)) & 0xFFFF) << 8);
        int res = -1;
        for(;;)
        {
            for(;;)
            {
                if(it_cur < 0) return res;
                if(res >= 0) return res;
                int c = it_cur;
                if((flags[c] & 0x18) == 0 && Z(c) == z) break;
                if(it_bound > 0 && --it_bound == 0) { it_ring = true; it_cur = -1; return -1; }   // (0x199FF goes round for ever)
                it_cur = nxt[c];
            }
            int c = it_cur, i3;
            uint32_t pw = pos[3 * c] | pos[3 * c + 1] << 8 | pos[3 * c + 2] << 16;
            // [U6 orig] flags2 is read only for the right / below / diagonal squares (0x19B35..), never for the square
            // itself (0x19AFD-0x19B1B); a tile past the 2048-entry table is outside the model (plan 94 / 97)
            int tile = it_base ? it_base[objw[c] & 0x3FF] + (objw[c] >> 10) : -1;
            na_tile = tile;                              // 0x19AFA: mov [bp-8], ax (before the position compare)
            if(pw == kw) i3 = c;
            else if(pw == k1) { i3 = res; if(it_f2(tile) & 0x80) { dat0658 = 1; i3 = c; } }
            else if(pw == k2) { int f2 = it_f2(tile); i3 = res; if(f2 & 0x40) { dat0658 = (f2 & 0x80) ? 2 : 1; i3 = c; } }
            else if(pw == k3) { i3 = res; if((it_f2(tile) & 0xC0) == 0xC0) { dat0658 = 3; i3 = c; } }
            else
            {
                if(it_second) { it_cur = -1; return res; }
                it_cur = head_tent(0, y + 1, x);
                it_second = 1;
                continue;
            }
            it_cur = nxt[c]; res = i3;
        }
    }

    // ---- 0x1C636
    void window(BlockSource &src, int z, int y, int x)
    {
        if(!win_keep) win_begin(); // §265: the buffer was the map back buffer until now (S7e 3a: not in the save's re-read)
        // [U6 orig] plan 109i-42 §94: 06F2 / the parameter are signed words (FFFF and -1 are identical).
        z = s16(z); win_level = s16(win_level);
        int local_c = 0, local_e = 0;
        if(win_level > 0 && win_level != z) { cleanup(z, y, x); if(win_level <= 5) unload(win_level + 0x3F); local_e = 1; if(writer_hang) return; }
        int want[4];
        if(z == 0)
        {
            int w0v;
            if(win_origin == -1)
                w0v = (((x - 0x40) >> 7) & 7) + (((y - 0x40) >> 4) & 0x38);
            else
            {
                int d16 = 0, lx = x + (win_origin & 7) * -0x80;
                while(lx < 5) { lx += 0x80; d16--; }
                while(lx > 0xFA) { lx -= 0x80; d16++; }
                int d14 = 0, ly = y + (win_origin & 0x38) * -0x10;
                while(ly < 5) { ly += 0x80; d14 -= 8; }
                while(ly > 0xFA) { ly -= 0x80; d14 += 8; }
                w0v = (((win_origin & 7) + d16) & 7) + (((win_origin & 0x38) + d14) & 0x38);
            }
            int w1v = ((w0v + 1) & 7) + (w0v & 0x38);
            want[0] = w0v; want[1] = w1v; want[2] = (w0v + 8) & 0x3F; want[3] = (w1v + 8) & 0x3F;
            win_origin = w0v;
        }
        else { want[0] = want[1] = want[2] = want[3] = -1; win_origin = -1; }
        if(win_level == 0)
            for(int s = 0; s < 4; s++)
            {
                bool wanted = false;
                for(int i = 0; i < 4; i++) if(want[i] == slots[s]) wanted = true;
                if(!wanted && slots[s] != -1)
                {
                    if(local_e == 0) { last_pred = -2; cleanup(z, y, x); }
                    // [U6 orig] §290: a surface window change on an on-foot step (0x2787E -> 0x28F67 -> 0x199FF, then
                    // 0x1838C -> 0x1C636 -> 0x1BD48): 0x1BA62's [bp-4] holds what 0x199FF's second 0x10C6E copy pushed
                    // (DI = 0xFFFF, 0x19A07) - unless the cleanup above deleted a record through 0x1AC65's 0x1ADC7 path,
                    // whose [bp-2] = the 0x1AB25 result lands there (codex, 0x1C7CB -> 0x1AE6A -> 0x1AC65). dosbox run5g
                    // / run5h BPM: nothing else but a timer interrupt (none in nuvie) writes it, between the blocks too.
                    // Other window changes (teleports, vehicles) are not measured: -1 as before
                    // [U6 orig] plan 109 F4c-1 A: a skiff's orthogonal step (dosbox runA / runB, s347): 0x2787E's straight
                    // 0x25D7F -> 0x19C1A leaves 0x197BA's [bp-2] = (y - BBCA) & 0x3FF there, or - when its nested 0x199FF
                    // met a candidate - 0x19AFA's tile; 0x0F54 has no frame below it and 0x1838C comes before 0x1B26F
                    // (0x2787E:150-151); the cleanup's 0x1AB25 result above it again
                    { int keep = b3_residue; if(keep < 0 && walk_window) walk_b3_used = b3_residue = last_pred != -2 ? (last_pred & 0xFF) : 0xFF;
                      else if(keep < 0 && veh_b3 >= 0) walk_b3_used = b3_residue = last_pred != -2 ? (last_pred & 0xFF) : (veh_b3 & 0xFF);
                      unload(slots[s]); b3_residue = keep; }
                    local_e++; slots[s] = -1;
                    if(writer_hang) return;                   // §276: 0x1BB34 never returns
                }
            }
        if(z == 0)
        {
            for(int i = 0; i < 4; i++)
            {
                bool have = false;
                for(int s = 0; s < 4; s++) if(slots[s] == want[i]) have = true;
                if(have) continue;
                int s = 0;
                while(s < 4 && slots[s] != -1) s++;
                load_block(src, want[i]); local_c++;
                if(merge_hang) return;                    // plan 109 F4-2: 0x1C098's merge never returns (its cycle would
                                                          // also make 0x1BFE7 loop for ever in nuvie)
                if(s < 4) slots[s] = want[i]; else win_origin = want[i];
            }
        }
        else if(win_level != z) { if(z >= 0 && z <= 5) load_block(src, z + 0x3F); local_c = 1; } // 1C566's guard; 1C87F still sorts
        if(merge_hang) return;
        win_level = z;
        if(local_c) fix_inventory();
        if(!shared_live.empty())
        {
            const int n0 = f4a_dropped_actors + f4a_dropped_objs;
            if(!inv_hang) remark(shared_live, -1);
            if(f4a_dropped_actors + f4a_dropped_objs > n0) recut += f4a_dropped_actors + f4a_dropped_objs - n0;
            shared_live.clear();
        }
        cut_live0.clear();                               // (plan 113i: an operation's own, not a write-out's)
    }

    bool needs_cache_refresh(int z, int y, int x, bool with_terrain = false) const
    {
        int bx = (x - 0x10) & 0x3F8, by = (y - 0x10) & 0x3F8;
        if(bx != prev_cache[0] || by != prev_cache[1] || z != prev_cache[2]) return true;
        return with_terrain && (!terrain_attached || bx != terrain.previous_x || by != terrain.previous_y
            || (z & 0xFFFF) != terrain.previous_z);
    }

    // ---- 0x18146 (list part)
    void cache_refresh(int z, int y, int x, U6TerrainCache::Source *source = 0)
    {
        bool refresh = needs_cache_refresh(z, y, x, source != 0);
        const bool moved = needs_cache_refresh(z, y, x);  // (18146's own condition)
        terrain_attached = source != 0;
        if(source) terrain.prepare(uint16_t(z), uint16_t(y), uint16_t(x));
        bbc8 = (x - 0x10) & 0x3F8;
        bbca = (y - 0x10) & 0x3F8;
        coord_mask = (z == 0) ? 0x3FF : 0xFF;
        if(refresh)
        {
            cache_rebuild();
            // [U6 orig] 0x181C6 / 0x18294: the re-sort runs with ds:06E6 = 0 (no movement flag 8 clearing, no 0x12F9B);
            // the original then writes 1 - the model restores the value it came with (1 inside a modelled command,
            // 0 for the engine-owned shadow) before the cleanup, whose spills keep the step side effects (plan 109i-17)
            int k = dat06e6;
            dat06e6 = 0;
            for(int i = 0; i < 0x100; i++)
            {
                int u5 = (X(i) - bbc8) & coord_mask, u1 = (Y(i) - bbca) & coord_mask;
                if(objw[i] != 0 && (flags[i] & 0x18) == 0 && Z(i) == (source ? level : z) && u5 < 0x28 && u1 < 0x28 && cache[u1 * 0x28 + u5] != i)
                {
                    // [U6 orig] plan 109 F4a-1e: a map actor cut out of the main list has no predecessor from the rebuilt
                    // heads - 0x1B26F does nothing and returns -1 (1B26F:43, :99), 18146 goes on (18146:41)
                    // plan 109 §493: or any record the main list does not reach (record 0 the party is aboard, outside the
                    // main list in the free-L state but not marked cut) - the same defined -1
                    if((!dropped.empty() && dropped[i]) || !reachable(i))
                    {
                        const int pf = pred_fail;          // (pred counts its failure; this one is 1B26F's defined -1)
                        if(pred(i) < 0) { pred_fail = pf; continue; }
                    }
                    relocate(i, Z(i), Y(i), X(i));
                }
            }
            dat06e6 = k;
            U6TerrainCache::State::Origin saved = {uint16_t(bbc8), uint16_t(bbca)};
            cleanup(source ? level : z, bbca + 0x14, bbc8 + 0x14);
            // 1829A..182C7: saved origin, but the global layer is read after cleanup.
            int now_z = source ? (level & 0xFFFF) : z;
            prev_cache[0] = saved.x; prev_cache[1] = saved.y; prev_cache[2] = now_z;
            if(source)
            {
                terrain.origin_x = uint16_t(bbc8); terrain.origin_y = uint16_t(bbca);
                terrain.mask = uint16_t(coord_mask);
                terrain.refill(*source, uint16_t(now_z), saved);
            }
            // [U6 orig] plan 114a: 0x18146's end calls 0x36D4E (ds:033D is always 0), whose 0x19E9E writes ds:BDD8 = 2C5A
            if(moved) bdd8 = source ? level : z;
        }
        pend0 = dat17b0;   // plan 131 U8: the word as the eggs' selection 0x36D4E (0x18357) still finds it
        dat17b0 = 1;   // [U6 orig] 0x18361: every 0x18146 asks for a map redraw, also with the origin unchanged (plan 109i-36)
    }

    // 1838C: the helper's arguments are the incoming globals; a window callback
    // may rewrite them. Read the current values again for MAP and for 18146.
    void update(BlockSource &objects, U6TerrainCache::Source &source, int z, int y, int x)
    {
        level = z & 0xFFFF; ctr_x = x & 0xFFFF; ctr_y = y & 0xFFFF;
        window(objects, level, ctr_y, ctr_x);
        if(merge_hang || inv_hang) return;               // plan 109 F4-2: 0x1C098 / 0x1BFE7 never return (0x18146 would walk the cycle)
        terrain.map.load(source, uint16_t(level), uint16_t(ctr_y), uint16_t(ctr_x));
        cache_refresh(level, ctr_y, ctr_x, &source);
    }

    int chain(std::vector<int> &out) const
    {
        out.clear();
        for(int r = nxt[SENTINEL]; r >= 0 && (int)out.size() <= N; r = nxt[r]) out.push_back(r);
        return (int)out.size();
    }
};

// [U6 orig] plan 109i-42 §95: 1C88A writes blocks using global 2C5A, then promotes temporary files and reloads.
inline void save_window(Mem &m, std::map<int, std::vector<Rec8> > &raw, int z, int y, int x)
{
    if(!m.win_keep) m.win_begin(); // §265: the buffer was the map back buffer until now (plan 113s S3c-7: or what a block read and a write left)
    z &= 0xFFFF;
    // [U6 orig] §283: the Save (Ctrl-S, 0x14318-0x14350) prints the answer with 0x17C83 right before 0x14EDF; its 0x1791E
    // push bp leaves FFB4 FD37 at SS:FF90..FF95 and nothing up to the write-out touches them (Unicorn pre3d, dosbox run4).
    // 0x1BA62's [bp-4] is SS:FF90 under 1BD48 (surface: B4) and SS:FF94 under 1C473 (a dungeon level: FD). A timer
    // interrupt landing in 1BD48's loop may push other bytes there in the original (run4: 0 after record 268) - nuvie's
    // write-out takes no interrupt (the user's rule for timing-dependent bytes: nuvie's state at that moment)
    struct B3 { Mem &m; int old; B3(Mem &mm, int v) : m(mm), old(mm.b3_residue) { m.b3_residue = v; } ~B3() { m.b3_residue = old; } };
    B3 b3(m, z == 0 ? 0xB4 : 0xFD);
    if(z == 0)
    {
        for(int s = 0; s < 4; s++)
            if(m.slots[s] != -1) { m.unload(m.slots[s]); if(m.writer_hang) return; }   // §276
    }
    else if(Mem::s16(z) > 0 && Mem::s16(z) <= 5)
        { m.unload(Mem::s16(z) + 0x3F); if(m.writer_hang) return; } // 1C473 rejects other signed word levels
    for(int b = 0; b < 0x45; b++)
        if(m.tmp_flag[b])
        {
            m.last_out = b;
            raw[b] = m.tmp_files[b];
            m.tmp_files.erase(b);
            m.tmp_flag[b] = 0;
        }
    for(int s = 0; s < 4; s++) m.slots[s] = -1;
    m.win_origin = -1; m.win_level = -1;
    struct Source : BlockSource
    {
        std::map<int, std::vector<Rec8> > &files;
        Source(std::map<int, std::vector<Rec8> > &f) : files(f) {}
        bool read_block(int b, std::vector<Rec8> &out)
        {
            std::map<int, std::vector<Rec8> >::const_iterator i = files.find(b);
            if(i == files.end()) return false;
            out = i->second; return true;
        }
    } src(raw);
    m.level = z;
    m.win_keep = true;                                   // plan 109 S7e 3a: 1C88A re-reads with the writer's bytes in place
    m.window(src, z, y, x);
    m.win_keep = false;
    if(m.merge_hang || m.inv_hang) return;               // plan 109 F4-2: 0x1C098 / 0x1BFE7 never return (the cache walk would loop)
    m.cache_rebuild();
}

} // namespace U6ObjList

#endif /* __U6ObjList_h__ */
