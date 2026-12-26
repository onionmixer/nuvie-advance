#ifndef __U6MusicDriver_h__
#define __U6MusicDriver_h__

/* [U6 orig] plan 113s S3c-4: the music driver U6ADLIB.DRV (reference environment: segment 0x4909) - its start 0x01C6 and its timer
 * interrupt 0x0367, over the same memory: every variable is at the driver's own offset, so a value past a table's end is what the
 * original reads there. The song is at 8 in its own segment (0x5599:8).
 *   0C repeat: where it goes on   4C its count   8C its start   CC its depth * 2   CE song   D2 position   D4 loop position
 *   D6 frequency words   E8 vibrato   F1 mute factor   FA / 103 its delay   10C slide   115 / 11E vibrato's size / factor
 *   127 vibrato's direction   130 mute factor's slide   139 delay   13A instruments   164 / 16D operators   176 notes   1A6 commands
 * Bytes from 0x164 on are the program's: one copy for every song, which the main thread may alter (Code). The mixer's thread plays;
 * the original's end (an endless loop, a frozen or an illegal instruction) is only noted here, and the main thread stops there. */

#include <atomic>
#include <mutex>
#include <vector>
#include <cstring>

class U6MusicDriver
{
public:
	typedef unsigned char u8;
	typedef unsigned short u16;
	enum { SIZE = 0x645, TABLES = 0x164, CODE = 0x1C6, LOAD = 0x2AC, STEPS = 100000 };

	/* the bytes of the driver that can change while the game runs */
	struct Code
	{
		std::atomic<u8> b[SIZE];
		std::atomic<u16> load;                       // 2AC (one word: the two bytes are written together)
		std::atomic<int> end;                        // 0, or the offset of the instruction the original ends at
		std::atomic<bool> altered;
		std::atomic<int> hurt;                       // plan 115a: a byte of the routines 257..31F the song itself has overwritten (81 03 k), 0: none
		std::atomic<int> ends;                       // ... of 1C6..256, run when a song ends or starts
		std::atomic<u8> clock;                       // what port 71h gives (the hour, BCD)
		std::atomic<u8> far_[11];                    // the song segment's F000..F00A: the old int 8 vector as an instrument's place
		Code() : clock(0) { for(int i = 0; i < 11; i++) far_[i] = 0; reset(); }
		void reset()                                 // the driver as its file has it
		{
			static const u8 t[CODE - TABLES] = {
				0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x11, 0x12, 0x03, 0x04, 0x05, 0x0B, 0x0C, 0x0D, 0x13, 0x14, 0x15,
				0x00, 0x00, 0x58, 0x01, 0x82, 0x01, 0xB0, 0x01, 0xCC, 0x01, 0x03, 0x02, 0x41, 0x02, 0x86, 0x02,
				0x00, 0x00, 0x6A, 0x01, 0x96, 0x01, 0xC7, 0x01, 0xE4, 0x01, 0x1E, 0x02, 0x5F, 0x02, 0xA8, 0x02,
				0x00, 0x00, 0x47, 0x01, 0x6E, 0x01, 0x9A, 0x01, 0xB5, 0x01, 0xE9, 0x01, 0x24, 0x02, 0x66, 0x02,
				0xAC, 0x03, 0xC5, 0x03, 0xF5, 0x03, 0x12, 0x04, 0x2A, 0x04, 0x3F, 0x04, 0x4F, 0x04, 0x6B, 0x04,
				0x84, 0x04, 0x9B, 0x03, 0x9B, 0x03, 0x9B, 0x03, 0x9B, 0x03, 0x9B, 0x03, 0x35, 0x05, 0x3C, 0x05 };
			for(int i = 0; i < SIZE; i++) b[i] = i >= TABLES && i < CODE ? t[i - TABLES] : 0;
			b[0x1ED] = 0x89; b[0x1F1] = 0x2E; b[0x2A2] = 0x8A; b[0x3A2] = 0x03; b[0x4A2] = 0xFB;
			load = 0x8A26; altered = false; end = 0; hurt = 0; ends = 0;
		}
	};
	static Code &code() { static Code c; return c; }

	/* [U6 orig] plan 115a: bytes 100..105 of the loaded song, overwritten by the program's writes through the picture driver's altered
	 * pointer (U6DrvBlock.h): the main thread leaves them here, the mixer's thread takes them before a tick of that song */
	struct Stray
	{
		enum { AT = 100, N = 6 };
		std::atomic<int> song;                       // ds:28C0, 0: none
		std::atomic<int> v[N];                       // -1: the song's own
		// two songs (stones.m, dungeon.m) are then led past their end: what lies in the segment there, as the main thread knows it
		std::mutex lock; std::vector<u8> after; int after_song; // the whole segment (its first 8 bytes: before the song), of which song; under the lock
		std::atomic<int> serial;                     // of after, 0: none
		Stray() : after_song(0), serial(0) { clear(0); }
		void set_after(std::vector<u8> &b, int n) { std::lock_guard<std::mutex> g(lock); after.swap(b); after_song = n; ++serial; }
		void clear(int n) { song = 0; { std::lock_guard<std::mutex> g(lock); after.clear(); after_song = 0; } for(int i = 0; i < N; i++) v[i] = -1; song = n; }
		void put(unsigned off, u8 b) { if(off >= AT && off < AT + N) v[off - AT] = b; }
	};
	static Stray &stray() { static Stray s; return s; }
	static std::mutex &ticking() { static std::mutex l; return l; } // held during a tick, and while the main thread takes the song away (then Stray::lock)
	bool stale() const { return after_seen && !live; }   // led past its end, but no longer the program's song
	void take_stray(int n) { live = n && stray().song == n; if(n && stray().song == n) for(int i = 0; i < Stray::N; i++) { const int b = stray().v[i]; if(b >= 0) song[8 + Stray::AT + i] = (u8)b; }
		if(n && stray().song == n && stray().v[0] >= 0 && after_seen != stray().serial)
		{
			std::lock_guard<std::mutex> g(stray().lock);
			if(stray().after_song == n && stray().after.size() == sizeof song)
			{
				after_seen = stray().serial;
				memcpy(song, stray().after.data(), 8); memcpy(song + 8 + length, stray().after.data() + 8 + length, sizeof song - 8 - length);
			}
		}
	}

	U6MusicDriver() { memset(m, 0, sizeof m); memset(song, 0, sizeof song); ah = 0; pw(0x162, 0x388); }
	virtual ~U6MusicDriver() {}

	void load(const u8 *data, unsigned long n)
	{
		memset(song, 0, sizeof song);
		if(n > sizeof song - 8) n = sizeof song - 8;
		if(data) memcpy(song + 8, data, n);
		length = data ? n : 0; after_seen = 0; broken = false;
	}
	void restore(const u8 *b) { memcpy(song + 8 + Stray::AT, b, Stray::N); memset(song, 0, 8); memset(song + 8 + length, 0, sizeof song - 8 - length); after_seen = 0; broken = false; }   // the song read again
	/* 0x01C6: the instruments' places stay */
	bool start()
	{
		if(code().b[0x1ED] != 0x89) return dead(0x1ED);
		memset(m + 0x0C, 0, 0x12E);
		pw(0xCE, 8); pw(0xD2, 8); pw(0xD4, 8);
		pw(0x15A, 0xFEA5); pw(0x15C, 0xF000);            // int 8's old vector (dosbox-x's BIOS)
		pw(0x15E, 0); pw(0x160, 0);
		return true;
	}
	/* 0x0367: false when the original does not come back from it */
	bool tick()
	{
		if(code().end) return false;
		pw(0x15E, 1);
		if(!((m[0x139] != 0 && --m[0x139] != 0) || commands())) return false;
		voices();
		if(broken) return dead(code().hurt);
		pw(0x15E, 0); pw(0x160, gw(0x160) + 0x4DAE);
		return true;
	}
	const u8 *state() const { return m; }
	const u8 *data() const { return song + 8; }

protected:
	virtual void write(u8 reg, u8 val) = 0;              // 0x0257

private:
	u8 m[TABLES];
	u8 song[0x10000];
	unsigned long length = 0; int after_seen = 0;        // the song's own bytes; the rest as set_after's
	bool broken = false, live = false;                   // live: the song the program has loaded (ds:28C0)
	u8 ah;                                               // AH between two of 0x0287's bytes

	u8 far_song(u16 si) const { return si >= 0xF000 && si < 0xF00B ? (u8)code().far_[si - 0xF000] : song[si]; }
	u8 g(unsigned a) const { a &= 0xFFFF; return a < TABLES ? m[a] : a < SIZE ? (u8)code().b[a] : 0; }
	void p(unsigned a, u8 v) { a &= 0xFFFF; if(a < TABLES) m[a] = v; else if(a < SIZE) { if(after_seen && !live) return; if(after_seen && a >= CODE && code().b[a] != v) { if(a < 0x257) { if(!code().ends) code().ends = a; } else if(a < 0x320 && !code().hurt) code().hurt = a; } code().b[a] = v; } }
	/* the original runs the routine lo..hi with a byte of it overwritten: it ends there (named, whatever the byte does) */
	bool runs(int lo, int hi) { if(code().hurt >= lo && code().hurt < hi) broken = true; return !broken; }
	void out(u8 reg, u8 val) { if(runs(0x257, 0x26C)) write(reg, val); }
	u16 gw(unsigned a) const { return g(a) | g(a + 1) << 8; }
	void pw(unsigned a, u16 v) { p(a, (u8)v); p(a + 1, v >> 8); }
	bool dead(int at) { if(code().altered || (after_seen && live)) code().end = at; return false; }

	void frequency(unsigned bx, u16 cx) { if(!runs(0x274, 0x287)) return; out((u8)(bx + 0xA0), (u8)cx); out((u8)(bx + 0xB0), cx >> 8); }  // 0x0274
	void mute(unsigned bx, u8 v) { if(runs(0x26C, 0x274)) out((u8)(g(bx + 0x16D) + 0x40), v); }                                  // 0x026C
	u16 note(u8 al) { runs(0x30B, 0x320); return gw(0x176 + 2 * (al & 0x1F)) + ((al & 0xE0) << 5); }                       // 0x030B

	bool instrument(unsigned bx, u16 si)                 // 0x0287
	{
		static const u8 reg[5] = { 0x20, 0x40, 0x60, 0x80, 0xE0 };
		if(!runs(0x287, 0x30B)) return dead(code().hurt);
		const u8 mod = g(bx + 0x164), car = g(bx + 0x16D);
		const u16 load2AC = code().load;                 // (once: the game writes it on another thread)
		for(int k = 0; k < 10; k++)
		{
			u8 al = (u8)((k < 5 ? mod : car) + reg[k % 5]);
			if(k == 1 && code().b[0x2A2] == 0x08)
				song[si++] |= ah;                        // or es:[si], ah
			else if(k == 2 && load2AC != 0x8A26)
			{	// a tile's place in the driver's cache over 2AC: one instruction, then and al, 46h for the next byte
				switch(load2AC)
				{
				case 0x71D4: ah = al / 0x71; al %= 0x71; break;
				case 0x71E4: al = code().clock; break;
				case 0x7204: al += 0x72; break;
				case 0x7214: al += 0x72; break;          // (no carry from al + 60h)
				case 0x7224: al &= 0x72; break;
				case 0x7234: al ^= 0x72; break;
				default: return dead(0x2AC);             // 71F4 halts with the interrupts off; 71C4 loads es:si from anywhere
				}
				al &= 0x46;
			}
			else
				ah = far_song(si++);
			out(al, ah);
		}
		out((u8)(bx + 0xC0), ah = far_song(si));
		return true;
	}

	bool commands()                                      // 0x039B
	{
		u16 si = gw(0xD2);
		ah = 0;
		for(int n = 0; n < STEPS; n++)
		{
			if(broken) return dead(code().hurt);
			const u8 al = song[si++];
			const u8 bl = code().b[0x3A2] == 0 ? al : al >> 3;
			unsigned bx = al & 0x0F;
			switch(gw(0x1A6 + (bl & 0x1E)))
			{
			case 0x3AC: { const u16 cx = note(song[si++]); pw(0xD6 + 2 * bx, cx); frequency(bx, cx); break; }
			case 0x3C5:
			{
				p(bx + 0x127, 0); p(bx + 0xE8, 0);
				u16 cx = note(song[si++]); frequency(bx, cx);
				cx |= 0x2000; pw(0xD6 + 2 * bx, cx); frequency(bx, cx); break;
			}
			case 0x3F5: { const u16 cx = note(song[si++]) | 0x2000; pw(0xD6 + 2 * bx, cx); frequency(bx, cx); break; }
			case 0x412: { p(bx + 0x130, 0); const u8 v = song[si++]; p(bx + 0xF1, v); mute(bx, v); break; }
			case 0x42A: out((u8)(g(bx + 0x164) + 0x40), song[si]); si++; break;
			case 0x43F: p(bx + 0x10C, song[si++]); break;
			case 0x44F: { const u8 v = song[si++]; p(bx + 0x115, v >> 4); p(bx + 0x11E, v & 0x0F); break; }
			case 0x46B: { const u8 k = song[si++]; ah = 0; if(!instrument(bx, gw(0x13A + 2 * k))) return false; break; }
			case 0x484:
				switch(bx)
				{
				case 1:
				{
					const u16 d = gw(0xCC);
					if(code().b[0x4A2] == 0x08) { p(d + si, g(d + si) | 0x20); break; }   // or word [bx+si], 20h; the carry is clear
					if(d >= 0x20) break;
					pw(d + 0x4C, song[si++]);
					pw(d + 0x0C, si + 2 - gw(0xCE));
					si = (song[si] | song[(u16)(si + 1)] << 8) + gw(0xCE);
					pw(d + 0x8C, si); pw(0xCC, d + 2);
					break;
				}
				case 2: p(0x139, song[si++]); pw(0xD2, si); return true;
				case 3: { const u8 k = song[si++]; pw(0x13A + 2 * k, si); si += 0x0B; break; }
				case 5: case 6:
				{
					const u8 v = song[si++];
					p((v >> 4) + 0x130, bx == 5 ? 1 : 0xFF);
					p((v >> 4) + 0x103, (v & 0x0F) + 1); p((v >> 4) + 0xFA, (v & 0x0F) + 1);
					break;
				}
				default: break;
				}
				break;
			case 0x39B: break;
			case 0x535: pw(0xD4, si); break;
			case 0x53C:
			{
				const u16 d = gw(0xCC);
				if(!d) { si = gw(0xD4); break; }
				const u16 left = gw(d + 0x4A) - 1;
				pw(d + 0x4A, left);
				if(left) { si = gw(d + 0x8A); break; }
				si = gw(d + 0x0A) + gw(0xCE); pw(0xCC, d - 2);
				break;
			}
			default: return dead(0x3A8);
			}
		}
		return dead(0x39B);
	}

	void voices()                                        // 0x0568
	{
		for(int bx = 8; bx >= 0; bx--)
		{
			const signed char slide = (signed char)g(bx + 0x10C);
			u16 cx = gw(0xD6 + 2 * bx);
			if(slide) { cx += slide; pw(0xD6 + 2 * bx, cx); frequency(bx, cx); }
			else if(g(bx + 0x11E) && (cx & 0x2000))
			{
				signed char v = (signed char)g(bx + 0xE8);
				if(v >= (signed char)g(bx + 0x115)) p(bx + 0x127, 1);
				else if(v <= 0) p(bx + 0x127, 0);
				v += g(bx + 0x127) ? -1 : 1;
				p(bx + 0xE8, (u8)v);
				frequency(bx, cx + (signed char)(u8)(v - (g(bx + 0x115) >> 1)) * (signed char)g(bx + 0x11E));
			}
			u8 f = g(bx + 0x130);
			if(!f) continue;
			p(bx + 0x103, g(bx + 0x103) - 1);
			if(g(bx + 0x103)) continue;
			p(bx + 0x103, g(bx + 0xFA));
			const signed char s = (signed char)(u8)(f + g(bx + 0xF1));
			f = (u8)s;
			if(s > 0x3F) { f = 0x3F; p(bx + 0x130, 0); }
			else if(s < 0) { f = 0; p(bx + 0x130, 0); }
			p(bx + 0xF1, f); mute(bx, f);
		}
	}
};

#endif
