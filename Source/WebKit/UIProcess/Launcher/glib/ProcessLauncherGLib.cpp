/*
 * Copyright (C) 2010 Apple Inc. All rights reserved.
 * Portions Copyright (c) 2010 Motorola Mobility, Inc.  All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY MOTOROLA INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL MOTOROLA INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ProcessLauncher.h"

#include "Connection.h"
#include "ProcessExecutablePath.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <wtf/FileSystem.h>
#include <wtf/RunLoop.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

void ProcessLauncher::launchProcess()
{
    IPC::Connection::SocketPair socketPair = IPC::Connection::createPlatformConnection(IPC::Connection::ConnectionOptions::SetCloexecOnServer);

    String executablePath;
    switch (m_launchOptions.processType) {
    case ProcessLauncher::ProcessType::Web:
        executablePath = executablePathOfWebProcess();
        break;
    case ProcessLauncher::ProcessType::Network:
        executablePath = executablePathOfNetworkProcess();
        break;
#if ENABLE(GPU_PROCESS)
    case ProcessLauncher::ProcessType::GPU:
        executablePath = executablePathOfGPUProcess();
        break;
#endif
    default:
        ASSERT_NOT_REACHED();
        close(socketPair.client);
        close(socketPair.server);
        return;
    }

    CString realExecutablePath = FileSystem::fileSystemRepresentation(executablePath);
    CString processIdentifier = String::number(m_launchOptions.processIdentifier.toUInt64()).utf8();
    CString webkitSocket = String::number(socketPair.client).utf8();

    Vector<CString> argStrings;
#if ENABLE(DEVELOPER_MODE)
    if (!m_launchOptions.processCmdPrefix.isNull()) {
        for (auto& arg : m_launchOptions.processCmdPrefix.split(' '))
            argStrings.append(arg.utf8());
    }
#endif
    argStrings.append(realExecutablePath);
    argStrings.append(processIdentifier);
    argStrings.append(webkitSocket);
#if ENABLE(DEVELOPER_MODE)
    if (m_launchOptions.processType == ProcessLauncher::ProcessType::Web && m_client && m_client->shouldConfigureJSCForTesting())
        argStrings.append(CString("--configure-jsc-for-testing"));
#endif

    Vector<char*> argv;
    argv.reserveInitialCapacity(argStrings.size() + 1);
    for (auto& arg : argStrings)
        argv.append(const_cast<char*>(arg.data()));
    argv.append(nullptr);

    // HBD uses a direct fork/exec launcher instead of GSubprocess/GIO.
    pid_t pid = fork();
    if (pid < 0) {
        close(socketPair.client);
        close(socketPair.server);
        return;
    }

    if (!pid) {
        close(socketPair.server);
        // Keep the child end of the IPC socket on the expected descriptor number,
        // but clear FD_CLOEXEC so it survives exec.
        fcntl(socketPair.client, F_SETFD, 0);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(socketPair.client);
    fcntl(socketPair.server, F_SETFD, FD_CLOEXEC);

    m_processIdentifier = static_cast<ProcessID>(pid);
    RELEASE_ASSERT(m_processIdentifier);

    RunLoop::main().dispatch([protectedThis = makeRef(*this), this, serverSocket = socketPair.server] {
        didFinishLaunchingProcess(m_processIdentifier, serverSocket);
    });
}

void ProcessLauncher::terminateProcess()
{
    if (m_isLaunching) {
        invalidate();
        return;
    }

    if (!m_processIdentifier)
        return;

    kill(m_processIdentifier, SIGKILL);
    m_processIdentifier = 0;
}

void ProcessLauncher::platformInvalidate()
{
}

} // namespace WebKit
