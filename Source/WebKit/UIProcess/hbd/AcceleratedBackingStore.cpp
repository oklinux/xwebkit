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
#include "AcceleratedBackingStore.h"

#include "WebPageProxy.h"
#include "UpdateInfo.h"
#include <WebCore/CairoUtilities.h>
#include <WebCore/PlatformDisplay.h>

#define _DEBUG

namespace WebKit {
using namespace WebCore;

bool AcceleratedBackingStore::checkRequirements()
{
    return true;
}

std::unique_ptr<AcceleratedBackingStore> AcceleratedBackingStore::create(WebPageProxy& webPage)
{
    return std::unique_ptr<AcceleratedBackingStore>(new AcceleratedBackingStore(webPage));
}

AcceleratedBackingStore::AcceleratedBackingStore(WebPageProxy& webPage)
    : m_webPage(webPage)
{
}

AcceleratedBackingStore::~AcceleratedBackingStore()
{
#ifdef _MGRM_PROCESSES
    if (m_webProcClientWinHDC) {
        DeleteMemDC(m_webProcClientWinHDC);
    }

    if (m_webProcClientWinHSURF) {
        DetachFromSharedSurface(m_webProcClientWinHSURF);
    }
#endif
}

void AcceleratedBackingStore::update(const LayerTreeContext&)
{
}

void AcceleratedBackingStore::updateClientWindowInfo(int clientId, uintptr_t handle)
{
    (void) clientId;
    (void) handle;
#ifdef _MGRM_PROCESSES
    if (clientId == m_webProcClientId &&
            handle == (uintptr_t)m_webProcClientWinHwnd) {
        goto out;
    }

    size_t sz_clwin;
    int fd_clwin;
    DWORD flags_clwin;
    HSURF ssurf_clwin;
    HDC memdc_clwin;

    fd_clwin = GetSharedSurfaceFDByClientWindow(clientId,
            (HWND) handle, &sz_clwin, &flags_clwin);

    if (fd_clwin < 0) {
        fprintf(stderr, "FAILED_CALL: GetSharedSurfaceFDByClientWindow(%d)\n", clientId);
        goto out;
    }

    fprintf(stderr, "Got fd of a shared surface: %d, %lu, %lx\n", fd_clwin,
            (unsigned long)sz_clwin, (unsigned long)flags_clwin);


    ssurf_clwin = AttachToSharedSurface(NULL, fd_clwin, sz_clwin, flags_clwin);
    if (ssurf_clwin == NULL) {
        fprintf(stderr, "FAILED_CALL: AttachToSharedSurface(%d)\n", fd_clwin);
        goto out;
    }

    memdc_clwin = CreateMemDCFromSurface(ssurf_clwin);
    if (memdc_clwin == HDC_INVALID) {
        fprintf(stderr, "FAILED_CALL: CreateMemDCFromSurface(%p)\n", ssurf_clwin);
        goto out;
    }


    m_webProcClientId = clientId;
    m_webProcClientWinHwnd = (HWND) handle;

    if (m_webProcClientWinHDC) {
        DeleteMemDC(m_webProcClientWinHDC);
    }
    m_webProcClientWinHDC = memdc_clwin;

    if (m_webProcClientWinHSURF) {
        DetachFromSharedSurface(m_webProcClientWinHSURF);
    }
    m_webProcClientWinHSURF = ssurf_clwin;

    m_webProcClientWinHDCWidth = (int)GetGDCapability(memdc_clwin, GDCAP_HPIXEL);
    m_webProcClientWinHDCHeight = (int)GetGDCapability(memdc_clwin, GDCAP_VPIXEL);

out:
    if (fd_clwin) {
        close(fd_clwin);
    }
    return;
#endif
}

bool AcceleratedBackingStore::needsPaint()
{
#ifdef _MGRM_PROCESSES
    return TestIfSharedSurfaceChanged(m_webProcClientWinHSURF, m_webProcClientDirtyAge);
#else
    return false;
#endif
}

bool AcceleratedBackingStore::paint(HDC hdc, const WebCore::IntRect& clipRect)
{
#if USE(OPENGL_OR_ES) && USE(TEXTURE_MAPPER)
#ifdef _MGRM_PROCESSES
    if (m_webProcClientWinHDC) {
        LockSharedSurface(m_webProcClientWinHSURF, &m_webProcClientDirtyAge, NULL, NULL);
        BitBlt(m_webProcClientWinHDC, 0, 0,
                m_webProcClientWinHDCWidth, m_webProcClientWinHDCHeight,
                hdc, 0, 0, 0);
        UnlockSharedSurface(m_webProcClientWinHSURF);
    }
#endif
#endif
    return true;
}

} // namespace WebKit
