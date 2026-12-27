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
#include "Cursor.h"

#include "SharedBuffer.h"
#include "Image.h"
#include "IntPoint.h"
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

namespace WebCore {

//static RefPtr<HCURSOR> createNamedCursor(int csrid)
static HCURSOR createNamedCursor(int csrid)
{
    return GetSystemCursor(csrid);
}


static HCURSOR createCustomCursor(Image* image, const IntPoint& hotSpot)
{
#ifdef _MGSCHEMA_COMPOSITING
    return LoadCursorFromPNGMem((void *)(image->data()->data()), (size_t)(image->width() * image->height() * 4), hotSpot.x(), hotSpot.y());
#else
    return createNamedCursor(IDC_ARROW);
#endif
}

void Cursor::ensurePlatformCursor() const
{
    if (m_platformCursor)
        return;

    switch (m_type) {
    case Cursor::Pointer:
        m_platformCursor = createNamedCursor(IDC_ARROW);;
        break;
    case Cursor::Cross:
        m_platformCursor = createNamedCursor(IDC_CROSS);
        break;
    case Cursor::Hand:
        m_platformCursor = createNamedCursor(IDC_HAND_POINT);
        break;
    case Cursor::IBeam:
        m_platformCursor = createNamedCursor(IDC_IBEAM);
        break;
    case Cursor::Wait:
        m_platformCursor = createNamedCursor(IDC_WAIT);
        break;
    case Cursor::Help:
        m_platformCursor = createNamedCursor(IDC_HELP);
        break;
    case Cursor::Move:
    case Cursor::MiddlePanning:
        m_platformCursor = createNamedCursor(IDC_MOVE);
        break;
    case Cursor::EastResize:
    case Cursor::EastPanning:
        m_platformCursor = createNamedCursor(IDC_SIZEWE);
        break;
    case Cursor::NorthResize:
    case Cursor::NorthPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENS);
        break;
    case Cursor::NorthEastResize:
    case Cursor::NorthEastPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENESW);
        break;
    case Cursor::NorthWestResize:
    case Cursor::NorthWestPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENWSE);
        break;
    case Cursor::SouthResize:
    case Cursor::SouthPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENS);
        break;
    case Cursor::SouthEastResize:
    case Cursor::SouthEastPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENWSE);
        break;
    case Cursor::SouthWestResize:
    case Cursor::SouthWestPanning:
        m_platformCursor = createNamedCursor(IDC_SIZENWSE);
        break;
    case Cursor::WestResize:
    case Cursor::WestPanning:
        m_platformCursor = createNamedCursor(IDC_SIZEWE);
        break;
    case Cursor::NorthSouthResize:
        m_platformCursor = createNamedCursor(IDC_SIZENS);
        break;
    case Cursor::EastWestResize:
        m_platformCursor = createNamedCursor(IDC_SIZEWE);
        break;
    case Cursor::NorthEastSouthWestResize:
        m_platformCursor = createNamedCursor(IDC_MOVE);
        break;
    case Cursor::NorthWestSouthEastResize:
        m_platformCursor = createNamedCursor(IDC_MOVE);
        break;
    case Cursor::ColumnResize:
        m_platformCursor = createNamedCursor(IDC_COLOMN);
        break;
    case Cursor::RowResize:
        m_platformCursor = createNamedCursor(IDC_ROW);
        break;
    case Cursor::VerticalText:
        m_platformCursor = createNamedCursor(IDC_PENCIL);
        break;
    case Cursor::Cell:
        m_platformCursor = createNamedCursor(IDC_PENCIL);
        break;
    case Cursor::ContextMenu:
        m_platformCursor = createNamedCursor(IDC_HAND_SELECT);
        break;
    case Cursor::Alias:
        m_platformCursor = createNamedCursor(IDC_PENCIL);
        break;
    case Cursor::Progress:
        m_platformCursor = createNamedCursor(IDC_BUSY);
        break;
    case Cursor::NoDrop:
        m_platformCursor = createNamedCursor(IDC_NODROP);
        break;
    case Cursor::NotAllowed:
        m_platformCursor = createNamedCursor(IDC_NONE);
        break;
    case Cursor::Copy:
        m_platformCursor = createNamedCursor(IDC_ARROW);
        break;
    case Cursor::None:
        m_platformCursor = createNamedCursor(IDC_NONE);
        break;
    case Cursor::ZoomIn:
        m_platformCursor = createNamedCursor(IDC_ARROW);
        break;
    case Cursor::ZoomOut:
        m_platformCursor = createNamedCursor(IDC_ARROW);
        break;
    case Cursor::Grab:
        m_platformCursor = createNamedCursor(IDC_ARROW);
        break;
    case Cursor::Grabbing:
        m_platformCursor = createNamedCursor(IDC_ARROW);
        break;
    case Cursor::Custom:
        if (m_image->isNull())
            m_platformCursor = createNamedCursor(IDC_ARROW);
        else
            m_platformCursor = createCustomCursor(m_image.get(), m_hotSpot);
        break;
    }
}

}
