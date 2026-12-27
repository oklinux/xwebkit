#include "config.h"
#include "WebPrintOperationGtk.h"

namespace WebKit {

RefPtr<WebPrintOperationGtk> WebPrintOperationGtk::create(WebPage*, const PrintInfo&)
{
    return nullptr;
}

WebPrintOperationGtk::~WebPrintOperationGtk() = default;

} // namespace WebKit
