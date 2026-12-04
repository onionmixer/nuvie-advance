#ifndef __U6AmbientPcm_h__
#define __U6AmbientPcm_h__
// Native PC-speaker output policy for 37345; all gameplay RNG runs before mixer submission.
#include <vector>
#include <algorithm>
#include <new>
#include "U6Ambient.h"
#include "decoder/PCSpeakerStream.h"

namespace U6AmbientPcm {
class Program : public Audio::AudioStream {
	std::vector<sint16> data;
	size_t used, read;
	uint16 tone;
	bool good;
	// [U6 orig] plan 109 §513 E1b: a list distance >= 0x100 (the out-of-range byte write) makes 37345's beep 3BAB8 run
	// 3B8AA's outer count 3 - (d sar 2) = 0xFFC2.. (dec / jnz: 0 = 65536) - up to 65536 units (17 samples each, python) per
	// entry, four entries: 4456448 samples. The buffer grows on demand up to this bound (which still catches a
	// nonterminating primitive read); normal lists stay within 8000 samples.
	enum { max_samples=5000000 };
	bool room(size_t n)
	{
		if(used+n>(size_t)max_samples) return false;
		if(data.size()<used+n) data.resize(std::min((size_t)max_samples,std::max(used+n,data.size()*2)));
		return true;
	}
	void append(Audio::AudioStream &stream)
	{
		while(good && !stream.endOfData()) {
			if(!room(512)) { discard(); break; }
			int n=stream.readBuffer(&data[used],512);
			if(n<=0 || n>512) { discard(); break; }
			used+=n;
		}
	}
public:
	explicit Program(bool enabled) : used(0), read(0), tone(0), good(enabled)
	{
		if(enabled) try { data.resize(176400); } catch(const std::bad_alloc &) { good=false; }
	}
	void discard() { good=false; used=0; }
	bool ready() const { return good; }
	size_t samples() const { return used; }
	void event(U6Ambient::Event kind, uint16 a, uint16 b, uint16 c, uint16 d, uint16 e)
	{
		if(!good) return;
		try {
			switch(kind) {
			case U6Ambient::SWEEP: { PCSpeakerStutterStream s(U6ObjList::Mem::s16(a),b,c,d,e); append(s); break; }
			case U6Ambient::BEEP:   // 3BAB8: the tone for 3B8AA(a, 1)'s a units - a == 0 is 65536 (dec / jnz)
				if(a) { PCSpeakerFreqStream s(b,a); append(s); }
				else { PCSpeakerFreqStream s(b,0xFFFF); append(s); PCSpeakerFreqStream s1(b,1); append(s1); }
				break;
			case U6Ambient::ON: tone=a; break;
			case U6Ambient::OFF: tone=0; break;
			case U6Ambient::DELAY:
				// 3B8AA(1,8): shift word at 3066+8 is 2. Native rate: 1/(750*4) seconds.
				if(a!=1 || b!=8 || !room(7)) { discard(); break; }
				if(tone) {
					PCSpeaker speaker(SPKR_OUTPUT_RATE); speaker.SetOn(); speaker.SetFrequency(tone);
					speaker.PCSPEAKER_CallBack(&data[used],7);
				} else std::fill(data.begin()+used,data.begin()+used+7,0);
				used+=7; break;
			case U6Ambient::NOISE: {
				// [U6 orig] plan 109 §513 E1b: 3BA34(bound a, length b, step c): loop { seed 408E8 = (((seed + 0x9248) ror 3)
				// ^ 0x9248) + 0x11; the speaker at seed % (a - 0x64 + 1) + 0x64; wait c units; acc += c } while (acc < b), signed
				// (jl 0x3BAA8): ceil(b / c) steps, one for b >= 0x8000. Rendered here rather than through PCSpeakerRandomStream
				// (shared with the SFX; it plays d / c + 1 steps and ends a read early on its last step). The seed restarts per
				// program at 0x7664 as before; the original's 408E8 runs on across 37345 / 36E85 / 21145 - recorded, not here.
				// c == 0, a zero modulus or a loop that never reaches b (the original hangs / divides by zero) - no list
				// distance gives one (python over every 16-bit d) - discard.
				const uint16 span=(uint16)(a-0x64+1);
				if(!c || !span) { discard(); break; }
				const uint32 per=c*(SPKR_OUTPUT_RATE/20/800);
				PCSpeaker spk(SPKR_OUTPUT_RATE); spk.SetOn();
				uint16 seed=0x7664; sint16 acc=0; uint32 steps=0;
				do {
					if(++steps>0x10000 || !room(per)) { discard(); break; }
					seed=(uint16)(seed+0x9248); seed=(uint16)((seed>>3)|(seed<<13)); seed^=0x9248; seed=(uint16)(seed+0x11);
					spk.SetFrequency((uint16)(seed%span+0x64));
					spk.PCSPEAKER_CallBack(&data[used],per); used+=per;
					acc=(sint16)(acc+(sint16)c);
				} while(acc<(sint16)b);
				break; }
			case U6Ambient::SFX:
				if(b!=18) { discard(); break; }
				{ PCSpeakerStutterStream s(-20,20000,2000,1,a/2); append(s); } break;
			default: break; // logical TILE/WAIT have their own main-thread consumer
			}
		} catch(const std::bad_alloc &) { discard(); }
	}
	int readBuffer(sint16 *out, const int count)
	{
		if(count<=0) return 0;
		size_t n=std::min((size_t)count,used-read);
		std::copy(data.begin()+read,data.begin()+read+n,out); read+=n;
		return (int)n;
	}
	bool isStereo() const { return false; }
	int getRate() const { return SPKR_OUTPUT_RATE; }
	bool endOfData() const { return read==used; }
	uint32 getLengthInMsec() { return (uint32)(used*1000/SPKR_OUTPUT_RATE); }
};
}
#endif
