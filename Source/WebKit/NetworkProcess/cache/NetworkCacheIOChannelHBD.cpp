/*
 * POSIX implementation of the NetworkCache IOChannel for xwebkit/HBD.
 * Replaces the GLib GFile/GInputStream/GOutputStream path with pread/pwrite.
 */

#include "config.h"
#include "NetworkCacheIOChannel.h"

#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>
#include <wtf/WorkQueue.h>

namespace WebKit {
namespace NetworkCache {

IOChannel::IOChannel(String&& filePath, Type type, std::optional<WorkQueue::QOS>)
    : m_path(WTFMove(filePath))
    , m_type(type)
{
    auto path = FileSystem::fileSystemRepresentation(m_path);
    int flags = O_CLOEXEC;
    switch (type) {
    case Type::Read:
        flags |= O_RDONLY;
        break;
    case Type::Write:
        flags |= O_RDWR | O_CREAT;
        break;
    case Type::Create:
        ::unlink(path.data());
        flags |= O_RDWR | O_CREAT | O_TRUNC;
        break;
    }
    m_fileDescriptor = ::open(path.data(), flags, 0600);
}

IOChannel::~IOChannel()
{
    if (FileSystem::isHandleValid(m_fileDescriptor))
        FileSystem::closeFile(m_fileDescriptor);
    m_fileDescriptor = FileSystem::invalidPlatformFileHandle;
}

void IOChannel::read(size_t offset, size_t size, WorkQueue& queue, Function<void(Data&, int error)>&& completionHandler)
{
    queue.dispatch([this, protectedThis = makeRef(*this), offset, size, completionHandler = WTFMove(completionHandler)] {
        if (!FileSystem::isHandleValid(m_fileDescriptor)) {
            Data data;
            completionHandler(data, -1);
            return;
        }

        struct stat st;
        if (::fstat(m_fileDescriptor, &st) || st.st_size < 0) {
            Data data;
            completionHandler(data, -1);
            return;
        }
        size_t fileSize = static_cast<size_t>(st.st_size);
        if (offset >= fileSize || !size) {
            Data data;
            completionHandler(data, 0);
            return;
        }
        size_t readSize = std::min(size, fileSize - offset);
        Vector<uint8_t> buffer(readSize);
        size_t done = 0;
        while (done < readSize) {
            ssize_t n = ::pread(m_fileDescriptor, buffer.data() + done, readSize - done, static_cast<off_t>(offset + done));
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                Data data;
                completionHandler(data, -1);
                return;
            }
            if (!n)
                break;
            done += static_cast<size_t>(n);
        }
        buffer.shrink(done);
        Data data(WTFMove(buffer));
        completionHandler(data, 0);
    });
}

void IOChannel::write(size_t offset, const Data& data, WorkQueue& queue, Function<void(int error)>&& completionHandler)
{
    queue.dispatch([this, protectedThis = makeRef(*this), offset, data, completionHandler = WTFMove(completionHandler)] {
        if (!FileSystem::isHandleValid(m_fileDescriptor)) {
            completionHandler(-1);
            return;
        }
        size_t done = 0;
        while (done < data.size()) {
            ssize_t n = ::pwrite(m_fileDescriptor, data.data() + done, data.size() - done, static_cast<off_t>(offset + done));
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                completionHandler(-1);
                return;
            }
            if (!n) {
                completionHandler(-1);
                return;
            }
            done += static_cast<size_t>(n);
        }
        completionHandler(0);
    });
}

} // namespace NetworkCache
} // namespace WebKit
