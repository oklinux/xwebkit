/*
 * HBD low power mode notifier: no UPower/GDBus dependency.
 */
#include "config.h"
#include "LowPowerModeNotifier.h"

namespace WebCore {

LowPowerModeNotifier::LowPowerModeNotifier(LowPowerModeChangeCallback&& callback)
    : m_callback(WTFMove(callback))
{
}

LowPowerModeNotifier::~LowPowerModeNotifier() = default;

bool LowPowerModeNotifier::isLowPowerModeEnabled() const
{
    return false;
}

} // namespace WebCore
