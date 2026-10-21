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
	void append(Audio::AudioStream &stream)
	{
		while(good && !stream.endOfData()) {
			if(data.size()-used<512) { discard(); break; }
			int n=stream.readBuffer(&data[used],512);
			if(n<=0 || n>512) { discard(); break; }
			used+=n;
		}
	}
public:
	// Valid four-entry lists require at most 8000 samples with the native primitives used here.
	// Reserve once, before RNG. The larger fixed bound also detects nonterminating primitive reads.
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
			case U6Ambient::BEEP: { PCSpeakerFreqStream s(b,a); append(s); break; }
			case U6Ambient::ON: tone=a; break;
			case U6Ambient::OFF: tone=0; break;
			case U6Ambient::DELAY:
				// 3B8AA(1,8): shift word at 3066+8 is 2. Native rate: 1/(750*4) seconds.
				if(a!=1 || b!=8 || data.size()-used<7) { discard(); break; }
				if(tone) {
					PCSpeaker speaker(SPKR_OUTPUT_RATE); speaker.SetOn(); speaker.SetFrequency(tone);
					speaker.PCSPEAKER_CallBack(&data[used],7);
				} else std::fill(data.begin()+used,data.begin()+used+7,0);
				used+=7; break;
			case U6Ambient::NOISE: { PCSpeakerRandomStream s(a,b,c); append(s); break; }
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
