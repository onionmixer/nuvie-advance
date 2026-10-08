/*
 *  PCSpeakerSfxManager.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Feb 9 2011.
 *  Copyright (c) 2011. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 *
 */

#include <string>
#include <map>

#include "nuvieDefs.h"
#include "mixer.h"
#include "decoder/PCSpeakerStream.h"
#include "PCSpeakerSfxManager.h"


PCSpeakerSfxManager::PCSpeakerSfxManager(Configuration *cfg, Audio::Mixer *m) : SfxManager(cfg, m)
{

}

PCSpeakerSfxManager::~PCSpeakerSfxManager()
{

}

bool PCSpeakerSfxManager::playSfx(SfxIdType sfx_id, uint8 volume)
{
	return playSfxLooping(sfx_id, NULL, volume);
}


bool PCSpeakerSfxManager::playSfxLooping(SfxIdType sfx_id, Audio::SoundHandle *handle, uint8 volume)
{
	Audio::AudioStream *stream = NULL;

	if(sfx_id == NUVIE_SFX_BLOCKED)
	{
		stream = new PCSpeakerFreqStream(311, 0xa);
	}
	else if(sfx_id == NUVIE_SFX_SUCCESS)
	{
		stream = new PCSpeakerFreqStream(2000, 0xa);
	}
	else if(sfx_id == NUVIE_SFX_FAILURE)
	{
		stream = new PCSpeakerSweepFreqStream(800, 2000, 50, 1);
	}
	else if(sfx_id == NUVIE_SFX_ATTACK_SWING)
	{
		stream = new PCSpeakerSweepFreqStream(400, 750, 150, 5);
	}
	else if(sfx_id == NUVIE_SFX_RUBBER_DUCK)
	{
		stream = new PCSpeakerSweepFreqStream(5000, 8000, 50, 1);
	}
	else if(sfx_id == NUVIE_SFX_HIT)
	{
		stream = new PCSpeakerRandomStream(0x2710, 0x320, 1);
	}
	else if(sfx_id == NUVIE_SFX_BROKEN_GLASS)
	{
		stream = makePCSpeakerGlassSfxStream(mixer->getOutputRate());
	}
	else if(sfx_id == NUVIE_SFX_CORPSER_DRAGGED_UNDER)
	{
		stream = new PCSpeakerSweepFreqStream(1200, 2000, 40, 1);
	}
	else if(sfx_id == NUVIE_SFX_CORPSER_REGURGITATE)
	{
		stream = new PCSpeakerRandomStream(0x258, 0x1b58, 1);
	}
	else if(sfx_id >= NUVIE_SFX_CASTING_MAGIC_P1 && sfx_id <= NUVIE_SFX_CASTING_MAGIC_P1_8)
	{
		uint8 magic_circle = sfx_id - NUVIE_SFX_CASTING_MAGIC_P1 + 1;
		stream = makePCSpeakerMagicCastingP1SfxStream(mixer->getOutputRate(), magic_circle);
	}
	else if(sfx_id >= NUVIE_SFX_CASTING_MAGIC_P2 && sfx_id <= NUVIE_SFX_CASTING_MAGIC_P2_8)
	{
		uint8 magic_circle = sfx_id - NUVIE_SFX_CASTING_MAGIC_P2 + 1;
		stream = makePCSpeakerMagicCastingP2SfxStream(mixer->getOutputRate(), magic_circle);
	}
	else if(sfx_id == NUVIE_SFX_BELL)
	{
		stream = new PCSpeakerStutterStream(-1, 0x4e20, 0x3e80, 1, 0x7d0);
	}
	else if(sfx_id == NUVIE_SFX_AVATAR_DEATH)
	{
		stream = makePCSpeakerAvatarDeathSfxStream(mixer->getOutputRate());
	}
	else if(sfx_id == NUVIE_SFX_KAL_LOR)
	{
		stream = makePCSpeakerKalLorSfxStream(mixer->getOutputRate());
	}
	else if(sfx_id == NUVIE_SFX_SLUG_DISSOLVE)
	{
		stream = makePCSpeakerSlugDissolveSfxStream(mixer->getOutputRate());
	}
	else if(sfx_id == NUVIE_SFX_HAIL_STONE)
	{
		stream = makePCSpeakerHailStoneSfxStream(mixer->getOutputRate());
	}
	else if(sfx_id == NUVIE_SFX_HAIL_HIT_ACTOR)
	{
		// [U6 orig] sound dispatcher 0x36E85 case 7 with arg < 0 (hail routine 0x38C40:123 sets -1 when a
		// [U6 orig] stone lands on an actor): FUN_3ba3_0004(0xBB8, 0x320, 1) - same primitive as NUVIE_SFX_HIT
		// [U6 orig] (0x2710, 0x320, 1).
		stream = new PCSpeakerRandomStream(0xbb8, 0x320, 1);
	}
  else if(sfx_id == NUVIE_SFX_EARTH_QUAKE)
  {
    stream = makePCSpeakerEarthQuakeSfxStream(mixer->getOutputRate());
  }

	if(stream)
	{
		sfx_duration = stream->getLengthInMsec();
		playSoundSample(stream, handle, volume);
		return true;
	}

	return false;
}

/* [U6 orig] sound dispatcher 0x36E85 (FUN_36e2_0065(freq, voice)), instrument voices:
 *   2  harp        -> FUN_3b95_0006(freq/2, 1, 6000, 30000, -5)   (0x3717D)
 *   3  harpsichord -> FUN_3b95_0006(freq,   1, 4000, 15000, -3)   (0x3719A)
 *   18 lute        -> FUN_3b95_0006(freq/2, 1, 2000, 20000, -20)  (0x371B3)
 *   19 panpipes    -> FUN_3bab_0008(freq/4, 200)                  (0x371D0)
 *   20 xylophone   -> FUN_3bab_0008(freq, 6), then FUN_3b95_0006(freq, 1, 700, 30000, -25) (0x3715A);
 *                     both primitives block until done, so the two tones play back to back.
 * PCSpeakerStutterStream takes FUN_3b95_0006's arguments last-pushed first (the bell uses the same
 * primitive: original (2000, 1, 16000, 20000, -1) = Stutter(-1, 20000, 16000, 1, 2000)). */
bool PCSpeakerSfxManager::playInstrumentNote(uint8 voice, uint16 freq, uint8 volume)
{
	Audio::AudioStream *stream = NULL;
	switch(voice)
	{
	case 2:  stream = new PCSpeakerStutterStream(-5, 30000, 6000, 1, freq / 2); break;
	case 3:  stream = new PCSpeakerStutterStream(-3, 15000, 4000, 1, freq); break;
	case 18: stream = new PCSpeakerStutterStream(-20, 20000, 2000, 1, freq / 2); break;
	case 19: stream = new PCSpeakerFreqStream(freq / 4, 200); break;
	case 20:
	{
		Audio::QueuingAudioStream *queue = Audio::makeQueuingAudioStream(SPKR_OUTPUT_RATE, false);
		queue->queueAudioStream(new PCSpeakerFreqStream(freq, 6), DisposeAfterUse::YES);
		queue->queueAudioStream(new PCSpeakerStutterStream(-25, 30000, 700, 1, freq), DisposeAfterUse::YES);
		queue->finish();
		stream = queue;
		break;
	}
	default: return false;
	}
	sfx_duration = stream->getLengthInMsec();
	playSoundSample(stream, NULL, volume);
	return true;
}

void PCSpeakerSfxManager::playSoundSample(Audio::AudioStream *stream, Audio::SoundHandle *looping_handle, uint8 volume)
{
	Audio::SoundHandle handle;

	if(looping_handle)
	{
		Audio::LoopingAudioStream *looping_stream = new Audio::LoopingAudioStream((Audio::RewindableAudioStream *)stream, 0);
		mixer->playStream(Audio::Mixer::kPlainSoundType, looping_handle, looping_stream, -1, volume);
	}
	else
	{
		mixer->playStream(Audio::Mixer::kPlainSoundType, &handle, stream, -1, volume);
	}

}
