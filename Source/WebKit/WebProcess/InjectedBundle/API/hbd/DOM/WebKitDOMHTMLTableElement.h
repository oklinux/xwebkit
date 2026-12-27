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

#ifndef WebKitDOMHTMLTableElement_h
#define WebKitDOMHTMLTableElement_h

#include <webkit2/WebKitDefines.h>
#include <webkitdom/WebKitDOMHTMLElement.h>
#include <webkitdom/webkitdomdefines.h>

G_BEGIN_DECLS

#define WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT            (webkit_dom_html_table_element_get_type())
#define WEBKIT_DOM_HTML_TABLE_ELEMENT(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT, WebKitDOMHTMLTableElement))
#define WEBKIT_DOM_HTML_TABLE_ELEMENT_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT, WebKitDOMHTMLTableElementClass)
#define WEBKIT_DOM_IS_HTML_TABLE_ELEMENT(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT))
#define WEBKIT_DOM_IS_HTML_TABLE_ELEMENT_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT))
#define WEBKIT_DOM_HTML_TABLE_ELEMENT_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_DOM_TYPE_HTML_TABLE_ELEMENT, WebKitDOMHTMLTableElementClass))

struct _WebKitDOMHTMLTableElement {
    WebKitDOMHTMLElement parent_instance;
};

struct _WebKitDOMHTMLTableElementClass {
    WebKitDOMHTMLElementClass parent_class;
};

WEBKIT_DEPRECATED GType
webkit_dom_html_table_element_get_type(void);

/**
 * webkit_dom_html_table_element_create_t_head:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLElement*
webkit_dom_html_table_element_create_t_head(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_delete_t_head:
 * @self: A #WebKitDOMHTMLTableElement
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_delete_t_head(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_create_t_foot:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLElement*
webkit_dom_html_table_element_create_t_foot(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_delete_t_foot:
 * @self: A #WebKitDOMHTMLTableElement
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_delete_t_foot(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_create_caption:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLElement*
webkit_dom_html_table_element_create_caption(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_delete_caption:
 * @self: A #WebKitDOMHTMLTableElement
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_delete_caption(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_insert_row:
 * @self: A #WebKitDOMHTMLTableElement
 * @index: A #glong
 * @error: #GError
 *
 * Returns: (transfer none): A #WebKitDOMHTMLElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLElement*
webkit_dom_html_table_element_insert_row(WebKitDOMHTMLTableElement* self, glong index, GError** error);

/**
 * webkit_dom_html_table_element_delete_row:
 * @self: A #WebKitDOMHTMLTableElement
 * @index: A #glong
 * @error: #GError
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_delete_row(WebKitDOMHTMLTableElement* self, glong index, GError** error);

/**
 * webkit_dom_html_table_element_get_caption:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLTableCaptionElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLTableCaptionElement*
webkit_dom_html_table_element_get_caption(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_caption:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #WebKitDOMHTMLTableCaptionElement
 * @error: #GError
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_caption(WebKitDOMHTMLTableElement* self, WebKitDOMHTMLTableCaptionElement* value, GError** error);

/**
 * webkit_dom_html_table_element_get_t_head:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLTableSectionElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLTableSectionElement*
webkit_dom_html_table_element_get_t_head(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_t_head:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #WebKitDOMHTMLTableSectionElement
 * @error: #GError
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_t_head(WebKitDOMHTMLTableElement* self, WebKitDOMHTMLTableSectionElement* value, GError** error);

/**
 * webkit_dom_html_table_element_get_t_foot:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer none): A #WebKitDOMHTMLTableSectionElement
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLTableSectionElement*
webkit_dom_html_table_element_get_t_foot(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_t_foot:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #WebKitDOMHTMLTableSectionElement
 * @error: #GError
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_t_foot(WebKitDOMHTMLTableElement* self, WebKitDOMHTMLTableSectionElement* value, GError** error);

/**
 * webkit_dom_html_table_element_get_rows:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer full): A #WebKitDOMHTMLCollection
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLCollection*
webkit_dom_html_table_element_get_rows(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_get_t_bodies:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: (transfer full): A #WebKitDOMHTMLCollection
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMHTMLCollection*
webkit_dom_html_table_element_get_t_bodies(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_get_align:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_align(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_align:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_align(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_bg_color:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_bg_color(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_bg_color:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_bg_color(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_border:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_border(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_border:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_border(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_cell_padding:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_cell_padding(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_cell_padding:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_cell_padding(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_cell_spacing:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_cell_spacing(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_cell_spacing:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_cell_spacing(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_rules:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_rules(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_rules:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_rules(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_summary:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_summary(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_summary:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_summary(WebKitDOMHTMLTableElement* self, const gchar* value);

/**
 * webkit_dom_html_table_element_get_width:
 * @self: A #WebKitDOMHTMLTableElement
 *
 * Returns: A #gchar
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gchar*
webkit_dom_html_table_element_get_width(WebKitDOMHTMLTableElement* self);

/**
 * webkit_dom_html_table_element_set_width:
 * @self: A #WebKitDOMHTMLTableElement
 * @value: A #gchar
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_html_table_element_set_width(WebKitDOMHTMLTableElement* self, const gchar* value);

G_END_DECLS

#endif /* WebKitDOMHTMLTableElement_h */
