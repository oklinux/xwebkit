/* 
 * Copyright (C) 2019 ~ 2020, 2023 Beijing FMSoft Technologies Co., Ltd.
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

#ifndef __HIVIEW_CANVAS_H__
#define __HIVIEW_CANVAS_H__

#if ENABLE(HIVIEW_ELEMENT)

#include <stdint.h>

#ifndef __has_declspec_attribute
#define __has_declspec_attribute(x) 0
#endif

#undef HIVIEW_API
#if defined(WIN32) || defined(_WIN32) || defined(__CC_ARM) || defined(__ARMCC__) || (__has_declspec_attribute(dllimport) && __has_declspec_attribute(dllexport))
#if defined(BUILDING_WebKit)
#define HIVIEW_API __declspec(dllexport)
#else
#define HIVIEW_API __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define HIVIEW_API __attribute__((visibility("default")))
#else
#define HIVIEW_API
#endif

#define INVALID_HANDLE 0

#define LINE_BUTT_CAP    0
#define LINE_ROUND_CAP   1
#define LINE_SQUARE_CAP  2

#define LINE_MITER_JOIN  0
#define LINE_ROUND_JOIN  1
#define LINE_BEVEL_JOIN  2


#define TEXT_ALIGN_START   0
#define TEXT_ALIGN_END     1
#define TEXT_ALIGN_LEFT    2
#define TEXT_ALIGN_RIGHT   3
#define TEXT_ALIGN_CENTER  4

#define TEXT_BASELINE_TOP          0
#define TEXT_BASELINE_HANGING      1
#define TEXT_BASELINE_MIDDLE       2
#define TEXT_BASELINE_ALPHABETIC   3
#define TEXT_BASELINE_IDEOGRAPHIC  4
#define TEXT_BASELINE_BOTTOM       5


#define COMPOSITE_CLEAR                     0
#define COMPOSITE_COPY                      1
#define COMPOSITE_SOURCE_OVER               2
#define COMPOSITE_SOURCE_IN                 3
#define COMPOSITE_SOURCE_OUT                4
#define COMPOSITE_SOURCE_ATOP               5
#define COMPOSITE_DESTINATION_OVER          6
#define COMPOSITE_DESTINATION_IN            7
#define COMPOSITE_DESTINATION_OUT           8
#define COMPOSITE_DESTINATION_ATOP          9
#define COMPOSITE_XOR                       10
#define COMPOSITE_DARKER                    11
#define COMPOSITE_LIGHTER                   12
#define COMPOSITE_DIFFERENCE                13



typedef uintptr_t HVIEW;
typedef uintptr_t HCONTEXT;
typedef uintptr_t HCANVASSTYLE;
typedef uintptr_t HCANVASGRADIENT;
typedef uintptr_t HCANVASPATTERN;
typedef uintptr_t HHTMLIMAGEELEMENT;
typedef uintptr_t HIMAGEDATA;
typedef uintptr_t HTIMER;
typedef uintptr_t HPARAM;


#ifdef __cplusplus
extern "C" {
#endif

HIVIEW_API HCONTEXT hiview_canvas_get_context(HVIEW view);
HIVIEW_API void hiview_canvas_save(HCONTEXT context);
HIVIEW_API void hiview_canvas_restore(HCONTEXT context);

HIVIEW_API void hiview_canvas_set_fill_style_by_color(HCONTEXT c, int color);
HIVIEW_API void hiview_canvas_set_fill_style_by_canvas_gradient(HCONTEXT c,HCANVASGRADIENT gradient);
HIVIEW_API void hiview_canvas_set_fill_style_by_canvas_pattern(HCONTEXT c, HCANVASPATTERN pattern);
HIVIEW_API HCANVASSTYLE hiview_canvas_get_fill_style(HCONTEXT c);

HIVIEW_API void hiview_canvas_set_stroke_style_by_color(HCONTEXT c, int color);
HIVIEW_API void hiview_canvas_set_stroke_style_by_canvas_gradient(HCONTEXT c,HCANVASGRADIENT gradient);
HIVIEW_API void hiview_canvas_set_stroke_style_by_canvas_pattern(HCONTEXT c, HCANVASPATTERN pattern);
HIVIEW_API HCANVASSTYLE hiview_canvas_get_stroke_style(HCONTEXT c);

HIVIEW_API void hiview_canvas_set_shadow_color(HCONTEXT c, int color);
HIVIEW_API int hiview_canvas_get_shadow_color(HCONTEXT c);

HIVIEW_API void hiview_canvas_set_shadow_blur(HCONTEXT c, float blur);
HIVIEW_API float hiview_canvas_get_shadow_blur(HCONTEXT c);

HIVIEW_API void hiview_canvas_set_shadow_offset_x(HCONTEXT c, float offset);
HIVIEW_API float hiview_canvas_get_shadow_offset_x(HCONTEXT c);

HIVIEW_API void hiview_canvas_set_shadow_offset_y(HCONTEXT c, float offset);
HIVIEW_API float hiview_canvas_get_shadow_offset_y(HCONTEXT c);

HIVIEW_API HCANVASGRADIENT hiview_canvas_create_linear_gradient(HCONTEXT c, float x0, float y0, float x1, float y1);
HIVIEW_API HCANVASGRADIENT hiview_canvas_create_radial_gradient(HCONTEXT c, float x0, float y0, float r0, float x1, float y1, float r1);
HIVIEW_API void hiview_canvas_add_gradient_color_stop(HCANVASGRADIENT gradient, float value, int color);


HIVIEW_API int hiview_canvas_get_line_cap(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_line_cap(HCONTEXT c, int value);

HIVIEW_API int hiview_canvas_get_line_join(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_line_join(HCONTEXT c, int value);

HIVIEW_API float hiview_canvas_get_line_width(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_line_width(HCONTEXT c, float value);

HIVIEW_API float hiview_canvas_get_miter_limit(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_miter_limit(HCONTEXT c, float value);


HIVIEW_API void hiview_canvas_rect(HCONTEXT c, float x, float y, float w, float h);
HIVIEW_API void hiview_canvas_fill_rect(HCONTEXT c, float x, float y, float w, float h);
HIVIEW_API void hiview_canvas_stroke_rect(HCONTEXT c, float x, float y, float w, float h);
HIVIEW_API void hiview_canvas_clear_rect(HCONTEXT c, float x, float y, float w, float h);


HIVIEW_API void hiview_canvas_fill(HCONTEXT c);
HIVIEW_API void hiview_canvas_stroke(HCONTEXT c);
HIVIEW_API void hiview_canvas_begin_path(HCONTEXT c);
HIVIEW_API void hiview_canvas_close_path(HCONTEXT c);
HIVIEW_API void hiview_canvas_clip(HCONTEXT c);


HIVIEW_API void hiview_canvas_move_to(HCONTEXT c, float x, float y);
HIVIEW_API void hiview_canvas_line_to(HCONTEXT c, float x, float y);
HIVIEW_API void hiview_canvas_quadratic_curve_to(HCONTEXT c, float cpx, float cpy, float x, float y);
HIVIEW_API void hiview_canvas_bezier_curve_to(HCONTEXT c, float cp1x, float cp1y, float cp2x, float cp2y, float x, float y);
HIVIEW_API void hiview_canvas_arc(HCONTEXT c, float x, float y, float r, float sa, float ea, int anticlockwise);
HIVIEW_API void hiview_canvas_arc_to(HCONTEXT c, float x0, float y0, float x1, float y1, float radius);
HIVIEW_API int hiview_canvas_is_point_in_path(HCONTEXT c, float x, float y);


HIVIEW_API void hiview_canvas_scale(HCONTEXT c, float sx, float sy);
HIVIEW_API void hiview_canvas_rotate(HCONTEXT c, float angleInRadians);
HIVIEW_API void hiview_canvas_translate(HCONTEXT c, float tx, float ty);
HIVIEW_API void hiview_canvas_transform(HCONTEXT c, float m11, float m12, float m21, float m22, float dx, float dy);
HIVIEW_API void hiview_canvas_set_transform(HCONTEXT c, float m11, float m12, float m21, float m22, float dx, float dy);


HIVIEW_API int hiview_canvas_get_text_align(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_text_align(HCONTEXT c, int v);

HIVIEW_API const char* hiview_canvas_get_font(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_font(HCONTEXT c, const char* font);

HIVIEW_API void hiview_canvas_fill_text(HCONTEXT c, const char* text, float x, float y);
HIVIEW_API void hiview_canvas_stroke_text(HCONTEXT c, const char* text, float x, float y);
HIVIEW_API float hiview_canvas_measure_text_width(HCONTEXT c, const char* text);


HIVIEW_API int hiview_canvas_get_image_data_width(HIMAGEDATA imgData);
HIVIEW_API int hiview_canvas_get_image_data_height(HIMAGEDATA imgData);
HIVIEW_API void hiview_canvas_set_image_data_content(HIMAGEDATA imgData, int index, int data);
HIVIEW_API int hiview_canvas_get_image_data_content(HIMAGEDATA imgData, int index);


HIVIEW_API HIMAGEDATA hiview_canvas_create_image_data(HCONTEXT c, float width, float height);
HIVIEW_API HIMAGEDATA hiview_canvas_create_image_data_by_image_data(HCONTEXT c, HIMAGEDATA imgData);
HIVIEW_API HIMAGEDATA hiview_canvas_get_image_data(HCONTEXT c, float sx, float sy, float sw, float sh);
HIVIEW_API void hiview_canvas_put_image_data(HCONTEXT c, HIMAGEDATA imgData, float dx, float dy);
HIVIEW_API void hiview_canvas_put_image_data_with_dirty_info(HCONTEXT c, HIMAGEDATA imgData, float dx, float dy, float dirtyX, float dirtyY, float dirtyWidth, float dirtyHeight);


HIVIEW_API float hiview_canvas_get_global_alpha(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_global_alpha(HCONTEXT c, float alpha);

HIVIEW_API int hiview_canvas_get_global_composite_operation(HCONTEXT c);
HIVIEW_API void hiview_canvas_set_global_composite_operation(HCONTEXT c, int composite);

HIVIEW_API HTIMER hiview_canvas_start_one_shot_timer(HCONTEXT c, long intervalMilliseconds, void (*func)());
HIVIEW_API HTIMER hiview_canvas_start_repeating_timer(HCONTEXT c, long intervalMilliseconds, void (*func)());
HIVIEW_API void hiview_canvas_stop_timer(HCONTEXT c, HTIMER timer);
HIVIEW_API void hiview_canvas_re_render(HCONTEXT c);
HIVIEW_API double hiview_canvas_get_time_ms(HCONTEXT c);
HIVIEW_API double hiview_canvas_get_local_time_ms(HCONTEXT c);

HIVIEW_API char* hiview_get_attribute(HVIEW v, const char* name);
HIVIEW_API void hiview_set_attribute(HVIEW v, const char* name, const char* value);
HIVIEW_API char* hiview_get_css_property(HVIEW v, const char* name);

HIVIEW_API void hiview_canvas_send_event(HVIEW v, const char* event, int isCanBubble, int isCancelable);
HIVIEW_API void hiview_canvas_send_hands_moved_event(HVIEW v, const char* info);

HIVIEW_API char* hiview_get_param(HVIEW v, const char* name);
HIVIEW_API HPARAM hiview_get_param_object(HVIEW v, const char* name);
HIVIEW_API HPARAM* hiview_get_all_param_object(HVIEW v, int* count);
HIVIEW_API char* hiview_get_param_value(HPARAM p);
HIVIEW_API void hiview_param_create_audio(HPARAM param);
HIVIEW_API void hiview_param_start_audio(HPARAM param);
HIVIEW_API void hiview_param_stop_audio(HPARAM param);

HIVIEW_API void hiview_set_extra(HVIEW v, void* extra);
HIVIEW_API void* hiview_get_extra(HVIEW v);

HIVIEW_API void hiview_canvas_draw_param_image(HVIEW v, HCONTEXT c, HPARAM param, float x, float y);


#ifdef __cplusplus
} // extern "C"
#endif

#endif // ENABLE(HIVIEW_ELEMENT)

#endif // __HIVIEW_CANVAS_H__

