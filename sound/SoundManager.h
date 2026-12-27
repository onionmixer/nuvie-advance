/*
 *  SoundManager.h
 *  Nuvie
 *
 *  Created by Adrian Boeing on Wed Jan 21 2004.
 *  Copyright (c) 2003. All rights reserved.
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

//notes: this file should be moved to the nuvie main directory instead of sound.

//priorities:
//todo:
//-sample loading partialy implemented, will do later (now is 21/01/04)
//-make songs fade in & out - add query/callback for end of song so that they can cycle
//-make samples sound from mapwindow
//-make samples fade in & out according to distance
//-try and use original .m files

#ifndef SOUNDMANAGER_H
#define SOUNDMANAGER_H
#include "Sound.h"
#include "Song.h"
#include "nuvieDefs.h"
#include "Configuration.h"
#include "NuvieIOFile.h"
#include "sdl-mixer.h"
#include "sfx.h"

#define SFX_PLAY_ASYNC true
#define SFX_PLAY_SYNC false

class SfxManager;
class CEmuopl;
namespace U6AmbientPcm { class Program; }
class U6SpeakerStream;

typedef struct {
	SfxIdType sfx_id;
	Audio::SoundHandle handle;
} SoundManagerSfx;

class SoundManager {
public:
	SoundManager();
	~SoundManager();

	bool nuvieStartup(Configuration *config);
	bool initAudio();
	void update_map_sfx(); //updates the active sounds
    void update(); // at the moment this just changes songs if required

    void musicPlayFrom(string group);

    void musicPause();
    void musicPlay();
    void musicPlay(const char *filename, uint16 song_num=0);

    void musicStop(); // SB-X
    Audio::SoundHandle playTownsSound(std::string filename, uint16 sample_num);
    bool isSoundPLaying(Audio::SoundHandle handle);
    // Takes ownership, waits for the program's length only; never pumps game callbacks or RNG. The device may still be
    // playing its end (a buffer or two) on return.
    bool playU6AmbientProgram(U6AmbientPcm::Program *program, bool hold = true);

    bool playSfx(uint16 sfx_id, bool async = false);
    bool playSfxMeanwhile(uint16 sfx_id); // plan 126 3-B: the caller's own wait lasts as long as the sound
    int playSfxChecked(uint16 sfx_id); // U6: the async wait as a checked wait (plan 109i-23): 1 done / no output, 0 refused
    bool playInstrumentNote(uint8 voice, uint16 freq); // [U6 orig] 0x36E85 instrument voices
    bool is_audio_enabled() { return audio_enabled && !u6_sound_off; }
    bool get_audio_setting() { return audio_enabled; } // (the player's switch, also while u6_sound_off)
    bool u6_sound_off = false; // [U6 orig] plan 123: ds:2C72 = 0 while a command runs (the crystal ball's eye)
    void set_audio_enabled(bool val);
    bool is_music_enabled() { return music_enabled; }
    void set_music_enabled(bool val);
    bool is_speech_enabled() { return speech_enabled; }
    void set_speech_enabled(bool val);
    bool is_sfx_enabled() { return sfx_enabled; }
    void set_sfx_enabled(bool val) { sfx_enabled = val; if(!val) u6_speaker_stop(); }
    void u6_speaker_stop(); // plan 126 3-A: what is left of the PC speaker's sounds is not played
    uint8 get_sfx_volume() { return sfx_volume; }
    void set_sfx_volume(uint8 val) { sfx_volume = val; }
    uint8 get_music_volume() { return music_volume; }
    void set_music_volume(uint8 val) {music_volume = val; }
    Sound *get_m_pCurrentSong() { return m_pCurrentSong; }

    bool stop_music_on_group_change;

private:
	bool LoadCustomSongs(string scriptname);
    bool LoadNativeU6Songs();
    bool loadSong(Song *song, const char *filename);
    bool loadSong(Song *song, const char *filename, const char *title);
    bool groupAddSong(const char *group, Song *song);

	//bool LoadObjectSamples(string sound_dir);
	//bool LoadTileSamples(string sound_dir);
	bool LoadSfxManager(string sfx_style);

	Sound* SongExists(string name); //have we loaded this sound before?
	Sound* SampleExists(string name); //have we loaded this sound before?


	Sound* RequestTileSound(int id);
	Sound* RequestObjectSound(int id);
	Sound* RequestSong(string group); //request a song from this group

	uint16 RequestObjectSfxId(uint16 obj_n);

	map<int,SoundCollection *> m_TileSampleMap;
	map<int,SoundCollection *> m_ObjectSampleMap;
	map<string,SoundCollection *> m_MusicMap;
	list<Sound *> m_Songs;
	list<Sound *> m_Samples;
	Configuration *m_Config;

	//state info:
	string m_CurrentGroup;
	Sound *m_pCurrentSong;
	list<SoundManagerSfx> m_ActiveSounds;
    bool audio_enabled;
    bool music_enabled;
    bool speech_enabled;
    bool sfx_enabled;

    uint8 music_volume;
    uint8 sfx_volume;

    SdlMixerManager *mixer;
    U6SpeakerStream *u6_speaker; // plan 113f: made with the first speaker program
    Audio::SoundHandle u6_speaker_handle;
    bool u6_pcspeaker; // plan 126 3-A: U6 with the PC speaker's sounds
    bool u6_speaker_submit(U6AmbientPcm::Program *program, bool hold);
    bool u6_speaker_sfx(uint16 sfx_id, bool hold, uint32 *ms);
    bool play_sfx(uint16 sfx_id, bool async, bool hold);
    SfxManager *m_SfxManager;

    CEmuopl *opl;

    int game_type; //FIXME there's a nuvie_game_t, but almost everything uses int game_type (or gametype)

public:
	static bool g_MusicFinished;
};

#endif
