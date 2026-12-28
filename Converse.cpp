/* Created by Joseph Applegate
 * Copyright (C) 2003 The Nuvie Team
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
#include <cstdlib>
#include <cctype>
#include <cstring>

#include "nuvieDefs.h"
#include "Game.h"
#include "Configuration.h"
#include "U6misc.h"
#include "U6Lzw.h"
#include "Player.h"
#include "Party.h"
#include "PartyView.h"
#include "ViewManager.h"
#include "ActorManager.h"
#include "U6Actor.h"
#include "SoundManager.h"
#include "Event.h"
#include "MapWindow.h"
#include "ConverseInterpret.h"
#include "ConverseSpeech.h"
#include "ConverseGump.h"
#include "GameClock.h"
#include "Converse.h"
#include "U6ObjListBridge.h"
#include "GUI.h"
#include "Background.h"

//#define CONVERSE_DEBUG


Converse::Converse()
{
    config = NULL;
    clock = NULL;
    actors = NULL;
    objects = NULL;
    player = NULL;
    views = NULL;
    last_view = NULL; u6_last_member = -1;
    scroll = NULL;

    conv_i = NULL;
    script = NULL;
    npc = NULL;
    npc_num = 0;
    script_num = 0;
    name = desc = NULL;
    src = NULL;
    src_num = 0;

    allowed_input = NULL;

    active = false;
    variables = NULL;
    party_all_the_time = false;
    speech = NULL;
    using_fmtowns = false;
    need_input = false;
    aname[15] = '\0';
    gametype = NUVIE_GAME_NONE;
}


/* Initialize global classes from the game.
 */
void
Converse::init(Configuration *cfg, nuvie_game_t t, MsgScroll *s,ActorManager *a,
               GameClock *c, Player *p, ViewManager *v, ObjManager *o)
{
    std::string townsdir;

    config = cfg;
    scroll = s;
    actors = a;
    clock = c;
    player = p;
    views = v;
    objects = o;
    gametype = t;

    cfg->value("config/cheats/party_all_the_time", party_all_the_time);
    cfg->value("config/audio/conversations_stop_music", conversations_stop_music, false);

    cfg->value("config/ultima6/townsdir", townsdir, "");
    if(townsdir != "" && directory_exists(townsdir.c_str()))
      using_fmtowns = true;
    
    speech = new ConverseSpeech();
    speech->init(config);
}


Converse::~Converse()
{
    if(running())
    {
        reset();
        DEBUG(0,LEVEL_INFORMATIONAL,"End conversation\n");
    }
    unload_conv();

    delete speech;
}


/* Free up allocated memory, reset values for new conversation. (call only when
 * ending a conversation or quitting)
 */
void Converse::reset()
{
    delete conv_i; conv_i = NULL;
    set_input(""); // delete
    set_output(""); // clear output
    if(script)
    {
      delete script;
      script = NULL;
    }
    
    if(name)
    {
        free(name);
        name = NULL;
    }
    if(desc)
    {
        free(desc);
        desc = NULL;
    }
    if(allowed_input)
    {
        free(allowed_input);
        allowed_input = NULL;
    }

    player->set_quest_flag((uint8)get_var(U6TALK_VAR_QUESTF));
    player->set_gargish_flag((uint16)get_var(U6TALK_VAR_GARGF));

    delete_variables();
}


/* Load `convfilename' as src.
 */
void Converse::load_conv(const std::string &convfilename)
{
    string conv_lib_str;
    if (gametype == NUVIE_GAME_U6 && using_fmtowns)
    {
	    config->pathFromValue("config/ultima6/townsdir", convfilename, conv_lib_str); //FIXME handle case insensitive filename here.
    }
	else
	{
		config_get_path(config,convfilename,conv_lib_str);
    } 

    unload_conv();
    src_num = 0;
    if(gametype == NUVIE_GAME_U6)
    {
        src = new U6Lib_n;
        src->open(conv_lib_str, 4);
        src_num = (convfilename == "converse.a") ? 1 : (convfilename == "converse.b") ? 2 : 0;
    }
    else // MD or SE gametype
    {
        src = new U6Lib_n;
        src->open(conv_lib_str, 4, gametype);
	src_num=1;
    }

#ifdef CONVERSE_DEBUG
    DEBUG(0,LEVEL_DEBUGGING,"Converse: load \"%s\"\n", convfilename.c_str());
#endif
}

uint32 Converse::get_script_num(uint8 a)
{
         if(gametype == NUVIE_GAME_U6)
          {
           if(a > 200) // (quick fix for U6: anything over 200 is a temporary npc)
             {
              Actor *npc = actors->get_actor(a);
              if(npc->get_obj_n() == 373) // OBJ_U6_WISP
                a = 201;
              else if(npc->get_obj_n() == 382) // OBJ_U6_GUARD
                a = 202;
             }
           //else if(a == 188)  // U6: temp. fix for shrines
           //   a = 191; // ??? -> Exodus
           //else if(a >= 191 && a <= 197) // shrines except spirituality & humility
           //   a += 2;
           //else if(a == 198)
           //   a = 192; // Spirituality -> Honesty
           //else if(a == 199)
           //   a = 200; // Humility -> Singularity
          }

 return a;
}

/* Check that loaded converse library (if any) has script for npc `a'. Load
 * another file if it doesn't.
 * Returns the real item number in the source.
 */
uint32 Converse::load_conv(uint8 a)
{
  if (gametype == NUVIE_GAME_U6){
    if(a <= 98)
    {
        if(src_num != 1)
            load_conv("converse.a");
    }
    else // a >= 99
    {
        if(src_num != 2)
            load_conv("converse.b");        
    }
  }
  else 
  {
        if(src_num != 1)
      	    load_conv("talk.lzc");
  }
 // we want to return the real item number in the converse file.
 if(gametype == NUVIE_GAME_U6 && a > 98)
 {
   a -= 99;
 }
 else if (gametype==NUVIE_GAME_SE)
 {
   a-=2; 
 }
 return a;
}


/* Returns name of loaded source file, identified by `src_num'.
 */
const char *Converse::src_name()
{
    if(src_num == 0)
        return("");
    if(gametype == NUVIE_GAME_U6)
        return((src_num == 1) ? "converse.a" : "converse.b");
    if(gametype == NUVIE_GAME_MD)
        return("talk.lzc");
    if(gametype == NUVIE_GAME_SE)
        return("talk.lzc");

 return("");
}


/* Get an NPC conversation from the source file.
 * Returns new ConvScript object.
 */
ConvScript *Converse::load_script(uint32 n)
{
    ConvScript *loaded = new ConvScript(src, n);
    if(!loaded->loaded())
    {
        delete loaded;
        loaded = NULL;
    }
    else
        DEBUG(0,LEVEL_INFORMATIONAL,"Read %s npc script (%s:%d)\n",
                loaded->compressed ? "encoded" : "unencoded", src_name(), (unsigned int)n);
    return(loaded);
}


/* Initialize Converse variable list, and set globals from game.
 */
void Converse::init_variables()
{
	if(variables)
		delete_variables();

    variables = new converse_variables_s[U6TALK_VAR__LAST_ + 1];
    for(uint32 v = 0; v <= U6TALK_VAR__LAST_; v++)
    {
        variables[v].cv = 0;
        variables[v].sv = NULL;
    }
    set_var(U6TALK_VAR_SEX, player->get_gender());
    set_var(U6TALK_VAR_KARMA, player->get_karma());
    set_var(U6TALK_VAR_GARGF, player->get_gargish_flag());
    set_var(U6TALK_VAR_PARTYLIVE, player->get_party()->get_party_size() - 1);
    // FIXME: count dead party members in PARTYALL, not in PARTYLIVE
    set_var(U6TALK_VAR_PARTYALL, get_var(U6TALK_VAR_PARTYLIVE));
    if(gametype == NUVIE_GAME_U6)
    {
        // [U6 orig] plan 109 §376: variable 0x18 (ds:B711) = the roster count - 1 (0x1EB48, a member twice in the roster
        // counted twice); variable 0x17 (ds:B70F) = the roster slots whose actor passes 0x1EE03 (nearby on the screen;
        // no status test), - 1 (0x1EF3B, once at the conversation's start 0x20CD0)
        Party *party = player->get_party();
        int live = 0;
        for(int k = 0; k < party->get_party_size(); k++)
            if(Game::get_game()->get_event()->u6_actor_available(party->get_actor(k), "partylive"))
                live++;
        set_var(U6TALK_VAR_PARTYLIVE, live - 1);
        set_var(U6TALK_VAR_PARTYALL, party->get_party_size() - 1);
        set_var(U6TALK_VAR_HOUR, clock->get_hour());       // [U6 orig] plan 125: 0x1EB1B - variable 0x11 (ds:B703) = ds:2C4D
        if(getenv("U6_OBJLIST_TRACE"))
            fprintf(stderr, "U6OBJLIST converse vars live %d all %d quest %d\n", live - 1, party->get_party_size() - 1, player->get_quest_flag());
    }
    set_var(U6TALK_VAR_HP, player->get_actor()->get_hp());
    set_svar(U6TALK_VAR_NPC_NAME, npc_name(npc_num));
    set_svar(U6TALK_VAR_PLAYER_NAME, player->get_name());
    set_var(U6TALK_VAR_QUESTF, player->get_quest_flag());
    set_var(U6TALK_VAR_WORKTYPE, npc->get_worktype());
}


/* Free memory used by Converse variable list.
 */
void Converse::delete_variables()
{
    for(uint32 v = 0; v <= U6TALK_VAR__LAST_; v++)
        if(variables[v].sv)
            free(variables[v].sv);
    delete [] variables;
    variables = NULL;
}


/* Create new script interpreter for the current game.
 * Returns pointer to object which is derived from ConverseInterpret.
 */
ConverseInterpret *Converse::new_interpreter()
{
    ConverseInterpret *ci = NULL;
    switch(gametype)
    {
        case NUVIE_GAME_U6:
            ci = (ConverseInterpret*)new U6ConverseInterpret(this);
            break;
        case NUVIE_GAME_MD:
            ci = (ConverseInterpret *)new MDTalkInterpret(this);
            break;
        case NUVIE_GAME_SE:
            ci = (ConverseInterpret *)new SETalkInterpret(this);
            break;
    }
    return(ci);
}


bool Converse::uses_u6_original_scroll() const
{
	Game *game = Game::get_game();
	return gametype == NUVIE_GAME_U6 && game->is_orig_style() && scroll == game->get_scroll();
}

/* Returns false if a conversation cannot be started with the NPC. This
 * represents an internal error, and doesn't have anything to do with the NPC
 * not wanting/being able to talk to the Avatar.
 */
bool Converse::start(uint8 n)
{
    U6ObjListBridge::ds_ran |= U6ObjListBridge::RAN_TALK; // plan 114a
    if(gametype == NUVIE_GAME_U6)
        Game::get_game()->get_map_window()->u6_cross = false; // [U6 orig] plan 128: 0x39466
    uint32 real_script_num = 0; // The script number in the converse file.

    // load, but make sure previous script is unloaded first
    if(running())
        stop();
    // [U6 orig] plan 109i-42 §272: Talk 0x1EA97 stops the song first (091A(0)), then talks, then 09A8
    const bool u6b = gametype == NUVIE_GAME_U6 && U6ObjListBridge::get()->active();
    if(u6b)
        U6ObjListBridge::get()->song_request(0);
    if(!(npc = actors->get_actor(n)))
        { if(u6b) U6ObjListBridge::get()->music_select(); return(false); }
    // get script num for npc number (and open file)
    script_num = get_script_num(n);
    real_script_num = load_conv(script_num);
    if(!src)
        { if(u6b) U6ObjListBridge::get()->music_select(); return(false); }

    script = load_script(real_script_num);
    // [U6 orig] plan 109i-42 §272: 0x395D0 puts the script into ds:4D50 - the LZW item decompressed, or (a zero header)
    // 0x2800 bytes read raw from item + 4 (into the next items, up to the file's end)
    if(u6b && script && script->buf && script->buf_len)
    {
        if(script->compressed)
            U6ObjListBridge::get()->buf4d50_write(script->buf, script->buf_len);
        else if(src)
        {
            std::vector<uint8> raw(0x2800, 0);
            uint32 n = src->read_raw(src->get_item_offset(real_script_num) + 4, &raw[0], 0x2800);
            U6ObjListBridge::get()->buf4d50_write(&raw[0], n);
        }
    }
    else if(u6b && !script)
        U6ObjListBridge::get()->music_select();             // no script: 0x1EA97 still reaches its 09A8
    
    // begin
    if(script)
    {
        active = true;
        // [U6 orig] plan 109 §513 W6-1b-1b-i: 0x20D10 saves 04C0 - the logical view (a finished Look's panel may still show)
        last_view = (gametype == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()) ? views->u6_logical_view() : views->get_current_view();
        u6_last_member = last_view ? (int)last_view->get_party_member_num() : -1; // [U6 orig] plan 109 §513 2c-2: 0x20D16 04B3
        u6_last_oob = (gametype == NUVIE_GAME_U6) ? views->u6_oob : -1; // (W6-1b-2b-1: the word as it is)
        if(!(conv_i = new_interpreter()))
        {
            DEBUG(0,LEVEL_CRITICAL,"Can't talk: Unimplemented or unknown game type\n");
            return(false);
        }
        views->close_all_gumps();
        // set current NPC and start conversation
        npc_num = n;
        init_variables();
        scroll->set_talking(true, actors->get_actor(npc_num));
        Game::get_game()->get_map_window()->set_walking(false);
        Game::get_game()->get_event()->u6_kept_drop(); // [U6 orig] plan 109 §513 PB-4b-5c-5b-5: not left for the map after the talk (the original's first read there gets it: recorded)
        Game::get_game()->get_map_window()->set_looking(false);
        if(conversations_stop_music)
            Game::get_game()->get_sound_manager()->musicStop();
        //Game::get_game()->get_event()->set_mode(WAIT_MODE); // ignore player actions
        Game::get_game()->pause_user();
        Game::get_game()->get_gui()->unblock();
        scroll->set_autobreak(true);
        /* moved into ConverseGump::set_talking()
        if(Game::get_game()->is_new_style())
        {
        	scroll->Show();
        	scroll->set_input_mode(false);
        	scroll->clear_scroll();
        	((ConverseGump *)scroll)->set_found_break_char(true);
        	//scroll->grab_focus();
        }
        */
        // [U6 orig] plan 109 §513 2b C3b: 0x20D1C - EBB4 set: no portrait call 0x1F69:0x2D9 (= 0x2F969, show_portrait's original);
        // nuvie's converse gump keeps its own portrait set-up
        if(!(gametype == NUVIE_GAME_U6 && views->u6_ebb4_get() && !Game::get_game()->using_new_converse_gump()))
            show_portrait(npc_num);
        unwait();
        DEBUG(0,LEVEL_INFORMATIONAL,"Begin conversation with \"%s\" (npc %d)\n", npc_name(n), n);
        return(true);
    }
    DEBUG(0,LEVEL_ERROR, "Failed to load npc %d from %s:%d\n",
            n, src_name(), script_num);
    return(false);
}


/* Stop execution of the current script.
 */
void Converse::stop()
{
	scroll->lang_read_abort(); // (plan 135: a talk stopped in its line)
	scroll->set_talking(false);
    MsgScroll *system_scroll = Game::get_game()->get_scroll();

    if((Game::get_game()->using_new_converse_gump() || scroll != system_scroll) && !scroll->is_converse_finished())
    {
    	return;
    }

    reset(); // free memory
    // [U6 orig] plan 109i-42 §272: 0x1EBD5 - the song again after the talk (09A8)
    if(gametype == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
    {
        U6ObjListBridge::get()->music_select();
        Event *ev = Game::get_game()->get_event();
        if(ev && ev->u6_talk_cmd) { ev->u6_talk_cmd = false; U6ObjListBridge::get()->music_select(); ev->u6_cmd_complete(); }   // §274: 0x142B4; plan 109 S14b-1: 0x14306
    }

    if(Game::get_game()->using_new_converse_gump())
    {
    	scroll->Hide();
        if(!Game::get_game()->is_new_style())
        {
            Game::get_game()->get_event()->endAction(true);
            GUI::get_gui()->force_full_redraw(); // need to remove converse background
        }
    }
    else
    {


      system_scroll->set_autobreak(false);
      system_scroll->command_prompt();

      if(scroll != system_scroll) //if using an alternate scroll eg wou fullmap scroll.
      {
        scroll->Hide();
      }
    }
    if(!Game::get_game()->is_new_style())
    {
        if(uses_u6_original_scroll() && u6_last_member >= 0)
        {
            // [U6 orig] 0x21090 compares live 04B3 with the current roster count.
            int live = views->u6_oob >= 0 ? views->u6_oob : views->u6_logical_view()->get_party_member_num();
            int size = Game::get_game()->get_party()->get_party_size();
            View *panel = last_view;
            int member = u6_last_oob >= 0 ? u6_last_oob : u6_last_member;
            if(live == size)
            {
                PartyView *party_view = views->get_party_view();
                party_view->u6_raw_scroll(-party_view->u6_row_offset());
                panel = party_view;
                member = 0;
            }
            // [U6 orig] 0x210AE restores the saved word verbatim. Stage 04C0 for the command checkpoint draw.
            if(member < size)
                panel->set_party_member((uint8)member);
            else
                views->u6_oob = member;
            views->u6_set_logical(panel);
        }
        else if(gametype == NUVIE_GAME_U6 && u6_last_member >= 0)
        {
            // [U6 orig] plan 109 §513 2c-2: 0x20AD3 restores 04C0 / 04B3 saved at the talk's start (0x20D10-0x20D19) - the
            // talk opcode 0xBE may have changed the member; the view first (set_current_view copies the outgoing view's
            // member), then the saved one, its fallback once
            views->set_current_view(last_view);
            int back = u6_last_member;
            int size = Game::get_game()->get_party()->get_party_size();
            if(back >= size) // a member left during the talk: the saved slot's nearest one below (once)
                back = size - 1;
            if(back >= 0)
                last_view->set_party_member((uint8)back);
            // [U6 orig] plan 109 §513 W6-1b-2b-1: 0x20AD3 writes the saved word back as it is - past the roster it stays so
            if(u6_last_oob >= 0)
            {
                if(u6_last_oob < size)
                    last_view->set_party_member((uint8)u6_last_oob);
                else
                    views->u6_oob = (sint16)u6_last_oob;
            }
        }
        else
        {
            if(last_view->set_party_member(last_view->get_party_member_num()) == false) // set party member left party
                last_view->prev_party_member(); // seems only needed with new converse gump but will leave here just in case
            views->set_current_view(last_view);
        }
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            views->u6_set_033a(); // [U6 orig] plan 109 §513 2b-4a: 0x20AD3 0x210BA - 033A after 04C0 / 04B3 are restored, always
    }

    Game::get_game()->unpause_user();
    if(conversations_stop_music)
    {
        SoundManager *sm = Game::get_game()->get_sound_manager();
        if(sm->is_audio_enabled() && sm->is_music_enabled())
            sm->musicPlay();
    }
    Game::get_game()->get_event()->set_mode(MOVE_MODE); // return control to player

    active = false;
    DEBUG(0,LEVEL_INFORMATIONAL,"End conversation\n");
}


/* Returns true if there is input available (placed at `in_str'.)
 */
bool Converse::input()
{
    if(scroll->has_input())
    {
     std::string s = scroll->get_input();
        set_input(s);
#ifdef CONVERSE_DEBUG
        DEBUG(0,LEVEL_DEBUGGING,"Converse: INPUT \"%s\"\n\n", get_input().c_str());
#endif
        return(true);
    }
    return(false);
}


/* Output string `s' or the current set output to the scroll view.
 */
void Converse::print(const char *s, bool formatted)
{
#ifdef CONVERSE_DEBUG
    DEBUG(0,LEVEL_DEBUGGING,"Converse: PRINT \"%s\"\n\n",s ? s : get_output().c_str());
#endif
    if(formatted && uses_u6_original_scroll())
        scroll->display_u6_converse_text(s ? s : get_output());
    else
        scroll->display_string(s ? s : get_output(), MSGSCROLL_NO_MAP_DISPLAY);
}

bool Converse::print_lang(const std::string &text, const char *english)
{
    return scroll->display_utf8(text, english);
}

void Converse::print_prompt()
{
  scroll->display_converse_prompt();
}

/* Get string value of variable `varnum'.
 */
const char *Converse::get_svar(uint8 varnum)
{
    if(gametype == NUVIE_GAME_U6 && varnum <= 9)
    {   // [U6 orig] plan 109 §513 2b C3a-2: $k = ds:E7AD + 100k (0x1EA97 re-points B72D[k] at every talk, never clears it; BSS: kept
        // across talks and Restore) - read up to its NUL, which may lie in a later buffer after an overrun
        uint8 *img = Game::get_game()->get_view_manager()->u6_svar_img();
        if(!memchr(img + 100 * varnum, 0, 1000 - 100 * varnum))
        {   // the original reads on past ds:EB94 (other memory): not modelled
            DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a-2: $%d has no NUL before ds:EB95 - a named stop\n", varnum);
            fprintf(stderr, "U6OBJLIST stop: converse $%d without a NUL in E7AD..EB94\n", varnum);
            if(conv_i) { conv_i->u6_stop_now = true; conv_i->stop(); }
            return("");
        }
        return((const char *)img + 100 * varnum);
    }
    if(gametype == NUVIE_GAME_U6 && varnum == U6TALK_VAR_INPUT && conv_i)
    {   // [U6 orig] plan 109 §513 2b C3c: $Z = B72D[35] = B773 = E732 (0x21039): the last line / key as read (an empty line stays ""
        // until a keyword compare fills "bye"; a key prompt's Enter / ESC 0x0D / 0x1B), before this talk's first input E732 as an
        // earlier talk / an N write left it; ds:0000 ("") while 0x21039 never ran in the process
        if(!views->u6_b773_get())
            return("");
        const char *z = views->u6_e732_cstr();
        if(!z)
        {   // (a 50-key line: its NUL is ds:E764's - not modelled)
            fprintf(stderr, "U6OBJLIST stop: converse $Z with E732 lacking a NUL\n");
            conv_i->u6_stop_now = true; conv_i->stop();
            return("");
        }
        return(z);
    }
    if(varnum <= U6TALK_VAR__LAST_ && variables[varnum].sv)
        return((const char *)variables[varnum].sv);
    return("");
}


/* Set string value of variable `varnum'.
 */
void Converse::set_svar(uint8 varnum, const char *set)
{
    if(gametype == NUVIE_GAME_U6 && varnum <= 9)
    {   // [U6 orig] plan 109 §513 2b C3a-2: strcpy into ds:E7AD + 100k (INPUTSTR 0x20E37, $ = DATA 0x2040B): a string of 100 bytes or
        // more runs into the next buffers ($k+1..); past ds:EB94 a named stop, nothing written
        uint8 *img = Game::get_game()->get_view_manager()->u6_svar_img();
        const size_t n = strlen(set ? set : "") + 1;
        if(100 * varnum + n > 1000)
        {
            DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a-2: $%d = %u bytes runs past ds:EB94 - a named stop\n", varnum, (unsigned)n);
            fprintf(stderr, "U6OBJLIST stop: converse $%d write past EB94\n", varnum);
            if(conv_i) { conv_i->u6_stop_now = true; conv_i->stop(); }
            return;
        }
        memmove(img + 100 * varnum, set ? set : "", n); // (the callers pass copies; $ = $ is ConverseInterpret::u6_svar_copy)
        return;
    }
    if(varnum <= U6TALK_VAR__LAST_)
        variables[varnum].sv = strdup(set);
}


std::string Converse::u6_portrait_caption(Actor *actor)
{
	// [U6 orig] 0x2F969, 0x2FC12-0x2FC40: actor 0 aliases 130 for the caption only.
	if(actor->get_actor_num() == 0)
		actor = actors->get_actor(130);
	if(!actor)
		return "";

	const uint8 number = actor->get_actor_num();
	// Keep the legacy shrine/statue captions. Item 39 handles the DOS redirect
	// marker: the selected record's quality byte for types 0x189, 0x18D,
	// 0x18E and 0x18F forces 0x1D15C when nonzero.
	if(number >= 189 && (number <= 191 || (number <= 200 && actor->get_obj_n() == 0)))
		return actors->look_actor(actor, false);

	U6Actor *u6_actor = static_cast<U6Actor *>(actor);
	// Both DOS caption branches use the roster name for party records, including the dead.
	if(actor->is_in_party())
		return u6_actor->u6_name();

	// [U6 orig] 0x2FC19-0x2FC40: test the whole talk byte before 0x1EDC6.
	// The record description fallback is 0x1D15C.
	if(actor->get_talk_flags())
	{
		const char *name = npc_name(number);
		return name ? name : "";
	}
	return u6_actor->u6_name();
}

/* Show portrait for npc `n'. */
void Converse::show_portrait(uint8 n)
{
    Game *game = Game::get_game();
    Actor *actor = (n == npc_num) ? npc : actors->get_actor(n);
    if(!actor)
        return;
    if(gametype == NUVIE_GAME_U6)
        views->u6_set_e70d(NULL); // [U6 orig] plan 109 §513 2c-1: 0x2F969's end 0x2FC94 (also with the converse gump)
    if(game->using_new_converse_gump())
    {
        if((game->is_original_plus() && game->get_converse_gump()->W() > game->get_game_width() - game->get_background()->get_border_width())
           || game->is_orig_style())
            views->close_current_view();
        ((ConverseGump *)scroll)->set_actor_portrait(actor);
    }
    else if(gametype == NUVIE_GAME_U6)
      {
        const std::string caption = u6_portrait_caption(actor);
        // [U6 orig] plan 109 §513 W6-1b-1b-ii: the talk's 0x2F969 restores 04C0 at its end (2F969.c 134): in a talk 04C0 is
        // the view before it (0x20D10) though the portrait shows
        View *u6_prev = views->u6_logical_view();
        views->set_portrait_mode(actor, caption.c_str());
        View *pv = views->u6_logical_view(); // (the fill's 04B3 is there now: it goes with 04C0)
        if(u6_prev && pv && u6_prev != pv)
          {
            u6_prev->u6_set_solo_clamp_off(true);
            { ViewManager::U6OobCarry carry(views); u6_prev->set_party_member(pv->get_party_member_num()); } // (plan 109 §513 W6-1b-2b-1: a copy of 04B3 - the out-of-roster word kept)
            u6_prev->u6_set_solo_clamp_off(false);
          }
        views->u6_set_logical(u6_prev);
      }
    else
      {
        const char *name = (actor->is_met() || player->get_party()->contains_actor(actor))
                         ? npc_name(n) : actors->look_actor(actor, false);
        views->set_portrait_mode(actor, name);
      }
}


static const char *u6_display_name(char *out, const unsigned char *buf, uint32 len, uint8 actor)
{
	if(!buf)
		return NULL;

	// [U6 orig] 0x1ED50: display names end at NUL or the first high-bit byte.
	uint32 i = 0;
	while(i < 15 && i + 2 < len && buf[i + 2] && !(buf[i + 2] & 0x80))
	{
		out[i] = buf[i + 2];
		++i;
	}
	// [U6 orig] 0x1ED89-0x1EDB9: only Dr. Cat gets a period.
	if(actor == 0x6e && i > 2)
		out[2] = '.';
	out[i] = '\0';
	return out;
}


/* Copy the NPC num's name from their conversation script. This is very U6
 * specific.
 * Returns the name as a non-modifiable string of 16 characters maximum. */
const char *Converse::npc_name(uint8 num)
{
    U6ObjListBridge::ds_ran |= U6ObjListBridge::RAN_NAME; // plan 114a
	if(gametype == NUVIE_GAME_U6)
	{
		// [U6 orig] 0x20CDA-0x20D07: SIDENT keeps a separate raw name for $N.
		if(num == npc_num && script)
			return u6_display_name(aname, script->get_buffer(), script->get_buf_len(), num);

		uint32 item = load_conv(get_script_num(num));
		ConvScript temp(src, item);
		return u6_display_name(aname, temp.get_buffer(), temp.get_buf_len(), num);
	}

    ConvScript *temp_script;
    convscript_buffer s_pt;
    aname[15] = '\0';

// FIX (crashing)
//    if(actors->get_actor(num))
//        actors->get_actor(num)->set_name(name);

    if((num == npc_num) && name) // use NPC name
        strncpy(aname, name, 15);
    else                              // or load another script
    {
//        uint32 temp_num = num;
        num = load_conv(get_script_num(num)); // get idx number; won't actually reload file
        temp_script = new ConvScript(src, num);
        s_pt = temp_script->get_buffer();
        if(!s_pt)
            return(NULL);

        // read name up to LOOK section, convert "_" to "."
        uint32 c;
        for(c = 0; s_pt[c+2] != 0xf1 && s_pt[c+2] != 0xf3 && c <= 14; c++)
            aname[c] = s_pt[c+2] != '_' ? s_pt[c+2] : '.';

        aname[c] = '\0';
        delete temp_script;
    }
    return(aname);
}


/* Start checking i/o object for some input, (optionally block all but allowed
 * input) and tell interpreter to wait.
 */
void Converse::poll_input(const char *allowed, bool nonblock)
{
    if(allowed_input)
        free(allowed_input);
    allowed_input = NULL;
    allowed_input = (allowed && strlen(allowed)) ? strdup(allowed) : NULL;

    scroll->set_input_mode(true, allowed_input, nonblock);
    if(gametype == NUVIE_GAME_U6 && !allowed_input && !Game::get_game()->is_new_style())
        // [U6 orig] plan 109 §513 2b C3a-2: ASK 0xF7 / INPUTSTR 0xF9 / INPUT 0xFB read with the line editor 0x1737A(0x32, E732)
        // (0x20DE2-0x20E53): up to 50 keys 0x20..0x7E (0x173FA-0x17409); set_input_mode(false) clears the cap again
        scroll->set_input_max_length(0x32);
    if(!allowed_input && uses_u6_original_scroll() && conv_i->get_input_opcode() == U6OP_ASK)
        scroll->lang_read_begin(script_num); // plan 135: what is said to somebody may be typed in the translation's language
    need_input = true;
    conv_i->wait();
    // [U6 orig] plan 109 §513 W6-1b-6b-4a: ASKC (0xF8) / INPUTNUM (0xFC) read 0x17099 (20AD3.c 157 / 194): a latch left by
    // 0xA9 returns 0x8E - INPUTNUM refuses it (2F69:0205: not a digit), ASKC compares it with the list's upper-cased bytes
    // (3CE6:0003, 20AD3.c 194-200) and reads on - the latch used. A line read (ASK / INPUT: 0x1737A) keeps it
    if(allowed_input && scroll->u6_talk_latch_take())
    {
        for(const char *p = allowed_input; *p; p++)
        {
            uint8 u = (uint8)*p;
            if(u >= 'a' && u <= 'z') u -= 0x20;
            if(u == 0x8E)
                DEBUG(0, LEVEL_WARNING, "plan 109 W6-1b-6b-4a: a talk list read takes the latch's 0x8E (%s) - not modelled, a named stop\n", allowed_input);
        }
    }
}


/* (test only: plan 109 §513 2b C3a) the loaded script's length, 0 without one */
uint32 Converse::selftest_script_len()
{
    return(script ? script->get_buf_len() : 0);
}


/* Stop polling i/o, tell interpreter to stop waiting.
 */
void Converse::unwait()
{
    need_input = false;
    conv_i->unwait();
}


/* Check talk input and determine if it needs to be handled before being passed
 * to the interpreter.
 * Returns false if the conversation should be stopped.
 */
bool Converse::override_input()
{
    bool overide_cheat = Game::get_game()->are_cheats_enabled() && party_all_the_time;
    if(in_str.empty())
        in_str = "bye";
    else if(gametype == NUVIE_GAME_U6 && strcasecmp(in_str.c_str(), "look") == 0) // [U6 orig] 0x3CD38: either case
    {   // [U6 orig] plan 109 §513 2b C3b-2: 0x21039-0x2106F - "You see " (ds:A8E), then 0x208F5 from E79D (the offset the last talk
        // with EBB4 0 wrote; with EBB4 set an earlier talk's, in this script), then the input statement again (E7A7)
        const bool look = conv_i->u6_look_begin(views->u6_e79d_get());
        if(!look || !conv_i->lang_look(views->u6_e79d_get()))
            print("You see ");
        if(!look)
            return(false); // (a named stop: the talk ends)
    }
    else if(in_str == "look")
    {
        print("You see ");
        print(desc);
        script->seek(script->pos() - 1); // back to ASK command
    }
    else if(overide_cheat && in_str == "join")
    {
        if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 // altars and statues
           && (npc->get_actor_num() >= 189 && npc->get_actor_num() <= 200))
            return true;
        else if(!npc->is_alive()) {
            print("\"How can I join you when I'm dead?\"\n*");
            return true;
        }
        if(!player->get_party()->contains_actor(npc))
            player->get_party()->add_actor(npc);
        print("\"Friends of Nuvie? Sure, I'll come along!\"\n*");
        return(false);
    }
    else if(overide_cheat && in_str == "leave")
    {
        if(player->get_party()->contains_actor(npc))
            player->get_party()->remove_actor(npc);
        print("\"For Nuvie!\"\n*");
        return(false);
    }
    return(true);
}

void Converse::collect_input()
{
	if(!Game::get_game()->using_new_converse_gump())
	{
	  print_prompt();
	}
  poll_input();
}

/* If not waiting, continue the active script. If waiting for input, check i/o
 * object (scroll), taking the input if available. Else wait until the scroll's
 * page is unbroken.
 */
void Converse::continue_script()
{
 speech->update();
 
    if(running())
    {
        if(!conv_i->waiting())
            conv_i->step();
        else if(need_input && input())
        {
            if(gametype == NUVIE_GAME_U6)
            {   // [U6 orig] plan 109 §513 2b C3c: every input statement rewrites E732 - a line (F7 / F9 / FB, 0x1737A) or a key (FC / FA /
                // F8: the key, Enter 0x0D / ESC 0x1B kept, 0x20EC5..) - then E79C = 0 (0x21001) and B773 = E732 (0x21039)
                if(!allowed_input && !Game::get_game()->using_new_converse_gump())
                {   // 0x1737A's in-place edit (erased keys stay, ESC zeroes only the first byte); then the line as the original reads
                    // it (ESC: "" - override_input's "bye", no "look"); 50 keys leave no NUL: in_str kept, a later E732 read stops
                    const uint8 *img; const bool *set;
                    scroll->u6_edit_image(&img, &set);
                    views->u6_e732_edit(img, set, in_str.length(), scroll->was_input_escaped());
                    std::string e732s;
                    if(views->u6_e732_str(e732s))
                        in_str = e732s;
                }
                else if(!allowed_input)
                    views->u6_e732_line(in_str); // (the new converse gump: its own line buffer - the plain line)
                else
                    views->u6_e732_key(in_str.empty() ? (scroll->was_input_escaped() ? 0x1B : 0x0D) : (uint8)in_str[0]);
                views->u6_e79c_set(0);
                views->u6_b773_set();
                conv_i->u6_note_input();
            }
			Game *game = Game::get_game();
			const uint8 input_opcode = conv_i->get_input_opcode();
			// [U6 orig] F7/F8 use one LF at 0x20FF5. F9/FB use two at 0x20EA7, and FC at 0x20F26-0x20F34.
			if(gametype == NUVIE_GAME_U6 && game->is_orig_style() && scroll == game->get_scroll()
			   && (input_opcode == U6OP_ASK || input_opcode == U6OP_ASKC))
				print("\n");
			else
				print("\n\n");
            const std::string line = in_str; // (before "" becomes "bye")
            if(!override_input())
            {
            	need_input = false;
            	conv_i->stop();
                stop();
                return;
            }
            // assign value to declared input variable
            if(conv_i->var_input())
                // [U6 orig] 0x20E2F: F9 copies the line as read, an empty one too
                conv_i->assign_input(gametype == NUVIE_GAME_U6 && input_opcode == U6OP_INPUTSTR ? line : in_str);
            set_svar(U6TALK_VAR_INPUT, get_input().c_str()); // set $Z
            unwait();
        }
        else if(!need_input && !scroll->get_page_break() && scroll->is_converse_finished())
        {
            // if page unbroken, unpause script
            unwait();
        }
        // interpreter has stopped itself
        if(conv_i->end())
            stop();
    }
}


void Converse::u6_script_put(uint32 off, uint8 v)
{
    if(active && script && script->buf && off < script->buf_len) script->buf[off] = v;
}

/*** ConvScript ***/

/* Init. and read data from U6Lib.
 */
ConvScript::ConvScript(U6Lib_n *s, uint32 idx)
{
    buf = NULL;
    buf_len = 0;
    src = s;
    src_index = idx;

    ref = 0;
    cpy = NULL;

    read_script();
    rewind();
}


/* Init. and use data from another ConvScript.
 */
ConvScript::ConvScript(ConvScript *orig)
{
    src = NULL;
    buf = NULL;
    buf_len = 0;
    src_index = 0;
    compressed = false;

    cpy = orig;
    ref = 1;
    cpy->ref += 1;

    rewind();
}


ConvScript::~ConvScript()
{
    if(ref == 0)
        free(buf);
    else if(cpy)
        cpy->ref -= 1;
}


/* Read (decode if necessary) the script data (with the pre-set item index) from
 * the loaded converse library.
 */
void ConvScript::read_script()
{
    unsigned char *undec_script = 0; // item as it appears in library
    unsigned char *dec_script = 0; // decoded
    uint32 undec_len = 0, dec_len = 0;
    U6Lzw decoder;
    uint8 gametype=src->get_game_type();

    undec_len = src->get_item_size(src_index);
    if(undec_len > 4)
    {
	undec_script = src->get_item(src_index);
	if (gametype==NUVIE_GAME_U6) {
	    // decode
	    if(!(undec_script[0] == 0 && undec_script[1] == 0
			&& undec_script[2] == 0 && undec_script[3] == 0))
	    {
		compressed = true;
		dec_script =
		    decoder.decompress_buffer(undec_script, undec_len, dec_len);
		free(undec_script);
	    }
	    else
	    {
		compressed = false;
		dec_len = undec_len - 4;
		dec_script = (unsigned char *)malloc(dec_len);
		memcpy(dec_script, undec_script + 4, dec_len);
		free(undec_script);
	    }
	}
	else
	{
	    // MD/SE compression handled by lzc library
		compressed = false;
		dec_len = undec_len;
		dec_script = undec_script;
	}
    }
    if(dec_len)
    {
        buf = (convscript_buffer)dec_script;
        buf_len = dec_len;
    }
}


/* Returns 8bit value from current script location in LSB-first form.
 */
converse_value ConvScript::read(uint32 advance)
{
    uint8 val = 0;
    while(advance--)
    {
        val = *buf_pt;
        ++buf_pt;
    }
    return(val);
}


/* Returns 16bit value from current script location in LSB-first form.
 */
converse_value ConvScript::read2()
{
    uint16 val = 0;
    val = *(buf_pt++);
    val += *(buf_pt++) << 8;
    return(val);
}


/* Returns 32bit value from current script location in LSB-first form.
 */
converse_value ConvScript::read4()
{
    uint32 val = 0;
    val = *(buf_pt++);
    val += *(buf_pt++) << 8;
    val += *(buf_pt++) << 16;
    val += *(buf_pt++) << 24;
    return(val);
}

void ConvScript::write2(converse_value val)
{
    *(buf_pt++) = val & 0xff;
    *(buf_pt++) = (val >> 8) & 0xff;
    return;
}


uint8 get_converse_gump_type_from_config(Configuration *config)
{
  std::string configvalue;
  config->value("config/general/converse_gump", configvalue, "default");

  if(string_i_compare(configvalue, "default"))
  {
    return CONVERSE_GUMP_DEFAULT;
  }
  else if(string_i_compare(configvalue, "u7style"))
  {
    return CONVERSE_GUMP_U7_STYLE;
  }
  else if(string_i_compare(configvalue, "wou"))
  {
    return CONVERSE_GUMP_WOU_STYLE;
  }

  return CONVERSE_GUMP_DEFAULT;
}
