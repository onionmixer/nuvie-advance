#ifndef NUVIE_AUDIO_RANDOM_H
#define NUVIE_AUDIO_RANDOM_H

#include <stdint.h>

namespace Audio {

// [U6 orig] 3BA4D-5D advances the private audio seed 408E8, separately from game RNG 408D8/408DA.
// Native sample variants use an instance-local copy (as PCSpeakerRandomStream does). This does not port
// the DOS waveform or its global audio-seed lifetime; output buffering must not advance gameplay RNG.
class VariantRandom {
	uint16_t value;
public:
	explicit VariantRandom(uint16_t seed = 0x7664) : value(seed) {}
	uint16_t next() {
		value = (uint16_t)(value + 0x9248);
		value = (uint16_t)((value >> 3) | (value << 13));
		value = (uint16_t)((value ^ 0x9248) + 0x11);
		return value;
	}
};

} // namespace Audio

#endif
