#pragma once

#include "CallbackID.h"
#include "PrintInfo.h"
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>

namespace WebCore {
class PrintContext;
class ResourceError;
};

namespace WebKit {

class WebPage;

// HBD: printing is not implemented; this lightweight stub avoids GLib/Gtk print dependencies.
class WebPrintOperationGtk : public RefCounted<WebPrintOperationGtk> {
public:
    static RefPtr<WebPrintOperationGtk> create(WebPage*, const PrintInfo&);
    virtual ~WebPrintOperationGtk();

    void disconnectFromPage() { }

    virtual void startPrint(WebCore::PrintContext*, CallbackID) = 0;
};

} // namespace WebKit
