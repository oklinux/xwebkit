#include "config.h"
#include "CurlSSLHandle.h"

#if USE(CURL)

#include <unistd.h>

namespace WebCore {

void CurlSSLHandle::platformInitialize()
{
    const char* envBundle = getenv("CURL_CA_BUNDLE");
    if (envBundle && *envBundle) {
        setCACertPath(String::fromUTF8(envBundle));
        return;
    }

    const char* systemBundle = "/etc/ssl/certs/ca-certificates.crt";
    if (access(systemBundle, R_OK) == 0)
        setCACertPath(String::fromUTF8(systemBundle));
}

} // namespace WebCore

#endif
