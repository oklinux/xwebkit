/* 
 * Copyright (C) 2021 Beijing FMSoft Technologies Co., Ltd.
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
#include "ScrollGestureController.h"

#include <WebCore/Scrollbar.h>
#if PLATFORM(HBD)
extern "C" BOOL GetCursorPos(POINT*);
#endif

namespace WebKit {

static constexpr uint32_t scrollCaptureThreshold { 200 };
static constexpr uint32_t axisLockMovementThreshold { 8 };
static constexpr uint32_t axisLockActivationThreshold { 15 };
static constexpr uint32_t axisLockReleaseThreshold { 30 };
static constexpr double timeThreshold { 300 }; //ms
static constexpr double offsetThreshold { 100 };  //px
static constexpr float baseDeceleration = { 0.00003 };
static constexpr float maxFactor { 3000.0 };
static constexpr float minFactor { 1.0 };
static constexpr float scrollFactor { 50.0 };

static inline POINT point(LPARAM lParam)
{
    POINT point = { LOSWORD(lParam), HISWORD(lParam) };
    return point;
}

//static uint32_t get

ScrollGestureController::EventVariant ScrollGestureController::handleEvent(const NativeWebTouchEvent& event)
{
    const MSG* msg = event.nativeEvent();
    LPARAM pos = msg->lParam;
    POINT position = point(pos);

    POINT cur;
    GetCursorPos(&cur);
    ScreenToClient(m_hwnd, &cur.x, &cur.y);

    if (position.x != cur.x || position.y != cur.y) {
        pos = MAKELONG(cur.x, cur.y);
        position = cur;
    }


    switch (msg->message) {
    case MSG_LBUTTONDOWN:
    {
        // Start of the touch interaction, first possible event is a mouse click.
        m_gesturedEvent = GesturedEvent::Click;
        MonotonicTime now = MonotonicTime::now();
        m_animation = { now, position.x, position.y, pos };
        m_start = { now, position.x, position.y };
        m_offset = { position.x, position.y };
        m_down = *msg;
        if (!m_historicalVelocityData) {
            m_historicalVelocityData = makeUnique<WebCore::HistoricalVelocityData>();
        }
        else {
            m_historicalVelocityData->clear();
        }
        break;
    }

    case MSG_MOUSEMOVE:
    {
        switch (m_gesturedEvent) {
        case GesturedEvent::None:
            break;
        case GesturedEvent::Click:
        {
            // If currently only gesturing a click, determine if the touch has progressed
            // so far that it should become a scrolling gesture.
            int32_t deltaX = position.x - m_start.x;
            int32_t deltaY = position.y - m_start.y;
            Seconds deltaTime = MonotonicTime::now() - m_start.time;

            int pixelsPerLineStep = WebCore::Scrollbar::pixelsPerLineStep();
            bool overThreshold = std::abs(deltaX) >= pixelsPerLineStep
                || std::abs(deltaY) >= pixelsPerLineStep
                || deltaTime.milliseconds() >= scrollCaptureThreshold;
            if (!overThreshold)
                break;

            // Over threshold, bump the gestured event and directly fall through to handling it.
            m_gesturedEvent = GesturedEvent::Axis;
            FALLTHROUGH;
        }
        case GesturedEvent::Axis:
        {
            AxisEvent generatedEvent;
            generatedEvent.event.hwnd = msg->hwnd;
            generatedEvent.event.message = 0;
            generatedEvent.event.wParam = msg->wParam;
            generatedEvent.event.lParam = pos;

            int x = -(m_offset.x - position.x);
            int y = -(m_offset.y - position.y);

            MonotonicTime c = MonotonicTime::now();
            if ((c - m_animation.startTime).milliseconds() > timeThreshold)
            {
                m_animation.startX = position.x;
                m_animation.startY = position.y;
                m_animation.startTime = c;
               // m_animation.position = pos;
            }

            generatedEvent.event.wParam = MAKELONG(x, y);
            generatedEvent.event.lParam = m_animation.position;
            m_offset.x = position.x;
            m_offset.y = position.y;
            m_velocity = m_historicalVelocityData->velocityForNewData(WebCore::FloatPoint(position.x, position.y), 1.0f, MonotonicTime::now());
            return generatedEvent;
        }
        }
        break;
    }

    case MSG_LBUTTONUP:
    {
        switch (m_gesturedEvent) {
        case GesturedEvent::None:
            break;
        case GesturedEvent::Click:
        {
            m_gesturedEvent = GesturedEvent::None;

            ClickEvent generatedEvent;
            generatedEvent.downEvent = m_down;
            generatedEvent.upEvent = *msg;
            return generatedEvent;
        }

        case GesturedEvent::Axis:
        {
            m_gesturedEvent = GesturedEvent::None;

            MonotonicTime now = MonotonicTime::now();
            float diffTime = (now - m_animation.startTime).milliseconds();
            float diffOffsetX = position.x - m_animation.startX;
            float diffOffsetY = position.y - m_animation.startY;

            int x = -(m_offset.x - position.x);
            int y = -(m_offset.y - position.y);

            if (diffTime > timeThreshold ||
                    (fabs(diffOffsetX) < offsetThreshold &&
                     fabs(diffOffsetY) < offsetThreshold)) {
                AxisEvent generatedEvent;
                generatedEvent.event.hwnd = msg->hwnd;
                generatedEvent.event.message = 0;
                generatedEvent.event.wParam = MAKELONG(x, y);
                generatedEvent.event.lParam = m_animation.position;
                m_offset.x = m_offset.y = 0;
                return generatedEvent;
            }

            m_velocity = m_historicalVelocityData->velocityForNewData(WebCore::FloatPoint(position.x, position.y), 1.0f, MonotonicTime::now());

            AutoEvent generatedEvent;
            generatedEvent.position = m_animation.position;

            float factor = scrollFactor;
            factor = factor <= 0.0 ? minFactor : (factor > maxFactor ? maxFactor : factor);
            float deceleration = baseDeceleration * factor;

#if 0
            float speed_x = fabs(m_velocity.horizontalVelocity / 1000);
            float speed_y = fabs(m_velocity.verticalVelocity / 1000);
#else
            float speed_x = 2 * fabs(diffOffsetX) / diffTime;
            float speed_y = 2 * fabs(diffOffsetY) / diffTime;
#endif

            generatedEvent.direction_x = diffOffsetX > 0 ? WebCore::ScrollLeft : WebCore::ScrollRight;
            generatedEvent.offset_x = (speed_x > 1 ?  speed_x / deceleration : std::pow(speed_x, 2) / deceleration);

            generatedEvent.direction_y = diffOffsetY > 0 ? WebCore::ScrollUp : WebCore::ScrollDown;
            generatedEvent.offset_y = (speed_y > 1 ?  speed_y / deceleration : std::pow(speed_y, 2) / deceleration);

            return generatedEvent;
        }
        }
        break;
    }
    default:
        break;
    }

    return NoEvent { };
}

} // namespace WebKit
