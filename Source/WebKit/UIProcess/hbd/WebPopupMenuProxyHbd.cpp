/* 
 * Copyright (C) 2020, 2023 Beijing FMSoft Technologies Co., Ltd.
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
#include "WebPopupMenuProxyHbd.h"

#include "WebViewHbd.h"
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>

namespace WebKit {
using namespace WebCore;


WebPopupMenuProxyHbd::WebPopupMenuProxyHbd(HWND webView, WebPopupMenuProxy::Client& client)
    : WebPopupMenuProxy(client)
    , m_webView(webView)
{
    notImplemented();
}

WebPopupMenuProxyHbd::~WebPopupMenuProxyHbd()
{
    notImplementedHBD();
}

void WebPopupMenuProxyHbd::showPopupMenu(const IntRect& rect, TextDirection, double pageScaleFactor, const Vector<WebPopupItem>& items, const PlatformPopupMenuData& data, int32_t selectedIndex)
{
    HMENU hmnu;
    MENUITEMINFO mii;

    memset (&mii, 0, sizeof(MENUITEMINFO));
    mii.type        = MFT_STRING;
    mii.id          = 0;
    mii.typedata    = (DWORD)"Select";
    hmnu = CreatePopupMenu (&mii);

    int i = 0;
    int j = 0;
    for(i = 0; i < items.size(); i++)
    {
        WebPopupItem temp = items[i];

        if(temp.m_type == WebPopupItem::Type::Separator)
        {
            //memset (&mii, 0, sizeof(MENUITEMINFO));
            //mii.type        = MFT_STRING;
            //mii.id          = 0;
            //mii.typedata    = (DWORD)"Select";
            //hmnu = CreatePopupMenu (&mii);
        }
        else
        {
            mii.mask        = MIIM_STATE | MIIM_ID | MIIM_TYPE | MIIM_DATA;
            mii.type        = MFT_STRING;

            if(temp.m_isEnabled)
            {
                if(temp.m_isSelected)
                    mii.state       = MFS_CHECKED;
                else
                    mii.state       = MFS_UNCHECKED;
            }
            else
                mii.state       = MFS_GRAYED;

            mii.id          = MSG_SELECTION_ID_START + j;
            mii.typedata    = (DWORD)(temp.m_text.latin1().data());
            InsertMenuItem(hmnu, j, TRUE, &mii);

            j++;
        }
    }

    HWND hwnd = m_webView;

    TrackPopupMenu(hmnu, TPM_LEFTALIGN | TPM_LEFTBUTTON, rect.x(), rect.y() + rect.height(), hwnd);
/*
    for(int i = 0; i < items.size(); i++)
    {
        WebPopupItem temp = items[i];
        if(temp.m_type == WebPopupItem::Separator)
            printf("IT IS SEPARATOR\n");
        else
        {
            printf("text: %s\n", temp.m_text.latin1().data());

            if(temp.m_isEnabled)
                printf("IT IS ENABLED\n");
            else
                printf("IT IS DISABLED\n");

            if(temp.m_isSelected)
                printf("IT IS SELECTED\n");
            else
                printf("IT IS UNSELECTED\n");

            if(temp.m_isLabel)
                printf("IT IS LABLED\n");
            else
                printf("IT IS UNLABLED\n");

        }
        printf("===============================================\n");
    }
*/
}

void WebPopupMenuProxyHbd::hidePopupMenu()
{
    notImplementedHBD();
}

bool WebPopupMenuProxyHbd::setFocusedIndex(int i, bool hotTracking)
{
    notImplementedHBD();
}

void WebPopupMenuProxyHbd::selectItem(unsigned itemIndex)
{
    notImplementedHBD();
}

void WebPopupMenuProxyHbd::activateItem(std::optional<unsigned> itemIndex)
{
    notImplementedHBD();
}

} // namespace WebKit
