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
 * u6m.cpp - Ultima 6 Music Player by Marc Winterrowd.
 * This code extends the Adlib Winamp plug-in by Simon Peter <dn.tlp@gmx.net>
 */

#include <stdlib.h>
#include "nuvieDefs.h"
#include "U6Lzw.h"

#include "u6m.h"

CPlayer *Cu6mPlayer::factory(Copl *newopl)
{
  return new Cu6mPlayer(newopl);
}

bool Cu6mPlayer::load(const std::string &filename)
{
	uint32 size = 0;
	U6Lzw lzw;
	unsigned char *data = lzw.decompress_file(filename, size);

	loaded = data != NULL;
	driver.load(data, data ? size : 0);
	free(data);
	rewind(0);
	return true;
}

/* [U6 orig] a song never ends: 0x0561 goes on at the loop's place */
bool Cu6mPlayer::update()
{
	if(loaded) driver.tick();
	return true;
}

void Cu6mPlayer::rewind(int subsong)
{
	opl->init();
	opl->write(1, 32);	// go to OPL2 mode
	driver.start();
}

float Cu6mPlayer::getrefresh()
{
	return ((float)60);   // the Ultima 6 music driver expects to be called at 60 Hz
}
