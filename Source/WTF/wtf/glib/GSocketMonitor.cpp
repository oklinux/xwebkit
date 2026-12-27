/*
 * Copyright (C) 2015 Igalia S.L.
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
#include "GSocketMonitor.h"

#if PLATFORM(HBD)
#include <poll.h>
#include <utility>
#include <wtf/ThreadSafeRefCounted.h>
#else
#include <gio/gio.h>
#include <wtf/glib/RunLoopSourcePriority.h>
#endif

namespace WTF {

#if PLATFORM(HBD)
struct HbdSocketMonitorState : public ThreadSafeRefCounted<HbdSocketMonitorState> {
    WTF_MAKE_NONCOPYABLE(HbdSocketMonitorState);
public:
    HbdSocketMonitorState() = default;
    RefPtr<RunLoop> runLoop;
    uint64_t monitorID { 0 };
    Function<gboolean(GIOCondition)> callback;
};
#endif

GSocketMonitor::GSocketMonitor() = default;

GSocketMonitor::~GSocketMonitor()
{
    stop();
}

#if PLATFORM(HBD)
void GSocketMonitor::start(int fd, GIOCondition condition, RunLoop& runLoop, Function<gboolean(GIOCondition)>&& callback)
{
    stop();
    if (fd < 0)
        return;
    int events = 0;
    if (condition & (G_IO_IN | G_IO_HUP | G_IO_ERR | G_IO_NVAL))
        events |= POLLIN;
    if (condition & G_IO_OUT)
        events |= POLLOUT;

    auto state = adoptRef(*new HbdSocketMonitorState);
    state->runLoop = &runLoop;
    state->callback = WTFMove(callback);
    state->monitorID = runLoop.addFileDescriptorMonitor(fd, events, [state](int revents) {
        if (!state->callback)
            return;
        GIOCondition gc = static_cast<GIOCondition>(0);
        if (revents & (POLLIN | POLLPRI))
            gc = static_cast<GIOCondition>(gc | G_IO_IN);
        if (revents & POLLOUT)
            gc = static_cast<GIOCondition>(gc | G_IO_OUT);
        if (revents & POLLHUP)
            gc = static_cast<GIOCondition>(gc | G_IO_HUP);
        if (revents & POLLERR)
            gc = static_cast<GIOCondition>(gc | G_IO_ERR);
        if (revents & POLLNVAL)
            gc = static_cast<GIOCondition>(gc | G_IO_NVAL);
        if (state->callback(gc))
            return;
        state->callback = nullptr;
        uint64_t id = std::exchange(state->monitorID, 0);
        if (id && state->runLoop)
            state->runLoop->removeFileDescriptorMonitor(id);
    });
    m_hbdState = WTFMove(state);
}

void GSocketMonitor::stop()
{
    if (m_hbdState) {
        auto state = WTFMove(m_hbdState);
        state->callback = nullptr;
        uint64_t id = std::exchange(state->monitorID, 0);
        if (id && state->runLoop)
            state->runLoop->removeFileDescriptorMonitor(id);
    }
}

#else

gboolean GSocketMonitor::socketSourceCallback(GSocket*, GIOCondition condition, GSocketMonitor* monitor)
{
    if (g_cancellable_is_cancelled(monitor->m_cancellable.get()))
        return G_SOURCE_REMOVE;
    return monitor->m_callback(condition);
}

void GSocketMonitor::start(GSocket* socket, GIOCondition condition, RunLoop& runLoop, Function<gboolean(GIOCondition)>&& callback)
{
    stop();
    m_cancellable = adoptGRef(g_cancellable_new());
    m_source = adoptGRef(g_socket_create_source(socket, condition, m_cancellable.get()));
    g_source_set_name(m_source.get(), "[WebKit] Socket monitor");
    m_callback = WTFMove(callback);
    g_source_set_callback(m_source.get(), reinterpret_cast<GSourceFunc>(reinterpret_cast<GCallback>(socketSourceCallback)), this, nullptr);
    g_source_set_priority(m_source.get(), RunLoopSourcePriority::RunLoopDispatcher);
    g_source_attach(m_source.get(), runLoop.mainContext());
}

void GSocketMonitor::stop()
{
    if (!m_source)
        return;
    g_cancellable_cancel(m_cancellable.get());
    m_cancellable = nullptr;
    g_source_destroy(m_source.get());
    m_source = nullptr;
    m_callback = nullptr;
}

#endif // PLATFORM(HBD)

} // namespace WTF
