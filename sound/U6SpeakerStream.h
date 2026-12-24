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
	enum { rate=SPKR_OUTPUT_RATE };
public:
	enum { late_ms=250 }; // more than the device's buffer and the mixer's read-ahead
	U6SpeakerStream() : pos(0), end(0), end_ms(0), end_part(0) {}

	// now: the caller's clock in ms. The caller goes on at now + the program's length at the earliest.
	void submit(U6AmbientPcm::Program *p, uint32 now)
	{
		std::unique_ptr<U6AmbientPcm::Program> program(p);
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
		const uint32 length=(uint32)((uint64_t)n*1000/rate);
		end=at+n; end_ms=now+length; end_part=(uint32)(n-(uint64_t)length*rate/1000);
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
		return done;
	}
	bool isStereo() const { return false; }
	int getRate() const { return rate; }
	bool endOfData() const { return false; }
};
#endif
