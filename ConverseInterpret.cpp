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

#include <ctype.h>
#include <algorithm>

#include "nuvieDefs.h"
#include "U6misc.h"

#include "Player.h"
#include "Party.h"
#include "U6UseCode.h"
#include "ActorManager.h"
#include "GameClock.h"
#include "Map.h"
#include "MapWindow.h"
#include "Effect.h"
#include "Script.h"
#include "ConverseInterpret.h"
#include "Event.h"
#include "ConverseSpeech.h"
#include "MsgScroll.h"
#include "U6ObjListBridge.h"
#include "U6Actor.h"
#include "ViewManager.h"
#include "LangCatalog.h"
#include "LangText.h"

//#define CONVERSE_DEBUG

/* [U6 orig] plan 109 S8a: the worktype opcode 0xCD, 0x205A1-0x2060C (with the original list model active): the byte is
 * written raw (no same-value test); a full word 0x91 also sets the asleep status (ds:9FAB | 4) and lays the actor down
 * (0x2B5A4, its rider dismount included); unless the word is 0x95 a playing musician's type 0x188 becomes 0x182 (frame
 * kept). Without the model nuvie's own set_worktype. Also the self-test op converse-cd. */
void ConverseInterpret::u6_op_worktype(Actor *cnpc, uint32 value)
{
    if(!(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active()))
    {
        cnpc->set_worktype(value);
        return;
    }
    U6ObjListBridge *bridge = U6ObjListBridge::get();
    uint8 id = cnpc->get_actor_num();
    uint16 w = value & 0xFFFF;
    cnpc->u6_set_worktype_byte((uint8)(w & 0xFF));
    if(w == 0x91)
    {
        cnpc->u6_set_status_byte(cnpc->u6_status_byte() | 4);
        bridge->status_sync(cnpc);
        static_cast<U6Actor *>(cnpc)->u6_sleep();   // status | 4 (again, idempotent) and 0x2B5A4
    }
    Actor *cur = Game::get_game()->get_actor_manager()->get_actor(id);
    if(w != 0x95 && cur && (cur->get_obj_n() & 0x3FF) == 0x188)
    {
        static_cast<U6Actor *>(cur)->u6_set_type_keep_frame(0x182);
        bridge->actor_word_written(cur);
    }
}

ConverseInterpret::ConverseInterpret(Converse *owner)
{
    converse = owner;
    b_frame = NULL;
    decl_v = decl_t = 0x00;
    in_start = 0;

    unwait();
    answer_mode = ANSWER_NO;
    stopped = false;
    db_lvar = false;
    db_loc = 0;
    db_offset = 0;
}


ConverseInterpret::~ConverseInterpret()
{
    leave_all(); // deletes b_frame when empty
}


/* Returns a value from the current location in the ConvScript, respecting any
 * present data-size definition.
 */
struct ConverseInterpret::in_val_s ConverseInterpret::read_value()
{
    ConvScript *cs = converse->script;
    converse_value nval = cs->read();
    uint8 dtype = nval;
    if(nval == 0xd3)
        nval = cs->read();
    else if(nval == 0xd2)
        nval = cs->read4();
    else if(nval == 0xd4)
        nval = cs->read2();
    else
        dtype = 0;
    struct in_val_s ival;
    ival.v = nval;
    ival.d = dtype;
    return(ival);
}


/* Read a control statement from the script.
 */
void ConverseInterpret::collect_input()
{
    ConvScript *cs = converse->script;
    converse_value cval = cs->peek();
	// [U6 orig] 0x208F5 dispatches these opening statements without operands.
	if(u6_opening_pending && (cval == U6OP_WAIT || cval == U6OP_ENDIF || cval == U6OP_ELSE || cval == U6OP_BYE))
	{
		add_val(cs->read());
		return;
	}
    // special cases
    if(cval == U6OP_JUMP) // 0xb0 (location)
    {
        add_val(cs->read()); // OPC
        add_val(cs->read4());
        return;
    }
    else if(cval == U6OP_SIDENT) // 0xff, get NPC identity
    {
        add_val(cs->read()); // OPC
        add_val(cs->read()); // number
        add_text(); // name
        return;
    }
    else if(cval == U6OP_KEYWORDS  // 0xef, get keyword list
            || cval == U6OP_ASKC   // ...0xf8, or characters allowed as input
            || cval == U6OP_SLOOK) // ...0xf1, or description
    {
        add_val(cs->read()); // OPC
        add_text();
        return;
    }
    // standard
    uint32 arg_num = 1; // which arg. of control statement will be evaluated
    do
    {
        if(is_print(cs->peek()) && (cs->overflow(1) || !is_valop(cs->peek(1))))
            break;
        if(cs->peek() == U6OP_EVAL) // 0xa7
        {
            cs->skip();
            // HACK forced by this input-collection design, don't eval if not
            // running (but this was supposed to be checked only in exec())
            if(!top_frame() || top_frame()->run) // "no frame" == run
                eval(arg_num++);
			// [U6 orig] 0x2046E calls the evaluator at 0x1F1BE, which exits on A7 or A8.
			// A completed opening IF leaves the next byte for the statement fetch.
            if(u6_stop_now || (u6_opening_pending && cval == U6OP_IF))
                break; // plan 109 §513 2b C3a: the statement is not collected further (step skips it)
        }
        else
        {
            struct in_val_s nval = read_value();
            add_val(nval.v, nval.d);
        }
    } while(!cs->overflow() && !is_ctrl(cs->peek()));
}


/* Interpret control codes and text from the ConvScript.
 */
/* [U6 orig] plan 109 §513 2b C3b-2: "look" (0x21039-0x2106F): "You see " (printed by the caller), E7AB = E79D, 0x208F5, E7AB =
 * E7A7. E79D is what the last talk with EBB4 0 wrote (its first 0xF1 + 1: 5..16 in the 200 shipped scripts, which land in this
 * script's name / description text, then a CB / Mole's IF - scanned) or an N write (0xA4 / 0xA5). Admitted: e inside the script,
 * no DATA write of this talk in [e, the first byte >= 0xF0 from e], and e in 5..16 or a plain text run (no format character the
 * two printers treat differently) up to a stop / control byte. Else a named stop (false). */
bool ConverseInterpret::u6_look_begin(uint32 e)
{
    ConvScript *cs = converse->script;
    const uint32 len = cs->get_buf_len();
    const unsigned char *b = cs->get_buffer();
    const char *why = NULL;
    if(u6_look_run)
        why = "nested";
    else if(e >= len)
        why = "past the script";
    else
    {
        uint32 end = e;
        while(end < len && b[end] < 0xF0)
            end++;
        for(size_t k = 0; k < u6_written.size() && !why; k++)
            if(u6_written[k] >= e && u6_written[k] <= end)
                why = "over bytes a DATA write changed";
        if(!why && !(e >= 5 && e <= 16))
        {
            uint32 p = e;
            while(p < len && is_print(b[p]) && !strchr("%&<>@^`{~+", b[p]))
                p++;
            const unsigned char c = p < len ? b[p] : 0xFF;
            if(!(c == 0xF7 || c >= 0xF0 || c == 0x00 || c == 0xF9 || c == 0xF8 || c == U6OP_ENDANSWER || c < 0x20))
                why = "not a plain text run";
        }
    }
    if(why)
    {
        fprintf(stderr, "U6OBJLIST stop: converse look from E79D 0x%04X not modelled (%s)\n", (unsigned)e, why);
        return false;
    }
    u6_look_ret = u6_stmt_start;
    cs->seek(e);
    u6_look_run = true;
    return true;
}

/* [U6 orig] plan 125: the Avatar dies in the inn's night (0x207C8): 0x1890C's end chooses a song (0x377C8), and 0x3773A unpacks it into ds:4D50
 * from its start - over the script of the talk, which goes on reading there. The bytes met so in the inns' talks are done as 0x208F5 /
 * 0x201EB / 0x20DB4 do them. True: a byte was done. */
bool ConverseInterpret::u6_overwritten()
{
    if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || stopped)
        return false;
    if(u6_over_end)
    {
        stop();
        return true;
    }
    U6ObjListBridge *b = U6ObjListBridge::get();
    ConvScript *cs = converse->script;
    if(!b || !b->active() || !b->b4d50_song_end)
        return false;
    if(u6_over_loads != b->b4d50_song_loads)
    {
        u6_over_loads = b->b4d50_song_loads;
        u6_over = b->b4d50_song_end;
        for(uint32 k = 0; k < u6_over; k++)
            converse->u6_script_put(k, b->buf4d50()[k]);
    }
    if(cs->pos() >= u6_over)
        return false;
    const uint32 at = cs->pos();
    const converse_value c = cs->peek();
    const bool text = c == 0x0A || (c >= 0x20 && c < 0x80), unknown = (c >= 0x80 && c < 0x9C) || (c >= 0xE0 && c < 0xEE);
    if(!text && getenv("U6_CONVERSE_TRACE"))
        fprintf(stderr, "U6CONV %04x: %x\n", (unsigned)at, (unsigned)c);
    if((top_frame() && !top_frame()->run) || !(text || unknown || (c > 0 && c < 0x20) || c == U6OP_BYE || c == U6OP_IF))
    {
        fprintf(stderr, "U6OBJLIST stop: converse 0x%02x at %u of a script overwritten by a song\n", (unsigned)c, (unsigned)at);
        stop();
    }
    else if(text)
    {
        std::string s;
        for(; cs->pos() < u6_over && !cs->overflow() && (cs->peek() == 0x0A || (cs->peek() >= 0x20 && cs->peek() < 0x80)); cs->skip())
            s += (char)cs->peek();
        converse->print(get_formatted_text(s.c_str(), false).c_str(), true);
    }
    else if(unknown)
    {
        converse->print("Unknown command.\n");                   // ds:09DB
        cs->skip();
    }
    else if(c == U6OP_BYE)
        stop();
    else if(c == U6OP_IF)
    {
        converse->print("Error occured.\n");                     // ds:09C7, then 0x1F1BE returns on a broken stack
        U6ObjListBridge::u6_hang("a song's bytes as a talk", "0x20143");
    }
    else
    {
        // 0x209A7 puts the byte back: a keyword's answer (0x20A64) leaves it to the outer 0x208F5, that one to the main loop
        const bool answer = Game::get_game()->get_view_manager()->u6_e79c_get() && !u6_ee_ran;
        for(int k = answer ? 2 : 1; k > 0; k--)
            converse->print("\nTry to print out a control char\n"); // ds:09ED
        converse->print("\nLogical error occured.");             // ds:0AD2
        u6_over_end = true;
    }
    return true;
}

void ConverseInterpret::step()
{
    ConvScript *cs = converse->script;

    flush();

    while(!waiting() && !cs->overflow() && !converse->is_waiting_for_scroll())
    {
        if(u6_overwritten())
            continue;
		if(u6_opening_pending && get_run())
		{
			// [U6 orig] 0x208F5, 0x2096E-0x209A7: check only at the next statement fetch.
			const converse_value c = cs->peek();
			const bool low_control = c != 0 && c < 0x20 && c != '\n';
			if(c >= 0xF0 || c == 0 || c == U6OP_ENDANSWER || low_control)
			{
				if(low_control)
					converse->print("\nTry to print out a control char\n"); // ds:09ED
				converse->print("\n"); // [U6 orig] 0x20D6E, ds:0999
				// [U6 orig] 0x20D7A-0x20D8B: scan from the stop byte through the first F2.
				uint32 f2 = cs->pos();
				while(f2 < cs->get_buf_len() && cs->get_buffer()[f2] != U6OP_SCONVERSE)
					f2++;
				u6_opening_pending = false;
				if(f2 == cs->get_buf_len())
				{
					fprintf(stderr, "U6OBJLIST stop: converse opening without an 0xF2 in the script\n");
					stop();
					break;
				}
				cs->seek(f2 + 1);
				if(converse->is_waiting_for_scroll())
					return;
				continue;
			}
		}
        if(!u6_had_input && cs->peek() == U6OP_KEYWORDS && (!top_frame() || top_frame()->run)
           && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_view_manager()->u6_e79c_get())
        {   // [U6 orig] plan 109 §513 2b C3c: 0x2092C-0x20959 - an 0xEF with E79C != 0 is passed over raw to past the next 0xEE (no
            // compare, no frame). Before a talk's first input E79C is an earlier talk's (or N-written) - after it nuvie's answer_mode
            // does the same
            const uint32 len = cs->get_buf_len();
            const unsigned char *b = cs->get_buffer();
            uint32 q = cs->pos() + 1;
            while(q < len && b[q] != U6OP_ENDANSWER)
                q++;
            if(q >= len)
            {
                fprintf(stderr, "U6OBJLIST stop: converse 0xEF skip (E79C set) without an 0xEE in the script\n");
                stop();
                break;
            }
            cs->seek(q + 1);
            continue;
        }
        if(u6_look_run && (!top_frame() || top_frame()->run))
        {   // [U6 orig] plan 109 §513 2b C3b-2: 0x208F5's item loop 0x2096E-0x209A7 - F7 / >= F0 / 0 / F9 / F8 / EE end the rerun, a
            // control byte prints ds:9ED and ends it, EF would match keywords (0x209B1; no admitted rerun reaches one); then
            // E7AB = E7A7 (0x2106C) - the input statement runs again. (A false IF's skip is inside the executor, 0x20485-0x204CF:
            // no check while skipping)
            const converse_value c = cs->peek();
            if(c == U6OP_KEYWORDS)
            {
                fprintf(stderr, "U6OBJLIST stop: converse look rerun reached 0xEF at %u\n", (unsigned)cs->pos());
                u6_look_run = false;
                stop();
                break;
            }
            if(c == 0xF7 || c >= 0xF0 || c == 0x00 || c == 0xF9 || c == 0xF8 || c == U6OP_ENDANSWER || (c < 0x20 && c != 0x0A))
            {
                if(c != 0x00 && c < 0x20)
                    converse->print("\nTry to print out a control char\n"); // ds:9ED
                u6_look_run = false;
                cs->seek(u6_look_ret);
                continue;
            }
        }
        if(is_print(cs->peek()))
        {
            lang_at = cs->pos();
            add_text(); // collect
            converse->set_output(get_text());
        }
        else if(is_ctrl(cs->peek()))
        {
            in_start = cs->pos();
            u6_stmt_start = in_start; // (C3b-2: E7A7)
            u6_stop_now = false;
            u6_svar_rstr = -1; // (C3a-2: an SVAR source counts only inside its own statement)
            collect_input(); // get opcode + data (1 statement/instruction)
            if(u6_stop_now)
            {   // [U6 orig] plan 109 §513 2b C3a: a named stop in an operand (moved E7A1) - the statement is not run with the
                // stand-in value; the conversation ends here (stop)
                flush();
                converse->set_output("");
                continue;
            }
        }
        else
        {
#ifdef CONVERSE_DEBUG
            DEBUG(1,LEVEL_DEBUGGING, "Converse: skipped 0x%02x at %04x\n", cs->peek(), cs->pos());
#endif
			if(!u6_opening_pending || get_run())
                converse->print("[Tried to print a control char.]\n");
            cs->skip();
        }
        exec(); // run it
    }

    if(cs->overflow() && !stopped)
    {
		if(u6_opening_pending)
			fprintf(stderr, "U6OBJLIST stop: converse opening without an 0xF2 in the script\n");
		else
            converse->print("\n[EOF]\n");
        stop();
    }
}


/* Collect text from script and add to end of collected text statement, or add
 * one character to text.
 */
void ConverseInterpret::add_text(unsigned char c)
{
    ConvScript *cs = converse->script;
    do
    {
        text.append(1,(unsigned char)cs->read());
    } while(!cs->overflow() && is_print(cs->peek()));
}


/* Add some code or data to end of collected control statement.
 */
void ConverseInterpret::add_val(converse_value c, uint8 d)
{
    struct in_val_s ivs;
    ivs.v = c;
    ivs.d = d;
    in.push_back(ivs);
}


/* Delete the top-level frame. If no frames are left, run==true for all code.
 */
void ConverseInterpret::leave()
{
    if(top_frame())
    {
        struct convi_frame_s *fp = b_frame->top();
#ifdef CONVERSE_DEBUG
        DEBUG(1,LEVEL_DEBUGGING,"Converse: ...leave %02x...\n", fp->start_c);
#endif
        delete fp; fp = NULL;
        b_frame->pop();
        if(b_frame->empty())
        {
            delete b_frame; b_frame = NULL;
        }
    }
}


/* Create new top-level frame for a code block starting at control code `c'.
 */
void ConverseInterpret::enter(converse_value c)
{
    struct convi_frame_s *ef = new convi_frame_s;
    ef->start = in_start; // start location
    ef->run = top_frame() ? top_frame()->run : true; // run if parent is
    ef->break_c = 0x00;
    ef->start_c = c;
    if(!b_frame)
        b_frame = new stack<struct convi_frame_s *>;
    b_frame->push(ef);
#ifdef CONVERSE_DEBUG
DEBUG(1,LEVEL_DEBUGGING,"Converse: ...enter %02x...\n", ef->start_c);
#endif
}


/* Leave the top-frame for end-code matching `c', and enter a new frame for
 * other codes. Toggle run mode if `c' is break-code.
 */
void ConverseInterpret::do_frame(converse_value c)
{
    switch(c)
    {
        case U6OP_IF: // 0xa1
            enter(U6OP_IF);
            break;
        case U6OP_ENDIF: // 0xa2
            leave(); // (0xa1)
            break;
        case U6OP_KEYWORDS: // 0xef
            if(!top_frame() || top_frame()->start_c != U6OP_KEYWORDS)
                enter(U6OP_KEYWORDS); // 0xef...0xef...0xee, can't be recursive
            break;
        case U6OP_ENDANSWER: // 0xee
            // [U6 orig] plan 109 §513 2b C3c: an EE reaches the main loop (0x21039) only when 0x208F5 stops on it - a running answer
            // (or no keyword block); a skipped answer's EE is consumed by the raw scan (0x20A72..). A repeated EE (the "look" loop)
            // must not close an enclosing IF frame
            u6_ee_ran = !top_frame() || top_frame()->run;
            if(Game::get_game()->get_game_type() != NUVIE_GAME_U6 || (top_frame() && top_frame()->start_c == U6OP_KEYWORDS))
                leave(); // (0xef)
            break;
    }
    if(c != 0x00 && c == get_break())
        set_run(!get_run());
}


/* Run (or skip) the stored control and text statements, and clear them.
 */
void ConverseInterpret::exec()
{
    do_frame(get_val(0));
    if(!top_frame() || top_frame()->run) // "no frame" == run
    {
        if(val_count())
            do_ctrl();
        if(!converse->get_output().empty())
            do_text();
    }
#ifdef CONVERSE_DEBUG
    else if(get_val(0) != 0x00) // show stepped over ctrl code (not text)
        DEBUG(1,LEVEL_DEBUGGING,"Converse: %04x ----: %02x\n", in_start, get_val(0));
#endif
    flush();
    converse->set_output(""); // clear output
}


/* Print script text, resolving special symbols as they are encountered.
 */
void ConverseInterpret::do_text()
{
  string output = get_formatted_text(converse->get_output().c_str());
  string translated;
  // plan 134: the English text is resolved once whatever is shown (its '#' sets ds:049D ..)
  if(lang_at >= 0 && lang_text((uint32)lang_at, converse->get_output(), translated) && converse->print_lang(translated, output.c_str()))
    return;
  converse->print(output.c_str(), true);
}

/* Plan 134: the translation of the run of text at `at' of the script (raw: its bytes), its symbols resolved without any effect on the game:
 * $P and $Z as they are, the other strings through the catalogue's values, #0..#9; \\n, \\\\, \\h .. \\e (marked as a keyword), \\1{A|B} (A behind a
 * character of the set 1, else B). False: there is none, or it cannot be shown now. */
bool ConverseInterpret::lang_text(uint32 at, const string &raw, string &out)
{
    const LangCatalog *lang = Game::get_game()->get_lang_catalog();
    const string *t = lang && converse->uses_u6_original_scroll() ? lang->converse(converse->script_num, at, raw) : NULL;
    if(!t || u6_stop_now || !Game::get_game()->get_scroll()->utf8_ready()) // (u6_stop_now: a string without its end, already told)
        return false;
    out.clear();
    for(size_t i = 0; i < t->length(); i++)
    {
        const char c = (*t)[i], n = i + 1 < t->length() ? (*t)[i + 1] : '\0';
        if(c == '$' && (isdigit((unsigned char)n) || (n && strchr("GNPTYZ", n))))
        {
            string v = n == 'G' ? converse->player->get_gender_title() : n == 'N' ? converse->name : n == 'P' ? converse->player->get_name()
                     : n == 'T' ? converse->clock->get_time_of_day_string() : n == 'Y' ? get_ystr() : converse->get_svar(n == 'Z' ? U6TALK_VAR_INPUT : n - '0');
            out += n == 'Z' ? converse->scroll->lang_typed_for(v) : n == 'P' ? v : lang->value(v); // (plan 135: $Z as it was typed)
            i++;
        }
        else if(c == '#' && isdigit((unsigned char)n))
        {
            char number[16];
            snprintf(number, sizeof(number), "%u", (unsigned)converse->get_var(n - '0'));
            out += number;
            i++;
        }
        else if(c == '\\' && isdigit((unsigned char)n) && i + 2 < t->length() && (*t)[i + 2] == '{')
        {
            const size_t bar = t->find('|', i), end = t->find('}', i);
            if(bar == string::npos || end == string::npos || bar > end)
                return false;
            const bool first = lang->in_set(n - '0', LangText::last(out));
            out += first ? t->substr(i + 3, bar - i - 3) : t->substr(bar + 1, end - bar - 1);
            i = end;
        }
        else if(c == '\\' && n)
        {
            out += n == 'n' ? '\n' : n == 'h' ? LangText::MARK_ON : n == 'e' ? LangText::MARK_OFF : n;
            i++;
        }
        else
            out += c;
    }
    return true;
}

/* Plan 134: is there a translation of the text a "look" begins to print at `at'? It is a whole sentence, "You see " in it. */
bool ConverseInterpret::lang_look(uint32 at)
{
    ConvScript *cs = converse->script;
    string raw, translated;
    if(at == 0 || at > cs->get_buf_len() || cs->get_buffer()[at - 1] != U6OP_SLOOK) // (another text of the script: no sentence with "You see ")
        return false;
    for(uint32 k = at; k < cs->get_buf_len() && is_print(cs->get_buffer()[k]); k++)
        raw += (char)cs->get_buffer()[k];
    if(!lang_text(at, raw, translated))
        return false;
    if(getenv("U6_SCROLL_TRACE")) // (test only: the English text)
        fprintf(stderr, "U6SCROLL You see \n");
    return true;
}

/* Print script text, resolving special symbols as they are encountered.
 */
string ConverseInterpret::get_formatted_text(const char *c_str, bool fm_towns)
{
    unsigned int i = 0;
    char symbol[3] = { '\0', '\0', '\0' },
         intval[16];
    string output;
    const uint32 len = strlen(c_str);
    uint32 last_value = 0;
    const bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;

    while(i < len)
    {
        switch(c_str[i])
        {
        
         case '$' :
         case '#' : // copy symbol
                    strncpy(symbol, &c_str[i], 2);
                   // evaluate
                   if(!strcmp(symbol, "$G")) // gender title
                      output.append(converse->player->get_gender_title());
                   else if(!strcmp(symbol, "$N")) // npc name
                      output.append(converse->name);
                   else if(!strcmp(symbol, "$P")) // player name
                      output.append(converse->player->get_name());
                   else if(!strcmp(symbol, "$T")) // time of day
                      output.append(converse->clock->get_time_of_day_string());
                   else if(!strcmp(symbol, "$Y")) // Y-string
                      output.append(get_ystr());
                   else if(!strcmp(symbol, "$Z")) // previous input
                      output.append(converse->get_svar(U6TALK_VAR_INPUT));
                   else if(symbol[0] == '$' // value of a string variable
                           && isdigit(symbol[1]))
                      output.append(converse->get_svar(strtol(&symbol[1], NULL, 10)));
                   else if(symbol[0] == '#' // value of a variable
                           && isdigit(symbol[1]))
                     {
                      last_value = converse->get_var(strtol(&symbol[1], NULL, 10));
                      if(u6)
                        MsgScroll::u6_number((int)last_value); // [U6 orig] 0x17B3A..0x17B4C: '#' sets ds:049D (plan 109i-39)
                      snprintf(intval, 16, "%u", last_value);

                      output.append((char *)intval);
                      output.append("");
                     }
                   else
                      output.append(symbol);

                   i += 2;
                   break;

         case '{' : if(!fm_towns) output.push_back('{');
                    i++; break; //FIXME what does this FM-Towns command do?

         case '~' :
                   if(!fm_towns)
                     {
                      output.push_back('~');
                      i++;
                     }
                   else if(i+3 <= len)
                     {
                      i++;
                      if(c_str[i] == 'P')
                        converse->get_speech()->play_speech(converse->script_num, (int)strtol(&c_str[i+1], NULL, 10));
                        
                      for(i++;isdigit(c_str[i]) && i < len;)
                        i++;
                     }
                   break;

         case '/' : // singular
         case '\\' : // plural
         {
                   // [U6 orig] plan 109i-39: the outputter 0x17A13 (DPRINT 0x202C9) - '/' letters print when ds:049D is 0,
                   // '\\' letters when it is not; letters are A-Z and a-z (DS3117 & 0xC); the whole section is copied
                   if(u6) U6ObjListBridge::get()->code_section(c_str + i);   // plan 113s S3c-4b
                   bool plural = u6 ? MsgScroll::u6_plural : last_value != 1;
                   bool show = false;
                   if ((!plural && c_str[i] == '/') ||
                       (plural && c_str[i] == '\\')) show = true;
                   ++i;
                   unsigned int count = 0;
                   while (i+count < len &&
                          ((c_str[i+count] >= 'a' && c_str[i+count] <= 'z')
                           || (u6 && c_str[i+count] >= 'A' && c_str[i+count] <= 'Z')))
                     // NOTE: the above check might not work for non-english
                     count++;
                   if (show) output.append(u6 ? std::string(&c_str[i], count) : std::string(count,c_str[i]));
                   i += count;
                   break;
         }

         default :
                   //skip fm-towns keyword commands when in original ui mode.
                   // They take the following form. '+actor_numberKeyword+' eg. '+3leave+'
                   if(c_str[i] == '+' && fm_towns && !Game::get_game()->is_new_style())
                   {
                     if(i+3 <= len)
                       {
                        i++;

                        for(;c_str[i] != 0x2b && i < len;) //0x2b = '+'
                          i++;

                        i++;
                       }
                   }
                   else
                   {
                      output.append(1,c_str[i]);
                      i += 1;
                   }
                   break;
        }
    }

    return output;
}


/* Execute a control statement/instruction (control code + optional arguments
 * which must have been evaluated already.)
 */
void ConverseInterpret::do_ctrl()
{
    stack<converse_typed_value> st;
#ifdef CONVERSE_DEBUG
    DEBUG(1,LEVEL_DEBUGGING,"Converse: %04x INSTR:", in_start);
    for(uint32 v = 0; v < val_count(); v++)
        DEBUG(1,LEVEL_DEBUGGING," 0x%02x", get_val(v));
    DEBUG(1,LEVEL_DEBUGGING,"\n");
#endif
    if(getenv("U6_CONVERSE_TRACE"))
    {   // (test only) the instruction about to run: its offset and its values (the last is the op)
        std::string vs;
        for(uint32 k = 0; k < val_count() && vs.size() < 120; k++) { char e[12]; snprintf(e, sizeof(e), " %x", (unsigned)get_val(k)); vs += e; }
        fprintf(stderr, "U6CONV %04x:%s\n", (unsigned)in_start, vs.c_str());
    }

    converse_typed_value v = {U6OP_VAR, 0};
    while(val_count())
    {
    	v.val = pop_val();
        st.push(v);
    }
    op(st);
}


/* Returns last item value from input list (and removes it from the same.)
 */
converse_value ConverseInterpret::pop_val()
{
    converse_value ret = 0;
    if(!in.empty())
    {
        ret = get_val(val_count() - 1);
        in.resize(val_count() - 1);
    }
    return(ret);
}


/* Returns last item data-size/type from value list (and removes it from the
 * same.)
 */
uint8 ConverseInterpret::pop_val_size()
{
    converse_value ret = 0;
    if(!in.empty())
    {
        ret = get_val_size(val_count() - 1);
        in.resize(val_count() - 1);
    }
    return(ret);
}


/* Returns any item value from the input list (and leaves the list alone.)
 */
converse_value ConverseInterpret::get_val(uint32 vi)
{
    if(vi < in.size())
        return(in[vi].v);
    return(0);
}


/* Returns any item data-size/type from the input list (and leaves the list
 * alone.)
 */
uint8 ConverseInterpret::get_val_size(uint32 vi)
{
    if(vi < in.size())
        return(in[vi].d);
    return(0);
}

void ConverseInterpret::set_ystr(const char *s)
{
	ystring = s ? s : "";
	converse->set_svar(U6TALK_VAR_YSTRING, ystring.c_str());
}

/* Set the return string `sn' to `s'.
 */
void ConverseInterpret::set_rstr(uint32 sn, const char *s)
{
    if(sn >= rstrings.size())
        rstrings.resize(rstrings.size() + 1);
    rstrings[sn] = s ? s : "";
}


/* Add a return string.
 * Returns the index into the list, which is used by an instruction.
 */
converse_value ConverseInterpret::add_rstr(const char *s)
{
    rstrings.push_back(s ? s : "");
    return(rstrings.size() - 1);
}


/* Returns and removes top item from a value stack.
 */
converse_value ConverseInterpret::pop_arg(stack<converse_typed_value> &vs)
{
    converse_value ret = 0;
    if(!vs.empty())
    {
        converse_typed_value val = vs.top();
        ret = val.val;
        vs.pop();
    }
    return(ret);
}

converse_typed_value ConverseInterpret::pop_typed_arg(stack<converse_typed_value> &vs)
{
    converse_typed_value ret = {0,0};
    if(!vs.empty())
    {
        ret = vs.top();
        vs.pop();
    }
    return(ret);
}

#if 0
bool MDTalkInterpret::op(stack<converse_value> &i)
{
    bool success = true;
    converse_value v[4], in; // args

    switch(in == pop_arg(i))
    {
        default:
            i.push(in);
            success = ConverseInterpret::op(i);
    }
    return(success);
}
#endif

bool ConverseInterpret::op_create_new(stack<converse_typed_value> &i)
{
  converse_value v[4];
  Actor *cnpc = NULL;

  v[0] = pop_arg(i); // npc
  v[1] = pop_arg(i); // obj
  v[2] = pop_arg(i); // qual
  v[3] = pop_arg(i); // quant
  cnpc = converse->actors->get_actor(npc_num(v[0]));
  // [U6 orig] plan 109 §370: NEW 0x20574 -> 0x1B701 on the model, nuvie's objects after it (with the shadow list)
  if(cnpc && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active()
     && U6ObjListBridge::get()->converse_items(cnpc, true, (uint16)v[1], (int)v[2], (int)v[3]) == 1)
    return true;
  if(cnpc)
  {
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && v[1] == 76) // Amulet of Submission
    {
      cnpc->remove_readied_object(ACTOR_NECK);
      Obj *cnpc_obj = cnpc->inventory_new_object(76, 1, 0);
      cnpc->add_readied_object(cnpc_obj);
    }
    else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && ((uint16)v[1] & 0x3ff) == OBJ_U6_GOLD && (uint16)v[1] != OBJ_U6_GOLD)
    {
      // [U6 orig] plan 109i-42 §205: NEW 0x20574 passes (qual << 8) | quant (shl and or of whole words) and the full word to
      // 0x1B701; 0x1B687 classes the full word, so a framed gold (0x58 | f << 10, Iolo's cheat menu) is class 0: quant & 0xFF
      // separate records (0x1A968, chain head, flags 0x31), each with the quantity word's high byte only, never merged
      uint16 qword = (uint16)((v[2] << 8) | v[3]);
      for(uint16 n = qword & 0xff; n > 0; n--)
      {
        Obj *gold = new Obj;
        gold->obj_n = OBJ_U6_GOLD;
        gold->frame_n = (uint8)((uint16)v[1] >> 10);
        gold->quality = (uint8)(qword >> 8);
        gold->qty = qword & 0xff00;
        cnpc->inventory_add_object(gold, NULL, false);
        gold->set_temporary(true); // inventory_add_object clears it
      }
    }
    else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && (uint16)v[1] == OBJ_U6_GOLD)
    {
      // [U6 orig] plan 109i-42 §205: NEW 0x20574 -> 0x1B701 class 4: (qual << 8) | quant is added whole to the first gold child
      Obj *gold = new Obj;
      gold->obj_n = OBJ_U6_GOLD;
      gold->qty = (uint16)((v[2] << 8) | v[3]);
      cnpc->inventory_add_object(gold, NULL, true);
    }
    else if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjList::Mem::stack_class((uint16)v[1]) == 2)
    {
      // [U6 orig] plan 109 §513 R2b-2c-5 K1e-b: NEW 0x20574-0x20585 passes (qual << 8) | quant (a whole-word or: quant > 0xFF
      // reaches the quality) and the full word (class 2: frame 0) to 0x1B701 - one call: a zero count byte adds nothing (1B701.c
      // 57), else one packed part merges / fills / makes records as ObjManager::u6_stack2_add (nuvie's path without the shadow)
      uint16 qword = (uint16)((v[2] << 8) | v[3]);
      if((qword & 0xff) != 0)
      {
        Obj *part = new Obj;
        part->obj_n = (uint16)v[1];
        part->quality = (uint8)(qword >> 8);
        part->qty = qword;
        cnpc->inventory_add_object(part, NULL, true);
      }
    }
    else
      cnpc->inventory_new_object(v[1], v[3], v[2]);
  }

  return true;
}

bool WOUConverseInterpret::op_create_new(stack<converse_typed_value> &i)
{
  converse_value v[4];
  Actor *cnpc = NULL;

  v[0] = pop_arg(i); // npc
  v[1] = pop_arg(i); // obj
  v[2] = pop_arg(i); // qual
  v[3] = pop_arg(i); // quant
  cnpc = converse->actors->get_actor(npc_num(v[0]));
  if(cnpc)
  {
    if(cnpc->can_carry_object(v[1], v[3]))
    {
      cnpc->inventory_new_object(v[1], v[3], v[2]);
      converse->set_var(WOUTALK_VAR_ADD_TO_INVENTORY_FAILED, 0);
    }
    else
    {
      converse->set_var(WOUTALK_VAR_ADD_TO_INVENTORY_FAILED, 1); //This var is set to true when the object cannot be added to the actor's inventory
    }
  }

  return true;
}

/* Run control code with arguments/operands (arranged on a stack from
 * top to bottom.)
 */
bool ConverseInterpret::op(stack<converse_typed_value> &i)
{
    bool success = true;
    converse_value v[4] = { 0, 0, 0, 0 }; // args
    converse_value in;
    ConvScript *cs = converse->script;
    Actor *cnpc = NULL;
    Obj *cnpc_obj = NULL;
    Player *player = converse->player;
//    converse_db_s *cdb;

    in = pop_arg(i);

#ifdef CONVERSE_DEBUG
    DEBUG(1, LEVEL_DEBUGGING, "op %s(%x)\n", op_str(in), in);
#endif

    switch(in)
    {
        case U6OP_SLEEP: // 0x9e
            // Note: It's usually unecessary to wait for the effect, as it
            // pauses input and the user can't continue the conversation until
            // the effect is complete.
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6
               && static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_converse_sleep())
                break;
            new SleepEffect(5); // sleep until sunrise
            break;
        case U6OP_HORSE: // 0x9c
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            {
                // [U6 orig] 0x208A1 -> 0x34AC1(p = 0): relocation to the centre, the facing frame, a new back (plan 109i-21)
                static_cast<U6UseCode *>(Game::get_game()->get_usecode())->u6_converse_horse(cnpc);
                break;
            }
            // FIXME: probably need to do more real actor/object set-up here
            cnpc_obj = cnpc->make_obj();
            cnpc_obj->frame_n = 0; // FIX for actors orginal direction.
            cnpc_obj->obj_n = OBJ_U6_HORSE_WITH_RIDER; // mount up.
            cnpc->init_from_obj(cnpc_obj);
            delete_obj(cnpc_obj);
            break;
        case U6OP_IF: // 0xa1 (test val)
            set_break(U6OP_ELSE);
            set_run(pop_arg(i) ? true : false);
            break;
        case U6OP_ENDIF: // 0xa2
            break; // (frame only)
        case U6OP_ELSE: // 0xa3
            break; // (frame only_
        case U6OP_SETF: // 0xa4 (npc, flagnum)
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
                cnpc->set_flag(pop_arg(i));
            break;
        case U6OP_CLEARF: // 0xa5 (npc, flagnum)
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
                cnpc->clear_flag(pop_arg(i));
            break;
        case U6OP_DECL: // 0xa6
        	db_lvar = false;
            v[0] = pop_arg(i); // variable
            v[1] = pop_arg(i); // type

            if(!i.empty())
            {
                converse_typed_value top = i.top();
            	if((top.val == 0xb2 || top.val == 0xb4))
            	{
            		if(top.val == 0xb2) // eg DB1[#2] = ...
            		{
            			pop_arg(i); //0xb2
            			pop_arg(i); //0xb4 DATA op.
            			db_lvar = true;
            			db_loc = v[0];
            			db_offset = converse->get_var(v[1]);
            		}
            		else if(top.val == 0xb4) // eg DB1[0] = ...
            		{
            			pop_arg(i); //0xb4 DATA op.
            			db_lvar = true;
            			db_loc = v[0];
            			db_offset = v[1];
            		}
#ifdef CONVERSE_DEBUG
            		DEBUG(1, LEVEL_DEBUGGING, "DB lvar found. location = %x, offset = %x", db_loc, db_offset);
#endif
            	}
            }
            let(v[0], v[1]);
            break;
        case U6OP_ASSIGN: // 0xa8
        case U6OP_SETNAME: // 0xd8
            v[0] = pop_arg(i); // value
            if(in == U6OP_ASSIGN) // 0xa8
            {
            	if(db_lvar)
            	{
            		set_db_integer(db_loc, db_offset, v[0]);
            	}
            	else
                if(decl_v <= U6TALK_VAR__LAST_)
                {
                    if(decl_t == 0xb3 && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && decl_v <= 9
                       && u6_svar_rstr >= 0 && v[0] == (converse_value)u6_svar_rstr && v[0] + 1 == rstrings.size())
                        u6_svar_copy(decl_v, u6_svar_k); // plan 109 §513 2b C3a-2: $ = $ (0x2045C)
                    else if(decl_t == 0xb3)
                    {
                        converse->set_svar(decl_v, get_rstr(v[0]));
                        if(decl_v == U6TALK_VAR_INPUT && Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                        {   // [U6 orig] plan 109 §513 2b C3c: $Z = B72D[35] = E732 (0x21039): `$Z = ...` strcpys into E732 (0x2045C)
                            const std::string zs = get_rstr(v[0]);
                            if(zs.length() + 1 > 50)
                            {
                                fprintf(stderr, "U6OBJLIST stop: converse $Z assignment past ds:E763 (%u bytes)\n", (unsigned)zs.length() + 1);
                                stop();
                                break;
                            }
                            Game::get_game()->get_view_manager()->u6_e732_line(zs);
                        }
                    }
                    else if(decl_t == 0xb2)
                        converse->set_var(decl_v, v[0]);
                }
                else
                {
                	converse->print("[Illegal variable]\n");
                	DEBUG(0, LEVEL_ERROR, "[Illegal variable] decl_v = %x decl_t = %x\n", decl_v, decl_t);
                }
            }
            else // // 0xd8, assign name of npc `result' to ystr
            {
                v[0] = npc_num(v[0]);
                // get name from party information
                if(player->get_party()->contains_actor(v[0]))
                {
                    v[0] = player->get_party()->get_member_num(v[0]);
                    set_ystr(player->get_party()->get_actor_name(v[0]));
                }
                else
                    set_ystr(converse->npc_name(v[0])); // read from script
            }
            let(); // clear
            break;
        case U6OP_JUMP: // 0xb0
            v[0] = pop_arg(i);
#ifdef CONVERSE_DEBUG
            DEBUG(1,LEVEL_DEBUGGING,"Converse: JUMP 0x%04x\n", v[0]);
#endif
            {
                uint32 at;
                if(!u6_loc(v[0], 0, 1, at, "jump", false)) // [U6 orig] plan 109 §513 2b C3a: 0x2052A - the target - E7A1
                    break;
                cs->seek(at);
            }
            leave_all(); // always run
            break;
        case U6OP_DPRINT: // 0xb5
        {
            v[0] = pop_arg(i); // db location
            v[1] = pop_arg(i); // index
            char *dstring = get_db_string(v[0], v[1], &lang_at);
            if(dstring)
            {
                converse->set_output(dstring); // data may have special symbols
//                converse->print(dstring); // data can have no special symbols -- wrong
//                converse->print("\n");
                free(dstring);
            }
            break;
        }
        case U6OP_BYE: // 0xb6
			// [U6 orig] 0x20967-0x2096C: BYE sets the end flag before the opening runner returns.
			if(u6_opening_pending)
				fprintf(stderr, "U6OBJLIST stop: converse BYE in the opening description\n");
            stop();
            break;
        case U6OP_NEW: // 0xb9 (npc, obj, qual, quant)
            op_create_new(i);
            break;
        case U6OP_DELETE: // 0xba
//bool Actor::inventory_del_object(uint16 obj_n, uint8 qty, uint8 quality);
            v[0] = pop_arg(i); // npc
            v[1] = pop_arg(i); // obj
            v[2] = pop_arg(i); // qual
            v[3] = pop_arg(i); // quant
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            // [U6 orig] plan 109 §370: DELETE 0x2056C -> 0x1B8B8 on the model, nuvie's objects after it (with the shadow list)
            if(cnpc && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active()
               && U6ObjListBridge::get()->converse_items(cnpc, false, (uint16)v[1], (int)v[2], (int)v[3]) == 1)
                break;
            if(cnpc)
            {
                bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
                // [U6 orig] plan 109i-42 §205: DELETE 0x2056C -> 0x1B8B8 with the full word and (qual << 8) | quant; a framed word
                // never equals a record's masked type: nothing goes
                if(u6 && (uint16)v[1] == OBJ_U6_GOLD)
                    cnpc->inventory_del_object(OBJ_U6_GOLD, (uint16)((v[2] << 8) | v[3]), 0);
                else if(!(u6 && ((uint16)v[1] & 0x3ff) == OBJ_U6_GOLD))
                    cnpc->inventory_del_object(v[1], v[3], v[2]);
            }
            break;
        case U6OP_GIVE: // 0xc9
            v[0] = pop_arg(i); // obj
            v[1] = pop_arg(i); // qual
            v[2] = pop_arg(i); // from
            v[3] = pop_arg(i); // to
            cnpc = converse->actors->get_actor(npc_num(v[2]));
            if(!cnpc)
                break;
            // [U6 orig] plan 109 §371: GIVE 0x20632 = 0x19FA2(quality, word, from) then 0x1B59D(0x10, to, r) - the record moves
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
            {
                Actor *to_npc = converse->actors->get_actor(npc_num(v[3]));
                if(to_npc && U6ObjListBridge::get()->converse_give(cnpc, to_npc, (int)v[0], (int)v[1]) == 1)
                    break;
            }
            cnpc->inventory_del_object(v[0], 1, v[1]);
            cnpc = converse->actors->get_actor(npc_num(v[3]));
            if(cnpc)
                cnpc->inventory_new_object(v[0], 1, v[1]);
            break;
        case U6OP_ADDKARMA: // 0xc4
            player->add_karma(pop_arg(i));
            break;
        case U6OP_SUBKARMA: // 0xc5
            player->subtract_karma(pop_arg(i));
            break;
        case MDOP_MISC_ACTION: // 0xd1
            v[0] = pop_arg(i); // action number
            Game::get_game()->get_script()->call_talk_script(v[0]);
            break;
        case U6OP_RESURRECT: // 0xd6
        {
            v[0] = npc_num(pop_arg(i));
            uint16 body = OBJ_U6_DEAD_BODY;

            // [U6 orig] plan 112c: 0x2071C - the first corpse 0x153 after the NPC's record, raised by 0x22B02 around the one
            // who carries it; no mouse 0x162 (nuvie's addition). Without the shadow list the old path
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            {
                cnpc = converse->actors->get_actor(v[0]);
                if(!cnpc || U6ObjListBridge::get()->converse_resurrect(cnpc) == 1)
                    break;
            }

            if(Game::get_game()->get_game_type() == NUVIE_GAME_SE)
              body = OBJ_SE_DEAD_BODY;
            else if(Game::get_game()->get_game_type() == NUVIE_GAME_MD)
              body = OBJ_MD_DEAD_BODY;

            if(v[0] == 0 && Game::get_game()->get_game_type() != NUVIE_GAME_U6) // Party
              cnpc = converse->player->get_party()->who_has_obj(body ,0,false);
            else
              cnpc = converse->actors->get_actor(v[0]);
          
            cnpc_obj = cnpc->inventory_get_object(body, 0, false);
            if(cnpc_obj != NULL)
              {
               if(converse->actors->resurrect_actor(cnpc_obj, converse->player->get_actor()->get_location()))
                 {
                  converse->objects->unlink_from_engine(cnpc_obj);
                  delete_obj(cnpc_obj);
                 }
              }
            break;
        }
        case U6OP_HEAL: // 0xd9
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
                cnpc->heal();
            break;
        case U6OP_CURE: // 0xdb
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
              cnpc->set_poisoned(false);
            break;
        case U6OP_WORKTYPE: // 0xcd
            v[0] = pop_arg(i); // npc
            v[1] = pop_arg(i); // worktype
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
                u6_op_worktype(cnpc, v[1]);
            break;
        case U6OP_INVENTORY: // 0xbe
        {
            // [U6 orig] plan 109 §513 2c-2: 0x20834-0x20886 - one argument; E70D = E70B = 0; 1 -> 04B3 = 2C54 (the selected
            // member); else the conversation's NPC: a party member -> 04B3 = its slot, otherwise E70D = the NPC (kept after
            // the talk, as Pickpocket's); then 0x1E2B5 at once. The original leaves 04C0 (the portrait panel) as it is - nuvie
            // shows the inventory view, restored at the talk's end (its 033A covers the panel); nuvie printed "!inventory"
            v[0] = pop_arg(i);
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
                Game::get_game()->get_view_manager()->u6_talk_inventory(converse->npc, (int)v[0]);
            else
                converse->print("!inventory\n");
            break;
        }
        case U6OP_PORTRAIT: // 0xbf
            converse->show_portrait(npc_num(pop_arg(i)));
            break;
        case U6OP_WAIT: // 0xcb, set page-break on scroller and wait
            converse->print("*");
            wait();
            break;
        case U6OP_ENDANSWER: // 0xee
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && u6_ee_ran)
            {   // [U6 orig] plan 109 §513 2b C3c: the main loop's EE entry 0x21024 -> 0x21039: B773 = E732, then E732 == "look" (ds:AEA)
                // -> "You see " (ds:A8E), 0x208F5 from E79D, E7AB = E7A7 = this EE (0x2105E-0x2106F) - while E732 stays "look" the
                // original returns to this EE forever
                ViewManager *vm = Game::get_game()->get_view_manager();
                vm->u6_b773_set();
                std::string e732s;
                if(!vm->u6_e732_str(e732s))
                {   // (a 50-key line: strcmp reads on into ds:E764 - not modelled)
                    fprintf(stderr, "U6OBJLIST stop: converse EE look test with E732 lacking a NUL\n");
                    stop();
                    break;
                }
                if(strcasecmp(e732s.c_str(), "look") == 0) // (0x3CD38: either case)
                {
                    const bool look = u6_look_begin(vm->u6_e79d_get());
                    if(!look || !lang_look(vm->u6_e79d_get()))
                        converse->print("You see ");
                    if(!look)
                        stop(); // (a refused rerun: the named stop printed by u6_look_begin)
                }
            }
            break; // (frame only)
        case U6OP_KEYWORDS: // 0xef (text:keywords)
            if(answer_mode != ANSWER_DONE) // havn't already answered
            {
                answer_mode = ANSWER_NO;
                std::string u6in = converse->get_input();
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                {   // [U6 orig] plan 109 §513 2b C3c: 0x209B1 - an empty E732 becomes "bye" (0x209BE-0x209D0); the keywords are compared
                    // with E732 - the last line / key as read (a key prompt's Enter / ESC: 0x0D / 0x1B, not override_input's "bye"), and
                    // before the talk's first input an earlier talk's line or N-written bytes; a match sets E79C (0x20A5B)
                    ViewManager *vm = Game::get_game()->get_view_manager();
                    if(vm->u6_e732_cstr() && !vm->u6_e732_cstr()[0])
                        vm->u6_e732_line("bye");
                    if(!vm->u6_e732_str(u6in))
                    {   // (a 50-key line: its NUL is ds:E764's - the original compares on into it; not modelled)
                        fprintf(stderr, "U6OBJLIST stop: converse keywords with E732 lacking a NUL\n");
                        stop();
                        break;
                    }
                }
                if(check_keywords(get_text(), u6in))
                {
                    answer_mode = ANSWER_YES;
                    u6_ee_ran = false;                     // (0x20A64: the answer runs)
                    if(converse->uses_u6_original_scroll())
                        converse->print("\n");             // [U6 orig] plan 125: 0x20A4F-0x20A54 - ds:0999 before the reply
                    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                        Game::get_game()->get_view_manager()->u6_e79c_set(1);
                }
            }
            break; // (frame only)
        case U6OP_SIDENT: // 0xff, arg 1 is id number, name follows
            v[0] = pop_arg(i);
            if(v[0] != converse->npc_num)
                DEBUG(0,LEVEL_WARNING,
                        "Converse: npc number in script (%d) does not"
                        " match actor number (%d)\n", v[0], converse->npc_num);
            converse->name = strdup(get_text().c_str()); // collected
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && converse->script)
            {   // [U6 orig] plan 125: 0x20CDA-0x20D07 - $N is the script from byte 2 to the first 0xF1 (a 0xF3 before it is a character)
                std::string raw;
                for(uint32 k = 2; k < converse->script->get_buf_len() && converse->script->get_buffer()[k] != U6OP_SLOOK && converse->script->get_buffer()[k]; k++)
                    raw += (char)converse->script->get_buffer()[k];
                free(converse->name);
                converse->name = strdup(raw.c_str());
            }
            break;
        case U6OP_SLOOK: // 0xf1, description follows
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_view_manager()->u6_ebb4_get())
            {   // [U6 orig] plan 109 §513 2b C3b: EBB4 set - 0x20D1C skips the portrait, "You see", the look text and E79D; then "\n"
                // (ds:999) and the raw scan from E7AB = 0 past the first 0xF2 (0x20D7A-0x20D8B): what lies between (a wait, 0xF3) is
                // passed over unrun
                ConvScript *cs = converse->script;
                uint32 f2 = 0;
                while(f2 < cs->get_buf_len() && cs->get_buffer()[f2] != U6OP_SCONVERSE)
                    f2++;
                converse->print("\n");
                if(f2 < cs->get_buf_len())
                    cs->seek(f2 + 1);
                break;
            }
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) // [U6 orig] plan 109 §513 2b C3b-2: 0x20D48-0x20D63 - E79D = just past
                Game::get_game()->get_view_manager()->u6_e79d_set((uint16)(in_start + 1)); // the first 0xF1 (EBB4 0 only)
            converse->desc = strdup(get_formatted_text(get_text().c_str()).c_str()); // collected
            // [U6 orig] 0x20D3C-0x20D47: ds:0A8C starts with two line breaks.
            {
                string translated; // (plan 134: a whole sentence)
                const bool lang = lang_text(in_start + 1, get_text(), translated);
                converse->print(!converse->uses_u6_original_scroll() ? "\nYou see " : lang ? "\n\n" : "\n\nYou see ");
                if(!lang || !converse->print_lang(translated, (string("You see ") + converse->desc).c_str()))
                    converse->print(converse->desc, true);
            }
			if(converse->uses_u6_original_scroll())
				u6_opening_pending = true;
			else
                converse->print("\n");
            break;
        case U6OP_SCONVERSE: // 0xf2
            break;
        case U6OP_SPREFIX: // 0xf3, Unknown
            break;
        case U6OP_ANSWER: // 0xf6
            set_break(U6OP_KEYWORDS); // run or skip to next 0xef
            if(answer_mode == ANSWER_YES) // depending on input comparison
            {
                set_run(true);
                answer_mode = ANSWER_DONE; // don't do further comparisons
            }
            else
                set_run(false);
            break;
        case U6OP_ASK: // 0xf7
			input_opcode = in;
            answer_mode = ANSWER_NO; // reset answer switch
            converse->collect_input();
            break;
        case U6OP_ASKC: // 0xf8 (blocking, single character input)
			input_opcode = in;
            answer_mode = ANSWER_NO; // reset answer switch
            converse->poll_input(get_text().c_str(), false); // collected=allowed input
            break;
        case U6OP_INPUTSTR: // 0xf9 (string or integer)
        	answer_mode = ANSWER_NO; // reset answer switch
        	//fall through here
        case U6OP_INPUT: // 0xfb (integer)
			input_opcode = in;
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                answer_mode = ANSWER_NO; // [U6 orig] plan 109 §513 2b C3c: 0x21001 E79C = 0 after every input (also FB / FC)
            v[0] = pop_arg(i); // var
            v[1] = pop_arg(i); // type (should be 0xb2)
            let(v[0], v[1]);
            converse->poll_input();
            break;
        case U6OP_INPUTNUM: // 0xfc
			input_opcode = in;
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                answer_mode = ANSWER_NO; // (C3c, as FB)
            v[0] = pop_arg(i); // var
            v[1] = pop_arg(i); // type
            let(v[0], v[1]);
            converse->poll_input("0123456789");
            break;
        default:
            converse->print("[Unknown command]\n");
            DEBUG(0,LEVEL_ERROR,"Converse: UNK OP=%02x\n", in);
            success = false;
    }
    return(success);
}


/* The other set of codes, these operate on the input values, so call them
 * valops. Output goes back to the stack.
 */
bool ConverseInterpret::evop(stack<converse_typed_value> &i)
{
    bool success = true;
    converse_value v[4]; // input
    converse_typed_value in;
    converse_typed_value out;
    Actor *cnpc = NULL;
    Obj *cnpc_obj = NULL;
//    converse_db_s *cdb;
    Player *player = converse->player;

    out.type = U6OP_VAR;
    out.val = 0;

    in.val = pop_arg(i);

#ifdef CONVERSE_DEBUG
    DEBUG(1, LEVEL_DEBUGGING, "evop %s(%x)\n", evop_str(in.val), in.val);
#endif

    switch(in.val)
    {
        case U6OP_GT: // 0x81
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] > v[1])
                out.val = 1;
            break;
        case U6OP_GE: // 0x82
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] >= v[1])
                out.val = 1;
            break;
        case U6OP_LT: // 0x83
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] < v[1])
                out.val = 1;
            break;
        case U6OP_LE: // 0x84
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] <= v[1])
                out.val = 1;
            break;
        case U6OP_NE: // 0x85
            if(pop_arg(i) != pop_arg(i))
                out.val = 1;
            break;
        case U6OP_EQ: // 0x86
                out.val = evop_eq(i);
            break;
        case U6OP_ADD: // 0x90
            out.val = pop_arg(i) + pop_arg(i);
            break;
        case U6OP_SUB: // 0x91
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            out.val = v[0] - v[1];
            break;
        case U6OP_MUL: // 0x92
            out.val = pop_arg(i) * pop_arg(i);
            break;
        case U6OP_DIV: // 0x93
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[1] == 0)
            {
                DEBUG(0,LEVEL_ERROR,"Converse: Divide error\n");
                success = false;
                stop();
            }
            else
                out.val = v[0] / v[1];
            break;
        case U6OP_LOR: // 0x94
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] || v[1])
                out.val = 1;
            break;
        case U6OP_LAND: // 0x95
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            if(v[0] && v[1])
                out.val = 1;
            break;
        case U6OP_CANCARRY: // 0x9a
            // [U6 orig] sub_1F1BE case 0x9A (0x1F553-0x1F5C2): sub_1DA30(npc) sums the load into
            // [U6 orig] ds:E6F4 (readied weight bytes) + ds:E6F7 (other items incl. contents), then
            // [U6 orig] cap = str[npc] * 200; load = (E6F4 + E6F7) * 10; result = cap > load ? cap - load : 0
            // [U6 orig] (16-bit signed compare). Units are therefore 1/10 stone * 10, i.e. 10x nuvie's
            // [U6 orig] float weight scale; scripts compare against constants in these units.
            // [U6 orig] 1F560 pushes only the operand's low word; 1F563 -> 1ED3A maps exact word 0xEB to the current NPC.
            v[0] = pop_arg(i);
            cnpc = converse->actors->get_actor(Game::get_game()->get_game_type() == NUVIE_GAME_U6
                ? npc_num((uint16)v[0]) : v[0]);
            if(cnpc)
            {
               if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
               {
                   Game::get_game()->get_view_manager()->u6_cache_count(cnpc); // [U6 orig] plan 109 §513 C1a: 0x1F569 0x1DA30(npc) - E6F6 too
                   Game::get_game()->get_view_manager()->u6_cache_fill(cnpc, NULL, false); // C2a: 0x1DA30 direct - its slots, no clear
               }
               sint32 cap = (sint32)cnpc->get_strength() * 200;
               sint32 load = (sint32)(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style()
                   ? Game::get_game()->get_view_manager()->u6_cache_load() : cnpc->u6_inventory_load_int()) * 10; // C1b: the cache 0x1F57C reads
               if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
               {
                  cap = (sint16)(uint16)cap;
                  load = (sint16)(uint16)load;
                  // 1F593 SUB is a word operation; CWD sign-extends even a negative difference after cap > load.
                  out.val = (converse_value)((cap > load) ? (sint16)(uint16)(cap - load) : 0);
               }
               else
                  out.val = (converse_value)((cap > load) ? (cap - load) : 0);
            }
            break;
        case U6OP_WEIGHT: // 0x9b
        {
            // [U6 orig] sub_1F1BE case 0x9B (0x1F4D3-0x1F520): w = weight_byte[obj] * qty;
            // [U6 orig] if the object is in the reduced-weight list (sub_1D88A) the result is w,
            // [U6 orig] otherwise w * 10 (16-bit multiply, sign-extended). Same units as CANCARRY.
            v[1] = pop_arg(i); // quantity
            v[0] = pop_arg(i); // object
            uint32 weight = (uint32)converse->objects->get_obj_weight_unscaled(v[0]) * v[1];
            if(!converse->objects->has_reduced_weight(v[0]))
                weight *= 10;
            out.val = (converse_value)(sint16)(weight & 0xffff);
            break;
        }
        case U6OP_HORSED: // 0x9d
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            cnpc_obj = cnpc->make_obj();
            if(cnpc_obj->obj_n == OBJ_U6_HORSE_WITH_RIDER)
                out.val = 1;
            delete_obj(cnpc_obj);
            break;
        case U6OP_HASOBJ: // 0x9f
            v[2] = pop_arg(i); // quality
            v[1] = pop_arg(i); // object
            v[0] = pop_arg(i); // npc
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc && cnpc->inventory_has_object(v[1], v[2], (v[2] != 0 ? true : false))) //don't search quality if quality is 0
                out.val = 1;
            break;
        case U6OP_RAND: // 0xa0
            v[1] = pop_arg(i); // max.
            v[0] = pop_arg(i); // min.
            if(v[0] >= v[1])
                out.val = v[0];
            else
                out.val = v[0] + (NUVIE_RAND()%(v[1]-v[0]+1));
            break;
        case U6OP_FLAG: // 0xab (npc, flag)
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
#ifdef CONVERSE_DEBUG
    DEBUG(1, LEVEL_DEBUGGING, "npc=%d bit=%d\n", v[0], v[1]);
#endif
            if(v[1] <= 7)
            {
                cnpc = converse->actors->get_actor(npc_num(v[0]));
                if(cnpc && (cnpc->get_talk_flags() & (1 << v[1])))
                    out.val = 1;
            }
            break;
        case U6OP_VAR: // 0xb2
            out.val = converse->get_var(pop_arg(i));
            break;
        case U6OP_SVAR: // 0xb3 (using new rstring)
        {
            const converse_value k = pop_arg(i);
            out.val = add_rstr(converse->get_svar(k)); // rstr num
            out.type = U6OP_SVAR;
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && k <= 9)
            {   // plan 109 §513 2b C3a-2: remember the source buffer - $ = $ copies inside ds:E7AD..EB94 (u6_svar_copy); values lose
                // their type in eval / do_ctrl, so only this statement's newest rstring counts (step resets it)
                u6_svar_rstr = (int)out.val;
                u6_svar_k = (uint8)k;
            }
            break;
        }
            break;
#if 0 /* old read style tries to detect if data is string or integer */
        case U6OP_DATA: // 0xb4
            v[1] = pop_arg(i); // index
            v[0] = pop_arg(i); // db location
            cdb = get_db(v[0], v[1]);
            if(!cdb)
                out.val = 0;
            else if(cdb->type == 0)
                out.val = add_rstr(cdb->s);
            else
                out.val = cdb->i;
            delete cdb;
            break;
#else /* new read assumes DATA may be assigned, and depend on variable type */
        case U6OP_DATA: // 0xb4
            v[1] = pop_arg(i); // index
            v[0] = pop_arg(i); // db location

            if(decl_t == 0xb3)
            {
                // [U6 orig] plan 109 §513 2b C3a-2: the original's $ = DATA is 0x20144 + the copy 0x2040B (u6_db_string_svar)
                const bool u6s = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && decl_v <= 9;
                char *dstring = u6s ? u6_db_string_svar(v[0], v[1]) : get_db_string(v[0], v[1]);
                if(dstring)
                {
                    out.val = add_rstr(dstring);
                    free(dstring);
                }
                else
                    out.val = add_rstr("");

                out.type = U6OP_SVAR;
            }
            else // this will work for 0xB2 assignment and normal stack ops
                out.val = get_db_integer(v[0], v[1]);
            break;
#endif
        case U6OP_INDEXOF: // 0xb7
            v[1] = pop_arg(i); // string variable
            v[0] = pop_arg(i); // db location
            out.val = find_db_string(v[0], converse->get_svar(v[1]));
            break;
        case U6OP_OBJCOUNT: // 0xbb
            v[1] = pop_arg(i); // object
            v[0] = pop_arg(i); // npc
            cnpc = converse->actors->get_actor(npc_num(v[0])); //FIXME should this be party?
            if(cnpc)
            {
                out.val = cnpc->inventory_count_object(v[1]);
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) // [U6 orig] plan 109i-42 §205: 0x1F40B cwd: the word is signed
                    out.val = (converse_value)(sint32)(sint16)out.val;
            }
            break;
        case U6OP_INPARTY: // 0xc6
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            {
                // [U6 orig] plan 109 §374: 0x1FA8D (evaluator 0x1F1BE, table cs:0x614) - a = 0x1ED3A(arg); 1 only when the
                // status byte (ds:9FAB) has 0x80, 0x1EE03(a) (aboard any 0x80 actor, else the centre +-4 on a square the
                // screen shows) and none of 0x10 / 0x04 / 0x02 (dead, asleep, paralysed), in that order; else 0. nuvie
                // looked at the roster only (a member at the screen's edge, or dead / asleep, answered 1)
                cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
                bool in = cnpc && (cnpc->get_status_flags() & 0x80)
                          && Game::get_game()->get_event()->u6_actor_available(cnpc, "inparty")
                          && !(cnpc->get_status_flags() & 0x16);
                if(in)
                    out.val = 1;
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST converse INPARTY npc %d -> %d\n", cnpc ? cnpc->get_actor_num() : -1, in ? 1 : 0);
            }
            else if(player->get_party()->contains_actor(npc_num(pop_arg(i))))
                out.val = 1;
            break;
        case U6OP_OBJINPARTY: // 0xc7 ?? check if party has object
        {
            v[1] = pop_arg(i); // qual
            v[0] = pop_arg(i); // obj
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
            {
                // [U6 orig] plan 112c: 0x1FA26 / 0x1F176 - the first roster slot near the centre (0x1EE03) whose member has
                // the type below it (0x21B03; quality 0: any); a mouse 0x162 is no corpse 0x153 (nuvie's addition)
                Party *party = player->get_party();
                out.val = 0x8001;
                for(int k = 0; k < party->get_party_size(); k++)
                {
                    cnpc = party->get_actor(k);
                    if(!cnpc || !Game::get_game()->get_event()->u6_actor_available(cnpc, "objinparty"))
                        continue;
                    int has = U6ObjListBridge::get()->converse_holder(cnpc, (int)v[0], (int)v[1]);
                    if(has < 0)
                        has = cnpc->inventory_get_object(v[0], v[1], v[1] != 0) != NULL;
                    if(has)
                        { out.val = cnpc->get_actor_num(); break; }
                }
            }
            else if(!player->get_party()->has_obj(v[0], v[1], false))
                out.val = 0x8001; // something OR'ed or u6val version of "no npc"?
            else
            {
                cnpc = player->get_party()->who_has_obj(v[0], v[1], false);
                assert(cnpc);
                out.val = cnpc->get_actor_num(); // first NPC that has object (sometimes 0xFFFF?)
            }
            break;
        }
        case U6OP_JOIN: // 0xca
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
            {
                // [U6 orig] 0x1EF66 (from 0x1F53A): aboard (ds:2C54 == ds:8E50, plan 109i-42 §210) answers 1 before
                // anything, then a party of 8 answers 2 (1EF66.c:9-13) - a member too. It has no 'already in party'
                // answer: on land it appends the member again (a second roster entry, 1EF66.c:16-37; reached by asking
                // a member Julia to join - her join keyword tests only her flag 1, plan 109 §367). plan 109 §373: as the
                // original - a second roster slot for the member (add_actor: the slot, the name, the raw roster; set_in_party
                // writes 0x1EF66's worktype 1, combat mode 3, 0x188 -> 0x182 and the alignment again), the answer 0
                const bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
                if(u6 && player->u6_aboard())
                    out.val = 1; // 1: NOT ON LAND
                else if(u6 && player->get_party()->get_party_size() >= player->get_party()->get_party_max())
                    out.val = 2; // 2: PARTY TOO LARGE (the original's order)
                else if(u6 && player->get_party()->contains_actor(cnpc))
                {
                    player->get_party()->add_actor(cnpc);
                    U6ObjListBridge::get()->status_sync(cnpc);
                    // 0: SUCCESS (the member twice in the roster)
                }
                else if(player->get_party()->contains_actor(cnpc))
                    out.val = 3; // 3: ALREADY IN PARTY
                else if(player->get_party()->get_party_size() >=
                        player->get_party()->get_party_max())
                    out.val = 2; // 2: PARTY TOO LARGE
                else if(player->get_actor()->get_actor_num() == 0) // vehicle
                    out.val = 1; // 1: NOT ON LAND
                else
                {
                    player->get_party()->add_actor(cnpc);
                    U6ObjListBridge::get()->status_sync(cnpc); // plan 109i-42 §45: the model learns 0x80 / the alignment
                }
                    // 0: SUCCESS
                if(getenv("U6_OBJLIST_TRACE"))
                    fprintf(stderr, "U6OBJLIST converse JOIN npc %d -> %d\n", cnpc->get_actor_num(), (int)out.val);
            }
            break;
        case U6OP_LEAVE: // 0xcc
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
            {
                // [U6 orig] 0x1F048 (from 0x1F5DC): aboard (ds:2C54 == ds:8E50, plan 109i-42 §210) answers 1 before the
                // roster search's 2
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && player->u6_aboard())
                    out.val = 1; // 1: NOT ON LAND
                else if(!player->get_party()->contains_actor(cnpc))
                    out.val = 2; // 2: NOT IN PARTY
                else if(player->get_actor()->get_actor_num() == 0) // vehicle
                    out.val = 1; // 1: NOT ON LAND
                else
                {
                    // [U6 orig] plan 109 S15e: 0x1F048 writes neither 2C54 nor 2CC3 - the selector stays S after the pull
                    bool u6 = Game::get_game()->get_game_type() == NUVIE_GAME_U6;
                    int S = !u6 ? -1 : player->u6_aboard() ? player->get_party()->get_party_size()
                                       : player->u6_selected_slot();
                    // [U6 orig] plan 109 §368: 0x1F048's drop loop (the member's children onto its square) - mirrored first
                    if(u6 && U6ObjListBridge::get()->active())
                        U6ObjListBridge::get()->converse_leave_drop(cnpc);
                    player->get_party()->remove_actor(cnpc);
                    U6ObjListBridge::get()->status_sync(cnpc); // plan 109i-42 §45
                    if(u6 && U6ObjListBridge::get()->active()) player->u6_restore_selector(S, "LEAVE");
                }
                    // 0: SUCCESS
            }
            break;
        case U6OP_NPCNEARBY: // 0xd7
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
                out.val = converse->npc->is_nearby(cnpc) ? 1 : 0;
            break;
        case U6OP_WOUNDED: // 0xda
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
                if(cnpc->get_hp() < cnpc->get_maxhp())
                    out.val = 1;
            break;
        case U6OP_POISONED: // 0xdc
            cnpc = converse->actors->get_actor(npc_num(pop_arg(i)));
            if(cnpc)
              out.val = cnpc->is_poisoned() ? 1 : 0;
            break;
        case U6OP_NPC: // 0xdd (val2=??)
            v[1] = pop_arg(i);
            v[0] = pop_arg(i); // 0+
            if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !v[1] && (sint16)v[0] >= 0 && (sint16)v[0] < player->get_party()->get_party_size())
            {   // [U6 orig] plan 125: 0x1F917 - second value 0: the n-th of the members that pass 0x1EE03 (0 when there are fewer)
                sint16 n = (sint16)v[0];
                for(int k = 0; k < player->get_party()->get_party_size(); k++)
                {
                    cnpc = player->get_party()->get_actor(k);
                    if(cnpc && Game::get_game()->get_event()->u6_actor_available(cnpc, "roster") && n-- == 0)
                        { out.val = cnpc->get_actor_num(); break; }
                }
                break;
            }
            // (0x1F941: 0 past the roster, whatever the second value)
            cnpc = Game::get_game()->get_game_type() == NUVIE_GAME_U6 && (sint16)v[0] >= player->get_party()->get_party_size() ? NULL : player->get_party()->get_actor(v[0]);
            out.val = cnpc ? cnpc->get_actor_num() : 0;
            break;
        case U6OP_EXP: // 0xe0
            v[1] = pop_arg(i); // add value
            v[0] = pop_arg(i); // npc
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
            {
                out.val = cnpc->get_exp() + v[1];
                cnpc->set_exp(out.val);
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
                    out.val = cnpc->get_exp(); // [U6 orig] 0x1F798: the stored word, after the 9999 limit
            }
            break;
        case U6OP_LVL: // 0xe1
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
            {
                out.val = cnpc->get_level() + v[1];
                cnpc->set_level(out.val);
            }
            break;
        case U6OP_STR: // 0xe2
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
            {
                out.val = cnpc->get_strength() + v[1];
                cnpc->set_strength(out.val);
            }
            break;
        case U6OP_INT: // 0xe3
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
            {
                out.val = cnpc->get_intelligence() + v[1];
                cnpc->set_intelligence(out.val);
            }
            break;
        case U6OP_DEX: // 0xe4
            v[1] = pop_arg(i);
            v[0] = pop_arg(i);
            cnpc = converse->actors->get_actor(npc_num(v[0]));
            if(cnpc)
            {
                out.val = cnpc->get_dexterity() + v[1];
                cnpc->set_dexterity(out.val);
            }
            break;
        default:
            DEBUG(0,LEVEL_ERROR,"Converse: UNK EVOP=%02x\n", in);
            success = false;
    }
    i.push(out);
    return(success);
}

converse_value ConverseInterpret::evop_eq(stack<converse_typed_value> &vs)
{
	converse_typed_value operand1 = pop_typed_arg(vs);
	converse_typed_value operand2 = pop_typed_arg(vs);
	converse_value out = 0;

	if(operand1.type == U6OP_VAR)
	{
		if(operand1.val == operand2.val)
			out = 1;
	}
	else
	{
		if(strcasecmp(get_rstr(operand1.val), get_rstr(operand2.val)) == 0)
			out = 1;
	}

	return out;
}

/* Take the values collected so far as input (starting with value `vi') and run
 * any assign/compare value ops that are mixed with the data. The result goes
 * back to the input list, and replaces everything after and including `vi'.
 */
void ConverseInterpret::eval(uint32 vi)
{
    stack<converse_typed_value> op_stk, r_stk;
    uint32 v = vi;
#ifdef CONVERSE_DEBUG
    DEBUG(1,LEVEL_DEBUGGING,"Converse: EVAL");
    for(uint32 w = 0; w < val_count(); w++)
        DEBUG(1,LEVEL_DEBUGGING," %s0x%02x%s", (w == vi) ? "(" : "", get_val(w), (w == val_count() - 1) ? ")" : "");
#endif

    while(v < val_count())
    {
        converse_typed_value a = {U6OP_VAR,0};
        a.val = get_val(v);
        uint8 ds = get_val_size(v++);
        op_stk.push(a);
        if(is_valop(a.val) && !ds)
        {
            if(u6_stop_now)
                break; // plan 109 §513 2b C3a: a named stop in an earlier operand - no further operator runs (EXP / LVL ... change state)
            evop(op_stk);
        }
    }
    in.resize(vi);
    if(op_stk.empty()) // took all parameters, no return
        add_val(0x00);
    else
    {
        while(!op_stk.empty())
        {
        	r_stk.push(op_stk.top()); // reverse
        	op_stk.pop();
        }
        while(!r_stk.empty())
            add_val(pop_arg(r_stk)); // return(s)
    }

#ifdef CONVERSE_DEBUG
    DEBUG(1,LEVEL_DEBUGGING, " ->");
    if(val_count())
    {
        for(uint32 w = 0; w < val_count(); w++)
            DEBUG(1,LEVEL_DEBUGGING," 0x%02x", get_val(w));
        DEBUG(1,LEVEL_DEBUGGING,"\n");
    }
#endif
}


/* Return `n' as-is or convert to number of NPC from Converse.
 */
uint8 ConverseInterpret::npc_num(uint32 n)
{
    return((n != 0xeb) ? n : converse->npc_num);
}


/* Returns true if the keywords list contains the input string, or contains an
 * asterisk (matching any input).
 */
/* [U6 orig] plan 125: 0x1ECB6(len, input, key) - does a word of the input (0x3CDA8 at spaces, ds:098C) begin with the key's first len
 * characters? No case; a '?' of the key fits any byte, the word's NUL too (then on into the next word). */
static bool u6_word_match(const string &key, size_t len, const string &input)
{
    string buf = input.substr(0, input.find('\0'));
    const size_t end = buf.length();
    buf.append(len + 1, '\0');
    for(size_t w = 0; w < end; )
    {
        if(buf[w] == ' ')
        {
            ++w;
            continue;
        }
        size_t next = buf.find(' ', w), i = 0;
        if(next == string::npos || next >= end)
            next = end;
        buf[next] = '\0';
        while(i < len && (key[i] == '?' || tolower((unsigned char)key[i]) == tolower((unsigned char)buf[w + i])))
            ++i;
        if(i == len)
            return true;
        w = next + 1;
    }
    return false;
}

bool ConverseInterpret::check_keywords(string keystr, string instr)
{
    if(Game::get_game()->get_game_type() == NUVIE_GAME_U6)
    {   // [U6 orig] plan 125: 0x209DA-0x20A3A
        for(size_t p = 0; ; )
        {
            const size_t e = keystr.find(',', p);
            const string key = keystr.substr(p, e == string::npos ? e : e - p);
            if(u6_word_match(key, key.length(), instr) || key[0] == '*')
                return true;
            if(e == string::npos)
                return false;
            p = e + 1;
        }
    }
    const char *strt_s = NULL;
    char *tok_s = NULL, *cmp_s = NULL;
    if(keystr == "*")
        return(true);
    // check each comma-separated keyword
    strt_s = keystr.c_str();
    for(uint32 c = 0; c < strlen(strt_s); c++)
    {
        // check at start of string and each keyword
        if(c == 0 || strt_s[c] == ',')
        {
            // copy from keyword start to end of string/keyword
            uint32 l;
            tok_s = strdup(&strt_s[(c == 0) ? c : c + 1]);
            for(l = 0; l < strlen(tok_s) && tok_s[l] != ','; l++);
            tok_s[l] = '\0';
            cmp_s = strdup(instr.c_str());
            // trim input to keyword size
            if(l < strlen(cmp_s))
                cmp_s[l] = '\0';
            // compare
            if(!strcasecmp(tok_s, cmp_s))
            {
                free(cmp_s);
                free(tok_s);
                return(true);
            }
            free(cmp_s);
            free(tok_s);
        }
    }
    return(false);
}


/* Assign input from Converse to the declared variable.
 */
void ConverseInterpret::assign_input(const std::string &line)
{
    // FIXME: Nuvie treats 0xF9-INPUTSTR & 0xFB-INPUT as identical, but in U6
    //        0xFB-INPUT could not input strings.
    if(decl_t == 0xb2)
        converse->set_var(decl_v, strtol(line.c_str(), NULL, 10));
    if(decl_t == 0xb3)
        converse->set_svar(decl_v, line.c_str());
}


/* [U6 orig] plan 109 §513 2b C3a: every script location the original resolves - JUMP 0xB0 (0x2052A), the data lookup 0x20144
 * (0x2018F / 0x201D7: DPRINT and "DB[i] = v" through 0x20353-0x203B0), integer DATA (0x1FBA4), string INDEXOF (0x1FF7D) and
 * integer INDEXOF 0xC3 (0x2008A, none in nuvie) - is `E7AB = location + offset - [E7A1]` in 16 bits, the final address wrapped,
 * then read from far [4D50] + E7AB. ds:E7A1 has no dedicated writer after the BSS clear (0); the indexed byte writes
 * ds:E6F9 + 04B3 with 04B3 = N 0xA8 / 0xA9 reach it - Ready 0x1E775 (1), Unready 0x1EA13, the inventory command 0x1E435, Drop
 * 0x30CF8 and Move 0x31B36 (0) - and it stays for the rest of the process. With E7A1 0 nuvie's location is used as it is (the
 * scripts are < 64 KB, nothing changes). With E7A1 != 0 the data readers use u6_view: the 0x2800-byte buffer 4D50 as nuvie
 * models it - the script, then the mirror's bytes after it (U6ObjListBridge::buf4d50: the rest of a raw read / an older
 * load) while known. An access (`width` bytes) past that view reads other memory: a named stop (the conversation ends). A jump
 * (data false) must land inside the script - the interpreter runs only the script's bytes: past it, a named stop too. */
bool ConverseInterpret::u6_moved()
{
    return Game::get_game()->get_game_type() == NUVIE_GAME_U6 && Game::get_game()->get_view_manager()->u6_e7a1_get() != 0;
}

void ConverseInterpret::u6_build_view()
{
    u6_view.assign(converse->script->get_buffer(), converse->script->get_buffer() + converse->script->get_buf_len());
    U6ObjListBridge *b = U6ObjListBridge::get();
    if(b->active())
        for(uint32 k = converse->script->get_buf_len(); k < b->buf4d50().size() && b->buf4d50_known(k); k++)
            u6_view.push_back(b->buf4d50()[k]);
}

bool ConverseInterpret::u6_loc(uint32 loc, uint32 add, uint32 width, uint32 &out, const char *what, bool data)
{
    out = loc + add;
    if(!u6_moved())
        return true;
    const uint16 e7a1 = Game::get_game()->get_view_manager()->u6_e7a1_get();
    out = (uint16)((loc & 0xFFFF) + add - e7a1);
    u6_build_view();
    const uint32 lim = data ? (uint32)u6_view.size() : converse->script->get_buf_len();
    const bool in = out + (width ? width : 1) <= lim;
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST converse e7a1 %04x %s 0x%x + %u -> 0x%x (script 0x%x view 0x%x)%s\n", e7a1, what, loc, add, out,
                converse->script->get_buf_len(), (unsigned)u6_view.size(), in ? "" : " past");
    if(!in)
    {
        DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a: E7A1 %04x moves the %s location 0x%x to 0x%x past the %s - a named stop\n", e7a1, what, loc, out, data ? "modelled buffer" : "script");
        fprintf(stderr, "U6OBJLIST stop: converse e7a1 location past the %s (%s)\n", data ? "modelled buffer" : "script", what);
        u6_stop_now = true; // (the statement being collected is not run: step)
        stop();
        return false;
    }
    return true;
}


/* plan 109 §513 2b C3a: with E7A1 != 0 a moved table (get_db_string / find_db_string) is scanned byte by byte in u6_view; a
 * byte past it is other memory (not modelled): a named stop, as u6_loc. With E7A1 0 nothing is checked (as before). */
bool ConverseInterpret::u6_scan_past(uint32 at, const char *what)
{
    if(!u6_moved() || at < u6_view.size())
        return false;
    DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a: the %s scan reaches 0x%x past the modelled buffer - a named stop\n", what, at);
    fprintf(stderr, "U6OBJLIST stop: converse e7a1 scan past the modelled buffer (%s)\n", what);
    u6_stop_now = true; // (the statement being collected is not run: step)
    stop();
    return true;
}


/* Collect data from section at `loc', index `i'.
 * Returns pointer to data, which can be 8bit integer or a character string.
 * FIXME: there is no checking for overflow beyond the initial location
 *        Deprecated function that guesses the data type, and reads incorrectly.
 */
struct ConverseInterpret::converse_db_s *
ConverseInterpret::get_db(uint32 loc, uint32 i)
{
    if(!u6_loc(loc, 0, 1, loc, "db")) // (legacy reader: the same base as get_db_string)
        return(NULL);
    convscript_buffer db = converse->script->get_buffer(loc);
    struct converse_db_s *item = NULL;
    uint32 d = 0, dbuf_len = 0, p = 0, e = 0;
    if(!db)
        return(NULL);

//    item = (struct converse_db_s *)malloc(sizeof(struct converse_db_s));
    item = new struct converse_db_s;
    item->type = 0; item->s = NULL; item->i = 0;
    while(e++ <= i)
    {
        if(is_print(db[p]) && is_print(db[p+1]))
        {
            d = 0; dbuf_len = 0;
            item->type = 0;
            do
            {
                if((d+1) >= dbuf_len)
                    dbuf_len += 16;
                item->s = (char *)realloc(item->s, dbuf_len);
                item->s[d++] = (char)(db[p]);
                item->s[d] = '\0';
            } while(is_print(db[++p]));
        }
        else
        {
            free(item->s); item->s = 0;
            item->type = 1;
            item->i = (uint8)(db[p++]);
        }
        ++p; // skip 0
    }
    return(item);
}


/* Collect data from section at `loc', index `i', as a string.
 * Returns pointer to NEW data, or NULL if only integer data is found.
 */
char *ConverseInterpret::get_db_string(uint32 loc, uint32 i, sint32 *at)
{
    if(!u6_loc(loc, 0, 1, loc, "string data")) // [U6 orig] plan 109 §513 2b C3a: 0x20144 - the table's base - E7A1, then the scan
        return(NULL);
    convscript_buffer db = u6_moved() ? &u6_view[loc] : converse->script->get_buffer(loc); // (C3a: 4D50 as modelled)
    char *item = NULL;
    uint32 d = 0, dbuf_len = 0, /* string pointer & length */
           p = 0; /* pointer into db */
    if(!db)
        return(NULL);
    /* skip to index */
    uint32 e = 0;
    while(e++ < i)
    {
        if(u6_scan_past(loc + p, "string data")) // (C3a: E7A1 != 0 only)
            return(NULL);
        if(db[p] == U6OP_ENDDATA)
            return(NULL);
        while(is_print(db[p++]))
            if(u6_scan_past(loc + p, "string data"))
                return(NULL);
    }

    if(u6_scan_past(loc + p, "string data"))
        return(NULL);
    if(at)
        *at = (sint32)(loc + p);
    d = 0; dbuf_len = 0;
    do
    {
        if((d+1) >= dbuf_len) // resize buffer as needed
            dbuf_len += 16;
        item = (char *)nuvie_realloc(item, dbuf_len);
        item[d++] = (char)(db[p]); // copy
        item[d] = '\0';
        if(u6_scan_past(loc + p + 1, "string data"))
        {
            free(item);
            return(NULL);
        }
    } while(is_print(db[++p]));
    return(item);
}


/* Collect data from section at `loc', index `i', as an integer.
 * Returns the two-byte integer value.
 */
converse_value ConverseInterpret::get_db_integer(uint32 loc, uint32 i)
{
    uint16 item = 0;
    uint32 p = 0; /* pointer into db */

    /* skip to index */
    uint32 e = 0;
    while(e++ < i)
        p += 2;

    /* use ConvScript functions to check overflow and read data correctly */
    uint32 at;
    if(!u6_loc(loc, p, 2, at, "integer data")) // [U6 orig] plan 109 §513 2b C3a: 0x1FBA4 - loc + 2 * index - E7A1, 16-bit
        return(0);
    if(u6_moved()) // (C3a: 4D50 as modelled, the word checked inside it by u6_loc)
        return((converse_value)(u6_view[at] | (u6_view[at + 1] << 8)));
    uint32 old_pos = converse->script->pos();
    converse->script->seek(at);
    if(!converse->script->overflow(+1))
        item = converse->script->read2();
    converse->script->seek(old_pos);

    return((converse_value)item);
}

void ConverseInterpret::set_db_integer(uint32 loc, uint32 i, converse_value val)
{
#ifdef CONVERSE_DEBUG
	DEBUG(1, LEVEL_DEBUGGING, "set_db_integer(%x, %x, %d)\n", loc, i, val);
#endif
	uint32 p = 0; /* pointer into db */

	/* skip to index */
	uint32 e = 0;
	while(e++ < i)
		p += 2;

	/* use ConvScript functions to check overflow and read data correctly */
	uint32 at;
	if(!u6_loc(loc, p, 2, at, "data write")) // [U6 orig] plan 109 §513 2b C3a: 0x20353-0x203B0 - 0x20144(0)'s E7AB (- E7A1)
		return;
	if(u6_moved()) // (C3a: 0x203B0 writes both bytes into 4D50 - the script's bytes here, the rest only in the mirror below)
	{
		const uint32 len = converse->script->get_buf_len();
		if(at < len) converse->script->get_buffer()[at] = (uint8)(val & 0xFF);
		if(at + 1 < len) converse->script->get_buffer()[at + 1] = (uint8)((val >> 8) & 0xFF);
	}
	else
	{
		uint32 old_pos = converse->script->pos();
		converse->script->seek(at);
		if(!converse->script->overflow(+1))
			converse->script->write2(val);
		converse->script->seek(old_pos);
	}
	// [U6 orig] plan 109i-42 §273: 0x201EB case 0xA6 / 0xD2 writes the word into the script as ds:4D50 holds it (no bound
	// test; 0x1F1BE's token 0xC1 rewrites a byte only when it is 0xEB, which no U6 script has after 0xC1 - scanned)
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && U6ObjListBridge::get()->active())
		U6ObjListBridge::get()->buf4d50_patch(at, (uint16)val); // (C3a: the address the word went to)
	if(Game::get_game()->get_game_type() == NUVIE_GAME_U6) // plan 109 §513 2b C3b-2: a later "look" rerun over these bytes is not admitted
	{
		for(uint32 w = at; w <= at + 1; w++)
			if(std::find(u6_written.begin(), u6_written.end(), w) == u6_written.end())
				u6_written.push_back(w);
	}

	return;
}

/* [U6 orig] plan 109 §513 2b C3a-2: "$k = DATA(loc, i)" (0x203D3-0x20439): 0x20144(1) sets E7AB = loc - E7A1 (0x2018F, 16 bits)
 * and skips i items by counting 0 bytes (0x2019E-0x201B4: no 0xB8 test, no printable test, i <= 0 skips none), then 0x2040B
 * copies the bytes up to a 0 (no length bound). All in far [4D50] = u6_view (the script, then the mirror's known bytes); a byte
 * past it is other memory: a named stop (NULL). Shipped scripts (E7A1 0): every reachable item lies in its table and is
 * printable - the same string as get_db_string (plan_c3a2_notes.md) */
char *ConverseInterpret::u6_db_string_svar(uint32 loc, uint32 i)
{
    const uint16 e7a1 = Game::get_game()->get_view_manager()->u6_e7a1_get();
    uint32 p = (uint16)((loc & 0xFFFF) - e7a1);
    u6_build_view();
    for(sint16 n = (sint16)(uint16)i; n > 0; ) // (si: a signed word, jg)
    {
        if(p >= u6_view.size())
            break; // (the stop below)
        if(u6_view[p++] == 0)
            n--;
    }
    std::string s;
    while(p < u6_view.size() && u6_view[p] != 0)
        s += (char)u6_view[p++];
    if(p >= u6_view.size())
    {
        DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a-2: $ = DATA(0x%x, %u) reads past the modelled buffer - a named stop\n", loc, i);
        fprintf(stderr, "U6OBJLIST stop: converse $ = DATA past the modelled buffer\n");
        u6_stop_now = true;
        stop();
        return(NULL);
    }
    if(getenv("U6_OBJLIST_TRACE"))
        fprintf(stderr, "U6OBJLIST converse svar data 0x%x [%u] e7a1 %04x -> %u bytes\n", loc, i, e7a1, (unsigned)s.size());
    return(strdup(s.c_str()));
}

/* [U6 orig] plan 109 §513 2b C3a-2: "$a = $b" (0x2043C-0x2045C) is strcpy 0x3C20E(B72D[a], B72D[b]) in ds: the count =
 * strlen(source) + 1 is fixed first (repne scasb), then rep movsb forward - an overlap (a > b inside the source string) repeats
 * the source's first bytes. Done in the image ds:E7AD..EB94; a source without a NUL before EB95, or a copy past it: a named stop */
void ConverseInterpret::u6_svar_copy(uint8 dst, uint8 src)
{
    uint8 *img = Game::get_game()->get_view_manager()->u6_svar_img();
    const uint8 *z = (const uint8 *)memchr(img + 100 * src, 0, 1000 - 100 * src);
    const uint32 n = z ? (uint32)(z - (img + 100 * src)) + 1 : 0;
    if(!z || 100 * dst + n > 1000)
    {
        DEBUG(0, LEVEL_WARNING, "plan 109 §513 C3a-2: $%d = $%d leaves ds:E7AD..EB94 - a named stop\n", dst, src);
        fprintf(stderr, "U6OBJLIST stop: converse $%d = $%d past EB94\n", dst, src);
        u6_stop_now = true;
        stop();
        return;
    }
    for(uint32 k = 0; k < n; k++) // (forward, byte by byte: rep movsb)
        img[100 * dst + k] = img[100 * src + k];
}


/* Scan data section `loc' for `dstring'. Stop at ENDDATA.
 * Returns the index of the string or the index of the ENDDATA marker.
 */
converse_value ConverseInterpret::find_db_string(uint32 loc, const char *dstring)
{
    if(!u6_loc(loc, 0, 1, loc, "string index")) // [U6 orig] plan 109 §513 2b C3a: 0x1FF7D - the table's base - E7A1
        return(0);
    convscript_buffer db = u6_moved() ? &u6_view[loc] : converse->script->get_buffer(loc); // (C3a: 4D50 as modelled)
    char *item = NULL; /* item being checked */
    uint32 d = 0, dbuf_len = 0, /* string pointer & length */
           p = 0, /* pointer into db */
           i = 0; /* item index */
#ifdef CONVERSE_DEBUG
DEBUG(1,LEVEL_DEBUGGING,"\nConverse: find_db_string(0x%04x, \"%s\")\n", loc, dstring);
#endif
    while(!u6_scan_past(loc + p, "string index") && (converse_value)(db[p]) != U6OP_ENDDATA) // (C3a: E7A1 != 0 only)
    {
        if(is_print(db[p]))
        {
            item = NULL;
            d = 0; dbuf_len = 0;
            do
            {
                if((d+1) >= dbuf_len) // resize buffer as needed
                    dbuf_len += 16;
                item = (char *)nuvie_realloc(item, dbuf_len);
                item[d++] = (char)(db[p]); // copy
                item[d] = '\0';
                if(u6_scan_past(loc + p + 1, "string index"))
                {
                    free(item);
                    return(0);
                }
            } while(is_print(db[++p]));
            ++p; // skip this unprintable now so it's not counted as an item
            if(item)
            {
                string item_str = item;
                string find_str = dstring;
                free(item);
                // match keywords format: clamp item to 4 characters
                if(item_str.size() > 4)
                    item_str.resize(4);
                // [U6 orig] plan 125: 0x1FFF7
                if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 ? u6_word_match(item_str, item_str.length(), find_str) : check_keywords(item_str, find_str))
                    return(i);
            }
        }
        else ++p;
        ++i;
    }
#ifdef CONVERSE_DEBUG
DEBUG(0,LEVEL_DEBUGGING,"\nConverse: find_db_string: not found; returning %d\n", i);
#endif
    return(i);
}

const char *ConverseInterpret::evop_str(converse_value op)
{
	switch(op)
	{
	case U6OP_GT: return "U6OP_GT";
	case U6OP_GE: return "U6OP_GE";
	case U6OP_LT: return "U6OP_LT";
	case U6OP_LE: return "U6OP_LE";
	case U6OP_NE: return "U6OP_NE";
	case U6OP_EQ: return "U6OP_EQ";
	case U6OP_ADD: return "U6OP_ADD";
	case U6OP_SUB: return "U6OP_SUB";
	case U6OP_MUL: return "U6OP_MUL";
	case U6OP_DIV: return "U6OP_DIV";
	case U6OP_LOR: return "U6OP_LOR";
	case U6OP_LAND: return "U6OP_LAND";
	case U6OP_CANCARRY: return "U6OP_CANCARRY";
	case U6OP_WEIGHT: return "U6OP_WEIGHT";
	case U6OP_HORSED: return "U6OP_HORSED";
	case U6OP_HASOBJ: return "U6OP_HASOBJ";
	case U6OP_RAND: return "U6OP_RAND";
	case U6OP_FLAG: return "U6OP_FLAG";
	case U6OP_VAR: return "U6OP_VAR";
	case U6OP_SVAR: return "U6OP_SVAR";
	case U6OP_DATA: return "U6OP_DATA";
	case U6OP_INDEXOF: return "U6OP_INDEXOF";
	case U6OP_OBJCOUNT: return "U6OP_OBJCOUNT";
	case U6OP_INPARTY: return "U6OP_INPARTY";
	case U6OP_OBJINPARTY: return "U6OP_OBJINPARTY";
	case U6OP_JOIN: return "U6OP_JOIN";
	case U6OP_LEAVE: return "U6OP_LEAVE";
	case U6OP_NPCNEARBY: return "U6OP_NPCNEARBY";
	case U6OP_WOUNDED: return "U6OP_WOUNDED";
	case U6OP_POISONED: return "U6OP_POISONED";
	case U6OP_NPC: return "U6OP_NPC";
	case U6OP_EXP: return "U6OP_EXP";
	case U6OP_LVL: return "U6OP_LVL";
	case U6OP_STR: return "U6OP_STR";
	case U6OP_INT: return "U6OP_INT";
	case U6OP_DEX: return "U6OP_DEX";
	default: break;
	}

	return "U6OP_UNKNOWN";
}

const char *ConverseInterpret::op_str(converse_value op)
{
	switch(op)
	{
	case U6OP_SLEEP: return "U6OP_SLEEP";
	case U6OP_HORSE: return "U6OP_HORSE";
	case U6OP_IF: return "U6OP_IF";
	case U6OP_ENDIF: return "U6OP_ENDIF";
	case U6OP_ELSE: return "U6OP_ELSE";
	case U6OP_SETF: return "U6OP_SETF";
	case U6OP_CLEARF: return "U6OP_CLEARF";
	case U6OP_DECL: return "U6OP_DECL";
	case U6OP_ASSIGN: return "U6OP_ASSIGN";
	case U6OP_SETNAME: return "U6OP_SETNAME";
	case U6OP_JUMP: return "U6OP_JUMP";
	case U6OP_DPRINT: return "U6OP_DPRINT";
	case U6OP_BYE: return "U6OP_BYE";
	case U6OP_NEW: return "U6OP_NEW";
	case U6OP_DELETE: return "U6OP_DELETE";
	case U6OP_GIVE: return "U6OP_GIVE";
	case U6OP_ADDKARMA: return "U6OP_ADDKARMA";
	case U6OP_SUBKARMA: return "U6OP_SUBKARMA";
	case U6OP_RESURRECT: return "U6OP_RESURRECT";
	case U6OP_HEAL: return "U6OP_HEAL";
	case U6OP_CURE: return "U6OP_CURE";
	case U6OP_WORKTYPE: return "U6OP_WORKTYPE";
	case U6OP_INVENTORY: return "U6OP_INVENTORY";
	case U6OP_PORTRAIT: return "U6OP_PORTRAIT";
	case U6OP_WAIT: return "U6OP_WAIT";
	case U6OP_ENDANSWER: return "U6OP_ENDANSWER";
	case U6OP_KEYWORDS: return "U6OP_KEYWORDS";
	case U6OP_SIDENT: return "U6OP_SIDENT";
	case U6OP_SLOOK: return "U6OP_SLOOK";
	case U6OP_SCONVERSE: return "U6OP_SCONVERSE";
	case U6OP_SPREFIX: return "U6OP_SPREFIX";
	case U6OP_ANSWER: return "U6OP_ANSWER";
	case U6OP_ASK: return "U6OP_ASK";
	case U6OP_ASKC: return "U6OP_ASKC";
	case U6OP_INPUTSTR: return "U6OP_INPUTSTR";
	case U6OP_INPUT: return "U6OP_INPUT";
	case U6OP_INPUTNUM: return "U6OP_INPUTNUM";
	default : break;
	}

	return "U6OP_UNKNOWN";
}
