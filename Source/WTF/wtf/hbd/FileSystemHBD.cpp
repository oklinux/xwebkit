/*
 * POSIX file system backend for the HBD port (no GIO/GFile dependency).
 */
#include "config.h"
#include <wtf/FileSystem.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wtf/UUID.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

namespace WTF {

namespace FileSystemImpl {

String stringFromFileSystemRepresentation(const char* representation)
{
    if (!representation)
        return { };
    return String::fromUTF8(representation);
}

CString fileSystemRepresentation(const String& path)
{
    if (path.isNull())
        return { };
    if (path.isEmpty())
        return CString("");
    return path.utf8();
}

bool validRepresentation(const CString& representation)
{
    auto* data = representation.data();
    return !!data && data[0] != '\0';
}

String filenameForDisplay(const String& string)
{
    return string;
}

std::optional<uint64_t> fileSize(PlatformFileHandle handle)
{
    struct stat st;
    if (fstat(handle, &st))
        return std::nullopt;
    if (st.st_size < 0)
        return std::nullopt;
    return static_cast<uint64_t>(st.st_size);
}

std::optional<WallTime> fileCreationTime(const String& path)
{
    struct stat st;
    if (stat(fileSystemRepresentation(path).data(), &st))
        return std::nullopt;
#if defined(__linux__)
    if (st.st_ctim.tv_sec)
        return WallTime::fromRawSeconds(static_cast<double>(st.st_ctim.tv_sec) + static_cast<double>(st.st_ctim.tv_nsec) / 1e9);
#endif
    return std::nullopt;
}

static String temporaryDirectory()
{
    const char* tmp = getenv("TMPDIR");
    if (!tmp || !*tmp)
        tmp = "/tmp";
    return String::fromUTF8(tmp);
}

String openTemporaryFile(const String& prefix, PlatformFileHandle& handle, const String& suffix)
{
    String path = FileSystem::pathByAppendingComponent(temporaryDirectory(), makeString(prefix, createCanonicalUUIDString(), suffix));
    auto filename = fileSystemRepresentation(path);
    if (!validRepresentation(filename)) {
        handle = invalidPlatformFileHandle;
        return String();
    }
    handle = ::open(filename.data(), O_RDWR | O_CREAT | O_EXCL, 0600);
    if (handle < 0) {
        handle = invalidPlatformFileHandle;
        return String();
    }
    return path;
}

PlatformFileHandle openFile(const String& path, FileOpenMode mode, FileAccessPermission permission, bool failIfFileExists)
{
    auto filename = fileSystemRepresentation(path);
    if (!validRepresentation(filename))
        return invalidPlatformFileHandle;

    int flags = 0;
    if (failIfFileExists)
        flags = O_RDWR | O_CREAT | O_EXCL;
    else if (mode == FileOpenMode::Read)
        flags = O_RDONLY;
    else
        flags = O_RDWR | O_CREAT;

    mode_t modeBits = (permission == FileAccessPermission::All) ? 0666 : 0600;
    int fd = ::open(filename.data(), flags, modeBits);
    return fd < 0 ? invalidPlatformFileHandle : fd;
}

void closeFile(PlatformFileHandle& handle)
{
    if (isHandleValid(handle))
        ::close(handle);
    handle = invalidPlatformFileHandle;
}

long long seekFile(PlatformFileHandle handle, long long offset, FileSeekOrigin origin)
{
    int whence = SEEK_SET;
    switch (origin) {
    case FileSeekOrigin::Beginning:
        whence = SEEK_SET;
        break;
    case FileSeekOrigin::Current:
        whence = SEEK_CUR;
        break;
    case FileSeekOrigin::End:
        whence = SEEK_END;
        break;
    default:
        ASSERT_NOT_REACHED();
    }
    off_t result = ::lseek(handle, static_cast<off_t>(offset), whence);
    return result == static_cast<off_t>(-1) ? -1 : static_cast<long long>(result);
}

bool truncateFile(PlatformFileHandle handle, long long offset)
{
    return ::ftruncate(handle, static_cast<off_t>(offset)) == 0;
}

int writeToFile(PlatformFileHandle handle, const void* data, int length)
{
    if (!length)
        return 0;
    const char* bytes = static_cast<const char*>(data);
    int total = 0;
    while (total < length) {
        ssize_t written = ::write(handle, bytes + total, static_cast<size_t>(length - total));
        if (written < 0) {
            if (errno == EINTR)
                continue;
            return total ? total : -1;
        }
        if (!written)
            break;
        total += static_cast<int>(written);
    }
    return total;
}

int readFromFile(PlatformFileHandle handle, void* data, int length)
{
    char* bytes = static_cast<char*>(data);
    while (true) {
        ssize_t bytesRead = ::read(handle, bytes, static_cast<size_t>(length));
        if (bytesRead < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        return static_cast<int>(bytesRead);
    }
}

std::optional<int32_t> getFileDeviceId(const CString& fsFile)
{
    struct stat st;
    if (stat(fsFile.data(), &st))
        return std::nullopt;
    return static_cast<int32_t>(st.st_dev);
}

std::optional<uint32_t> volumeFileBlockSize(const String&)
{
    return std::nullopt;
}

#if USE(FILE_LOCK)
bool lockFile(PlatformFileHandle handle, OptionSet<FileLockMode> lockMode)
{
    return flock(handle, lockMode.toRaw()) != -1;
}

bool unlockFile(PlatformFileHandle handle)
{
    return flock(handle, LOCK_UN) != -1;
}
#endif

} // namespace FileSystemImpl
} // namespace WTF
