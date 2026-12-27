#ifndef __U6AmbientPcm_h__
#define __U6AmbientPcm_h__
// Native PC-speaker output; all gameplay RNG runs before mixer submission.
#include <vector>
#include <algorithm>
#include <new>
#include "U6Ambient.h"
#include "U6Speaker.h"
#include "mixer/audiostream.h"

namespace U6AmbientPcm {
/* One sound (or a group without a break between them) as samples. plan 126 3-A: made by U6Speaker's replica of the original's
 * speaker routines, at its own rate */
class Program : public Audio::AudioStream, private U6Speaker::Sink {
	std::vector<sint16> data;
	size_t read;
	bool good, done;
	// [U6 orig] plan 109 §513 E1b: a list distance >= 0x100 (the out-of-range byte write) makes 37345's beep 3BAB8 run
	// 3B8AA's outer count 3 - (d sar 2) = 0xFFC2.. (dec / jnz: 0 = 65536) - up to 65536 units per entry, four entries:
	// about 10.1 million samples. The buffer grows on demand up to this bound.
	enum { max_samples=11000000 };
	U6Speaker::Wave wave;
	U6Speaker::Tune tune;
	void state(uint32_t cycles, bool on, uint16_t div) { wave.state(cycles,on,div); }
	void check() { if(wave.full) discard(); }
public:
	enum { rate=U6Speaker::sample_rate };
	explicit Program(bool enabled) : read(0), good(enabled), done(false), wave(data,max_samples), tune(*this) {}
	void discard() { good=false; data.clear(); }
	bool ready() const { return good; }
	size_t samples() const { return data.size(); }
	// the speaker's routines of the original, one after the other
	template<class F> void play(F f)
	{
		if(!good) return;
		try { if(!f(tune)) discard(); else check(); } catch(const std::bad_alloc &) { discard(); }
	}
	void event(U6Ambient::Event kind, uint16 a, uint16 b, uint16 c, uint16 d, uint16 e)
	{
		play([&](U6Speaker::Tune &t) {
			switch(kind) {
			case U6Ambient::SWEEP: t.stutter((sint16)a,b,c,d,e); break;
			case U6Ambient::BEEP: t.tone(b,a); break;
			case U6Ambient::ON: t.on(a); break;
			case U6Ambient::OFF: t.off(); break;
			case U6Ambient::DELAY: if(a!=1 || b!=8) return false; t.rest(40); t.delay(a,b); break;   // (its random numbers' time)
			// [U6 orig] a step of 0, a zero modulus (the original hangs / divides by zero): no list distance gives one
			case U6Ambient::NOISE: return t.noise(a,b,c);
			case U6Ambient::SFX: return b==18 && t.effect(18,a,[](int, int lo) { return lo; });
			default: break; // logical TILE/WAIT have their own main-thread consumer
			}
			return true;
		});
	}
	void finish() { if(!done && good) { done=true; try { wave.finish(); check(); } catch(const std::bad_alloc &) { discard(); } } }
	int readBuffer(sint16 *out, const int count)
	{
		if(count<=0) return 0;
		size_t n=std::min((size_t)count,data.size()-read);
		std::copy(data.begin()+read,data.begin()+read+n,out); read+=n;
		return (int)n;
	}
	bool isStereo() const { return false; }
	int getRate() const { return rate; }
	bool endOfData() const { return read==data.size(); }
	uint32 getLengthInMsec() { return (uint32)((uint64_t)data.size()*1000/rate); }
};
}
#endif
