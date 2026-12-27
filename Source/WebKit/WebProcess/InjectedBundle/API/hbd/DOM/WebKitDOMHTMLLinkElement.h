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

#ifndef WebKitDOMHTMLLinkElement_h
#define WebKitDOMHTMLLinkElement_h

#include <webkit2/WebKitDefines.h>
#include <webkitdom/WebKitDOMHTMLElement.h>
#include <webkitdom/webkitdomdefines.h>

G_BEGIN_DECLS

#define WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT            (webkit_dom_html_link_element_get_type())
#define WEBKIT_DOM_HTML_LINK_ELEMENT(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT, WebKitDOMHTMLLinkElement))
#define WEBKIT_DOM_HTML_LINK_ELEMENT_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT, WebKitDOMHTMLLinkElementClass)
#define WEBKIT_DOM_IS_HTML_LINK_ELEMENT(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT))
#define WEBKIT_DOM_IS_HTML_LINK_ELEMENT_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT))
#define WEBKIT_DOM_HTML_LINK_ELEMENT_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_DOM_TYPE_HTML_LINK_ELEMENT, WebKitDOMHTMLLinkElementClass))

struct _WebKitDOMHTMLLinkElement {
    WebKitDOMHTMLElement parent_instance;
};

struct _WebKitDOMHTMLLinkElementClass {
    WebKitDOMHTMLElementClass parent_class;
};

WEBKIT_DEPRECATED GType
webkit_dom_html_link_element_get_type(void);

/**
 * webkit_dom_html_link_element_get_disabled:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_html_link_element_get_disabled(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_disabled:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gboolean
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_disabled(WebKitDOMHTMLLinkElement* self, gboolean value);

/**
 * webkit_dom_html_link_element_get_charset:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_charset(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_charset:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_charset(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_href:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_href(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_href:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_href(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_hreflang:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_hreflang(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_hreflang:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_hreflang(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_media:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_media(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_media:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_media(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_rel:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_rel(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_rel:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_rel(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_rev:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_rev(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_rev:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_rev(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_target:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_target(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_target:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_target(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_type_attr:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_link_element_get_type_attr(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_type_attr:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_type_attr(WebKitDOMHTMLLinkElement* self, const gchar* value);

/**
 * webkit_dom_html_link_element_get_sheet:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: (transfer full): A #WebKitDOMStyleSheet
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMStyleSheet*
webkit_dom_html_link_element_get_sheet(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_get_sizes:
 * @self: A #WebKitDOMHTMLLinkElement
 *
 * Returns: (transfer full): A #WebKitDOMDOMTokenList
 *
 * Since: 2.16
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMDOMTokenList*
webkit_dom_html_link_element_get_sizes(WebKitDOMHTMLLinkElement* self);

/**
 * webkit_dom_html_link_element_set_sizes:
 * @self: A #WebKitDOMHTMLLinkElement
 * @value: a #gchar
 *
 * Since: 2.16
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_link_element_set_sizes(WebKitDOMHTMLLinkElement* self, const gchar* value);

G_END_DECLS

#endif /* WebKitDOMHTMLLinkElement_h */
