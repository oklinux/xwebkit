/*
 * Copyright (C) 2008 Collabora Ltd.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "config.h"
#include "SharedBuffer.h"

#include <wtf/glib/GUniquePtr.h>
#include <wtf/text/CString.h>
#include <wtf/Vector.h>

#include <glib.h>

#if PLATFORM(HBD)
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace WebCore {

SharedBuffer::SharedBuffer(GBytes* bytes)
{
    ASSERT(bytes);
    m_size = g_bytes_get_size(bytes);
    m_segments.append({ 0, DataSegment::create(GRefPtr<GBytes>(bytes)) });
}

Ref<SharedBuffer> SharedBuffer::create(GBytes* bytes)
{
    return adoptRef(*new SharedBuffer(bytes));
}

GRefPtr<GBytes> SharedBuffer::createGBytes() const
{
    ref();
    GRefPtr<GBytes> bytes = adoptGRef(g_bytes_new_with_free_func(data(), size(), [](gpointer data) {
        static_cast<SharedBuffer*>(data)->deref();
    }, const_cast<SharedBuffer*>(this)));
    return bytes;
}

RefPtr<SharedBuffer> SharedBuffer::createFromReadingFile(const String& filePath)
{
    if (filePath.isEmpty())
        return nullptr;

    CString filename = FileSystem::fileSystemRepresentation(filePath);
#if PLATFORM(HBD)
    int fd = ::open(filename.data(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        LOG_ERROR("Failed to open file %s", FileSystem::filenameForDisplay(filePath).utf8().data());
        return nullptr;
    }
    struct stat st;
    if (::fstat(fd, &st) < 0 || st.st_size < 0) {
        ::close(fd);
        LOG_ERROR("Failed to stat file %s", FileSystem::filenameForDisplay(filePath).utf8().data());
        return nullptr;
    }
    Vector<uint8_t> contents;
    contents.grow(static_cast<size_t>(st.st_size));
    size_t totalRead = 0;
    while (totalRead < contents.size()) {
        ssize_t numRead = ::read(fd, contents.data() + totalRead, contents.size() - totalRead);
        if (numRead < 0) {
            if (errno == EINTR)
                continue;
            ::close(fd);
            LOG_ERROR("Failed to fully read contents of file %s", FileSystem::filenameForDisplay(filePath).utf8().data());
            return nullptr;
        }
        if (!numRead)
            break;
        totalRead += static_cast<size_t>(numRead);
    }
    ::close(fd);
    if (totalRead != contents.size()) {
        LOG_ERROR("Failed to fully read contents of file %s", FileSystem::filenameForDisplay(filePath).utf8().data());
        return nullptr;
    }
    return SharedBuffer::create(contents.data(), contents.size());
#else
    GUniqueOutPtr<gchar> contents;
    gsize size;
    GUniqueOutPtr<GError> error;
    if (!g_file_get_contents(filename.data(), &contents.outPtr(), &size, &error.outPtr())) {
        LOG_ERROR("Failed to fully read contents of file %s - %s", FileSystem::filenameForDisplay(filePath).utf8().data(), error->message);
        return nullptr;
    }

    return SharedBuffer::create(contents.get(), size);
#endif
}

} // namespace WebCore
