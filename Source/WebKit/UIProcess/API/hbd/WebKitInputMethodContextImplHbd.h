/*
 * Copyright (C) 2019 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include "WebKitInputMethodContext.h"
#include <webkit2/WebKitDefines.h>

G_BEGIN_DECLS

#define WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD            (webkit_input_method_context_impl_hbd_get_type())
#define WEBKIT_INPUT_METHOD_CONTEXT_IMPL_HBD(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD, WebKitInputMethodContextImplHbd))
#define WEBKIT_IS_INPUT_METHOD_CONTEXT_IMPL_HBD(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD))
#define WEBKIT_INPUT_METHOD_CONTEXT_IMPL_HBD_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD, WebKitInputMethodContextImplHbdClass))
#define WEBKIT_IS_INPUT_METHOD_CONTEXT_IMPL_HBD_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD))
#define WEBKIT_INPUT_METHOD_CONTEXT_IMPL_HBD_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_TYPE_INPUT_METHOD_CONTEXT_IMPL_HBD, WebKitInputMethodContextImplHbdClass))

typedef struct _WebKitInputMethodContextImplHbd        WebKitInputMethodContextImplHbd;
typedef struct _WebKitInputMethodContextImplHbdClass   WebKitInputMethodContextImplHbdClass;
typedef struct _WebKitInputMethodContextImplHbdPrivate WebKitInputMethodContextImplHbdPrivate;

struct _WebKitInputMethodContextImplHbd {
    WebKitInputMethodContext parent;

    WebKitInputMethodContextImplHbdPrivate* priv;
};

struct _WebKitInputMethodContextImplHbdClass {
    WebKitInputMethodContextClass parentClass;
};

GType webkit_input_method_context_impl_hbd_get_type();
WebKitInputMethodContext* webkitInputMethodContextImplHbdNew();
void webkitInputMethodContextImplHbdSetClientWidget(WebKitInputMethodContextImplHbd*, HWND);

G_END_DECLS

