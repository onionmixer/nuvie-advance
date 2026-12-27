#ifndef __U6Speaker_h__
#define __U6Speaker_h__
/* [U6 orig] plan 126 3-A: the PC speaker as game.exe drives it. The original's sounds are loops that write the timer's channel 2
 * (port 42h: the divisor) and the speaker's gate (port 61h, bits 0-1) and wait in counted loops (ds:2FC6, measured at the start,
 * 0x3B35E). Tune follows those routines and gives the states (gate, divisor) with their lengths in instructions of the reference
 * machine (dosbox-x, 3000 a ms, ds:2FC6 = 1305); Wave makes samples of them. No nuvie types: tools/compare/u6_speaker_check.py
 * compiles this file alone and compares it with the port writes of the original. */
#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace U6Speaker {

enum { sample_rate=44100, cycles_per_second=3000000, loop_count=1305 /* ds:2FC6 */, timer_rate=1193182 };

inline uint16_t &noise_seed() { static uint16_t s=0x7664; return s; }   // ds:3098: runs on from sound to sound

// the samples (0 .. 2 * level) of the speaker's states
class Wave {
	enum { level=5000 };
	std::vector<int16_t> &out;
	size_t limit;
	double sum, filled, last;       // the sample being filled (in samples), the one before
	bool gate, high;
	double left;                    // timer ticks to the end of this half period
	static uint32_t half(uint16_t div, bool h) { const uint32_t d=div ? div : 0x10000; return h ? (d+1)/2 : d/2; }
	void put(double samples, double v)
	{
		while(samples>0 && !full) {
			double n=1.0-filled; if(n>samples) n=samples;
			sum+=n*v; filled+=n; samples-=n;
			if(filled>=1.0-1e-9) {
				if(out.size()>=limit) { full=true; return; }
				out.push_back((int16_t)((sum+last)*level));     // (with the one before: the 19.9 kHz carrier of a stutter)
				last=sum; sum=0; filled=0;
			}
		}
	}
public:
	bool full;
	Wave(std::vector<int16_t> &o, size_t max) : out(o), limit(max), sum(0), filled(0), last(0), gate(false), high(false), left(0), full(false) {}
	void state(uint32_t cycles, bool on, uint16_t div)
	{
		if(on && !gate) { high=true; left=half(div,true); }     // the gate's rising edge starts the period (mode 3)
		gate=on;
		if(!on) { put((double)cycles*sample_rate/cycles_per_second,0); return; }
		double ticks=(double)cycles*timer_rate/cycles_per_second;
		while(ticks>0 && !full) {
			const double n=ticks<left ? ticks : left;
			put(n*sample_rate/timer_rate,high ? 1 : 0);
			ticks-=n; left-=n;
			if(left<=0) { high=!high; left+=half(div,high); }       // a new divisor counts from the half period's end
		}
	}
	// the last part sample
	void finish() { if(filled>0) put(1.0-filled,0); }
};

struct Sink { virtual ~Sink() {} virtual void state(uint32_t cycles, bool on, uint16_t div)=0; };

class Tune {
	Sink &sink;
	bool gate;
	uint16_t div;
	static uint32_t units(uint32_t count, int shift) { return (count ? count : 0x10000)*(2*(uint32_t)(loop_count>>shift)+3); }
	void wait(uint32_t cycles) { if(cycles) sink.state(cycles,gate,div); }
public:
	Tune(Sink &s) : sink(s), gate(false), div(0) {}
	// 0x3BA08: the tone f from now on (18 and lower: the original divides by too little and stops)
	void on(uint16_t f) { wait(14); div=(uint16_t)(f>0x12 ? 0x1234DE/f : 0xFFFF); wait(3); gate=true; wait(5); }
	void off() { wait(2); gate=false; wait(1); }                     // 0x3BA00
	// 0x3B8AA(count, k): the shift is the word at ds:3066 + k (k = 1: 0, k = 8: 2)
	void delay(uint16_t count, int k) { wait(units(count,k==8 ? 2 : 0)+18); }
	void rest(uint32_t cycles) { wait(cycles); }                     // the caller's own instructions
	// 0x3BAB8(f, count)
	void tone(uint16_t f, uint16_t count) { wait(8); on(f); wait(4); delay(count,1); wait(1); off(); wait(2); }
	// 0x3BA34(bound, length, step): noise between 100 and bound
	bool noise(uint16_t bound, uint16_t length, uint16_t step)
	{
		const uint16_t span=(uint16_t)(bound-0x64+1);
		if(!step || !span) return false;                // (the original never ends / divides by zero)
		uint16_t &seed=noise_seed(); int16_t acc=0; uint32_t n=0;
		wait(11); gate=true;
		do {
			if(++n>0x10000) return false;
			seed=(uint16_t)(seed+0x9248); seed=(uint16_t)((seed>>3)|(seed<<13)); seed^=0x9248; seed=(uint16_t)(seed+0x11);
			wait(22); div=(uint16_t)(0x1234DE/(seed%span+0x64));
			wait(units(step,4)+9);
			acc=(int16_t)(acc+(int16_t)step);
		} while(acc<(int16_t)length);
		wait(2); gate=false; wait(5);
		return true;
	}
	// 0x3B956(step, start, count, unit, add): a sum that runs over 16 bits against a sliding threshold
	void stutter(int16_t step, uint16_t start, uint16_t count, uint16_t unit, uint16_t add)
	{
		uint16_t sum=0, bx=start;
		wait(15); div=0x3C; wait(6);
		uint32_t n=count ? count : 0x10000;
		do {
			sum=(uint16_t)(sum+add);
			const bool g=sum>bx;
			wait(9); gate=g; wait(g ? 0 : 1);
			bx=(uint16_t)(bx+step);
			wait(6+(unit ? unit : 0x10000)*(2*(uint32_t)(loop_count/24)+3)+3);
		} while(--n);
		wait(2); gate=false; wait(6);
	}
	// 0x36E28(length, step, end, start)
	void sweep(uint16_t start, uint16_t end, uint16_t step, uint16_t length)
	{
		if((int16_t)length<=0 || !step) return;
		const int16_t add=(int16_t)((int16_t)(uint16_t)((end-start)*step)/(int16_t)length);
		uint16_t f=start;
		wait(18);
		for(int16_t i=0; i<(int16_t)length; i=(int16_t)(i+step)) { wait(4); on(f); wait(4); delay(step,1); wait(3); f=(uint16_t)(f+add); }
		wait(3); off(); wait(5);
	}
	// 0x21145(circle 1..8): the noise (part 1), the two stutters round which the screen is turned over (part 2)
	void cast(int part, int circle)
	{
		static const uint8_t slide[]={3,2,2,2,1,1,1,1,1};                                                   // ds:0EC8
		static const uint16_t up[]={0xA8C,0xBB8,0x3E8,0x64,0x1388,0xFA0,0x9C4,0x3E8,1};                      // ds:0EA4
		static const uint16_t down[]={0x7FBC,0x7918,0x9088,0xAFC8,0x7918,0x84D0,0x8E94,0x9858,0xA410};       // ds:0EB6
		static const uint16_t pitch[]={0x226A,0x1E96,0x1B94,0x1996,0x173E,0x15C2,0x143C,0x12D4,0x1180};      // ds:0E92
		if(circle<0 || circle>8) return;
		if(part==1) { noise(700,(uint16_t)(circle*0x640+8000),800); return; }
		stutter(slide[circle],up[circle],(uint16_t)(circle*4000+10000),1,pitch[circle]);
		stutter((int16_t)-slide[circle],down[circle],(uint16_t)(circle*4000+10000),1,pitch[circle]);
	}
	void bell() { stutter(-1,20000,16000,1,2000); }                 // 0x32AAD
	void death()                                                    // 0x2A8A5
	{
		static const uint16_t t[]={0x12C,0x119,0x12C,0xFA,0x119,0xDE,0xFA,0xFA};
		for(int i=0; i<8; ++i) stutter(3,1,20000,1,t[i]);
	}
	// the slot of the crackling sounds: 40 of them, a tone (0: none) and the delay (1, 8) each
	void slot(uint16_t f, int draws=1) { wait(9+23*draws); if(f) on(f); else off(); wait(5); delay(1,8); wait(3); }
	/* 0x36E85(arg, number). draw(high, low): the game's random numbers, in the original's order (both ends count) */
	template<class Draw> bool effect(int number, uint16_t arg, Draw draw)
	{
		wait(12);
		switch(number) {
		case 0: off(); break;
		case 1: tone(arg,10); break;                                 // a blocked step: 311
		case 2: stutter(-5,30000,6000,1,(uint16_t)((int16_t)arg>>1)); break;    // the harp
		case 3: stutter(-3,15000,4000,1,arg); break;                 // the harpsichord
		case 4: return noise(10000,800,1);                           // a hit
		case 7:                                                      // hail
			if((int16_t)arg<0) return noise(3000,800,1);
			for(int i=0; i<40; ++i) {
				if((int16_t)arg<=0x13) { wait(5); delay(1,8); wait(3); }
				else {
					wait(6);
					if(draw(7,0)==0) slot((uint16_t)(draw(0x28,0)+arg),2); else slot(0);
				}
			}
			off(); break;
		case 8: for(int i=0; i<40; ++i) slot((uint16_t)draw(200,19)); off(); break;     // an earthquake
		case 9: sweep(1200,2000,1,40); break;                        // a corpser drags one under
		case 10: return noise(600,7000,1);                           // ... and gives one back
		case 11: for(int i=0; i<20; ++i) { wait(8); if(!noise((uint16_t)draw(4800,600),350,1)) return false; } break;       // an acid slug
		case 12: case 13: sweep(800,2000,1,50); break;               // a failure
		case 14: tone(2000,10); break;                               // a success
		case 15: for(int f=2000; f<20000; f+=1000) { wait(6); if(!noise((uint16_t)f,120,40)) return false; } break;         // broken glass
		case 17: sweep(400,750,5,150); break;                        // a swing
		case 18: stutter(-20,20000,2000,1,(uint16_t)((int16_t)arg>>1)); break;  // the lute
		case 19: tone((uint16_t)((int16_t)arg>>2),200); break;       // the panpipes
		case 20: tone(arg,6); stutter(-25,30000,700,1,arg); break;   // the xylophone
		case 21:                                                     // Kal Lor
			for(int i=0; i<50; ++i) { wait(26); stutter((int16_t)((50-i)*4),(uint16_t)(10000-i*64),1000,1,(uint16_t)(i*16+800)); }
			stutter(8,0,8000,1,1600); break;
		case 22: sweep(5000,8000,1,100); break;                      // the rubber duck
		default: return false;                                       // (5, 16: a flight's, U6ObjListBridge's flight_sound; the rest: none)
		}
		wait(6);
		return true;
	}
};

}
#endif
