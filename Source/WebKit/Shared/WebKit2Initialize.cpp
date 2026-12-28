/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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
#include "WebKit2Initialize.h"

#include "LogInitialization.h"
#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/Options.h>
#include <WebCore/LogInitialization.h>
#include <WebCore/WebCoreJITOperations.h>
#include <wtf/LogInitialization.h>
#include <wtf/MainThread.h>
#include <wtf/RefCounted.h>
#include <wtf/RunLoop.h>
#include <wtf/Threading.h>
#include <mutex>

namespace WebKit {

#if !PLATFORM(COCOA)

static void initializeWebKit2Once(bool needsJavaScriptCore)
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [needsJavaScriptCore] {
        if (needsJavaScriptCore)
            JSC::initialize();
#if PLATFORM(HBD)
        if (needsJavaScriptCore) {
            // HBD_LOW_MEMORY_HEAP_GROWTH: keep JSC heaps compact under HBD memory limits.
            // Explicit JSC_* environment overrides keep precedence.
            if (!getenv("JSC_smallHeapGrowthFactor"))
                JSC::Options::smallHeapGrowthFactor() = 1.1;
            if (!getenv("JSC_mediumHeapGrowthFactor"))
                JSC::Options::mediumHeapGrowthFactor() = 1.1;
            if (!getenv("JSC_largeHeapGrowthFactor"))
                JSC::Options::largeHeapGrowthFactor() = 1.05;
        }
#endif
        else
            WTF::initialize();
        WTF::initializeMainThread();
        AtomString::init();

        WTF::RefCountedBase::enableThreadingChecksGlobally();

#if !LOG_DISABLED || !RELEASE_LOG_DISABLED
        WTF::logChannels().initializeLogChannelsIfNecessary();
        WebCore::logChannels().initializeLogChannelsIfNecessary();
        WebKit::logChannels().initializeLogChannelsIfNecessary();
#endif // !LOG_DISABLED || !RELEASE_LOG_DISABLED

        if (needsJavaScriptCore)
            WebCore::populateJITOperations();
    });
}

void InitializeWebKit2()
{
    initializeWebKit2Once(false);
}

void InitializeWebKit2WithJavaScriptCore()
{
    initializeWebKit2Once(true);
}

#endif // !PLATFORM(COCOA)

} // namespace WebKit
