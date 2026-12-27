/*
 * GMainContext/GMainLoop/GSource GRefPtr specializations for HBD.
 * Kept in a separate object so non-main-loop users do not pull in other GObject types.
 */
#include "config.h"
#include <wtf/glib/GRefPtr.h>

#if USE(GLIB)

#include <glib.h>

namespace WTF {

template <> GMainContext* refGPtr(GMainContext* ptr)
{
    if (ptr)
        g_main_context_ref(ptr);
    return ptr;
}

template <> void derefGPtr(GMainContext* ptr)
{
    if (ptr)
        g_main_context_unref(ptr);
}

template <> GMainLoop* refGPtr(GMainLoop* ptr)
{
    if (ptr)
        g_main_loop_ref(ptr);
    return ptr;
}

template <> void derefGPtr(GMainLoop* ptr)
{
    if (ptr)
        g_main_loop_unref(ptr);
}

template <> GSource* refGPtr(GSource* ptr)
{
    if (ptr)
        g_source_ref(ptr);
    return ptr;
}

template <> void derefGPtr(GSource* ptr)
{
    if (ptr)
        g_source_unref(ptr);
}


} // namespace WTF

#endif // USE(GLIB)
