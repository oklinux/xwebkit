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

#if PLATFORM(HBD) && (defined(__x86_64__) || defined(__i386__))
#include <immintrin.h>
#endif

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

#if PLATFORM(HBD)
#if defined(__x86_64__) || defined(__i386__)
__attribute__((target("avx2")))
static bool copyRectCheckOpaqueAVX2(unsigned char* dst, size_t dstStride, const unsigned char* src, size_t srcStride, int width, int height)
{
    const __m256i full = _mm256_set1_epi32((int)0xff000000u);
    __m256i a0 = full, a1 = full, a2 = full, a3 = full;
    bool tailOpaque = true;
    size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        const unsigned char* s = src + static_cast<size_t>(y) * srcStride;
        unsigned char* d = dst + static_cast<size_t>(y) * dstStride;
        size_t x = 0;
        for (; x + 128 <= rowBytes; x += 128) {
            __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + x));
            __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + x + 32));
            __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + x + 64));
            __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + x + 96));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + x), v0);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + x + 32), v1);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + x + 64), v2);
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + x + 96), v3);
            a0 = _mm256_and_si256(a0, v0);
            a1 = _mm256_and_si256(a1, v1);
            a2 = _mm256_and_si256(a2, v2);
            a3 = _mm256_and_si256(a3, v3);
        }
        for (; x + 32 <= rowBytes; x += 32) {
            __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(s + x));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(d + x), v);
            a0 = _mm256_and_si256(a0, v);
        }
        for (; x + 4 <= rowBytes; x += 4) {
            uint32_t v;
            memcpy(&v, s + x, 4);
            memcpy(d + x, &v, 4);
            if ((v >> 24) != 0xff)
                tailOpaque = false;
        }
    }
    __m256i acc = _mm256_and_si256(_mm256_and_si256(a0, a1), _mm256_and_si256(a2, a3));
    uint32_t lanes[8];
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(lanes), acc);
    uint32_t all = lanes[0] & lanes[1] & lanes[2] & lanes[3] & lanes[4] & lanes[5] & lanes[6] & lanes[7];
    return tailOpaque && (all & 0xff000000u) == 0xff000000u;
}
#endif

static bool copyRectAndCheckOpaque(unsigned char* dst, size_t dstStride, const unsigned char* src, size_t srcStride, int width, int height)
{
#if defined(__x86_64__) || defined(__i386__)
    static int haveAVX2 = -1;
    if (haveAVX2 < 0) {
        __builtin_cpu_init();
        haveAVX2 = __builtin_cpu_supports("avx2") ? 1 : 0;
    }
    if (haveAVX2)
        return copyRectCheckOpaqueAVX2(dst, dstStride, src, srcStride, width, height);
#endif
    size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y)
        memcpy(dst + static_cast<size_t>(y) * dstStride, src + static_cast<size_t>(y) * srcStride, rowBytes);
    return false;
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
    if (HWND hwnd = m_webPageProxy.viewWidget())
        HBDX11SetWindowBackBufferOpaqueRect(hwnd, 0, 0, 0, 0);
    if (m_hbdDirect && m_deviceScaleFactor == 1 && bitmap->data()) {
        cairo_surface_t* surface = m_backend->surface();
        int surfaceWidth = cairo_image_surface_get_width(surface);
        int surfaceHeight = cairo_image_surface_get_height(surface);
        IntRect surfaceBounds(IntPoint(), IntSize(surfaceWidth, surfaceHeight));
        bool canCopyDirectly = cairo_image_surface_get_format(surface) == CAIRO_FORMAT_ARGB32;
        IntRect unionRect;
        size_t totalArea = 0;
        if (canCopyDirectly) {
            bool first = true;
            for (const auto& updateRect : updateInfo.updateRects) {
                IntRect srcRect = updateRect;
                srcRect.move(-updateRectLocation.x(), -updateRectLocation.y());
                if (!surfaceBounds.contains(srcRect) || !surfaceBounds.contains(updateRect)) {
                    canCopyDirectly = false;
                    break;
                }
                if (first)
                    unionRect = updateRect;
                else
                    unionRect.unite(updateRect);
                first = false;
                totalArea += static_cast<size_t>(updateRect.width()) * static_cast<size_t>(updateRect.height());
            }
            if (canCopyDirectly && unionRect != updateInfo.updateRectBounds)
                canCopyDirectly = false;
        }
        if (canCopyDirectly) {
            cairo_surface_flush(surface);
            const unsigned char* srcBase = static_cast<const unsigned char*>(bitmap->data());
            size_t srcStride = bitmap->bytesPerRow();
            unsigned char* dstBase = cairo_image_surface_get_data(surface);
            int dstStride = cairo_image_surface_get_stride(surface);
            IntRect hintRect = updateInfo.updateRectBounds;
            bool hintCandidate = !updateInfo.updateRects.isEmpty() &&
                static_cast<size_t>(hintRect.width()) * static_cast<size_t>(hintRect.height()) == totalArea;
            bool allOpaque = true;
            for (const auto& updateRect : updateInfo.updateRects) {
                IntRect srcRect = updateRect;
                srcRect.move(-updateRectLocation.x(), -updateRectLocation.y());
                const unsigned char* src = srcBase + static_cast<size_t>(srcRect.y()) * srcStride + static_cast<size_t>(srcRect.x()) * 4;
                unsigned char* dst = dstBase + static_cast<size_t>(updateRect.y()) * dstStride + static_cast<size_t>(updateRect.x()) * 4;
                if (hintCandidate) {
                    if (!copyRectAndCheckOpaque(dst, dstStride, src, srcStride, srcRect.width(), srcRect.height()))
                        allOpaque = false;
                    continue;
                }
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
            if (hintCandidate && allOpaque) {
                if (HWND hwnd = m_webPageProxy.viewWidget())
                    HBDX11SetWindowBackBufferOpaqueRect(hwnd, hintRect.x(), hintRect.y(), hintRect.width(), hintRect.height());
            }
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
