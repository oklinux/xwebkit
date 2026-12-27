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

#include "config.h"
#include "PlatformKeyboardEvent.h"
#include "WindowsKeyboardCodes.h"

#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

#include <wtf/ASCIICType.h>
#include <wtf/HexNumber.h>

#ifndef MAPKS_VSC_TO_KS_EX
#define MAPKS_VSC_TO_KS_EX 3
#endif

namespace WebCore {

static const unsigned short HIGH_BIT_MASK_SHORT = 0x8000;

static String keyIdentifierForWindowsKeyCode(unsigned short keyCode)
{
    switch (keyCode) {
        case SCANCODE_MENU:
            return "Alt";
        case SCANCODE_CONTROL:
            return "Control";
        case SCANCODE_LEFTSHIFT:
        case SCANCODE_RIGHTSHIFT:
            return "Shift";
        case SCANCODE_CAPSLOCK:
            return "CapsLock";
        case SCANCODE_LEFTWIN:
        case SCANCODE_RIGHTWIN:
            return "Win";
        case SCANCODE_BACKSPACE: //FIXME
            return "Clear";
        case SCANCODE_DOWN:
            return "Down";
        case SCANCODE_END:
            return "End";
        case SCANCODE_ENTER:
            return "Enter";
        case SCANCODE_COMMA:  // FIXME
            return "Execute";
        case SCANCODE_F1:
            return "F1";
        case SCANCODE_F2:
            return "F2";
        case SCANCODE_F3:
            return "F3";
        case SCANCODE_F4:
            return "F4";
        case SCANCODE_F5:
            return "F5";
        case SCANCODE_F6:
            return "F6";
        case SCANCODE_F7:
            return "F7";
        case SCANCODE_F8:
            return "F8";
        case SCANCODE_F9:
            return "F9";
        case SCANCODE_F10:
            return "F11";
        case SCANCODE_F12:
            return "F12";
        case SCANCODE_F13:
            return "F13";
        case SCANCODE_F14:
            return "F14";
        case SCANCODE_F15:
            return "F15";
        case SCANCODE_F16:
            return "F16";
        case SCANCODE_F17:
            return "F17";
        case SCANCODE_F18:
            return "F18";
        case SCANCODE_F19:
            return "F19";
        case SCANCODE_F20:
            return "F20";
        case SCANCODE_F21:
            return "F21";
        case SCANCODE_F22:
            return "F22";
        case SCANCODE_F23:
            return "F23";
        case SCANCODE_F24:
            return "F24";
        case SCANCODE_HELP:
            return "Help";
        case SCANCODE_HOME:
            return "Home";
        case SCANCODE_INSERT:
            return "Insert";
        case SCANCODE_LEFT:
            return "Left";
        case SCANCODE_PAGEDOWN:
            return "PageDown";
        case SCANCODE_PAGEUP:
            return "PageUp";
        case SCANCODE_PAUSE:
            return "Pause";
        case SCANCODE_PRINTSCREEN:
            return "PrintScreen";
        case SCANCODE_RIGHT:
            return "Right";
        case SCANCODE_SCROLLLOCK:
            return "Scroll";
        case SCANCODE_APOSTROPHE: //FIXME
            return "Select";
        case SCANCODE_UP:
            return "Up";
        case SCANCODE_REMOVE:
            return "U+007F"; // Standard says that DEL becomes U+007F.
        default:
            return makeString("U+", hex(toASCIIUpper(keyCode), 4));
    }
}

static bool isKeypadEvent(WPARAM wParam, LPARAM lParam, PlatformEvent::Type type)
{
    if (type != PlatformEvent::RawKeyDown && type != PlatformEvent::KeyUp)
        return false;

    switch (LOWORD(wParam)) {
        case SCANCODE_NUMLOCK:
        case SCANCODE_KEYPAD0:
        case SCANCODE_KEYPAD1:
        case SCANCODE_KEYPAD2:
        case SCANCODE_KEYPAD3:
        case SCANCODE_KEYPAD4:
        case SCANCODE_KEYPAD5:
        case SCANCODE_KEYPAD6:
        case SCANCODE_KEYPAD7:
        case SCANCODE_KEYPAD8:
        case SCANCODE_KEYPAD9:
        case SCANCODE_KEYPADMULTIPLY:
        case SCANCODE_KEYPADPLUS:
        case SCANCODE_KEYPADENTER:
        case SCANCODE_KEYPADMINUS:
        case SCANCODE_KEYPADPERIOD:
        case SCANCODE_KEYPADDIVIDE:
            return true;
        case SCANCODE_ENTER:
            return lParam & MASK_KS_SHIFTKEYS; //FIXME
        case SCANCODE_INSERT:
        case SCANCODE_DELETE:
        case SCANCODE_PAGEUP:
        case SCANCODE_PAGEDOWN:
        case SCANCODE_END:
        case SCANCODE_HOME:
        case SCANCODE_LEFT:
        case SCANCODE_UP:
        case SCANCODE_RIGHT:
        case SCANCODE_DOWN:
            return !(lParam & MASK_KS_SHIFTKEYS); //FIXME
        default:
            return false;
    }
}


static int windowsKeycodeWithLocation(WPARAM keycode, LPARAM keyData)
{
    return keycode;
}

static inline String singleCharacterString(UChar c)
{
    return String(&c, 1);
}

int PlatformKeyboardEvent::windowsKeyCodeForHbdKeyCode(WPARAM code)
{
    switch (code) {
    case SCANCODE_CANCEL:
        return 0x03; // (03) The Cancel key
    case SCANCODE_KEYPAD0:
        return VK_NUMPAD0; // (60) Numeric keypad 0 key
    case SCANCODE_KEYPAD1:
        return VK_NUMPAD1; // (61) Numeric keypad 1 key
    case SCANCODE_KEYPAD2:
        return VK_NUMPAD2; // (62) Numeric keypad 2 key
    case SCANCODE_KEYPAD3:
        return VK_NUMPAD3; // (63) Numeric keypad 3 key
    case SCANCODE_KEYPAD4:
        return VK_NUMPAD4; // (64) Numeric keypad 4 key
    case SCANCODE_KEYPAD5:
        return VK_NUMPAD5; // (65) Numeric keypad 5 key
    case SCANCODE_KEYPAD6:
        return VK_NUMPAD6; // (66) Numeric keypad 6 key
    case SCANCODE_KEYPAD7:
        return VK_NUMPAD7; // (67) Numeric keypad 7 key
    case SCANCODE_KEYPAD8:
        return VK_NUMPAD8; // (68) Numeric keypad 8 key
    case SCANCODE_KEYPAD9:
        return VK_NUMPAD9; // (69) Numeric keypad 9 key
    case SCANCODE_KEYPADMULTIPLY:
        return VK_MULTIPLY; // (6A) Multiply key
    case SCANCODE_KEYPADPLUS:
        return VK_ADD; // (6B) Add key
    case SCANCODE_KEYPADMINUS:
        return VK_SUBTRACT; // (6D) Subtract key
    case SCANCODE_KEYPADPERIOD:
        return VK_DECIMAL; // (6E) Decimal key
    case SCANCODE_KEYPADDIVIDE:
        return VK_DIVIDE; // (6F) Divide key

    case SCANCODE_PAGEUP:
        return VK_PRIOR; // (21) PAGE UP key
    case SCANCODE_PAGEDOWN:
        return VK_NEXT; // (22) PAGE DOWN key
    case SCANCODE_END:
        return VK_END; // (23) END key
    case SCANCODE_HOME:
        return VK_HOME; // (24) HOME key
    case SCANCODE_LEFT:
        return VK_LEFT; // (25) LEFT ARROW key
    case SCANCODE_UP:
        return VK_UP; // (26) UP ARROW key
    case SCANCODE_RIGHT:
        return VK_RIGHT; // (27) RIGHT ARROW key
    case SCANCODE_DOWN:
        return VK_DOWN; // (28) DOWN ARROW key

    case SCANCODE_BACKSPACE:
        return VK_BACK; // (08) BACKSPACE key
    case SCANCODE_TAB:
        return VK_TAB; // (09) TAB key
//    case SCANCODE_CLEAR:
//        return VK_CLEAR; // (0C) CLEAR key
    case SCANCODE_ENTER:
        return VK_RETURN; // (0D) Return key

        // VK_SHIFT (10) SHIFT key
        // VK_CONTROL (11) CTRL key

    case SCANCODE_MENU:
        return VK_APPS; // (5D) Applications key (Natural keyboard)

        // VK_MENU (12) ALT key

    case SCANCODE_PAUSE:
        return VK_PAUSE; // (13) PAUSE key
    case SCANCODE_CAPSLOCK:
        return VK_CAPITAL; // (14) CAPS LOCK key
//    case SCANCODE_Kana_Lock:
//    case SCANCODE_Kana_Shift:
//        return VK_KANA; // (15) Input Method Editor (IME) Kana mode
//    case SCANCODE_Hangul:
//        return VK_HANGUL; // VK_HANGUL (15) IME Hangul mode
        // VK_JUNJA (17) IME Junja mode
        // VK_FINAL (18) IME final mode
//    case SCANCODE_HANGUL_HANJA:
 //       return VK_HANJA; // (19) IME Hanja mode
//    case SCANCODE_KANJI:
 //       return VK_KANJI; // (19) IME Kanji mode
    case SCANCODE_ESCAPE:
        return VK_ESCAPE; // (1B) ESC key
        // VK_CONVERT (1C) IME convert
        // VK_NONCONVERT (1D) IME nonconvert
        // VK_ACCEPT (1E) IME accept
        // VK_MODECHANGE (1F) IME mode change request
    case SCANCODE_SPACE:
        return VK_SPACE; // (20) SPACEBAR
#if 0
    case SCANCODE_PAGEUP:
        return VK_PRIOR; // (21) PAGE UP key
    case SCANCODE_PAGEDOWN:
        return VK_NEXT; // (22) PAGE DOWN key
    case SCANCODE_END:
        return VK_END; // (23) END key
    case SCANCODE_HOME:
        return VK_HOME; // (24) HOME key
    case SCANCODE_LEFT:
        return VK_LEFT; // (25) LEFT ARROW key
    case SCANCODE_UP:
        return VK_UP; // (26) UP ARROW key
    case SCANCODE_RIGHT:
        return VK_RIGHT; // (27) RIGHT ARROW key
    case SCANCODE_DOWN:
        return VK_DOWN; // (28) DOWN ARROW key
#endif
    case SCANCODE_APOSTROPHE: //FIXME
        return VK_SELECT; // (29) SELECT key
    case SCANCODE_PRINT:
        return VK_SNAPSHOT; // (2C) PRINT SCREEN key
//    case SCANCODE_EXECUTE:
//        return VK_EXECUTE; // (2B) EXECUTE key
    case SCANCODE_INSERT:
        return VK_INSERT; // (2D) INS key
    case SCANCODE_DELETE:
        return VK_DELETE; // (2E) DEL key
    case SCANCODE_HELP:
        return VK_HELP; // (2F) HELP key
    case SCANCODE_0:
//    case SCANCODE_PARENRIGHT:
        return VK_0; //  (30) 0) key
    case SCANCODE_1:
//    case SCANCODE_EXCLAM:
        return VK_1; //  (31) 1 ! key
    case SCANCODE_2:
//    case SCANCODE_AT:
        return VK_2; //  (32) 2 & key
    case SCANCODE_3:
//    case SCANCODE_NUMBERSIGN:
        return VK_3; // case '3': case '#';
    case SCANCODE_4:
//    case SCANCODE_DOLLAR: //  (34) 4 key '$';
        return VK_4;
    case SCANCODE_5:
//    case SCANCODE_PERCENT:
        return VK_5; //  (35) 5 key  '%'
    case SCANCODE_6:
//    case SCANCODE_asciicircum:
        return VK_6; //  (36) 6 key  '^'
    case SCANCODE_7:
 //   case SCANCODE_ampersand:
        return VK_7; //  (37) 7 key  case '&'
    case SCANCODE_8:
//    case SCANCODE_asterisk:
        return VK_8; //  (38) 8 key  '*'
    case SCANCODE_9:
//    case SCANCODE_KPLEFTPAREN:
        return VK_9; //  (39) 9 key '('
    case SCANCODE_A:
        return VK_A; //  (41) A key case 'a': case 'A': return 0x41;
    case SCANCODE_B:
        return VK_B; //  (42) B key case 'b': case 'B': return 0x42;
    case SCANCODE_C:
        return VK_C; //  (43) C key case 'c': case 'C': return 0x43;
    case SCANCODE_D:
        return VK_D; //  (44) D key case 'd': case 'D': return 0x44;
    case SCANCODE_E:
        return VK_E; //  (45) E key case 'e': case 'E': return 0x45;
    case SCANCODE_F:
        return VK_F; //  (46) F key case 'f': case 'F': return 0x46;
    case SCANCODE_G:
        return VK_G; //  (47) G key case 'g': case 'G': return 0x47;
    case SCANCODE_H:
        return VK_H; //  (48) H key case 'h': case 'H': return 0x48;
    case SCANCODE_I:
        return VK_I; //  (49) I key case 'i': case 'I': return 0x49;
    case SCANCODE_J:
        return VK_J; //  (4A) J key case 'j': case 'J': return 0x4A;
    case SCANCODE_K:
        return VK_K; //  (4B) K key case 'k': case 'K': return 0x4B;
    case SCANCODE_L:
        return VK_L; //  (4C) L key case 'l': case 'L': return 0x4C;
    case SCANCODE_M:
        return VK_M; //  (4D) M key case 'm': case 'M': return 0x4D;
    case SCANCODE_N:
        return VK_N; //  (4E) N key case 'n': case 'N': return 0x4E;
    case SCANCODE_O:
        return VK_O; //  (4F) O key case 'o': case 'O': return 0x4F;
    case SCANCODE_P:
        return VK_P; //  (50) P key case 'p': case 'P': return 0x50;
    case SCANCODE_Q:
        return VK_Q; //  (51) Q key case 'q': case 'Q': return 0x51;
    case SCANCODE_R:
        return VK_R; //  (52) R key case 'r': case 'R': return 0x52;
    case SCANCODE_S:
        return VK_S; //  (53) S key case 's': case 'S': return 0x53;
    case SCANCODE_T:
        return VK_T; //  (54) T key case 't': case 'T': return 0x54;
    case SCANCODE_U:
        return VK_U; //  (55) U key case 'u': case 'U': return 0x55;
    case SCANCODE_V:
        return VK_V; //  (56) V key case 'v': case 'V': return 0x56;
    case SCANCODE_W:
        return VK_W; //  (57) W key case 'w': case 'W': return 0x57;
    case SCANCODE_X:
        return VK_X; //  (58) X key case 'x': case 'X': return 0x58;
    case SCANCODE_Y:
        return VK_Y; //  (59) Y key case 'y': case 'Y': return 0x59;
    case SCANCODE_Z:
        return VK_Z; //  (5A) Z key case 'z': case 'Z': return 0x5A;
    case SCANCODE_LEFTWIN:
        return VK_LWIN; // (5B) Left Windows key (Microsoft Natural keyboard)
    case SCANCODE_RIGHTWIN:
        return VK_RWIN; // (5C) Right Windows key (Natural keyboard)
    case SCANCODE_SLEEP:
        return VK_SLEEP; // (5F) Computer Sleep key
        // VK_SEPARATOR (6C) Separator key
        // VK_SUBTRACT (6D) Subtract key
        // VK_DECIMAL (6E) Decimal key
        // VK_DIVIDE (6F) Divide key
        // handled by key code above

    case SCANCODE_NUMLOCK:
        return VK_NUMLOCK; // (90) NUM LOCK key

    case SCANCODE_SCROLLLOCK:
        return VK_SCROLL; // (91) SCROLL LOCK key

    case SCANCODE_LEFTSHIFT:
        return VK_LSHIFT; // (A0) Left SHIFT key
    case SCANCODE_RIGHTSHIFT:
        return VK_RSHIFT; // (A1) Right SHIFT key
    case SCANCODE_LEFTCONTROL:
        return VK_LCONTROL; // (A2) Left CONTROL key
    case SCANCODE_RIGHTCONTROL:
        return VK_RCONTROL; // (A3) Right CONTROL key
    case SCANCODE_LEFTALT:
        return VK_LMENU; // (A4) Left MENU key
    case SCANCODE_RIGHTALT:
        return VK_RMENU; // (A5) Right MENU key

#if 0
    case SCANCODE_BACKSPACE:
        return VK_BROWSER_BACK; // VK_BROWSER_BACK (A6) Windows 2000/XP: Browser Back key
#endif
    case SCANCODE_FORWARD:
        return VK_BROWSER_FORWARD; // (A7) Windows 2000/XP: Browser Forward key
    case SCANCODE_REFRESH:
        return VK_BROWSER_REFRESH; // (A8) Windows 2000/XP: Browser Refresh key
    case SCANCODE_STOP:
        return VK_BROWSER_STOP; // (A9) Windows 2000/XP: Browser Stop key
    case SCANCODE_SEARCH:
        return VK_BROWSER_SEARCH; // (AA) Windows 2000/XP: Browser Search key
//    case SCANCODE_FAVORITES:
//        return VK_BROWSER_FAVORITES; // (AB) Windows 2000/XP: Browser Favorites key
    case SCANCODE_HOMEPAGE:
        return VK_BROWSER_HOME; // (AC) Windows 2000/XP: Browser Start and Home key
    case SCANCODE_MUTE:
        return VK_VOLUME_MUTE; // (AD) Windows 2000/XP: Volume Mute key
    case SCANCODE_VOLUMEDOWN:
        return VK_VOLUME_DOWN; // (AE) Windows 2000/XP: Volume Down key
    case SCANCODE_VOLUMEUP:
        return VK_VOLUME_UP; // (AF) Windows 2000/XP: Volume Up key
    case SCANCODE_NEXTSONG:
        return VK_MEDIA_NEXT_TRACK; // (B0) Windows 2000/XP: Next Track key
    case SCANCODE_PREVIOUSSONG:
        return VK_MEDIA_PREV_TRACK; // (B1) Windows 2000/XP: Previous Track key
    case SCANCODE_STOPCD:
        return VK_MEDIA_STOP; // (B2) Windows 2000/XP: Stop Media key
        // VK_MEDIA_PLAY_PAUSE (B3) Windows 2000/XP: Play/Pause Media key
        // VK_LAUNCH_MAIL (B4) Windows 2000/XP: Start Mail key
    case SCANCODE_MEDIA:
        return VK_MEDIA_LAUNCH_MEDIA_SELECT; // (B5) Windows 2000/XP: Select Media key
        // VK_LAUNCH_APP1 (B6) Windows 2000/XP: Start Application 1 key
        // VK_LAUNCH_APP2 (B7) Windows 2000/XP: Start Application 2 key

        // VK_OEM_1 (BA) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the ';:' key
    case SCANCODE_SEMICOLON:
        return VK_OEM_1; // case ';': case ':': return 0xBA;
        // VK_OEM_PLUS (BB) Windows 2000/XP: For any country/region, the '+' key
//    case SCANCODE_PLUS:
    case SCANCODE_EQUAL:
        return VK_OEM_PLUS; // case '=': case '+': return 0xBB;
        // VK_OEM_COMMA (BC) Windows 2000/XP: For any country/region, the ',' key
    case SCANCODE_COMMA:
    case SCANCODE_LESS:
        return VK_OEM_COMMA; // case ',': case '<': return 0xBC;
        // VK_OEM_MINUS (BD) Windows 2000/XP: For any country/region, the '-' key
    case SCANCODE_MINUS:
//    case SCANCODE_UNDERSCORE:
        return VK_OEM_MINUS; // case '-': case '_': return 0xBD;
        // VK_OEM_PERIOD (BE) Windows 2000/XP: For any country/region, the '.' key
    case SCANCODE_PERIOD:
//    case SCANCODE_GREATER:
        return VK_OEM_PERIOD; // case '.': case '>': return 0xBE;
        // VK_OEM_2 (BF) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the '/?' key
    case SCANCODE_SLASH:
    case SCANCODE_QUESTION:
        return VK_OEM_2; // case '/': case '?': return 0xBF;
        // VK_OEM_3 (C0) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the '`~' key
//    case SCANCODE_ASCIITILDE:
//    case SCANCODE_QUOTELEFT:
//        return VK_OEM_3; // case '`': case '~': return 0xC0;
        // VK_OEM_4 (DB) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the '[{' key
    case SCANCODE_BRACKET_LEFT:
//    case SCANCODE_BRACE_LEFT:
        return VK_OEM_4; // case '[': case '{': return 0xDB;
        // VK_OEM_5 (DC) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the '\|' key
    case SCANCODE_BACKSLASH:
//    case SCANCODE_BAR:
        return VK_OEM_5; // case '\\': case '|': return 0xDC;
        // VK_OEM_6 (DD) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the ']}' key
    case SCANCODE_BRACKET_RIGHT:
//    case SCANCODE_BRACE_RIGHT:
        return VK_OEM_6; // case ']': case '}': return 0xDD;
        // VK_OEM_7 (DE) Used for miscellaneous characters; it can vary by keyboard. Windows 2000/XP: For the US standard keyboard, the 'single-quote/double-quote' key
//    case SCANCODE_QUOTERIGHT:
//    case SCANCODE_QUOTEDBL:
//        return VK_OEM_7; // case '\'': case '"': return 0xDE;
        // VK_OEM_8 (DF) Used for miscellaneous characters; it can vary by keyboard.
        // VK_OEM_102 (E2) Windows 2000/XP: Either the angle bracket key or the backslash key on the RT 102-key keyboard
    case SCANCODE_REWIND:
        return 0xE3; // (E3) Android/GoogleTV: Rewind media key (Windows: VK_ICO_HELP Help key on 1984 Olivetti M24 deluxe keyboard)
//    case SCANCODE_FORWARD:
//        return 0xE4; // (E4) Android/GoogleTV: Fast forward media key  (Windows: VK_ICO_00 '00' key on 1984 Olivetti M24 deluxe keyboard)
        // VK_PROCESSKEY (E5) Windows 95/98/Me, Windows NT 4.0, Windows 2000/XP: IME PROCESS key
        // VK_PACKET (E7) Windows 2000/XP: Used to pass Unicode characters as if they were keystrokes. The VK_PACKET key is the low word of a 32-bit Virtual Key value used for non-keyboard input methods. For more information, see Remark in KEYBDINPUT,SendInput, WM_KEYDOWN, and WM_KEYUP
        // VK_ATTN (F6) Attn key
        // VK_CRSEL (F7) CrSel key
        // VK_EXSEL (F8) ExSel key
        // VK_EREOF (F9) Erase EOF key
    case SCANCODE_PLAY:
        return VK_PLAY; // VK_PLAY (FA) Play key
        // VK_ZOOM (FB) Zoom key
        // VK_NONAME (FC) Reserved for future use
        // VK_PA1 (FD) PA1 key
        // VK_OEM_CLEAR (FE) Clear key
    case SCANCODE_F1:
        return VK_F1;
    case SCANCODE_F2:
        return VK_F2;
    case SCANCODE_F3:
        return VK_F3;
    case SCANCODE_F4:
        return VK_F4;
    case SCANCODE_F5:
        return VK_F5;
    case SCANCODE_F6:
        return VK_F6;
    case SCANCODE_F7:
        return VK_F7;
    case SCANCODE_F8:
        return VK_F8;
    case SCANCODE_F9:
        return VK_F9;
    case SCANCODE_F10:
        return VK_F10;
    case SCANCODE_F11:
        return VK_F11;
    case SCANCODE_F12:
        return VK_F12;
    case SCANCODE_F13:
        return VK_F13;
    case SCANCODE_F14:
        return VK_F14;
    case SCANCODE_F15:
        return VK_F15;
    case SCANCODE_F16:
        return VK_F16;
    case SCANCODE_F17:
        return VK_F17;
    case SCANCODE_F18:
        return VK_F18;
    case SCANCODE_F19:
        return VK_F19;
    case SCANCODE_F20:
        return VK_F20;
    case SCANCODE_F21:
        return VK_F21;
    case SCANCODE_F22:
        return VK_F22;
    case SCANCODE_F23:
        return VK_F23;
    case SCANCODE_F24:
        return VK_F24;
//    case SCANCODE_VOIDSYMBOL:
//       return VK_PROCESSKEY;

#if 0
    // TV keycodes from DASE / OCAP / CE-HTML standards.
    case SCANCODE_RED:
        return 0x193; // General purpose color-coded media function key, as index 0 (red)
    case SCANCODE_GREEN:
        return 0x194; // General purpose color-coded media function key, as index 1 (green)
    case SCANCODE_YELLOW:
        return 0x195; // General purpose color-coded media function key, as index 2 (yellow)
    case SCANCODE_BLUE:
        return 0x196; // General purpose color-coded media function key, as index 3 (blue)
    case SCANCODE_POWER:
        return 0x199; // Toggle power state
    case SCANCODE_RECORD:
        return 0x1A0; // Initiate or resume recording of currently selected media
    case SCANCODE_DISPLAY_OFF:
        return 0x1BC; // Swap video sources
    case SCANCODE_SUBTITLE:
        return 0x1CC; // Toggle display of subtitles, if available
    case SCANCODE_VIDEO:
        return 0x26F; // Access on-demand content or programs
#endif
    default:
        return 0;
    }

}

PlatformKeyboardEvent::PlatformKeyboardEvent(HWND, WPARAM code, LPARAM keyData, Type type, bool systemKey)
    : PlatformEvent(type, code & KS_SHIFT, code & KS_CTRL, code & KS_ALT, false, WallTime::fromRawSeconds(::GetTickCount() * 0.001))
    , m_text((type == PlatformEvent::Char) ? singleCharacterString(code) : String())
    , m_unmodifiedText((type == PlatformEvent::Char) ? singleCharacterString(code) : String())
    , m_keyIdentifier((type == PlatformEvent::Char) ? String() : keyIdentifierForWindowsKeyCode(code))
    , m_windowsVirtualKeyCode((type == RawKeyDown || type == KeyUp) ? windowsKeyCodeForHbdKeyCode(code) : 0)
    , m_autoRepeat(keyData & KS_REPEATED)
    , m_isKeypad(isKeypadEvent(code, keyData, type))
    , m_isSystemKey(systemKey)
{
}

void PlatformKeyboardEvent::disambiguateKeyDownEvent(Type, bool)
{
    // No KeyDown events on Windows to disambiguate.
    ASSERT_NOT_REACHED();
}

bool PlatformKeyboardEvent::currentCapsLockState()
{
#if 0 // FIXME: crash webProcess
     return GetShiftKeyStatus() & KS_CAPSLOCK;
#endif
     return false;
}

void PlatformKeyboardEvent::getCurrentModifierState(bool& shiftKey, bool& ctrlKey, bool& altKey, bool& metaKey)
{
#if 0 // FIXME: crash webProcess
    DWORD status = GetShiftKeyStatus();
    shiftKey = status & KS_SHIFT;
    ctrlKey = status & KS_CTRL;
    altKey = status & KS_ALT;
    metaKey = false;
#endif
    shiftKey = false;
    ctrlKey = false;
    altKey = false;
    metaKey = false;
}

}
