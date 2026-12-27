#include "config.h"
#include "WebProcessPool.h"

#include "NetworkProcessCreationParameters.h"
#include <string.h>

namespace WebKit {

static bool memoryPressureMonitorDisabled()
{
    static const char* disableMemoryPressureMonitor = getenv("WEBKIT_DISABLE_MEMORY_PRESSURE_MONITOR");
    return disableMemoryPressureMonitor && !strcmp(disableMemoryPressureMonitor, "1");
}

void WebProcessPool::platformInitializeNetworkProcess(NetworkProcessCreationParameters& parameters)
{
    if (memoryPressureMonitorDisabled())
        parameters.shouldSuppressMemoryPressureHandler = true;
}

} // namespace WebKit
