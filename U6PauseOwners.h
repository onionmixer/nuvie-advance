#ifndef __U6PauseOwners_h__
#define __U6PauseOwners_h__

#include <stdint.h>
#include <map>

// Native effect ownership for the explicit U6 pump; not a DOS pause-state port.
// Raw legacy requests remain separate from the composed output bits.
class U6PauseOwners
{
	uint8_t legacy;
	std::map<const void *,uint8_t> leases;
public:
	U6PauseOwners() : legacy(0) {}
	void set_legacy(uint8_t mask, bool on)
	{
		if(on) legacy|=mask; else legacy&=(uint8_t)~mask;
	}
	void acquire(const void *owner, uint8_t mask)
	{
		if(mask) leases[owner]|=mask;
	}
	void release(const void *owner, uint8_t mask)
	{
		std::map<const void *,uint8_t>::iterator i=leases.find(owner);
		if(i==leases.end()) return;
		i->second&=(uint8_t)~mask;
		if(!i->second) leases.erase(i);
	}
	uint8_t effective() const
	{
		uint8_t out=legacy;
		for(std::map<const void *,uint8_t>::const_iterator i=leases.begin();i!=leases.end();++i) out|=i->second;
		return out;
	}
	uint8_t raw_legacy() const { return legacy; }
	unsigned owners() const { return leases.size(); }
};

// U6 effect requests cannot be consumed by a legacy caller's unmatched release.
// Keep native bookkeeping wide; no truncation into Game's old 16-bit legacy count.
class U6PauseUsers
{
	uint64_t legacy;
	std::map<const void *,uint64_t> users;
public:
	U6PauseUsers() : legacy(0) {}
	void set_legacy(bool on)
	{
		if(on) ++legacy; else if(legacy) --legacy;
	}
	void acquire(const void *owner) { ++users[owner]; }
	void release(const void *owner)
	{
		std::map<const void *,uint64_t>::iterator i=users.find(owner);
		if(i==users.end()) return;
		if(--i->second==0) users.erase(i);
	}
	void release_all(const void *owner) { users.erase(owner); }
	uint64_t total() const
	{
		uint64_t out=legacy;
		for(std::map<const void *,uint64_t>::const_iterator i=users.begin();i!=users.end();++i) out+=i->second;
		return out;
	}
	uint64_t raw_legacy() const { return legacy; }
	unsigned owners() const { return users.size(); }
};

#endif
