#ifndef __U6ExplosionFootprint_h__
#define __U6ExplosionFootprint_h__
// [U6 orig] 38962 + 37CBD(flags=6,range=3): logical rays/list, independent of driver/audio output.
#include <stdint.h>
#include <string.h>
namespace U6ExplosionFootprint {
static const int8_t dx[16]={2,1,0,1,-1,-1,-2,-1,0,-1,-2,-2,2,2,1,1};
static const int8_t dy[16]={-1,2,-2,-1,2,-1,0,1,2,-2,-1,1,1,0,1,-2};
struct State {
	uint16_t x[16],y[16],last_x,last_y;
	int16_t hits[64];
	State() : last_x(0),last_y(0) { memset(x,0,sizeof(x));memset(y,0,sizeof(y));for(int i=0;i<64;++i) hits[i]=-1; }
	bool same(const State &s) const {
		return last_x==s.last_x && last_y==s.last_y && !memcmp(x,s.x,sizeof(x))
			&& !memcmp(y,s.y,sizeof(y)) && !memcmp(hits,s.hits,sizeof(hits));
	}
};
struct Host {
	virtual ~Host() {}
	virtual bool terrain(int x,int y,uint8_t &flags)=0;
	virtual bool first(int x,int y,int &record)=0;
	virtual bool next(int &record)=0;
	// flags is the actual covering tile's flags2 (base+frame-ds0658).
	virtual bool item(int record,uint16_t &word,uint8_t &movement,uint8_t &flags)=0;
};
inline bool eligible(int r,uint16_t word,uint8_t movement)
{ return r<0x100 && !((word&0x3FF)==0x165 && (word>>10)==0) && !(movement&0x10); }
inline bool cell(Host &h,int x,int y,uint8_t *bits,State &s,int *append,bool &blocked)
{
	int r=-1;blocked=false;
	if(!h.first(x,y,r)) return false;
	while(r>=0 && (!append || *append<63)) {
		uint16_t word=0;uint8_t movement=0,flags=0;
		if(!h.item(r,word,movement,flags)) return false;
		if(eligible(r,word,movement)) {
			if(append) s.hits[(*append)++]=(int16_t)r;
			else bits[r>>3]|=(uint8_t)(1u<<(r&7));
		}
		if(flags&0x20) { blocked=true;break; }
		if(!h.next(r)) return false;
	}
	return true;
}
// [U6 orig] plan 109i-38: 0x2BB2F -> 37CBD(flags 0, one path) from (fx,fy) to (tx,ty) within range (DS196C).
// end = the last tile entered (the caller's x/y on return), last = ds:EBFE/EC00 (the last tile that passed, the start
// at first: 37D07/37D11), reached = end is the requested tile; the shared EC1E list gets the path's actors (numeric
// order, at most 63) and a new sentinel, its tail kept. The EC9E re-target (2B8E1) is not made.
// stop_step: the zero-based pixel step of a range cut / block (-1: none; 0x38642 stores it), length: the pixel steps (major)
// - plan 109 §513 F2: the attack flight's dirty rect (U6DirtyRect::undrawn_path / drawn_path)
struct Line { bool reached; uint16_t end_x,end_y; int32_t stop_step,length; };
inline bool line(Host &h,uint16_t fx,uint16_t fy,uint16_t tx,uint16_t ty,int range,const uint8_t *range_tbl,Line &out,
                 State &shared)
{
	State s=shared;s.last_x=fx;s.last_y=fy;
	uint8_t bits[32]={0};
	int px=fx*16+8,py=fy*16+8,x=fx,y=fy;
	// [U6 orig] 37CBD:104-105: the pixel deltas are 16-bit words (an endpoint 0xFFFF lies west of x 1) - plan 109i-42 §143b
	int a=(int16_t)(uint16_t)((tx-fx)*16),b=(int16_t)(uint16_t)((ty-fy)*16);
	int xlo=a<0?-1:1,xhi=xlo,ylo=0,yhi=b<0?-1:1;
	int major=a<0?-a:a,minor=b<0?-b:b;
	if(major<minor) { int t=major;major=minor;minor=t;ylo=yhi;xhi=xlo;xlo=0; }
	int error=2*minor-major,lo=2*minor,hi=2*(minor-major);
	out.stop_step=-1;out.length=major;
	for(int step=0;step<major;++step) {
		bool high=error>=0;error+=high?hi:lo;px+=high?xhi:xlo;py+=high?yhi:ylo;
		int nx=px>>4,ny=py>>4;if(nx==x && ny==y) continue;
		int ax=nx-fx,ay=ny-fy;if(ax<0) ax=-ax;if(ay<0) ay=-ay;
		if(!(ax<8 && ay<8 && range_tbl[ax*8+ay]<=range)) { out.stop_step=step;break; }
		x=nx;y=ny;uint8_t flags=0;
		if(!h.terrain((uint16_t)nx,(uint16_t)ny,flags)) return false;   // the original's tile words
		bool blocked=true;
		if((ax<2 && ay<2 && (flags&8)) || !(flags&0x20))
			if(!cell(h,(uint16_t)nx,(uint16_t)ny,bits,s,NULL,blocked)) return false;
		if(blocked) { out.stop_step=step;break; }
		s.last_x=(uint16_t)nx;s.last_y=(uint16_t)ny;
	}
	int n=0;for(int r=0;r<256 && n<63;++r) if(bits[r>>3]&(1u<<(r&7))) s.hits[n++]=(int16_t)r;
	s.hits[n]=-1;
	out.end_x=(uint16_t)x;out.end_y=(uint16_t)y;out.reached=out.end_x==tx && out.end_y==ty;
	shared=s;return true;
}
// [U6 orig] plan 109i-42 §143a: 37CBD(flags 0) with n paths (1..16) from (fx,fy) to (tx[i],ty[i]) within range (DS196C)
// - the triple crossbow's 0x2BB89 call (n = its bolts, at most 3). The paths step together, one pixel each in path order
// (37CBD:138-149). When a path enters a new tile: the range cut first (37CBD:195-196), then the tile becomes its current
// one, then the terrain boundary (an adjacent window passes) and the blocking object; a stop sets its length to this
// pixel AND ends this pixel's inner loop (37CBD:236), so the later paths do not move on this pixel and can end a pixel
// short. end = the last tile entered, reached = it is the request (a blocked request still counts), last = path 0's last
// tile passed (EBFE/EC00, the start at first); EC1E as line(). No centre scan (that is 38962's), no EC9E re-target.
// stop_step / length: as Line, per path (plan 109 §513 F2b: the triple crossbow's dirty rect, U6DirtyRect::drawn_rays)
struct Lines { bool reached[16]; uint16_t end_x[16],end_y[16]; int32_t stop_step[16],length[16]; };
inline bool lines(Host &h,uint16_t fx,uint16_t fy,int n,const uint16_t *tx,const uint16_t *ty,int range,const uint8_t *range_tbl,
                  Lines &out,State &shared)
{
	if(n<1 || n>16) return false;
	struct Ray { int px,py,x,y,major,minor,xlo,xhi,ylo,yhi,error,lo,hi; } rays[16];
	State s=shared;s.last_x=fx;s.last_y=fy; // lines: EC1E tail kept
	uint8_t bits[32]={0};int steps=0;
	for(int i=0;i<n;++i) {
		Ray &r=rays[i];r.x=fx;r.y=fy;r.px=fx*16+8;r.py=fy*16+8;
		int a=(int16_t)(uint16_t)((tx[i]-fx)*16),b=(int16_t)(uint16_t)((ty[i]-fy)*16);   // 37CBD:104-105 words
		r.xlo=r.xhi=a<0?-1:1;r.ylo=0;r.yhi=b<0?-1:1;
		r.major=a<0?-a:a;r.minor=b<0?-b:b;
		if(r.major<r.minor) { int t=r.major;r.major=r.minor;r.minor=t;r.ylo=r.yhi;r.xhi=r.xlo;r.xlo=0; }
		r.error=2*r.minor-r.major;r.lo=2*r.minor;r.hi=2*(r.minor-r.major);
		if(r.major>steps) steps=r.major;
		out.length[i]=r.major;out.stop_step[i]=-1;
	}
	for(int step=0;step<steps;++step) for(int i=0;i<n;++i) {
		Ray &r=rays[i];if(step>=r.major) continue;
		bool high=r.error>=0;r.error+=high?r.hi:r.lo;r.px+=high?r.xhi:r.xlo;r.py+=high?r.yhi:r.ylo;
		int nx=r.px>>4,ny=r.py>>4;if(nx==r.x && ny==r.y) continue;
		int ax=nx-fx,ay=ny-fy;if(ax<0) ax=-ax;if(ay<0) ay=-ay;
		bool stop=!(ax<8 && ay<8 && range_tbl[ax*8+ay]<=range); // lines
		if(!stop) {
			r.x=nx;r.y=ny; // lines: before the boundary test
			uint8_t flags=0;
			if(!h.terrain((uint16_t)nx,(uint16_t)ny,flags)) return false;   // the original's tile words
			bool blocked=true;
			if((ax<2 && ay<2 && (flags&8)) || !(flags&0x20))
				if(!cell(h,(uint16_t)nx,(uint16_t)ny,bits,s,NULL,blocked)) return false;
			stop=blocked;
		}
		if(stop) { r.major=step;out.stop_step[i]=step;break; } // lines
		if(i==0) { s.last_x=(uint16_t)nx;s.last_y=(uint16_t)ny; } // lines
	}
	for(int i=0;i<n;++i) {
		out.end_x[i]=(uint16_t)rays[i].x;out.end_y[i]=(uint16_t)rays[i].y;
		out.reached[i]=out.end_x[i]==tx[i] && out.end_y[i]==ty[i];
	}
	int k=0;for(int r=0;r<256 && k<63;++r) if(bits[r>>3]&(1u<<(r&7))) s.hits[k++]=(int16_t)r; // lines hits
	s.hits[k]=-1;
	shared=s;return true;
}
// stop_steps (plan 109 §513 F4): each ray's blocked pixel step, -1 none (U6DirtyRect::drawn_rays' trail rect / steps)
inline bool run(Host &h,uint16_t cx,uint16_t cy,State &out,int32_t *stop_steps=NULL)
{
	if(stop_steps) for(int i=0;i<16;++i) stop_steps[i]=-1;
	struct Ray { int px,py,x,y,major,minor,xlo,xhi,ylo,yhi,error,lo,hi; } rays[16];
	State s=out;s.last_x=cx;s.last_y=cy; // EC1E tail beyond the new sentinel survives nested calls.
	uint8_t bits[32]={0};int steps=0;
	for(int i=0;i<16;++i) {
		Ray &r=rays[i];r.x=cx;r.y=cy;r.px=cx*16+8;r.py=cy*16+8;
		int a=dx[i]*16,b=dy[i]*16;
		r.xlo=r.xhi=a<0?-1:1;r.ylo=0;r.yhi=b<0?-1:1;
		r.major=a<0?-a:a;r.minor=b<0?-b:b;
		if(r.major<r.minor) { int t=r.major;r.major=r.minor;r.minor=t;r.ylo=r.yhi;r.xhi=r.xlo;r.xlo=0; }
		r.error=2*r.minor-r.major;r.lo=2*r.minor;r.hi=2*(r.minor-r.major);
		if(r.major>steps) steps=r.major;
	}
	for(int step=0;step<steps;++step) for(int i=0;i<16;++i) {
		Ray &r=rays[i];if(step>=r.major) continue;
		bool high=r.error>=0;r.error+=high?r.hi:r.lo;r.px+=high?r.xhi:r.xlo;r.py+=high?r.yhi:r.ylo;
		int nx=r.px>>4,ny=r.py>>4;if(nx==r.x && ny==r.y) continue;
		// These fixed endpoints never exceed |dx|=|dy|=2 (DS196C <=3); production bounds exclude signed overflow.
		r.x=nx;r.y=ny;uint8_t flags=0;
		if(!h.terrain(nx,ny,flags)) return false;
		int ax=nx-cx,ay=ny-cy;if(ax<0) ax=-ax;if(ay<0) ay=-ay;
		bool blocked=true;
		if((ax<2 && ay<2 && (flags&8)) || !(flags&0x20))
			if(!cell(h,nx,ny,bits,s,NULL,blocked)) return false;
		if(blocked) { r.major=step;if(stop_steps) stop_steps[i]=step;break; } // 38644: break the entire inner ray loop for THIS pixel.
		if(i==0) { s.last_x=(uint16_t)nx;s.last_y=(uint16_t)ny; }
	}
	for(int i=0;i<16;++i) { s.x[i]=(uint16_t)rays[i].x;s.y[i]=(uint16_t)rays[i].y; }
	int n=0;for(int a=0;a<256 && n<63;++a) if(bits[a>>3]&(1u<<(a&7))) s.hits[n++]=(int16_t)a;
	s.hits[n]=-1; // 38950 writes a fresh ray sentinel before 38962 scans the shared list.
	// 389BD..389CE scans only indices 0..61, even when the ray list already has 63 entries.
	n=0;while(n<62 && s.hits[n]>=0) ++n;
	bool ignored=false;if(!cell(h,cx,cy,bits,s,&n,ignored)) return false;
	s.hits[n]=-1;out=s;return true;
}
}
#endif
