/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
 * Copyright (C) 2011,2014 Igalia S.L.
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include <cstring>
#include "BackingStore.h"

#include "ShareableBitmap.h"
#include "UpdateInfo.h"
#include "WebPageProxy.h"
#include <WebCore/BackingStoreBackendCairoImpl.h>
#include <WebCore/CairoUtilities.h>
#include <WebCore/GraphicsContextCairo.h>
#include <WebCore/RefPtrCairo.h>
#include <cairo.h>

#if PLATFORM(GTK) && PLATFORM(X11) && defined(GDK_WINDOWING_X11) && !USE(GTK4)
#include <WebCore/BackingStoreBackendCairoX11.h>
#include <WebCore/PlatformDisplayX11.h>
#include <gdk/gdkx.h>
#endif

#if PLATFORM(HBD)
#include <HBDX11.h>
#endif

namespace WebKit {
using namespace WebCore;

#if PLATFORM(HBD)
// HBD: let the Cairo backing store render straight into the HBDX11 window back buffer.
// This removes the duplicated full-window buffer and the per-paint BitBlt between them.
class BackingStoreBackendCairoHbd final : public BackingStoreBackendCairo {
public:
    BackingStoreBackendCairoHbd(uint32_t* pixels, const IntSize& size, float deviceScaleFactor)
        : BackingStoreBackendCairo(size)
    {
        int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, size.width());
        m_surface = adoptRef(cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(pixels), CAIRO_FORMAT_ARGB32,
            size.width(), size.height(), stride));
        cairo_surface_set_device_scale(m_surface.get(), deviceScaleFactor, deviceScaleFactor);
    }

private:
    void scroll(const IntRect& scrollRect, const IntSize& scrollOffset) override
    {
        IntRect targetRect = scrollRect;
        targetRect.move(scrollOffset);
        targetRect.intersect(scrollRect);
        if (targetRect.isEmpty())
            return;

        // Scroll in place (overlapping rows in the right order) instead of
        // allocating a second full-window Cairo surface on every scroll.
        cairo_surface_flush(m_surface.get());
        int stride = cairo_image_surface_get_stride(m_surface.get());
        unsigned char* base = cairo_image_surface_get_data(m_surface.get());
        int dx = scrollOffset.width();
        int dy = scrollOffset.height();
        bool down = dy > 0;
        int yStart = down ? targetRect.maxY() - 1 : targetRect.y();
        int yEnd = down ? targetRect.y() - 1 : targetRect.maxY();
        int step = down ? -1 : 1;
        for (int y = yStart; y != yEnd; y += step) {
            unsigned char* dstRow = base + (size_t)y * (size_t)stride;
            unsigned char* srcRow = base + (size_t)(y - dy) * (size_t)stride;
            memmove(dstRow + (size_t)targetRect.x() * 4,
                srcRow + (size_t)(targetRect.x() - dx) * 4,
                (size_t)targetRect.width() * 4);
        }
        cairo_surface_mark_dirty(m_surface.get());
    }
};
#endif

std::unique_ptr<BackingStoreBackendCairo> BackingStore::createBackend()
{
#if PLATFORM(GTK) && PLATFORM(X11) && defined(GDK_WINDOWING_X11) && !USE(GTK4)
    const auto& sharedDisplay = PlatformDisplay::sharedDisplay();
    if (is<PlatformDisplayX11>(sharedDisplay)) {
        GdkVisual* visual = gtk_widget_get_visual(m_webPageProxy.viewWidget());
        GdkScreen* screen = gdk_visual_get_screen(visual);
        ASSERT(downcast<PlatformDisplayX11>(sharedDisplay).native() == GDK_SCREEN_XDISPLAY(screen));
        return makeUnique<BackingStoreBackendCairoX11>(GDK_WINDOW_XID(gdk_screen_get_root_window(screen)),
            GDK_VISUAL_XVISUAL(visual), gdk_visual_get_depth(visual), m_size, m_deviceScaleFactor);
    }
#endif

#if PLATFORM(HBD)
    if (HWND hwnd = m_webPageProxy.viewWidget()) {
        int width = 0, height = 0, stride = 0;
        if (uint32_t* pixels = HBDX11GetWindowBackBuffer(hwnd, &width, &height, &stride)) {
            IntSize scaledSize = m_size;
            scaledSize.scale(m_deviceScaleFactor);
            if (width == scaledSize.width() && height == scaledSize.height() && stride == width) {
                m_hbdDirect = true;
                return makeUnique<BackingStoreBackendCairoHbd>(pixels, m_size, m_deviceScaleFactor);
            }
        }
    }
    m_hbdDirect = false;
#endif
    return makeUnique<BackingStoreBackendCairoImpl>(m_size, m_deviceScaleFactor);
}

#if PLATFORM(HBD)
void BackingStore::paint(HDC hdc, const IntRect& rect)
{
    ASSERT(m_backend);
    if (m_hbdDirect)
        return; // Already painted directly into the window back buffer; EndPaint flushes it to X11.

    cairo_surface_t* surface = m_backend->surface();
    cairo_surface_flush(surface);
    MYBITMAP bmp = { };
    bmp.flags = MYBMP_TYPE_RGBA | MYBMP_FLOW_DOWN;
    bmp.depth = 32;
    bmp.w = cairo_image_surface_get_width(surface);
    bmp.h = cairo_image_surface_get_height(surface);
    bmp.pitch = cairo_image_surface_get_stride(surface);
    bmp.bits = cairo_image_surface_get_data(surface);
    bmp.size = static_cast<size_t>(bmp.pitch) * bmp.h;
    if (HDC memdc = CreateMemDCFromMyBitmap(&bmp, nullptr)) {
        BitBlt(memdc, rect.x(), rect.y(), rect.width(), rect.height(), hdc, rect.x(), rect.y(), 0);
        DeleteMemDC(memdc);
    }
}

#else

void BackingStore::paint(cairo_t* context, const IntRect& rect)
{
    ASSERT(m_backend);

    cairo_save(context);
    cairo_set_operator(context, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(context, m_backend->surface(), 0, 0);
    cairo_rectangle(context, rect.x(), rect.y(), rect.width(), rect.height());
    cairo_fill(context);
    cairo_restore(context);
}
#endif

void BackingStore::incorporateUpdate(ShareableBitmap* bitmap, const UpdateInfo& updateInfo)
{
    if (!m_backend)
        m_backend = createBackend();


    scroll(updateInfo.scrollRect, updateInfo.scrollOffset);

    // Paint all update rects.
    IntPoint updateRectLocation = updateInfo.updateRectBounds.location();
#if PLATFORM(HBD)
    if (m_hbdDirect && m_deviceScaleFactor == 1 && bitmap->data()) {
        cairo_surface_t* surface = m_backend->surface();
        int surfaceWidth = cairo_image_surface_get_width(surface);
        int surfaceHeight = cairo_image_surface_get_height(surface);
        IntRect surfaceBounds(IntPoint(), IntSize(surfaceWidth, surfaceHeight));
        bool canCopyDirectly = cairo_image_surface_get_format(surface) == CAIRO_FORMAT_ARGB32;
        if (canCopyDirectly) {
            for (const auto& updateRect : updateInfo.updateRects) {
                IntRect srcRect = updateRect;
                srcRect.move(-updateRectLocation.x(), -updateRectLocation.y());
                if (!surfaceBounds.contains(srcRect) || !surfaceBounds.contains(updateRect)) {
                    canCopyDirectly = false;
                    break;
                }
            }
        }
        if (canCopyDirectly) {
            cairo_surface_flush(surface);
            const unsigned char* srcBase = static_cast<const unsigned char*>(bitmap->data());
            size_t srcStride = bitmap->bytesPerRow();
            unsigned char* dstBase = cairo_image_surface_get_data(surface);
            int dstStride = cairo_image_surface_get_stride(surface);
            for (const auto& updateRect : updateInfo.updateRects) {
                IntRect srcRect = updateRect;
                srcRect.move(-updateRectLocation.x(), -updateRectLocation.y());
                const unsigned char* src = srcBase + static_cast<size_t>(srcRect.y()) * srcStride + static_cast<size_t>(srcRect.x()) * 4;
                unsigned char* dst = dstBase + static_cast<size_t>(updateRect.y()) * dstStride + static_cast<size_t>(updateRect.x()) * 4;
                if (srcRect.x() == 0 && updateRect.x() == 0 && srcRect.width() == surfaceWidth && srcStride == static_cast<size_t>(dstStride)) {
                    memcpy(dst, src, static_cast<size_t>(srcRect.height()) * dstStride);
                    continue;
                }
                size_t rowBytes = static_cast<size_t>(srcRect.width()) * 4;
                for (int y = 0; y < srcRect.height(); ++y) {
                    memcpy(dst, src, rowBytes);
                    src += srcStride;
                    dst += dstStride;
                }
            }
            cairo_surface_mark_dirty(surface);
            return;
        }
    }
#endif
    GraphicsContextCairo graphicsContext(m_backend->surface());

    // When m_webPageProxy.drawsBackground() is false, bitmap contains transparent parts as a background of the webpage.
    // For such case, bitmap must be drawn using CompositeOperator::Copy to overwrite the existing surface.
    graphicsContext.setCompositeOperation(WebCore::CompositeOperator::Copy);

    for (const auto& updateRect : updateInfo.updateRects) {
        IntRect srcRect = updateRect;
        srcRect.move(-updateRectLocation.x(), -updateRectLocation.y());
        bitmap->paint(graphicsContext, deviceScaleFactor(), updateRect.location(), srcRect);
    }
}

void BackingStore::scroll(const IntRect& scrollRect, const IntSize& scrollOffset)
{
    if (scrollOffset.isZero())
        return;

    ASSERT(m_backend);
    m_backend->scroll(scrollRect, scrollOffset);
}

} // namespace WebKit
