/* 
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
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

#if !defined(__WEBKITDOM_H_INSIDE__) && !defined(BUILDING_WEBKIT)
#error "Only <webkitdom/webkitdom.h> can be included directly."
#endif

#ifndef WebKitDOMHTMLDocument_h
#define WebKitDOMHTMLDocument_h

#include <webkit2/WebKitDefines.h>
#include <webkitdom/WebKitDOMDocument.h>
#include <webkitdom/webkitdomdefines.h>

G_BEGIN_DECLS

#define WEBKIT_DOM_TYPE_HTML_DOCUMENT            (webkit_dom_html_document_get_type())
#define WEBKIT_DOM_HTML_DOCUMENT(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_DOM_TYPE_HTML_DOCUMENT, WebKitDOMHTMLDocument))
#define WEBKIT_DOM_HTML_DOCUMENT_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_DOM_TYPE_HTML_DOCUMENT, WebKitDOMHTMLDocumentClass)
#define WEBKIT_DOM_IS_HTML_DOCUMENT(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_DOM_TYPE_HTML_DOCUMENT))
#define WEBKIT_DOM_IS_HTML_DOCUMENT_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_DOM_TYPE_HTML_DOCUMENT))
#define WEBKIT_DOM_HTML_DOCUMENT_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_DOM_TYPE_HTML_DOCUMENT, WebKitDOMHTMLDocumentClass))

struct _WebKitDOMHTMLDocument {
    WebKitDOMDocument parent_instance;
};

struct _WebKitDOMHTMLDocumentClass {
    WebKitDOMDocumentClass parent_class;
};

WEBKIT_DEPRECATED GType
webkit_dom_html_document_get_type(void);

/**
 * webkit_dom_html_document_close:
 * @self: A #WebKitDOMHTMLDocument
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_close(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_clear:
 * @self: A #WebKitDOMHTMLDocument
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_clear(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_capture_events:
 * @self: A #WebKitDOMHTMLDocument
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_capture_events(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_release_events:
 * @self: A #WebKitDOMHTMLDocument
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_release_events(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_get_width:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_document_get_width(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_get_height:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_document_get_height(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_get_dir:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_dir(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_dir:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_dir(WebKitDOMHTMLDocument* self, const gchar* value);

/**
 * webkit_dom_html_document_get_bg_color:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_bg_color(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_bg_color:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_bg_color(WebKitDOMHTMLDocument* self, const gchar* value);

/**
 * webkit_dom_html_document_get_fg_color:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_fg_color(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_fg_color:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_fg_color(WebKitDOMHTMLDocument* self, const gchar* value);

/**
 * webkit_dom_html_document_get_alink_color:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_alink_color(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_alink_color:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_alink_color(WebKitDOMHTMLDocument* self, const gchar* value);

/**
 * webkit_dom_html_document_get_link_color:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_link_color(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_link_color:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_link_color(WebKitDOMHTMLDocument* self, const gchar* value);

/**
 * webkit_dom_html_document_get_vlink_color:
 * @self: A #WebKitDOMHTMLDocument
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_document_get_vlink_color(WebKitDOMHTMLDocument* self);

/**
 * webkit_dom_html_document_set_vlink_color:
 * @self: A #WebKitDOMHTMLDocument
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_document_set_vlink_color(WebKitDOMHTMLDocument* self, const gchar* value);

G_END_DECLS

#endif /* WebKitDOMHTMLDocument_h */
