#ifndef __U6BackBuffer_h__
#define __U6BackBuffer_h__
/* [U6 orig] plan 109i-42 §268 (S7e stage 2c): the original's 176x176 map back buffer (the far buffer ds:9E39, 0x7900
 * bytes) as 0x1297E draws it through the MCGA driver (u6mcga.drv) function 0x42 - a port of the reference
 * runtime/work/109i42/s301/render.py, which rebuilds a dosbox capture byte for byte (§267):
 *  - for row 0..10, col 0..10 at (row * 16, col * 16): the terrain word D7F5[cell], then the cell's list E567 / E5E0 / D5DC;
 *  - then (0x1297E(1)) the cursor tile (ds:0492 == 1), the border tiles 0x1B0..0x1B7.
 * blit (driver 0x24D9): dest = buf + y * 176 + x, no clipping; mask kind 0 plain 16x16, 1 transparent (0xFF skipped),
 * 2 / 3 pixel block (skip byte 0, then {disp word, len byte, 0 ends, copy len}); a word with 0x1800 bits draws the
 * outline (0x23C6) in 0x0B / 0x0C / 0x09. Tiles below 0x200 come from the in-memory maptiles (tileindx paragraphs),
 * tiles from 0x200 from objtiles.vga by masktype's blocks.
 * What this port does not reproduce is reported as unknown cells (the caller leaves those bytes unknown): tile aliases
 * (driver 0x4B from 1190E / 12023 / 13305 / 32A1D), the water / shore tiles the driver cycles in place (8..47), the
 * cursor, the mouse pointer and the ds:2C69 random pixels. */
#include <stdint.h>
#include <string.h>
#include <vector>
#include <set>
#include <map>

namespace U6BackBuffer
{

enum { W = 176, SIZE = 176 * 176 };

struct Tiles
{
    std::vector<uint8_t> mapt;      // maptiles.vga, LZW-decompressed
    std::vector<uint16_t> tidx;     // tileindx.vga (2048 words: paragraphs)
    std::vector<uint8_t> mt;        // masktype.vga, LZW-decompressed (0xF80)
    std::vector<uint8_t> objt;      // objtiles.vga
    std::vector<uint16_t> basetile; // basetile (1024 words)
    std::set<int> unknown_tiles;    // tiles whose pixels this port cannot give (aliases, cycled water)
    std::vector<uint8_t> animmask;  // animmask.vga, LZW-decompressed (§270: driver 0x3F's 32 masks, 0x40 each)
    std::vector<uint8_t> animdata;  // animdata (count, tile_to_animate[32], first_anim_frame[32], and_masks[32], shift_values[32])
    std::map<int, uint16_t> mask_at;   // plan 113s S3c-2c: the driver's table 2C80 where it is altered (else 0x40 * i)
    std::map<size_t, uint8_t> kept;    // ... and the shore pixels the list before it left (offsets in mapt)
    uint16_t mask_of(int i) const { const std::map<int, uint16_t>::const_iterator k = mask_at.find(i); return k == mask_at.end() ? (uint16_t)(0x40 * i) : k->second; }
    bool ok() const { return !mapt.empty() && tidx.size() >= 2048 && mt.size() >= 0xE00 && !objt.empty() && basetile.size() >= 1024; }
    uint8_t mask(int n) const { return mt[n & 0x7FF]; }
};

inline uint16_t rw(const uint8_t *p, uint16_t o) { return (uint16_t)(p[o] | (p[(uint16_t)(o + 1)] << 8)); }

// driver 0x2249 for n >= 0x200: the 2 KB block cs:[0x1E88 + 2 * blk] paragraphs into objtiles.vga (0x7F0 read); the
// block's tiles laid out from its first tile, plain / transparent 0x10 paragraphs, a pixel block (mask bit 3) byte 0's
inline bool obj_tile(const Tiles &t, int n, uint8_t out[256])
{
    const uint8_t *blk = &t.mt[0x600];
    int b = blk[n], first = n;
    while(first - 1 >= 0x200 && blk[first - 1] == b) first--;
    size_t boff_i = 0xE00 + 2 * (size_t)b;
    if(boff_i + 1 >= t.mt.size()) return false;
    size_t base = (size_t)(t.mt[boff_i] | t.mt[boff_i + 1] << 8) * 16, p = 0;
    for(int k = first; k < n; k++)
    {
        if(base + p >= t.objt.size()) return false;
        p += (t.mask(k) & 8) ? t.objt[base + p] * 16 : 0x100;
    }
    memset(out, 0, 256);
    for(size_t i = 0; i < 256 && base + p + i < t.objt.size() && p + i < 0x7F0; i++) out[i] = t.objt[base + p + i];
    return true;
}

inline bool tile_data(const Tiles &t, int n, uint8_t out[256])
{
    n &= 0x7FF;
    if(n < 0x200)
    {
        size_t off = (size_t)t.tidx[n] * 16;
        if(off + 256 > t.mapt.size()) return false;
        memcpy(out, &t.mapt[off], 256);
        return true;
    }
    return obj_tile(t, n, out);
}

// [U6 orig] plan 116: 0x128E1's three points in the 16 x 16 cell of a clock's upper half: the centre, the hour's, the minute's
inline void clock_hands(int hour, int minute, int hx[3], int hy[3])
{
    static const int dx[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, dy[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };   // ds:01A2, ds:01AA
    static const int at[12] = { 0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 7, 7 };                                // ds:034B
    const int h = at[hour % 12], m = minute * 2 / 15 & 7;
    hx[0] = 4; hy[0] = 14; hx[1] = 4 + dx[h]; hy[1] = 14 + dy[h]; hx[2] = 4 + dx[m]; hy[2] = 14 + dy[m];
}

// driver 0x42 (0x24D9): one tile word at (y, x)
inline bool blit(const Tiles &t, uint8_t *buf, int y, int x, uint16_t word)
{
    uint8_t data[256];
    const int n = word & 0x7FF;
    if(!tile_data(t, n, data)) return false;
    int kind = t.mask(n) & 3;
    unsigned di = (unsigned)(y * W + x);
    if(word & 0x1800)
    {
        // 0x23C6: the tile decoded to 16x16 (a pixel block: 0xFF fill, the 176-stride displacements folded to 16),
        // pixel 0 -> the colour, anything else -> 0xFF; drawn as kind 1
        const uint8_t col = (word & 0x1800) == 0x800 ? 0x0B : (word & 0x1800) == 0x1000 ? 0x0C : 0x09;
        uint8_t tt[256];
        if(t.mask(n) & 2)
        {
            memset(tt, 0xFF, 256);
            int si = 1, d = 0;
            for(int guard = 0; guard < 256; guard++)
            {
                int ax = (int16_t)(data[si] | data[si + 1] << 8); si += 2;
                d += ax;
                while(ax >= 16) { d -= 160; ax -= 176; }
                int ln = data[si]; si++;
                if(ln == 0) break;
                d &= 0xFF;
                for(int i = 0; i < ln && d + i < 256 && si + i < 256; i++) tt[d + i] = data[si + i];
                si += ln; d += ln;
                if(si >= 253) break;
            }
        }
        else
            memcpy(tt, data, 256);
        for(int i = 0; i < 256; i++) data[i] = tt[i] == 0 ? col : 0xFF;
        kind = 1;
    }
    if(kind == 0)
    {
        for(int r = 0; r < 16; r++) memcpy(buf + di + r * W, data + r * 16, 16);
    }
    else if(kind == 1)
    {
        for(int r = 0; r < 16; r++)
            for(int c = 0; c < 16; c++)
                if(data[r * 16 + c] != 0xFF) buf[di + r * W + c] = data[r * 16 + c];
    }
    else
    {
        int si = 1;
        for(int guard = 0; guard < 256; guard++)
        {
            int disp = data[si] | data[si + 1] << 8; si += 2;
            di = (di + disp) & 0xFFFF;
            int ln = data[si]; si++;
            if(ln == 0) break;
            for(int i = 0; i < ln && si + i < 256; i++) if(di + i < SIZE) buf[di + i] = data[si + i];
            si += ln; di += ln;
            if(si >= 253) break;
        }
    }
    return true;
}

// 0x1297E(1): the border (pixel-block tiles inside their cells)
// corner: where 0x1B5 goes (plan 113s S3c-2: 1 with an altered instruction)
inline void border(const Tiles &t, uint8_t *buf, int corner = 0xA0)
{
    blit(t, buf, 0, 0, 0x1B0); blit(t, buf, 0, 0xA0, 0x1B2); blit(t, buf, 0xA0, 0, 0x1B3); blit(t, buf, corner, corner, 0x1B5);
    for(int i = 1; i < 10; i++)
    {
        blit(t, buf, 0, i * 16, 0x1B1); blit(t, buf, 0xA0, i * 16, 0x1B4);
        blit(t, buf, i * 16, 0, 0x1B6); blit(t, buf, i * 16, 0xA0, 0x1B7);
    }
}

/* the frame from a DS image (D7F5 / E567 / E5E0 / D5DC): buf (SIZE bytes) drawn from what it holds; known[i] = 0 for the
 * cells this port cannot give. cursor: ds:0492 == 1 (cy, cx, 0495 < 0) - pass cursor_on false when unknown, then
 * cursor_unknown marks everything unknown. Returns false when the tiles are missing. */
inline bool render(const Tiles &t, const uint8_t *ds, uint8_t *buf, uint8_t *known, bool cursor_unknown, int corner = 0xA0)
{
    if(!t.ok()) return false;
    memset(known, 1, SIZE);
    const int clock_tile = t.basetile[0x9F] & 0x7FF;
    for(int row = 0; row < 11; row++)
        for(int col = 0; col < 11; col++)
        {
            const int y = row * 16, x = col * 16;
            bool unk = false;
            uint16_t wd = rw(ds, (uint16_t)(0xD7F5 + 2 * (row * 11 + col)));
            if(t.unknown_tiles.count(wd & 0x7FF)) unk = true;
            if(!blit(t, buf, y, x, wd)) unk = true;
            int k = ds[(uint16_t)(0xE567 + row * 11 + col)], guard = 0;
            while(k && guard++ < 256)
            {
                uint16_t nw = rw(ds, (uint16_t)(0xD5DC + 2 * k));
                if(t.unknown_tiles.count(nw & 0x7FF)) unk = true;
                if(!blit(t, buf, y, x, nw)) unk = true;
                if((nw & 0x7FF) == clock_tile)
                {   // plan 116: 0x128E1 - into the buffer while ds:ECC4 leads to the driver's block (the callers put it and the time into ds)
                    const int ptr = rw(ds, 0xECC4), seg = rw(ds, 0xECC6);
                    int hx[3], hy[3];
                    if((ptr & 0xFF) == 0) unk = true;
                    else if(ptr == 0x52 && seg == 0x45AA)
                    {
                        clock_hands(ds[0x2C4D], ds[0x2C4C], hx, hy);
                        for(int i = 0; i < 3; i++) buf[(y + hy[i]) * W + x + hx[i]] = 0;
                    }
                }
                k = ds[(uint16_t)(0xE5E0 + k)];
            }
            if(unk)
                for(int r = 0; r < 16; r++) memset(known + (y + r) * W + x, 0, 16);
        }
    border(t, buf, corner);
    if(cursor_unknown) memset(known, 0, SIZE);
    return true;
}

/* [U6 orig] plan 109i-42 §270 (S7e 2b-2): the driver's tile memory after the idle routine 0x12023 - each run does
 * `inc ds:0338`, re-points the animated tiles (0x4B: tile_to_animate[i] -> first_anim_frame[i] + ((and_mask[i] & c) >>
 * shift[i]) for the water entries, mode 1) and, when the new counter is even, driver 0x3F (2D2F): for i = 0..31 a masked
 * copy (0x2CFA, animmask + 0x40 * i: m[0] bytes, then {skip, copy} pairs until 0, the same offsets in source and
 * destination) from the tile the static table cs:0x2C00 names (as re-pointed) into shore tile 16 + i. Sources (frames
 * 448..511) and destinations do not overlap, so the memory depends on the last call only; before the first call it is
 * the file (= frame 4). A dosbox capture (ds:0338 = 0x9D) is rebuilt with 0 differences (runtime/work/109i42/s302/water.py). */
// (plan 113m: put(source, destination) for every byte the copy moves, offsets in the tile memory of size bytes)
template<class Put> inline bool shore_copies(const Tiles &t, unsigned counter, size_t size, Put put)
{
    if(t.animmask.size() < 32 * 0x40 || t.animdata.size() < 194) return false;
    static const uint8_t src_tile[32] = { 11,11,13,13,15,15,9,9, 13,15,11,9,11,13,15,9, 13,15,15,9,9,11,11,13, 9,11,15,13,13,15,9,11 };
    std::vector<uint32_t> par(512);
    for(int n = 0; n < 512; n++) par[n] = t.tidx[n];
    const uint8_t *a = &t.animdata[0];
    const int cnt = a[0] | a[1] << 8;
    for(int i = 0; i < cnt && i < 32; i++)
    {
        const int tile = a[2 + 2 * i] | a[3 + 2 * i] << 8, first = a[66 + 2 * i] | a[67 + 2 * i] << 8;
        const int msk = a[130 + i], shf = a[162 + i] & 0x1F;
        if(tile < 8 || tile > 15) continue;                          // only the water tiles feed 0x3F (mode 1 entries)
        const int v = first + ((msk & counter) >> shf);
        if(v < 0x200) par[tile] = par[v];
    }
    for(int i = 0; i < 32; i++)
    {
        size_t si = (size_t)par[src_tile[i]] * 16, di = (size_t)par[16 + i] * 16, bx = t.mask_of(i);
        if(si + 256 > size || di + 256 > size) return false;
        int c = t.animmask[bx++];
        for(int k = 0; k < c; k++) put(si + k, di + k);
        si += c; di += c;
        for(int guard = 0; guard < 64; guard++)
        {
            c = t.animmask[bx++]; if(c == 0) break;
            si += c; di += c;
            c = t.animmask[bx++]; if(c == 0) break;
            for(int k = 0; k < c && di + k < size && si + k < size; k++) put(si + k, di + k);
            si += c; di += c;
        }
    }
    return true;
}
// plan 113s S3c-2c: the pixels a mask list copies (false: it runs past the loaded masks)
inline bool shore_list(const Tiles &t, int at, std::vector<int> &px)
{
    size_t bx = (size_t)at, p = 0;
    px.clear();
    if(bx >= t.animmask.size()) return false;
    for(int c = t.animmask[bx++]; ; )
    {
        for(int k = 0; k < c; k++) px.push_back((int)p++);
        if(bx >= t.animmask.size()) return false;
        c = t.animmask[bx++]; if(!c) return true;
        p += c;
        if(bx >= t.animmask.size()) return false;
        c = t.animmask[bx++]; if(!c) return true;
        if(p + c > 256) return false;
    }
}
inline bool tile_memory(const Tiles &t, unsigned counter, std::vector<uint8_t> &mem)
{
    mem = t.mapt;
    for(std::map<size_t, uint8_t>::const_iterator k = t.kept.begin(); k != t.kept.end(); ++k) if(k->first < mem.size()) mem[k->first] = k->second;
    if(counter < 2) return true;                                     // 0x3F has not run yet
    return shore_copies(t, counter, mem.size(), [&](size_t si, size_t di) { mem[di] = mem[si]; });
}

/* [U6 orig] plan 109 §416: the tiles as the frame routine 0x1297E blits them at idle counter ds:0338 - the tile memory of
 * that counter (tile_memory) and the water tiles 8..15 re-pointed to their frame (driver 0x4B, mode 1 entries of animdata).
 * With them the water / shore cells of the back buffer are known; the other animated tiles stay unknown. */
inline bool animated(const Tiles &t, unsigned counter, Tiles &o)
{
    // (plan 109 §424: validated against a capture at counter 6 / 7. [U6 orig] 0x12023 (12023.c:20-37) increments ds:0338,
    //  then re-points every animated tile (driver 0x4B) and runs 0x3F only on an even counter: from the first tick on the
    //  water tiles are re-pointed and tile_memory gives the shore bytes (the file's until the second tick). Before the
    //  first tick (counter 0) the tiles are the file's 16-byte stubs: those cells stay unknown. The water entries are
    //  taken as mode 1 as tile_memory does; 0x12023 reads the mode from ds:B62D)
    if(counter < 1) return false;
    o = t;
    std::vector<uint8_t> mem;
    if(t.animdata.size() < 194 || !tile_memory(t, counter, mem)) return false;
    o.mapt.swap(mem);
    const uint8_t *a = &t.animdata[0];
    const int cnt = a[0] | a[1] << 8;
    for(int i = 0; i < cnt && i < 32; i++)
    {
        const int tile = a[2 + 2 * i] | a[3 + 2 * i] << 8, first = a[66 + 2 * i] | a[67 + 2 * i] << 8;
        const int msk = a[130 + i], shf = a[162 + i] & 0x1F;
        if(tile < 8 || tile > 15) continue;
        const int v = first + ((msk & counter) >> shf);
        if(v < 0x200 && (size_t)v < t.tidx.size() && (size_t)tile < o.tidx.size())
        {
            o.tidx[tile] = t.tidx[v];
            // (plan 109 §417: the frame is drawn as the frame - a plain tile; the file's water tiles 8..15 are 16-byte
            //  pixel-block stubs with mask 0x0A, the frames 448.. have mask 0: measured against the dosbox capture)
            if((size_t)v < o.mt.size() && (size_t)tile < o.mt.size()) o.mt[tile] = t.mt[v];
        }
    }
    for(int k = 8; k <= 47; k++) o.unknown_tiles.erase(k);
    return true;
}

} // namespace U6BackBuffer

#endif /* __U6BackBuffer_h__ */
