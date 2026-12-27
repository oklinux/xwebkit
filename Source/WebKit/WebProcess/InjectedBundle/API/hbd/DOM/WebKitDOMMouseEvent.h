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

#ifndef WebKitDOMMouseEvent_h
#define WebKitDOMMouseEvent_h

#include <webkit2/WebKitDefines.h>
#include <webkitdom/WebKitDOMUIEvent.h>
#include <webkitdom/webkitdomdefines.h>

G_BEGIN_DECLS

#define WEBKIT_DOM_TYPE_MOUSE_EVENT            (webkit_dom_mouse_event_get_type())
#define WEBKIT_DOM_MOUSE_EVENT(obj)            (G_TYPE_CHECK_INSTANCE_CAST((obj), WEBKIT_DOM_TYPE_MOUSE_EVENT, WebKitDOMMouseEvent))
#define WEBKIT_DOM_MOUSE_EVENT_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST((klass),  WEBKIT_DOM_TYPE_MOUSE_EVENT, WebKitDOMMouseEventClass)
#define WEBKIT_DOM_IS_MOUSE_EVENT(obj)         (G_TYPE_CHECK_INSTANCE_TYPE((obj), WEBKIT_DOM_TYPE_MOUSE_EVENT))
#define WEBKIT_DOM_IS_MOUSE_EVENT_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE((klass),  WEBKIT_DOM_TYPE_MOUSE_EVENT))
#define WEBKIT_DOM_MOUSE_EVENT_GET_CLASS(obj)  (G_TYPE_INSTANCE_GET_CLASS((obj),  WEBKIT_DOM_TYPE_MOUSE_EVENT, WebKitDOMMouseEventClass))

struct _WebKitDOMMouseEvent {
    WebKitDOMUIEvent parent_instance;
};

struct _WebKitDOMMouseEventClass {
    WebKitDOMUIEventClass parent_class;
};

WEBKIT_DEPRECATED GType
webkit_dom_mouse_event_get_type(void);

/**
 * webkit_dom_mouse_event_init_mouse_event:
 * @self: A #WebKitDOMMouseEvent
 * @type: A #gchar
 * @canBubble: A #gboolean
 * @cancelable: A #gboolean
 * @view: A #WebKitDOMDOMWindow
 * @detail: A #glong
 * @screenX: A #glong
 * @screenY: A #glong
 * @clientX: A #glong
 * @clientY: A #glong
 * @ctrlKey: A #gboolean
 * @altKey: A #gboolean
 * @shiftKey: A #gboolean
 * @metaKey: A #gboolean
 * @button: A #gushort
 * @relatedTarget: A #WebKitDOMEventTarget
 *
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED void
webkit_dom_mouse_event_init_mouse_event(WebKitDOMMouseEvent* self, const gchar* type, gboolean canBubble, gboolean cancelable, WebKitDOMDOMWindow* view, glong detail, glong screenX, glong screenY, glong clientX, glong clientY, gboolean ctrlKey, gboolean altKey, gboolean shiftKey, gboolean metaKey, gushort button, WebKitDOMEventTarget* relatedTarget);

/**
 * webkit_dom_mouse_event_get_screen_x:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_screen_x(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_screen_y:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_screen_y(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_client_x:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_client_x(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_client_y:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_client_y(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_ctrl_key:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_mouse_event_get_ctrl_key(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_shift_key:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_mouse_event_get_shift_key(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_alt_key:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_mouse_event_get_alt_key(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_meta_key:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #gboolean
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gboolean
webkit_dom_mouse_event_get_meta_key(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_button:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #gushort
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED gushort
webkit_dom_mouse_event_get_button(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_related_target:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: (transfer full): A #WebKitDOMEventTarget
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMEventTarget*
webkit_dom_mouse_event_get_related_target(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_offset_x:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_offset_x(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_offset_y:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_offset_y(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_x:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_x(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_y:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: A #glong
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED glong
webkit_dom_mouse_event_get_y(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_from_element:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: (transfer none): A #WebKitDOMNode
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMNode*
webkit_dom_mouse_event_get_from_element(WebKitDOMMouseEvent* self);

/**
 * webkit_dom_mouse_event_get_to_element:
 * @self: A #WebKitDOMMouseEvent
 *
 * Returns: (transfer none): A #WebKitDOMNode
 *
 * Deprecated: 2.22: Use JavaScriptCore API instead
**/
WEBKIT_DEPRECATED WebKitDOMNode*
webkit_dom_mouse_event_get_to_element(WebKitDOMMouseEvent* self);

G_END_DECLS

#endif /* WebKitDOMMouseEvent_h */
