/* 
 * Copyright (C) 2020, 2023 Beijing FMSoft Technologies Co., Ltd.
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 * 
 * Or,
 * 
 * As this component is a program released under LGPLv3, which claims
 * explicitly that the program could be modified by any end user
 * even if the program is conveyed in non-source form on the system it runs.
 * Generally, if you distribute this program in embedded devices,
 * you might not satisfy this condition. Under this situation or you can
 * not accept any condition of LGPLv3, you need to get a commercial license
 * from FMSoft, along with a patent license for the patents owned by FMSoft.
 * 
 * If you have got a commercial/patent license of this program, please use it
 * under the terms and conditions of the commercial license.
 * 
 * For more information about the commercial license and patent license,
 * please refer to
 * <https://hybridos.fmsoft.cn/blog/hybridos-licensing-policy/>.
 * 
 * Also note that the LGPLv3 license does not apply to any entity in the
 * Exception List published by Beijing FMSoft Technologies Co., Ltd.
 * 
 * If you are or the entity you represent is listed in the Exception List,
 * the above open source or free software license does not apply to you
 * or the entity you represent. Regardless of the purpose, you should not
 * use the software in any way whatsoever, including but not limited to
 * downloading, viewing, copying, distributing, compiling, and running.
 * If you have already downloaded it, you MUST destroy all of its copies.
 * 
 * The Exception List is published by FMSoft and may be updated
 * from time to time. For more information, please see
 * <https://www.fmsoft.cn/exception-list>.
 */ 

#if !defined(__WEBKIT2_H_INSIDE__) && !defined(WEBKIT2_COMPILATION) && !defined(__WEBKIT_WEB_EXTENSION_H_INSIDE__)
#error "Only <webkit2/webkit2.h> can be included directly."
#endif

#ifndef WebKitDefines_h
#define WebKitDefines_h

/* HBD: self-contained GObject/GLib API declarations; no GLib headers required. */
#ifdef __cplusplus
#define G_BEGIN_DECLS extern "C" {
#define G_END_DECLS }
#else
#define G_BEGIN_DECLS
#define G_END_DECLS
#endif
typedef char gchar;
typedef int gint;
typedef unsigned int guint;
typedef int gboolean;
typedef void* gpointer;
typedef unsigned long GType;
typedef unsigned int GQuark;
typedef long long GTimeSpan;
typedef void (*GDestroyNotify)(gpointer);
typedef void (*GCallback)(void);
typedef struct _GAsyncResult GAsyncResult;
typedef struct _GError GError;
typedef struct _GCancellable GCancellable;
typedef struct _GList GList;
typedef struct _GVariant GVariant;
typedef struct _GBytes GBytes;
typedef struct _GClosure GClosure;
typedef struct _GHashTable GHashTable;
typedef struct _GParamSpec GParamSpec;
typedef struct _GTypeInterface GTypeInterface;
typedef struct _GDateTime GDateTime;
typedef struct _GFile GFile;
typedef struct _GAction GAction;
typedef struct _GUnixFDList GUnixFDList;
typedef struct _GTlsCertificate GTlsCertificate;
typedef struct _GInputStream GInputStream;
typedef struct _GObject { gpointer _hbd_reserved; } GObject;
typedef struct _GObjectClass { gpointer _hbd_reserved; } GObjectClass;
typedef struct _GInitiallyUnowned { GObject parent; } GInitiallyUnowned;
typedef struct _GInitiallyUnownedClass { GObjectClass parent_class; } GInitiallyUnownedClass;
typedef void (*GAsyncReadyCallback)(GObject*, GAsyncResult*, gpointer);
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define G_TYPE_CHECK_INSTANCE_CAST(obj, type, ctype) ((ctype*)(obj))
#define G_TYPE_CHECK_INSTANCE_TYPE(obj, type) ((obj) != nullptr)
#define G_TYPE_CHECK_CLASS_CAST(klass, type, ctype) ((ctype*)(klass))
#define G_TYPE_CHECK_CLASS_TYPE(klass, type) ((klass) != nullptr)
#define G_TYPE_INSTANCE_GET_CLASS(obj, type, ctype) ((ctype*)nullptr)
#define G_TYPE_INSTANCE_GET_INTERFACE(obj, type, ctype) ((ctype*)nullptr)
#define G_DEFINE_AUTOPTR_CLEANUP_FUNC(Type, func) typedef Type* Type##_autoptr
#define G_DEPRECATED
#define G_DEPRECATED_FOR(f)
#define G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#define G_GNUC_END_IGNORE_DEPRECATIONS

#ifdef G_OS_WIN32
#    ifdef BUILDING_WEBKIT
#        define WEBKIT_API __declspec(dllexport)
#    else
#        define WEBKIT_API __declspec(dllimport)
#    endif
#else
#    define WEBKIT_API __attribute__((visibility("default")))
#endif

#define WEBKIT_DEPRECATED WEBKIT_API G_DEPRECATED
#define WEBKIT_DEPRECATED_FOR(f) WEBKIT_API G_DEPRECATED_FOR(f)

#endif /* WebKitDefines_h */
