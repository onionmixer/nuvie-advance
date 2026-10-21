#ifndef __U6Effects_h__
#define __U6Effects_h__
// [U6 orig] 0x12C6C / 0x12CB6 / 0x3914D. Read globals at the original branch boundaries.
#include <stdint.h>

namespace U6Effects {
struct Host {
	virtual ~Host() {}
	virtual uint16_t pending()=0;
	virtual void pending(uint16_t value)=0;
	virtual uint16_t enabled()=0;
	virtual uint8_t quake()=0;
	virtual void quake(uint8_t value)=0;
	virtual bool redraw()=0; // 18F86, not just a GUI repaint
	virtual bool idle()=0;
	virtual bool screen(uint16_t value)=0;
	virtual bool sound()=0;
	virtual bool shake(uint16_t magnitude, uint16_t count)=0;
	virtual int random(uint16_t high, uint16_t low)=0;
	virtual bool pixel(uint16_t a, uint16_t b, uint16_t c, uint16_t d, uint16_t e, uint16_t f)=0;
	virtual bool sound8()=0; // 36E85(0,8), including its sound-flag gate and gameplay RNG
};

inline bool dispatch(Host &h, bool only_pending=false)
{
	if(only_pending && !h.pending()) return true;
	if(h.pending()) {
		if(!h.redraw()) return false;
		h.pending(0); // clears even a new pending value written by redraw
	}
	// This branch is latched once; callbacks can change enabled for the NEXT dispatch.
	if(h.enabled()) {
		if(!h.idle()) return false;
		if(!h.screen(1)) return false;
		if(!h.sound()) return false;
	}
	uint8_t q=h.quake(); // current value, after sound
	if(q) {
		h.quake(0); // before a callback which can recursively dispatch
		if(!h.shake(1,q)) return false;
	}
	return true;
}

inline bool shake(Host &h, uint16_t magnitude, uint16_t count)
{
	if(!h.screen(0)) return false;
	int n=count&0x8000 ? (int)count-0x10000 : count;
	for(int i=0; i<n; ++i) {
		uint16_t x=h.random((uint16_t)(magnitude+16),(uint16_t)(16-magnitude));
		uint16_t y=h.random((uint16_t)(magnitude+16),(uint16_t)(16-magnitude));
		// Original fn45 stack words, last-pushed first.
		if(!h.pixel(16,16,(uint16_t)(y+144),(uint16_t)(x+144),y,x)) return false;
		if(!h.sound8()) return false;
	}
	return dispatch(h); // 391BF, even for zero or signed-negative count
}
}
#endif
