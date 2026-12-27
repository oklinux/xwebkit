/* 
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * 
 * Or,
 * 
 * As this component is a program released under LGPLv3, which claims
 * explicitly that the program could be modified by any end user
 * even if the program is conveyed in non-source form on the system it runs.
 * Generally, if you distribute this program in embedded devices,
 * you might not satisfy this condition. Under this situation or you can
 * not accept any condition of LGPLv3, you need to get a commercial license
 * from FMSoft, along with a patent license for the patents owned by FMSoft.
 * 
 * If you have got a commercial/patent license of this program, please use it
 * under the terms and conditions of the commercial license.
 * 
 * For more information about the commercial license and patent license,
 * please refer to
 * <https://hybridos.fmsoft.cn/blog/hybridos-licensing-policy/>.
 * 
 * Also note that the LGPLv3 license does not apply to any entity in the
 * Exception List published by Beijing FMSoft Technologies Co., Ltd.
 * 
 * If you are or the entity you represent is listed in the Exception List,
 * the above open source or free software license does not apply to you
 * or the entity you represent. Regardless of the purpose, you should not
 * use the software in any way whatsoever, including but not limited to
 * downloading, viewing, copying, distributing, compiling, and running.
 * If you have already downloaded it, you MUST destroy all of its copies.
 * 
 * The Exception List is published by FMSoft and may be updated
 * from time to time. For more information, please see
 * <https://www.fmsoft.cn/exception-list>.
 */ 

#pragma once

#if ENABLE(SCHEMA_LCMD)


#include "config.h"
#include "FilterBase.h"
#include "HbdUnicode.h"

using namespace WebKit;


#if PLATFORM(HBD)
#ifndef LANGCODE_unknown
#define LANGCODE_unknown 0
#define CTR_NONE 0
#define WBR_NORMAL 0
#define LBP_NORMAL 0
#endif
enum {
    BOV_LB_BREAK_FLAG = 1u << 0,
    BOV_LB_MANDATORY = 1u << 1,
    BOV_GB_CHAR_BREAK = 1u << 2,
    BOV_WHITESPACE = 1u << 3,
    BOV_GB_CURSOR_POS = 1u << 4,
    BOV_WB_WORD_START = 1u << 5,
    BOV_WB_WORD_END = 1u << 6,
    BOV_SB_SENTENCE_BOUNDARY = 1u << 7,
    BOV_SB_SENTENCE_START = 1u << 8,
    BOV_SB_SENTENCE_END = 1u << 9,
    BOV_EXPANDABLE_SPACE = 1u << 10,
    BOV_WB_WORD_BOUNDARY = 1u << 11,
};

static bool hbd_is_word_char(gunichar c)
{
    return hbdIsLetterOrNumber(c) || c == '_' || c >= 0x80;
}

static glong UStrGetBreaks(int, int, int, int, const gunichar* text, glong len, guint16** out)
{
    *out = (guint16*)calloc(len + 1, sizeof(guint16));
    if (!*out)
        return 0;
    for (glong i = 0; i <= len; ++i) {
        guint16 f = 0;
        if (i < len) {
            gunichar c = text[i];
            bool space = hbdIsSpace(c);
            bool word = hbd_is_word_char(c);
            bool prevWord = i > 0 && hbd_is_word_char(text[i - 1]);
            bool nextWord = i + 1 < len && hbd_is_word_char(text[i + 1]);
            f |= BOV_GB_CHAR_BREAK | BOV_GB_CURSOR_POS;
            if (space) {
                f |= BOV_WHITESPACE;
                if (c == ' ' || c == '\t')
                    f |= BOV_EXPANDABLE_SPACE;
            }
            if (c == '\n' || c == '\r') {
                f |= BOV_LB_BREAK_FLAG | BOV_LB_MANDATORY;
                f |= BOV_SB_SENTENCE_BOUNDARY;
            } else if (space) {
                f |= BOV_LB_BREAK_FLAG;
            }
            if (word && !prevWord) {
                f |= BOV_WB_WORD_START | BOV_WB_WORD_BOUNDARY | BOV_SB_SENTENCE_START;
            }
            if (word && !nextWord) {
                f |= BOV_WB_WORD_END | BOV_WB_WORD_BOUNDARY | BOV_SB_SENTENCE_END;
            }
            if (c == '.' || c == '!' || c == '?' || c == 0x3002 || c == 0xff01 || c == 0xff1f) {
                f |= BOV_SB_SENTENCE_END | BOV_SB_SENTENCE_BOUNDARY | BOV_LB_BREAK_FLAG;
            }
            if (i == 0)
                f |= BOV_SB_SENTENCE_START;
        } else {
            f |= BOV_LB_BREAK_FLAG | BOV_LB_MANDATORY | BOV_WB_WORD_END | BOV_SB_SENTENCE_END;
        }
        (*out)[i] = f;
    }
    return len + 1;
}
#endif

namespace WebKit {

Vector<String> FilterBase::splitUTF8(const char* source, const char* sourceEnd)
{
    Vector<String> result;
    for (int sourceOffset = 0; sourceOffset < sourceEnd - source; ) {
        int begin = sourceOffset;

        UChar32 character;
        U8_NEXT(reinterpret_cast<const uint8_t*>(source), sourceOffset, sourceEnd - source, character);
        if (character < 0)
            break;
        result.append(String(source + begin, sourceOffset - begin));
    }
    return result;
}

#if 0
Vector<Row> FilterBase::doFilter(Vector<Row> rowVec, String param)
{
    return rowVec;
}
#endif

UCharBreaker::UCharBreaker(const char* text, const char *lang)
 : m_text(text)
 , m_lang(lang)
#if PLATFORM(HBD)
 , m_breakOpps(NULL)
 , m_breakOppsCount(0)
#else
 , m_logAttrs(NULL)
 , m_logAttrsCount(0)
#endif
{
}

UCharBreaker::~UCharBreaker()
{
#if PLATFORM(HBD)
    if (m_breakOpps) {
        free(m_breakOpps);
    }
#else
    if (m_logAttrs) {
        free(m_logAttrs);
    }
#endif
}

void UCharBreaker::doUStrGetBreaks()
{
    if (!m_text)
        return;

    int textLen = strlen(m_text);
    if (textLen <= 0)
        return;

#if PLATFORM(HBD)
    glong ucsLen = 0;
    gunichar* ucs = hbdUTF8ToUCS4Fast(m_text, -1, &ucsLen);
    if(!ucs || ucsLen <=0) {
        return;
    }
    m_breakOppsCount = UStrGetBreaks(LANGCODE_unknown, CTR_NONE, WBR_NORMAL, LBP_NORMAL, ucs, ucsLen, &m_breakOpps);
    free(ucs);
#else
    m_logAttrsCount = textLen + 1;
    m_logAttrs = (PangoLogAttr*)calloc(m_logAttrsCount, sizeof(PangoLogAttr));
    PangoLanguage* plang = pango_language_from_string(m_lang);
    pango_get_log_attrs(m_text, textLen, -1, plang, m_logAttrs, m_logAttrsCount);
#endif
}


BreakType UCharBreaker::getBreakType(glong idx)
{
    BreakType type = {  };
#if PLATFORM(HBD)
    guint16 flag;
    if (idx > m_breakOppsCount) {
        goto out;
    }

    flag = m_breakOpps[idx];
    type.is_line_break = flag & BOV_LB_BREAK_FLAG;
    type.is_mandatory_break = flag & BOV_LB_MANDATORY;
    type.is_char_break = flag & BOV_GB_CHAR_BREAK;
    type.is_white = flag & BOV_WHITESPACE;
    type.is_cursor_position = flag & BOV_GB_CURSOR_POS;
    type.is_word_start = flag & BOV_WB_WORD_START;
    type.is_word_end = flag & BOV_WB_WORD_END;
    type.is_sentence_boundary = flag & BOV_SB_SENTENCE_BOUNDARY;
    type.is_sentence_start = flag & BOV_SB_SENTENCE_START;
    type.is_sentence_end = flag & BOV_SB_SENTENCE_END;
    type.is_expandable_space = flag & BOV_EXPANDABLE_SPACE;
    type.is_word_boundary = flag & BOV_WB_WORD_BOUNDARY;
    type.backspace_deletes_character = 0;
    type.break_inserts_hyphen = 0;
    type.break_removes_preceding = 0;

#else
    if (idx > m_logAttrsCount) {
        goto out;
    }

    type.is_line_break = m_logAttrs[idx].is_line_break;
    type.is_mandatory_break = m_logAttrs[idx].is_mandatory_break;
    type.is_char_break = m_logAttrs[idx].is_char_break;
    type.is_white = m_logAttrs[idx].is_white;
    type.is_cursor_position = m_logAttrs[idx].is_cursor_position;
    type.is_word_start = m_logAttrs[idx].is_word_start;
    type.is_word_end = m_logAttrs[idx].is_word_end;
    type.is_sentence_boundary = m_logAttrs[idx].is_sentence_boundary;
    type.is_sentence_start = m_logAttrs[idx].is_sentence_start;
    type.is_sentence_end = m_logAttrs[idx].is_sentence_end;
    type.backspace_deletes_character = m_logAttrs[idx].backspace_deletes_character;
    type.is_expandable_space = m_logAttrs[idx].is_expandable_space;
    type.is_word_boundary = m_logAttrs[idx].is_word_boundary;
    type.break_inserts_hyphen = m_logAttrs[idx].break_inserts_hyphen;
    type.break_removes_preceding = m_logAttrs[idx].break_removes_preceding;
#endif

out:
    return type;
}

} // namespace WebKit

#endif // ENABLE(SCHEMA_LCMD)
