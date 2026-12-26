#ifndef __U6Ambient_h__
#define __U6Ambient_h__
// [U6 orig] 0x37345, 0x13867 and WT98. Native PCM is a separate output boundary.
#include "U6Render.h"
#include <stddef.h>
#include <string.h>

namespace U6Ambient {

enum Event { RANDOM=1, SWEEP, BEEP, ON, OFF, DELAY, NOISE, SFX, TILE, WAIT };
struct Host {
	virtual ~Host() {}
	virtual int random(uint16_t high, uint16_t low)=0;
	virtual void event(Event kind, uint16_t a=0, uint16_t b=0, uint16_t c=0, uint16_t d=0, uint16_t e=0)=0;
};
struct State {
	uint16_t limit, driver, port;
	uint8_t clock_strikes, bell_strikes, previous_hour;
	uint16_t video, dollar; uint8_t mouse;   // [U6 orig] plan 109 S6-0: ds:1C8 / 1CE / 1D0 (exe 0 / 0 / 1)
	State() : limit(1), driver(0), port(0x388), clock_strikes(0), bell_strikes(0), previous_hour(0xFF), video(0), dollar(0), mouse(1) {}
};
// Original ds:28DA,2910,28C2; includes each tune's FF sentinel.
static const uint8_t tune0[] = {2,6,6,0,0,2,7,7,0,0,6,11,8,11,9,6,8,7,2,6,0,0,0,2,7,0,0,0,6,11,8,7,8,6,0,0,0,7,10,10,11,7,8,10,11,7,6,8,7,6,5,3,2,255};
static const uint8_t tune1[] = {3,4,6,0,12,0,0,0,9,9,11,9,8,9,7,0,2,3,4,0,11,0,0,0,8,8,9,8,7,8,6,0,3,4,6,0,12,0,9,0,9,0,11,9,8,9,7,7,8,9,11,0,7,0,8,0,6,0,9,0,0,0,0,0,255};
static const uint16_t frequency[] = {3116,3497,3926,4159,4406,4668,5240,5882,6231,6602,6995,7851};

// The tunes as they are in the data segment now: a byte there can be written over (plan 113s S3c-6; for the life of the program)
struct Tunes { uint8_t t[2][sizeof(tune1)]; Tunes() { memcpy(t[0],tune0,sizeof(tune0)); memcpy(t[1],tune1,sizeof(tune1)); } };
inline Tunes &tunes() { static Tunes t; return t; }
// a note (ds:28DA / 2910, not the FF at the end) or a rest over one of them; false: another place or value
inline bool poke_tune(int a, int v)
{
	const int song=a>=0x2910, i=a-(song ? 0x2910 : 0x28DA);
	if(i<0 || i>=(int)(song ? sizeof(tune1) : sizeof(tune0))-1 || v<0 || v>(int)(sizeof(frequency)/sizeof(frequency[0]))) return false;
	tunes().t[song][i]=(uint8_t)v;
	return true;
}
inline bool valid_tune(const U6Render::State &r)
{ return r.song<2 && r.position<(r.song ? sizeof(tune1)-1 : sizeof(tune0)-1); }
inline uint8_t note(const U6Render::State &r) { return tunes().t[r.song ? 1 : 0][r.position]; }
inline int sar2(uint16_t v) { int n=U6ObjList::Mem::s16(v); return n>=0 ? n/4 : -((-n+3)/4); }

// [U6 orig] plan 109 §513 E2: with a count past 4 (the out-of-range byte write to ECAB), 37345 goes on reading entries past the
// list (ECAA.., the projectile dirty rect ECBC.., the driver table ECC4, the near heap EDFA..) while no limit is reached. True if
// every RNG outcome ends inside the list: time stop (no loop), or the successes that need no RNG (0xEA / 0x11F; 0x9F / 0xEC by
// tick and strikes; 0x188 by its note, position simulated) reach the signed limit after some entry of the first four.
/* [U6 orig] 37345's type table (cs:0x567, 10 words): a list word that selects a case */
inline bool is_type(uint16_t t)
{
	switch(t) { case 0x9F: case 0xEC: case 0xA4: case 0xC9: case 0x130: case 0x13D: case 0x13F: case 0xEA: case 0x11F:
	case 0x188: return true; default: return false; }
}

inline bool ends_in_list(const State &s, const U6Render::State &r, uint16_t tick, uint8_t time_stop)
{
	if(time_stop) return true;
	U6Render::State c=r;
	int sure=0;
	for(int i=0; i<4 && i<r.list.count; ++i) {
		switch(r.list.type[i]) {
		case 0x9F: if((s.clock_strikes && !(tick&3)) || !(tick&15) || (tick&15)==8) ++sure; break;
		case 0xEC: if(s.bell_strikes && !(tick&15)) ++sure; break;
		case 0xEA: case 0x11F: ++sure; break;
		case 0x188: { int n=note(c); if(n && !s.driver) ++sure; ++c.position; if(note(c)==0xFF) c.position=0; break; }
		default: break;
		}
		if(sure>=U6ObjList::Mem::s16(s.limit)) return true;
	}
	return false;
}

/* [U6 orig] plan 109 §513 R1: the distance words of past entries 13..16, ECC6 / ECC8 / ECCA / ECCC (0x45AA / 5 / 0 / 0 in the
 * reference environment, process lifetime): ECC8.. take Ready / Unready's byte E6F9 + N (N 0x5CF..0x5D4); ECC6 (N 0x5CD / 0x5CE)
 * is the driver far pointer's segment - refused there */
inline uint16_t *past_distance() { static uint16_t w[4] = { 0x45AA, 0x0005, 0x0000, 0x0000 }; return w; }
/* [U6 orig] plan 109 §513 R1: past words written to a value nuvie does not know - bit 0: ECB8's high byte 1 (E2's entry 11: the
 * last driver offset, 0x30 / 0x3F among them, | 0x100); bit 1: EDF8's high byte (entry 171: strtok's pointer, an unknown stack
 * low byte after a talk). Never cleared (the next driver call / keyword split rewrites them - not modelled) */
inline uint8_t &past_unknown() { static uint8_t f = 0; return f; }

/* past: NULL - the loop stops at entry 4 (a count past 4 plays then only when ends_in_list holds, E2a, or effect_sound
 * found the entries past the list unread); else the dirty rect words ECBC..ECC2 that 37345 reads as entries 13..16 past
 * the list (plan 109 §513 E2c-b2): the loop runs to the count (<= 0x104, the preflight) with those four types and the
 * distance words ECC6 / ECC8 / ECCA / ECCC (past_distance(): 0x45AA / 5 / 0 / 0 in the dosbox-x reference environment, E2b,
 * plus R1's byte writes); the other
 * entries 4..count-1 hold no type there (E2: entry 4 is the count word, refused by effect_sound if a type) and only reach
 * the limit test. */
inline void sound(State &s, U6Render::State &r, uint16_t tick, uint8_t time_stop, uint16_t bell_tile, Host &h,
                  const uint16_t *past = 0)
{
	int successes=0;
	const int last=past ? (int)r.list.count : (r.list.count<4 ? (int)r.list.count : 4);
	if(!time_stop) for(int i=0; i<last; ++i) {
		uint16_t t=0, d=0;
		if(i<4) { t=r.list.type[i]; d=r.list.distance[i]; }
		else if(i>=13 && i<=16) { t=past[i-13]; d=past_distance()[i-13]; }
		switch(t) {
		case 0x9F:
			if(s.clock_strikes && !(tick&3)) { h.event(SWEEP,-10,20000,2000,1,3116); ++successes; }
			else if(!(tick&15) || (tick&15)==8) { h.event(BEEP,3-sar2(d),(tick&15)==8 ? 2000 : 3000); ++successes; }
			break;
		case 0xEC:
			if(s.bell_strikes && !(tick&15)) { h.event(SWEEP,-10,20000,2000,1,3116); ++successes; }
			break;
		case 0xA4: case 0xC9: case 0x130: case 0x13D:
			if(h.random(3,0)==0) {
				++successes;
				for(int j=0; j<5; ++j) {
					if(h.random((uint16_t)(d+7),0)==0) h.event(ON,h.random(15000,2000));
					else h.event(OFF);
					h.event(DELAY,1,8);
				}
				h.event(OFF);
			}
			break;
		case 0x13F:
			if(h.random(1,0)==0) {
				++successes;
				for(int j=0; j<80; ++j) {
					if(h.random(15,0)==0) h.event(ON,h.random((uint16_t)(1500-(d<<8)),200));
					else h.event(OFF);
					h.event(DELAY,1,8);
				}
				h.event(OFF);
			}
			break;
		case 0xEA: h.event(NOISE,25000-(d<<11),30-4*d,10); ++successes; break;
		case 0x11F: h.event(NOISE,10000-(d<<10),60-4*d,20); ++successes; break;
		case 0x188: {
			int n=note(r);
			if(n && !s.driver) { h.event(SFX,frequency[n-1],18); ++successes; }
			++r.position;
			if(note(r)==0xFF) r.position=0;
			break;
		}
		default: break;
		}
		// Signed limit comparison is AFTER every candidate, including ignored/skipped ones.
		if(successes>=U6ObjList::Mem::s16(s.limit)) break;
	}
	if(s.clock_strikes && !(tick&3)) --s.clock_strikes;
	if(s.bell_strikes && !(tick&15)) {
		--s.bell_strikes;
		if(!s.bell_strikes) h.event(TILE,0,bell_tile);
	}
	h.event(WAIT,1);
}

inline uint8_t strikes(uint8_t hour) { uint8_t n=hour%12; return n ? n : 12; }
// Two other original hour-change flags remain outside this narrow sound port.
inline void turn(State &s, uint8_t hour, uint8_t &hour_flag)
{
	if(s.previous_hour!=hour) {
		if(s.previous_hour!=0xFF) { hour_flag=1; s.clock_strikes=strikes(hour); }
		s.previous_hour=hour;
	}
}
inline bool bell(State &s, uint8_t hour, uint8_t &hour_flag)
{
	if(!hour_flag) return false;
	hour_flag=0; s.bell_strikes=strikes(hour); return true;
}
inline int upper(uint8_t c) { return c>='a' && c<='z' ? c-'a'+'A' : c; }
// 117F6/11796. Generic argument parser; _main passes only the first six file bytes.
inline void config(State &s, const uint8_t *p, size_t n)
{
	for(size_t i=0; i<n && p[i]; ++i) {
		bool hex=false;
		switch(upper(p[i])) {
		case '$': s.dollar=1; break;          // 0x11860 (nothing clears it)
		case 'V': s.video=0; break;           // 0x11869..0x1188D: ds:1C8 = 0..4
		case 'E': s.video=1; break;
		case 'T': s.video=2; break;
		case 'C': s.video=3; break;
		case 'H': s.video=4; break;
		case 'M': s.mouse=1; break;           // 0x11895 / 0x1189C: ds:1D0
		case 'K': s.mouse=0; break;
		case 'N': s.driver=0; break;
		case 'A': s.driver=1; s.port=0x388; hex=i+1<n && (p[i+1]=='2' || p[i+1]=='3'); break;
		case 'X': s.driver=2; s.port=0x220; hex=i+1<n && p[i+1]=='2'; break;
		case 'Y': s.driver=3; break;
		case 'R': s.driver=4; break;
		case 'Z': s.driver=5; s.port=0x220; hex=i+1<n && p[i+1]=='2'; break;
		case 'I': s.driver=6; s.port=0x280; hex=i+1<n && p[i+1]=='2'; break;
		default: break;
		}
		if(hex) {
			s.port=0;
			while(i+1<n) {
				int c=upper(p[i+1]), d=c>='0' && c<='9' ? c-'0' : c>='A' && c<='F' ? c-'A'+10 : -1;
				if(d<0) break;
				s.port=(uint16_t)((s.port<<4)+d); ++i;
			}
		}
	}
}
}
#endif
