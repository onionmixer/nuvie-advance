/*
 * Adplug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2003 Simon Peter, <dn.tlp@gmx.net>, et al.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * u6m.h - Ultima 6 Music Player by Marc Winterrowd.
 * This code extends the Adlib Winamp plug-in by Simon Peter <dn.tlp@gmx.net>
 */

#ifndef H_ADPLUG_U6M
#define H_ADPLUG_U6M

#include "adplug_player.h"
#include "U6MusicDriver.h"

/* plan 113s S3c-4: the original driver's own code and memory (U6MusicDriver.h), writing to this player's chip */
class Cu6mPlayer: public CPlayer
{
public:
	static CPlayer *factory(Copl *newopl);

	Cu6mPlayer(Copl *newopl) : CPlayer(newopl), driver(newopl) {}

	bool load(const std::string &filename);
	bool update();
	void rewind(int subsong);
	float getrefresh();

	std::string gettype()
	{
		return std::string("Ultima 6 Music");
	}

private:
	struct Driver : public U6MusicDriver
	{
		Copl *opl;
		explicit Driver(Copl *o) : opl(o) {}
		void write(u8 reg, u8 val) { opl->write(reg, val); }
	} driver;
	int number = 0;                                      // plan 115a: ds:28C0's for this file, 0: another
	unsigned char own[U6MusicDriver::Stray::N];         // its bytes 100..105 as the file has them
	bool loaded = false;                                 // a song file was read
};

#endif
