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
#include "WebEventFactory.h"

#include <WebCore/PlatformKeyboardEvent.h>
#include <WebCore/Scrollbar.h>
#include <WebCore/WindowsKeyboardCodes.h>
#include <wtf/ASCIICType.h>
#include <wtf/HexNumber.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

namespace WebKit {

using namespace WebCore;

static inline POINT point(LPARAM lParam)
{
    POINT point = { LOSWORD(lParam), HISWORD(lParam) };
    return point;
}

static inline int clickCount(WebEvent::Type type, WebMouseEvent::Button button, const POINT& position, double timeStampSeconds)
{
    static int gLastClickCount;
    static double gLastClickTime;
    static POINT lastClickPosition;
    static WebMouseEvent::Button lastClickButton = WebMouseEvent::LeftButton;

    //FIXME: 300ms read etc file
    bool cancelPreviousClick = (
            (position.x != lastClickPosition.x || position.y != lastClickPosition.y)
            || ((timeStampSeconds - gLastClickTime) * 1000.0 > 300));

    if (type == WebEvent::MouseDown) {
        if (!cancelPreviousClick && (button == lastClickButton))
            ++gLastClickCount;
        else {
            gLastClickCount = 1;
            lastClickPosition = position;
        }
        gLastClickTime = timeStampSeconds;
        lastClickButton = button;
    } else if (type == WebEvent::MouseMove) {
        if (cancelPreviousClick) {
            gLastClickCount = 0;
            lastClickPosition.x = 0;
            lastClickPosition.y = 0;
            gLastClickTime = 0;
        }
    }

    return gLastClickCount;
}

static inline bool IsKeyInDownState(int vk)
{
    return GetShiftKeyStatus() & vk;
}

static inline OptionSet<WebEvent::Modifier> modifiersForEvent(WPARAM wparam)
{
    OptionSet<WebEvent::Modifier> modifiers;
    if (wparam & KS_CTRL)
        modifiers.add(WebEvent::Modifier::ControlKey);
    if (wparam & KS_SHIFT)
        modifiers.add(WebEvent::Modifier::ShiftKey);
    if (wparam & KS_ALT)
        modifiers.add(WebEvent::Modifier::AltKey);
    return modifiers;
}

static inline OptionSet<WebEvent::Modifier> modifiersForCurrentKeyState()
{
    OptionSet<WebEvent::Modifier> modifiers;
    if (IsKeyInDownState(KS_CTRL))
        modifiers.add(WebEvent::Modifier::ControlKey);
    if (IsKeyInDownState(KS_SHIFT))
        modifiers.add(WebEvent::Modifier::ShiftKey);
    if (IsKeyInDownState(KS_ALT))
        modifiers.add(WebEvent::Modifier::AltKey);
    return modifiers;
}

static inline WebEvent::Type keyboardEventTypeForEvent(UINT message)
{
    switch (message) {
    case MSG_SYSKEYDOWN:
    case MSG_KEYDOWN:
        return WebEvent::RawKeyDown;
        break;
    case MSG_SYSKEYUP:
    case MSG_KEYUP:
        return WebEvent::KeyUp;
        break;
    case MSG_SYSCHAR:
    case MSG_CHAR:
        return WebEvent::Char;
        break;
    default:
        ASSERT_NOT_REACHED();
        return WebEvent::Char;
    }
}

static inline bool isSystemKeyEvent(UINT message)
{
    switch (message) {
    case MSG_SYSKEYDOWN:
    case MSG_SYSKEYUP:
    case MSG_SYSCHAR:
        return true;
    default:
        return false;
    }
}

static bool isKeypadEvent(WPARAM wParam, LPARAM lParam, WebEvent::Type type)
{
    if (type != WebEvent::RawKeyDown && type != WebEvent::KeyUp)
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

static bool input_char (WPARAM wParam, char* buf, int* size)
{
    if (wParam == 127) // BS
        wParam = '\b';

    buf [0] = FIRSTBYTE (wParam);
    buf [1] = SECONDBYTE (wParam);
    buf [2] = THIRDBYTE (wParam);
    buf [3] = FOURTHBYTE (wParam);

    if (buf [3]) {
        *size = 4;
    }
    else if (buf [2]) {
        *size = 3;
    }
    else if (buf [1]) {
        *size = 2;
    }
    else {
        *size = 1;

        if (buf[0] < 0x20 && buf[0] != '\b' && buf[0] != '\r') { //>
            return false;
        }
    }
    return true;
}

static String textFromEvent(WPARAM wparam, WebEvent::Type type)
{
    if (type != WebEvent::Char)
        return String();

    char charBuffer [4] = {0};
    int chars;
    bool sawError;

    if (!input_char(wparam, charBuffer, &chars))
        return String();

    return String::fromUTF8(charBuffer, chars);
}

static String unmodifiedTextFromEvent(WPARAM wparam, WebEvent::Type type)
{
    if (type != WebEvent::Char)
        return String();

    char charBuffer [3] = {0};
    int chars;
    bool sawError;

    //FixMe:
    if (!input_char(wparam, charBuffer, &chars))
        return String();

    return String::fromUTF8(charBuffer, chars);
}

static String keyIdentifierFromEvent(WPARAM wparam, WebEvent::Type type)
{
    if (type == WebEvent::Char)
        return String();

    unsigned short keyCode = LOWORD(wparam);
    switch (keyCode) {
    case SCANCODE_MENU:
        return String("Alt");
    case SCANCODE_CONTROL:
        return String("Control");
    case SCANCODE_LEFTSHIFT:
    case SCANCODE_RIGHTSHIFT:
        return String("Shift");
    case SCANCODE_CAPSLOCK:
        return String("CapsLock");
    case SCANCODE_LEFTWIN:
    case SCANCODE_RIGHTWIN:
        return String("Win");
    case SCANCODE_BACKSPACE: //FIXME
        return String("Clear");
    case SCANCODE_DOWN:
        return String("Down");
    case SCANCODE_END:
        return String("End");
    case SCANCODE_ENTER:
        return String("Enter");
    case SCANCODE_COMMA:  // FIXME
        return String("Execute");
    case SCANCODE_F1:
        return String("F1");
    case SCANCODE_F2:
        return String("F2");
    case SCANCODE_F3:
        return String("F3");
    case SCANCODE_F4:
        return String("F4");
    case SCANCODE_F5:
        return String("F5");
    case SCANCODE_F6:
        return String("F6");
    case SCANCODE_F7:
        return String("F7");
    case SCANCODE_F8:
        return String("F8");
    case SCANCODE_F9:
        return String("F9");
    case SCANCODE_F10:
        return String("F11");
    case SCANCODE_F12:
        return String("F12");
    case SCANCODE_F13:
        return String("F13");
    case SCANCODE_F14:
        return String("F14");
    case SCANCODE_F15:
        return String("F15");
    case SCANCODE_F16:
        return String("F16");
    case SCANCODE_F17:
        return String("F17");
    case SCANCODE_F18:
        return String("F18");
    case SCANCODE_F19:
        return String("F19");
    case SCANCODE_F20:
        return String("F20");
    case SCANCODE_F21:
        return String("F21");
    case SCANCODE_F22:
        return String("F22");
    case SCANCODE_F23:
        return String("F23");
    case SCANCODE_F24:
        return String("F24");
    case SCANCODE_HELP:
        return String("Help");
    case SCANCODE_HOME:
        return String("Home");
    case SCANCODE_INSERT:
        return String("Insert");
    case SCANCODE_LEFT:
        return String("Left");
    case SCANCODE_PAGEDOWN:
        return String("PageDown");
    case SCANCODE_PAGEUP:
        return String("PageUp");
    case SCANCODE_PAUSE:
        return String("Pause");
    case SCANCODE_PRINTSCREEN:
        return String("PrintScreen");
    case SCANCODE_RIGHT:
        return String("Right");
    case SCANCODE_SCROLLLOCK:
        return String("Scroll");
    case SCANCODE_APOSTROPHE: //FIXME
        return String("Select");
    case SCANCODE_UP:
        return String("Up");
    case SCANCODE_REMOVE:
        return String("U+007F"); // Standard says that DEL becomes U+007F.
    default:
        return makeString("U+", hex(toASCIIUpper(keyCode), 4));
    }
}

WebMouseEvent WebEventFactory::createWebMouseEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, float deviceScaleFactor)
{
    WebCore::IntPoint position(point(lParam));
    position.scale(1 / deviceScaleFactor);

    WebCore::IntPoint globalPosition(position.x(), position.y());

    WebEvent::Type type;
    WebMouseEvent::Button button = WebMouseEvent::NoButton;
    switch (message) {
    case MSG_MOUSEMOVE:
        type = WebEvent::MouseMove;
        if (wParam & KS_LEFTBUTTON)
            button = WebMouseEvent::LeftButton;
        else if (wParam & KS_RIGHTBUTTON)
            button = WebMouseEvent::MiddleButton;
        else if (wParam & KS_MIDDLEBUTTON)
            button = WebMouseEvent::RightButton;
        break;
    case MSG_LBUTTONDOWN:
        type = WebEvent::MouseDown;
        button = WebMouseEvent::LeftButton;
        break;
    case MSG_LBUTTONUP:
        type = WebEvent::MouseUp;
        button = WebMouseEvent::LeftButton;
        break;
    default:
        ASSERT_NOT_REACHED();
        type = WebEvent::KeyDown;
    }

    double timestamp = ::GetTickCount() * 0.01;

    int clickCount = WebKit::clickCount(type, button, position, timestamp);
    auto modifiers = modifiersForEvent(wParam);

    return WebMouseEvent(type, button, 0, position, globalPosition, 0, 0, 0, clickCount, modifiers, WallTime::now());
}

WebWheelEvent WebEventFactory::createWebWheelEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, float deviceScaleFactor)
{
    WebCore::IntPoint position(point(lParam));
    position.scale(1 / deviceScaleFactor);

    WebCore::IntPoint globalPosition(position.x(), position.y());
    WebCore::IntPoint depoint(point(wParam));
    depoint.scale(1 / deviceScaleFactor);

    WebWheelEvent::Granularity granularity = WebWheelEvent::ScrollByPixelWheelEvent;

    auto modifiers = modifiersForEvent(wParam);

    WebCore::FloatSize wheelTicks = WebCore::FloatSize(depoint.x(), depoint.y());
    WebCore::FloatSize delta = wheelTicks;

    return WebWheelEvent(WebEvent::Wheel, position, globalPosition, delta, wheelTicks, granularity, modifiers, WallTime::now());
}

WebKeyboardEvent WebEventFactory::createWebKeyboardEvent(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    WebEvent::Type type = keyboardEventTypeForEvent(message);
    String text = textFromEvent(wparam, type);
    String unmodifiedText = unmodifiedTextFromEvent(wparam, type);
    String keyIdentifier = keyIdentifierFromEvent(wparam, type);
    int windowsVirtualKeyCode = (type == WebEvent::RawKeyDown || type == WebEvent::KeyUp) ? PlatformKeyboardEvent::windowsKeyCodeForHbdKeyCode(wparam) : 0;
    int nativeVirtualKeyCode = static_cast<int>(wparam);
    int macCharCode = 0;
    bool autoRepeat = lparam & KS_REPEATED;
    bool isKeypad = isKeypadEvent(wparam, lparam, type);
    bool isSystemKey = isSystemKeyEvent(message);
    auto modifiers = modifiersForCurrentKeyState();

    // FIXME : xue
    String key = keyIdentifier;
    String code = keyIdentifier;

    return WebKeyboardEvent(type, text, unmodifiedText, key, code, keyIdentifier, windowsVirtualKeyCode, nativeVirtualKeyCode, macCharCode, autoRepeat, isKeypad, isSystemKey, modifiers, WallTime::now());
}

#if ENABLE(TOUCH_EVENTS)
WebTouchEvent WebEventFactory::createWebTouchEvent(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, float deviceScaleFactor)
{
    static int id = 0;
    WebCore::IntPoint position(point(lParam));
    position.scale(1 / deviceScaleFactor);

    WebCore::IntPoint globalPosition(position.x(), position.y());
    WebCore::IntPoint pointCoordinates(position.x(), position.y());

    WebKit::WebPlatformTouchPoint::TouchPointState pointState;
    WebEvent::Type type;

    switch (message) {
    case MSG_MOUSEMOVE:
        if (wParam & KS_LEFTBUTTON)
        {
            type = WebEvent::TouchMove;
            pointState = WebKit::WebPlatformTouchPoint::TouchPointState::TouchMoved;
        }
        break;

    case MSG_LBUTTONDOWN:
        type = WebEvent::TouchStart;
        pointState = WebKit::WebPlatformTouchPoint::TouchPointState::TouchPressed;
        id = ::GetTickCount();
        break;

    case MSG_LBUTTONUP:
        type = WebEvent::TouchEnd;
        pointState = WebKit::WebPlatformTouchPoint::TouchPointState::TouchReleased;
        break;

    default:
        ASSERT_NOT_REACHED();
    }

    Vector<WebKit::WebPlatformTouchPoint> touchPoints;
    touchPoints.reserveCapacity(1);

    touchPoints.uncheckedAppend(
            WebKit::WebPlatformTouchPoint(id, pointState,
                pointCoordinates, pointCoordinates));

    auto modifiers = modifiersForEvent(wParam);
    return WebTouchEvent(type, WTFMove(touchPoints), modifiers, WallTime::now());
}
#endif // ENABLE(TOUCH_EVENTS)

} // namespace WebKit
