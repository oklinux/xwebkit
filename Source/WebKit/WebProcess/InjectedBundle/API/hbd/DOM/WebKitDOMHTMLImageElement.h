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

#ifndef WebKitDOMHTMLImageElement_h
#define WebKitDOMHTMLImageElement_h

#include <webkit2/WebKitDefines.h>
#include <webkitdom/WebKitDOMHTMLElement.h>
#include <webkitdom/webkitdomdefines.h>

G_BEGIN_DECLS

#define WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT            (webkit_dom_html_image_element_get_type())
#define WEBKIT_DOM_HTML_IMAGE_ELEMENT(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT, WebKitDOMHTMLImageElement))
#define WEBKIT_DOM_HTML_IMAGE_ELEMENT_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT, WebKitDOMHTMLImageElementClass)
#define WEBKIT_DOM_IS_HTML_IMAGE_ELEMENT(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT))
#define WEBKIT_DOM_IS_HTML_IMAGE_ELEMENT_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT))
#define WEBKIT_DOM_HTML_IMAGE_ELEMENT_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_DOM_TYPE_HTML_IMAGE_ELEMENT, WebKitDOMHTMLImageElementClass))

struct _WebKitDOMHTMLImageElement {
    WebKitDOMHTMLElement parent_instance;
};

struct _WebKitDOMHTMLImageElementClass {
    WebKitDOMHTMLElementClass parent_class;
};

WEBKIT_DEPRECATED GType
webkit_dom_html_image_element_get_type(void);

/**
 * webkit_dom_html_image_element_get_name:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_name(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_name:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_name(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_align:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_align(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_align:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_align(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_alt:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_alt(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_alt:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_alt(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_border:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_border(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_border:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_border(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_height:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_height(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_height:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #glong
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_height(WebKitDOMHTMLImageElement* self, glong value);

/**
 * webkit_dom_html_image_element_get_hspace:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_hspace(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_hspace:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #glong
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_hspace(WebKitDOMHTMLImageElement* self, glong value);

/**
 * webkit_dom_html_image_element_get_is_map:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_html_image_element_get_is_map(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_is_map:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gboolean
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_is_map(WebKitDOMHTMLImageElement* self, gboolean value);

/**
 * webkit_dom_html_image_element_get_long_desc:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_long_desc(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_long_desc:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_long_desc(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_src:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_src(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_src:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_src(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_use_map:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_use_map(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_use_map:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_use_map(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_vspace:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_vspace(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_vspace:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #glong
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_vspace(WebKitDOMHTMLImageElement* self, glong value);

/**
 * webkit_dom_html_image_element_get_width:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_width(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_width:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #glong
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_width(WebKitDOMHTMLImageElement* self, glong value);

/**
 * webkit_dom_html_image_element_get_complete:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_html_image_element_get_complete(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_get_lowsrc:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_image_element_get_lowsrc(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_set_lowsrc:
 * @self: A #WebKitDOMHTMLImageElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_image_element_set_lowsrc(WebKitDOMHTMLImageElement* self, const gchar* value);

/**
 * webkit_dom_html_image_element_get_natural_height:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_natural_height(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_get_natural_width:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_natural_width(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_get_x:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_x(WebKitDOMHTMLImageElement* self);

/**
 * webkit_dom_html_image_element_get_y:
 * @self: A #WebKitDOMHTMLImageElement
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_html_image_element_get_y(WebKitDOMHTMLImageElement* self);

G_END_DECLS

#endif /* WebKitDOMHTMLImageElement_h */
