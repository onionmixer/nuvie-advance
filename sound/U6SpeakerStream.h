#ifndef __U6SpeakerStream_h__
#define __U6SpeakerStream_h__
/* [U6 orig] plan 113f: the PC speaker as one endless stream. The original's sounds hold the program for their own length only
 * (0x3B8AA); the audio device takes its samples a buffer (about 93 ms) at a time. Each program is placed on the stream as far
 * after the one before as the clock says, so the caller need not wait for the device. */
#include <algorithm>
#include <deque>
#include <memory>
#include "U6AmbientPcm.h"
#include "mixer/mutex.h"

class U6SpeakerStream : public Audio::AudioStream {
	struct Item { std::unique_ptr<U6AmbientPcm::Program> program; uint64_t start; };
	mutable Common::Mutex mutex;
	std::deque<Item> items;
	uint64_t pos;       // samples given to the mixer (silence included)
	uint64_t end;       // where the last program ends
	uint32 end_ms;      // the caller's clock at that end, and the samples of its last part of a ms
	uint32 end_part;
	const bool coupled; // plan 126 3-A: the speaker follows changes only (60 Hz and up); a closed gate is the low level
	double in, level;
	enum { rate=U6AmbientPcm::Program::rate };
public:
	enum { late_ms=250 }; // more than the device's buffer and the mixer's read-ahead
	explicit U6SpeakerStream(bool ac=true) : pos(0), end(0), end_ms(0), end_part(0), coupled(ac), in(0), level(0) {}

	// now: the caller's clock in ms. The caller goes on at now + the program's length at the earliest.
	void submit(U6AmbientPcm::Program *p, uint32 now)
	{
		std::unique_ptr<U6AmbientPcm::Program> program(p);
		p->finish();
		const size_t n=p->samples();
		Common::StackLock lock(mutex);
		const sint32 passed=(sint32)(now-end_ms);
		uint64_t gap=passed>0 ? (uint64_t)passed*rate/1000 : 0;
		gap=gap>end_part ? gap-end_part : 0;
		uint64_t at=end+gap;
		const uint64_t late=pos+(uint64_t)late_ms*rate/1000;
		if(at>late) // the first sound, or the device stood still: at once; a device slower than the clock: the silences give way
			at=end<=pos ? pos : std::min(end+gap/2,std::max(end,late));
		if(at<pos) at=pos;
		Item item; item.program=std::move(program); item.start=at;
		items.push_back(std::move(item));
		// (given before the one before is over: its time follows that one's end)
		const bool queued=passed<=0; // (at its very end: the rest of that ms counts)
		const uint64_t all=n+(queued ? end_part : 0);
		const uint32 length=(uint32)(all*1000/rate);
		end=at+n; end_ms=(queued ? end_ms : now)+length; end_part=(uint32)(all-(uint64_t)length*rate/1000);
	}
	// by the caller's clock: how long the sounds given so far go on
	uint32 ahead_ms(uint32 now) const
	{
		Common::StackLock lock(mutex);
		const sint32 d=(sint32)(end_ms-now);
		return d>0 ? (uint32)d : 0; // (the mixer may have taken it all already: read ahead, not heard)
	}
	// plan 126 3-A: the sound off, another game loaded, a long sound the game did not wait for: what is left is not played
	void clear(uint32 now)
	{
		Common::StackLock lock(mutex);
		items.clear(); end=pos; end_ms=now; end_part=0;
	}
	// how much is still to be given to the mixer
	uint32 pending_ms() const
	{
		Common::StackLock lock(mutex);
		return end>pos ? (uint32)((end-pos)*1000/rate) : 0;
	}
	// (called by the mixer with its own lock held: no mixer call in here)
	int readBuffer(sint16 *out, const int count)
	{
		Common::StackLock lock(mutex);
		const int all=count;
		int done=0;
		while(done<count) {
			if(items.empty() || items.front().start>pos) {
				int n=count-done;
				if(!items.empty() && items.front().start-pos<(uint64_t)n) n=(int)(items.front().start-pos);
				std::fill(out+done,out+done+n,0); done+=n; pos+=n;
				continue;
			}
			int n=items.front().program->readBuffer(out+done,count-done);
			if(n<=0) { items.pop_front(); continue; }
			done+=n; pos+=n;
		}
		if(coupled) for(int i=0; i<all; ++i) {
			const double x=out[i];
			level=(level+x-in)*0.99149; in=x;               // exp(-2 pi 60 / 44100)
			if(level<0.5 && level>-0.5) level=0;
			out[i]=(sint16)level;
		}
		return done;
	}
	bool isStereo() const { return false; }
	int getRate() const { return rate; }
	bool endOfData() const { return false; }
};
#endif
