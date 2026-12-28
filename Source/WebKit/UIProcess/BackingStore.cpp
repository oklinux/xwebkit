/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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
#include "BackingStore.h"

#include "ShareableBitmap.h"
#include "UpdateInfo.h"
#if PLATFORM(HBD)
#include <unordered_map>
#endif

#if USE(DIRECT2D)
#include <d2d1.h>
#include <d3d11_1.h>
#endif

namespace WebKit {
using namespace WebCore;

#if PLATFORM(HBD)
namespace {
struct HbdCachedFrameBitmap {
    RefPtr<ShareableBitmap> bitmap;
    uint64_t memoryID { 0 };
};

std::unordered_map<const BackingStore*, HbdCachedFrameBitmap>& hbdCachedFrameBitmaps()
{
    static auto* bitmaps = new std::unordered_map<const BackingStore*, HbdCachedFrameBitmap>();
    return *bitmaps;
}
}
#endif

BackingStore::BackingStore(const IntSize& size, float deviceScaleFactor, WebPageProxy& webPageProxy)
    : m_size(size)
    , m_deviceScaleFactor(deviceScaleFactor)
    , m_webPageProxy(webPageProxy)
{
    ASSERT(!m_size.isEmpty());
}

BackingStore::~BackingStore()
{
#if PLATFORM(HBD)
    hbdCachedFrameBitmaps().erase(this);
    if (m_memdc) {
        DeleteMemDC (m_memdc);
    }
#endif
}

void BackingStore::incorporateUpdate(const UpdateInfo& updateInfo)
{
    ASSERT(m_size == updateInfo.viewSize);
    
    RefPtr<ShareableBitmap> bitmap;
#if PLATFORM(HBD)
    IntSize expectedSize = m_size;
    expectedSize.scale(m_deviceScaleFactor);
    auto& cached = hbdCachedFrameBitmaps()[this];
    if (updateInfo.frameMemoryID && cached.memoryID == updateInfo.frameMemoryID && cached.bitmap && cached.bitmap->size() == expectedSize)
        bitmap = cached.bitmap;
#endif
    if (!bitmap) {
        bitmap = ShareableBitmap::create(updateInfo.bitmapHandle);
        if (!bitmap)
            return;
#if PLATFORM(HBD)
        if (updateInfo.frameMemoryID) {
            cached.memoryID = updateInfo.frameMemoryID;
            cached.bitmap = bitmap;
        } else {
            cached.memoryID = 0;
            cached.bitmap = nullptr;
        }
#endif
    }

#if ASSERT_ENABLED
#if PLATFORM(HBD)
    IntSize frameSize = m_size;
    frameSize.scale(m_deviceScaleFactor);
    ASSERT(bitmap->size() == frameSize);
#else
    IntSize updateSize = updateInfo.updateRectBounds.size();
    updateSize.scale(m_deviceScaleFactor);
    ASSERT(bitmap->size() == updateSize);
#endif
#endif
    
    incorporateUpdate(bitmap.get(), updateInfo);
}

} // namespace WebKit
