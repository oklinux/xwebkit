/*
 * Copyright (C) 2016 Konstantin Tokavev <annulen@yandex.ru>
 * Copyright (C) 2016 Yusuke Suzuki <utatane.tea@gmail.com>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include <wtf/RunLoop.h>
#if PLATFORM(HBD)
#include <climits>
#include <cmath>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <algorithm>
#include <dlfcn.h>
#endif

namespace WTF {

#if PLATFORM(HBD)
// HBD's WTF core must stay linkable without GLib (standalone jsc has no GLib).
// When a GLib-based host (xwebkit) has libglib loaded, resolve the default
// GMainContext entry points lazily so POSIX RunLoop can coexist with Soup/GIO.
namespace {

struct GLibPollFD {
    int fd;
    unsigned short events;
    unsigned short revents;
};

struct GLibMainContextAPI {
    void* (*defaultContext)();
    int (*acquire)(void*);
    void (*release)(void*);
    void (*prepare)(void*, int*);
    int (*query)(void*, int, int*, GLibPollFD*, int);
    int (*check)(void*, int, GLibPollFD*, int);
    void (*dispatch)(void*);
    bool available() const { return defaultContext && acquire && release && prepare && query && check && dispatch; }
};

static const GLibMainContextAPI& glibMainContextAPI()
{
    static const GLibMainContextAPI api = [] {
        GLibMainContextAPI result { };
        result.defaultContext = reinterpret_cast<void* (*)()>(dlsym(RTLD_DEFAULT, "g_main_context_default"));
        result.acquire = reinterpret_cast<int (*)(void*)>(dlsym(RTLD_DEFAULT, "g_main_context_acquire"));
        result.release = reinterpret_cast<void (*)(void*)>(dlsym(RTLD_DEFAULT, "g_main_context_release"));
        result.prepare = reinterpret_cast<void (*)(void*, int*)>(dlsym(RTLD_DEFAULT, "g_main_context_prepare"));
        result.query = reinterpret_cast<int (*)(void*, int, int*, GLibPollFD*, int)>(dlsym(RTLD_DEFAULT, "g_main_context_query"));
        result.check = reinterpret_cast<int (*)(void*, int, GLibPollFD*, int)>(dlsym(RTLD_DEFAULT, "g_main_context_check"));
        result.dispatch = reinterpret_cast<void (*)(void*)>(dlsym(RTLD_DEFAULT, "g_main_context_dispatch"));
        return result;
    }();
    return api;
}

} // anonymous namespace
#endif

class RunLoop::TimerBase::ScheduledTask : public ThreadSafeRefCounted<ScheduledTask> {
WTF_MAKE_NONCOPYABLE(ScheduledTask);
public:
    static Ref<ScheduledTask> create(Function<void()>&& function, Seconds interval, bool repeating)
    {
        return adoptRef(*new ScheduledTask(WTFMove(function), interval, repeating));
    }

    ScheduledTask(Function<void()>&& function, Seconds interval, bool repeating)
        : m_function(WTFMove(function))
        , m_fireInterval(interval)
        , m_isRepeating(repeating)
    {
        updateReadyTime();
    }

    bool fired()
    {
        if (!isActive())
            return false;

        if (!m_isRepeating)
            deactivate();

        if (isActive())
            updateReadyTime();

        m_function();

        return isActive();
    }

    MonotonicTime scheduledTimePoint() const
    {
        return m_scheduledTimePoint;
    }

    void updateReadyTime()
    {
        m_scheduledTimePoint = MonotonicTime::now();
        if (!m_fireInterval)
            return;
        m_scheduledTimePoint += m_fireInterval;
    }

    struct EarliestSchedule {
        bool operator()(const RefPtr<ScheduledTask>& lhs, const RefPtr<ScheduledTask>& rhs)
        {
            return lhs->scheduledTimePoint() > rhs->scheduledTimePoint();
        }
    };

    bool isActive() const
    {
        return m_isActive.load();
    }

    void deactivate()
    {
        m_isActive.store(false);
    }

private:
    Function<void ()> m_function;
    MonotonicTime m_scheduledTimePoint;
    Seconds m_fireInterval;
    std::atomic<bool> m_isActive { true };
    bool m_isRepeating;
};

RunLoop::RunLoop()
{
#if PLATFORM(HBD)
    if (::pipe2(m_wakeUpPipe, O_NONBLOCK | O_CLOEXEC))
        m_wakeUpPipe[0] = m_wakeUpPipe[1] = -1;
#endif
}

RunLoop::~RunLoop()
{
#if PLATFORM(HBD)
    if (m_wakeUpPipe[0] != -1)
        ::close(m_wakeUpPipe[0]);
    if (m_wakeUpPipe[1] != -1)
        ::close(m_wakeUpPipe[1]);
    m_wakeUpPipe[0] = m_wakeUpPipe[1] = -1;
#endif
    Locker locker { m_loopLock };
    m_shutdown = true;
    m_readyToRun.notifyOne();

    // Here is running main loops. Wait until all the main loops are destroyed.
    if (!m_mainLoops.isEmpty())
        m_stopCondition.wait(m_loopLock);
}

inline bool RunLoop::populateTasks(RunMode runMode, Status& statusOfThisLoop, Deque<RefPtr<TimerBase::ScheduledTask>>& firedTimers, Vector<std::pair<RefPtr<FileDescriptorMonitor>, int>>& readyMonitors)
{
    Locker locker { m_loopLock };
    bool isDrain = runMode == RunMode::Drain;
    MonotonicTime sleepUntil = MonotonicTime::infinity();
    if (isDrain && !m_schedules.isEmpty())
        sleepUntil = m_schedules.first()->scheduledTimePoint();

    bool waitedOnFileDescriptors = false;
#if PLATFORM(HBD)
    const auto& glibAPI = glibMainContextAPI();
    // Only the main RunLoop may drive the default GMainContext. Background RunLoops
    // (for example the NetworkCache storage thread) must not steal libsoup/GIO
    // callbacks from the main thread.
    bool pumpGLib = glibAPI.available() && RunLoop::isMain();
    if (m_wakeUpPipe[0] != -1 && !m_shutdown && statusOfThisLoop != Status::Stopping) {
        // HBD keeps the POSIX RunLoop for IPC fd monitors. Iterate() performs a non-blocking
        // poll so embedders that drive WTF with iterate()+usleep() still service IPC sockets.
        void* glibContext = nullptr;
        bool glibAcquired = false;
        int glibMaxPriority = 0;
        int glibTimeout = -1;
        Vector<GLibPollFD> glibPollFDs;
        if (pumpGLib) {
            glibContext = glibAPI.defaultContext();
            glibAcquired = glibAPI.acquire(glibContext);
            if (glibAcquired) {
                glibAPI.prepare(glibContext, &glibMaxPriority);
                int glibFdCount = glibAPI.query(glibContext, glibMaxPriority, &glibTimeout, nullptr, 0);
                if (glibFdCount > 0) {
                    glibPollFDs.resize(glibFdCount);
                    glibFdCount = glibAPI.query(glibContext, glibMaxPriority, &glibTimeout, glibPollFDs.data(), glibFdCount);
                    if (glibFdCount < 0)
                        glibFdCount = 0;
                    glibPollFDs.resize(glibFdCount);
                }
            }
        }

        Vector<pollfd> fds;
        Vector<RefPtr<FileDescriptorMonitor>> monitors;
        fds.append({ m_wakeUpPipe[0], POLLIN, 0 });
        for (auto& entry : m_fileDescriptorMonitors) {
            RefPtr<FileDescriptorMonitor> monitor = entry.value;
            if (monitor->fd < 0)
                continue;
            monitors.append(WTFMove(monitor));
            fds.append({ monitors.last()->fd, static_cast<short>(monitors.last()->events), 0 });
        }
        size_t glibPollIndex = fds.size();
        for (auto& gpollfd : glibPollFDs)
            fds.append({ gpollfd.fd, static_cast<short>(gpollfd.events | POLLERR | POLLHUP), 0 });

        int timeout;
        if (!isDrain || m_pendingTasks)
            timeout = 0;
        else {
            timeout = glibTimeout;
            if (!std::isinf(sleepUntil)) {
                Seconds remaining = sleepUntil - MonotonicTime::now();
                int wtfTimeout;
                if (remaining <= 0_s)
                    wtfTimeout = 0;
                else {
                    double milliseconds = remaining.milliseconds();
                    wtfTimeout = milliseconds >= INT_MAX ? INT_MAX : std::max(1, static_cast<int>(std::ceil(milliseconds)));
                }
                timeout = timeout < 0 ? wtfTimeout : std::min(timeout, wtfTimeout);
            }
        }

        locker.unlockEarly();
        int result = ::poll(fds.data(), fds.size(), timeout);
        if (result > 0) {
            if (fds[0].revents & POLLIN) {
                char buffer[64];
                while (::read(m_wakeUpPipe[0], buffer, sizeof(buffer)) > 0) { }
            }
            for (size_t i = 1; i < glibPollIndex; ++i) {
                if (fds[i].revents)
                    readyMonitors.append({ monitors[i - 1], fds[i].revents });
            }
            for (size_t i = 0; i < glibPollFDs.size(); ++i)
                glibPollFDs[i].revents = fds[glibPollIndex + i].revents;
        }
        if (pumpGLib && glibAcquired) {
            if (glibAPI.check(glibContext, glibMaxPriority, glibPollFDs.isEmpty() ? nullptr : glibPollFDs.data(), static_cast<int>(glibPollFDs.size())))
                glibAPI.dispatch(glibContext);
            glibAPI.release(glibContext);
        }
        m_loopLock.lock();
        struct RelockGuard {
            Lock& lock;
            ~RelockGuard() { lock.unlock(); }
        } relockGuard { m_loopLock };
        waitedOnFileDescriptors = true;
    }
#endif
    if (isDrain && !waitedOnFileDescriptors) {
        m_readyToRun.waitUntil(m_loopLock, sleepUntil, [&] {
            return m_shutdown || m_pendingTasks || statusOfThisLoop == Status::Stopping;
        });
    }

    if (statusOfThisLoop == Status::Stopping || m_shutdown) {
        m_mainLoops.removeLast();
        if (m_mainLoops.isEmpty())
            m_stopCondition.notifyOne();
        return false;
    }
    m_pendingTasks = false;
    if (runMode == RunMode::Iterate)
        statusOfThisLoop = Status::Stopping;

    // Check expired timers.
    MonotonicTime now = MonotonicTime::now();
    while (!m_schedules.isEmpty()) {
        RefPtr<TimerBase::ScheduledTask> earliest = m_schedules.first();
        if (earliest->scheduledTimePoint() > now)
            break;
        std::pop_heap(m_schedules.begin(), m_schedules.end(), TimerBase::ScheduledTask::EarliestSchedule());
        m_schedules.removeLast();
        firedTimers.append(WTFMove(earliest));
    }

    return true;
}

void RunLoop::runImpl(RunMode runMode)
{
    ASSERT(this == &RunLoop::current());

    Status statusOfThisLoop = Status::Clear;
    {
        Locker locker { m_loopLock };
        m_mainLoops.append(&statusOfThisLoop);
    }

    Deque<RefPtr<TimerBase::ScheduledTask>> firedTimers;
    Vector<std::pair<RefPtr<FileDescriptorMonitor>, int>> readyMonitors;
    while (true) {
        readyMonitors.clear();
        if (!populateTasks(runMode, statusOfThisLoop, firedTimers, readyMonitors))
            return;

        for (auto& entry : readyMonitors) {
            if (entry.first->callback)
                entry.first->callback(entry.second);
        }

        // Dispatch scheduled timers.
        while (!firedTimers.isEmpty()) {
            RefPtr<TimerBase::ScheduledTask> task = firedTimers.takeFirst();
            if (task->fired()) {
                // Reschedule because the timer requires repeating.
                // Since we will query the timers' time points before sleeping,
                // we do not call wakeUp() here.
                schedule(*task);
            }
        }
        performWork();
    }
}

void RunLoop::run()
{
    RunLoop::current().runImpl(RunMode::Drain);
}

void RunLoop::iterate()
{
    RunLoop::current().runImpl(RunMode::Iterate);
}

void RunLoop::setWakeUpCallback(WTF::Function<void()>&& function)
{
    RunLoop::current().m_wakeUpCallback = WTFMove(function);
}

// RunLoop operations are thread-safe. These operations can be called from outside of the RunLoop's thread.
// For example, WorkQueue::{dispatch, dispatchAfter} call the operations of the WorkQueue thread's RunLoop
// from the caller's thread.

void RunLoop::stop()
{
    Locker locker { m_loopLock };
    if (m_mainLoops.isEmpty())
        return;

    Status* status = m_mainLoops.last();
    if (*status != Status::Stopping) {
        *status = Status::Stopping;
        m_readyToRun.notifyOne();
    }
}

void RunLoop::wakeUpWithLock()
{
    m_pendingTasks = true;
#if PLATFORM(HBD)
    if (m_wakeUpPipe[1] != -1) {
        char byte = 1;
        ssize_t ignored = ::write(m_wakeUpPipe[1], &byte, sizeof(byte));
        (void)ignored;
    }
#endif
    m_readyToRun.notifyOne();

    if (m_wakeUpCallback)
        m_wakeUpCallback();
}

void RunLoop::wakeUp()
{
    Locker locker { m_loopLock };
    wakeUpWithLock();
}

RunLoop::CycleResult RunLoop::cycle(RunLoopMode)
{
    iterate();
    return CycleResult::Continue;
}

void RunLoop::scheduleWithLock(Ref<TimerBase::ScheduledTask>&& task)
{
    m_schedules.append(task.ptr());
    std::push_heap(m_schedules.begin(), m_schedules.end(), TimerBase::ScheduledTask::EarliestSchedule());
}

void RunLoop::schedule(Ref<TimerBase::ScheduledTask>&& task)
{
    Locker locker { m_loopLock };
    scheduleWithLock(WTFMove(task));
}

void RunLoop::scheduleAndWakeUpWithLock(Ref<TimerBase::ScheduledTask>&& task)
{
    scheduleWithLock(WTFMove(task));
    wakeUpWithLock();
}

#if PLATFORM(HBD)
uint64_t RunLoop::addFileDescriptorMonitor(int fd, int events, Function<void(int)>&& callback)
{
    Locker locker { m_loopLock };
    uint64_t identifier = m_nextFileDescriptorMonitorID++;
    m_fileDescriptorMonitors.set(identifier, adoptRef(*new FileDescriptorMonitor(fd, events, WTFMove(callback))));
    wakeUpWithLock();
    return identifier;
}

void RunLoop::removeFileDescriptorMonitor(uint64_t identifier)
{
    Locker locker { m_loopLock };
    m_fileDescriptorMonitors.remove(identifier);
    wakeUpWithLock();
}
#endif

// Since RunLoop does not own the registered TimerBase,
// TimerBase and its owner should manage these lifetime.
RunLoop::TimerBase::TimerBase(RunLoop& runLoop)
    : m_runLoop(runLoop)
    , m_scheduledTask(nullptr)
{
}

RunLoop::TimerBase::~TimerBase()
{
    Locker locker { m_runLoop->m_loopLock };
    stopWithLock();
}

void RunLoop::TimerBase::start(Seconds interval, bool repeating)
{
    Locker locker { m_runLoop->m_loopLock };
    stopWithLock();
    m_scheduledTask = ScheduledTask::create([this] {
        fired();
    }, interval, repeating);
    m_runLoop->scheduleAndWakeUpWithLock(*m_scheduledTask);
}

void RunLoop::TimerBase::stopWithLock()
{
    if (m_scheduledTask) {
        m_scheduledTask->deactivate();
        m_scheduledTask = nullptr;
    }
}

void RunLoop::TimerBase::stop()
{
    Locker locker { m_runLoop->m_loopLock };
    stopWithLock();
}

bool RunLoop::TimerBase::isActive() const
{
    Locker locker { m_runLoop->m_loopLock };
    return isActiveWithLock();
}

bool RunLoop::TimerBase::isActiveWithLock() const
{
    return m_scheduledTask && m_scheduledTask->isActive();
}

Seconds RunLoop::TimerBase::secondsUntilFire() const
{
    Locker locker { m_runLoop->m_loopLock };
    if (isActiveWithLock())
        return std::max<Seconds>(m_scheduledTask->scheduledTimePoint() - MonotonicTime::now(), 0_s);
    return 0_s;
}

} // namespace WTF
