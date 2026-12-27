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

#include "config.h"

#if ENABLE(HIVIEW_ELEMENT)

#include "HiViewCanvas.h"
#include "HiViewContext.h"
#include "HandsMovedEvent.h"
#include "HTMLImageElement.h"
#include "HVMLHiViewElement.h"
#include "HTMLParamElement.h"
#include "TextMetrics.h"
#include "ImageData.h"
#include "RenderStyle.h"
#include "StyleProperties.h"
#include "CSSStyleDeclaration.h"
#include "CSSParser.h"
#include "CSSPropertyParser.h"
#include "CanvasStyle.h"
#include "CanvasGradient.h"
#include "CanvasPattern.h"
#include "CanvasRenderingContext2D.h"
#include "CanvasRenderingContext.h"
#include <memory>
#include "CanvasRenderingContext2D.h"
#include "HTMLParserIdioms.h"
#include "CachedImage.h"

#if ENABLE(WEBGL)
#include "WebGLContextAttributes.h"
#include "WebGLRenderingContext.h"
#endif

#if ENABLE(WEBGL2)
#include "WebGL2RenderingContext.h"
#endif

#if ENABLE(WEBGPU)
#include "GPUCanvasContext.h"
#endif


using namespace WTF::Unicode;
using namespace WebCore;

CanvasRenderingContext2D* getContext(HCONTEXT c)
{
    if (!c)
        return NULL;

    HiViewContext* hiViewContext = (HiViewContext*)c;
    return hiViewContext ? hiViewContext->getContext().get() : NULL;
}

HVMLHiViewElement* getHiView(HVIEW v)
{
    if (!v)
        return NULL;

    return (HVMLHiViewElement*)v;
}

void put_timer(HCONTEXT c, std::unique_ptr<Timer> t)
{
    if (!c)
        return;

    HiViewContext* hiViewContext = (HiViewContext*)c;
    hiViewContext->putTimer(WTFMove(t));
}

HCONTEXT hiview_canvas_get_context(HVIEW view)
{
    if (!view)
        return INVALID_HANDLE;

    HVMLHiViewElement* hiview = (HVMLHiViewElement*)view;
    return (HCONTEXT)(hiview->getHiViewContext().ptr());
}

void hiview_canvas_save(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (context)
        context->save();
}

void hiview_canvas_restore(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (context)
        context->restore();
}

void hiview_canvas_set_fill_style_by_color(HCONTEXT c, int color)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setFillStyle(CanvasStyle(asSRGBA(PackedColor::ARGB { static_cast<uint32_t>(color) })));
}

void hiview_canvas_set_fill_style_by_canvas_gradient(HCONTEXT c, HCANVASGRADIENT gradient)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    if (!gradient)
        return;

    CanvasGradient *cg = (CanvasGradient*)gradient;
    context->setFillStyle(CanvasStyle(*cg));
}

void hiview_canvas_set_fill_style_by_canvas_pattern(HCONTEXT c, HCANVASPATTERN pattern)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    if (!pattern)
        return;

    CanvasPattern *pt = (CanvasPattern*)pattern;
    context->setFillStyle(CanvasStyle(*pt));
}

HCANVASSTYLE hiview_canvas_get_fill_style(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    const CanvasStyle& style = context->getFillStyle();
    return (HCANVASSTYLE)&style;
}


void hiview_canvas_set_stroke_style_by_color(HCONTEXT c, int color)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setStrokeStyle(CanvasStyle(asSRGBA(PackedColor::ARGB { static_cast<uint32_t>(color) })));
}

void hiview_canvas_set_stroke_style_by_canvas_gradient(HCONTEXT c, HCANVASGRADIENT gradient)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    if (!gradient)
        return;

    CanvasGradient *cg = (CanvasGradient*)gradient;
    context->setStrokeStyle(CanvasStyle(*cg));
}

void hiview_canvas_set_stroke_style_by_canvas_pattern(HCONTEXT c, HCANVASPATTERN pattern)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    if (!pattern)
        return;

    CanvasPattern *pt = (CanvasPattern*)pattern;
    context->setStrokeStyle(CanvasStyle(*pt));
}

HCANVASSTYLE hiview_canvas_get_stroke_style(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    const CanvasStyle& style = context->getStrokeStyle();
    return (HCANVASSTYLE)&style;
}

void hiview_canvas_set_shadow_color(HCONTEXT c, int color)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    Color col(asSRGBA(PackedColor::ARGB { static_cast<uint32_t>(color) }));
    context->setShadowColor(serializationForHTML(col));
}

static Color parseColor(const String& colorString)
{
    Color color = CSSParser::parseColor(colorString);
    if (color.isValid())
        return color;
    return CSSParser::parseSystemColor(colorString);
}

int hiview_canvas_get_shadow_color(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    Color color = parseColor(context->shadowColor());

    SRGBA<uint8_t> srgba = color.tryGetAsSRGBABytes().value();
    PackedColor::ARGB argb(srgba);
    return argb.value;
}

void hiview_canvas_set_shadow_blur(HCONTEXT c, float blur)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setShadowBlur(blur);
}

float hiview_canvas_get_shadow_blur(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->shadowBlur();
}

void hiview_canvas_set_shadow_offset_x(HCONTEXT c, float offset)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setShadowOffsetX(offset);
}

float hiview_canvas_get_shadow_offset_x(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->shadowOffsetX();
}

void hiview_canvas_set_shadow_offset_y(HCONTEXT c, float offset)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setShadowOffsetY(offset);
}

float hiview_canvas_get_shadow_offset_y(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->shadowOffsetY();
}

HCANVASGRADIENT hiview_canvas_create_linear_gradient(HCONTEXT c, float x0, float y0, float x1, float y1)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    ExceptionOr<Ref<CanvasGradient>> gr = context->createLinearGradient(x0, y0, x1, y1);
    if (gr.hasException())
        return INVALID_HANDLE;

    Ref<CanvasGradient> refGr = gr.releaseReturnValue();
    return (HCANVASGRADIENT)(refGr.ptr());
}

HCANVASGRADIENT hiview_canvas_create_radial_gradient(HCONTEXT c, float x0, float y0, float r0, float x1, float y1, float r1)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    ExceptionOr<Ref<CanvasGradient>> gr = context->createRadialGradient(x0, y0, r0, x1, y1, r1);
    if (gr.hasException())
        return INVALID_HANDLE;

    Ref<CanvasGradient> refGr = gr.releaseReturnValue();
    return (HCANVASGRADIENT)(refGr.ptr());
}


HCANVASPATTERN hiview_canvas_create_pattern(HCONTEXT c, HHTMLIMAGEELEMENT image, int repeatX, int repeatY)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    HTMLImageElement* element = (HTMLImageElement*)image;
    ExceptionOr<RefPtr<CanvasPattern>> gp =  context->createPattern(*element, repeatX, repeatY);
    return (HCANVASGRADIENT)(gp.releaseReturnValue().get());
}

void hiview_canvas_add_gradient_color_stop(HCANVASGRADIENT gradient, float value, int color)
{
    if (!gradient)
        return;

    CanvasGradient* cg = (CanvasGradient*) gradient;
    if (!cg)
        return;


    Color col(asSRGBA(PackedColor::ARGB { static_cast<uint32_t>(color) }));
    cg->addColorStop(value, serializationForHTML(col));
}

int hiview_canvas_get_line_cap(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    return  (int)context->lineCap();
}

void hiview_canvas_set_line_cap(HCONTEXT c, int value)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    CanvasLineCap clc = CanvasLineCap::Butt;

    switch (value) {
    case LINE_BUTT_CAP:
        clc = CanvasLineCap::Butt;
        break;

    case LINE_ROUND_CAP:
        clc = CanvasLineCap::Round;
        break;

    case LINE_SQUARE_CAP:
        clc = CanvasLineCap::Square;
        break;
    }

    context->setLineCap(clc);
}

int hiview_canvas_get_line_join(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    return (int)context->lineJoin();
}

void hiview_canvas_set_line_join(HCONTEXT c, int value)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    CanvasLineJoin clj = CanvasLineJoin::Round;
    switch (value) {
    case LINE_ROUND_JOIN:
        clj = CanvasLineJoin::Round;
        break;

    case LINE_BEVEL_JOIN:
        clj = CanvasLineJoin::Bevel;
        break;

    case LINE_MITER_JOIN:
        clj = CanvasLineJoin::Miter;
        break;
    }
    context->setLineJoin(clj);
}

float hiview_canvas_get_line_width(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    return context->lineWidth();
}

void hiview_canvas_set_line_width(HCONTEXT c, float value)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setLineWidth(value);
}

float hiview_canvas_get_miter_limit(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    return context->miterLimit();
}

void hiview_canvas_set_miter_limit(HCONTEXT c, float value)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setMiterLimit(value);
}

void hiview_canvas_rect(HCONTEXT c, float x, float y, float w, float h)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->rect(x, y, w,h);
}

void hiview_canvas_fill_rect(HCONTEXT c, float x, float y, float w, float h)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->fillRect(x, y, w,h);
}

void hiview_canvas_stroke_rect(HCONTEXT c, float x, float y, float w, float h)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->strokeRect(x, y, w,h);
}

void hiview_canvas_clear_rect(HCONTEXT c, float x, float y, float w, float h)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->clearRect(x, y, w,h);
}

void hiview_canvas_fill(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->fill();
}

void hiview_canvas_stroke(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->stroke();
}

void hiview_canvas_begin_path(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->beginPath();
}

void hiview_canvas_close_path(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->closePath();
}

void hiview_canvas_clip(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->clip();
}

void hiview_canvas_move_to(HCONTEXT c, float x, float y)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->moveTo(x, y);
}

void hiview_canvas_line_to(HCONTEXT c, float x, float y)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->lineTo(x, y);
}

void hiview_canvas_quadratic_curve_to(HCONTEXT c, float cpx, float cpy, float x, float y)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->quadraticCurveTo(cpx, cpy, x, y);
}

void hiview_canvas_bezier_curve_to(HCONTEXT c, float cp1x, float cp1y, float cp2x, float cp2y, float x, float y)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->bezierCurveTo(cp1x, cp1y, cp2x, cp2y, x, y);
}

void hiview_canvas_arc(HCONTEXT c, float x, float y, float r, float sa, float ea, int anticlockwise)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->arc(x, y, r, sa, ea, anticlockwise);
}

void hiview_canvas_arc_to(HCONTEXT c, float x0, float y0, float x1, float y1, float radius)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->arcTo(x0, y0, x1, y1, radius);
}

int hiview_canvas_is_point_in_path(HCONTEXT c, float x, float y)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->isPointInPath(x, y);
}

void hiview_canvas_scale(HCONTEXT c, float sx, float sy)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->scale(sx, sy);
}

void hiview_canvas_rotate(HCONTEXT c, float angleInRadians)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->rotate(angleInRadians);
}

void hiview_canvas_translate(HCONTEXT c, float tx, float ty)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->translate(tx, ty);
}

void hiview_canvas_transform(HCONTEXT c, float m11, float m12, float m21, float m22, float dx, float dy)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->transform(m11, m12, m21, m22, dx, dy);
}

void hiview_canvas_set_transform(HCONTEXT c, float m11, float m12, float m21, float m22, float dx, float dy)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setTransform(m11, m12, m21, m22, dx, dy);
}

int hiview_canvas_get_text_align(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return TEXT_ALIGN_START;

    CanvasTextAlign ta = context->textAlign();
    switch(ta)
    {
        case CanvasTextAlign::Start:
            return TEXT_ALIGN_START;

        case CanvasTextAlign::End:
            return TEXT_ALIGN_END;

        case CanvasTextAlign::Left:
            return TEXT_ALIGN_LEFT;

        case CanvasTextAlign::Right:
            return TEXT_ALIGN_RIGHT;

        case CanvasTextAlign::Center:
            return TEXT_ALIGN_CENTER;

        default:
            return TEXT_ALIGN_START;
    }
}

void hiview_canvas_set_text_align(HCONTEXT c, int v)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    CanvasTextAlign ta = CanvasTextAlign::Start;
    switch(v)
    {
        case TEXT_ALIGN_START:
            ta = CanvasTextAlign::Start;
            break;

        case TEXT_ALIGN_END:
            ta = CanvasTextAlign::End;
            break;

        case TEXT_ALIGN_LEFT:
            ta = CanvasTextAlign::Left;
            break;

        case TEXT_ALIGN_RIGHT:
            ta = CanvasTextAlign::Right;
            break;

        case TEXT_ALIGN_CENTER:
            ta = CanvasTextAlign::Center;
            break;
    }

    context->setTextAlign(ta);
}


int hiview_canvas_get_text_baseline(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return TEXT_ALIGN_START;

    CanvasTextBaseline ta = context->textBaseline();
    switch(ta)
    {
        case CanvasTextBaseline::Top:
            return TEXT_BASELINE_TOP;
        case CanvasTextBaseline::Hanging:
            return TEXT_BASELINE_HANGING;
        case CanvasTextBaseline::Middle:
            return TEXT_BASELINE_MIDDLE;
        case CanvasTextBaseline::Alphabetic:
            return TEXT_BASELINE_ALPHABETIC;
        case CanvasTextBaseline::Ideographic:
            return TEXT_BASELINE_IDEOGRAPHIC;
        case CanvasTextBaseline::Bottom:
            return TEXT_BASELINE_BOTTOM;
        default:
            return TEXT_BASELINE_BOTTOM;
    }
}

void hiview_canvas_set_text_baseline(HCONTEXT c, int v)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    CanvasTextBaseline ta = CanvasTextBaseline::Bottom;
    switch(v)
    {
        case TEXT_BASELINE_TOP:
            ta = CanvasTextBaseline::Top;
            break;

        case TEXT_BASELINE_HANGING:
            ta = CanvasTextBaseline::Hanging;
            break;

        case TEXT_BASELINE_MIDDLE:
            ta = CanvasTextBaseline::Middle;
            break;

        case TEXT_BASELINE_ALPHABETIC:
            ta = CanvasTextBaseline::Alphabetic;
            break;

        case TEXT_BASELINE_IDEOGRAPHIC:
            ta = CanvasTextBaseline::Ideographic;
            break;

        case TEXT_BASELINE_BOTTOM:
            ta = CanvasTextBaseline::Bottom;
            break;
    }

    context->setTextBaseline(ta);
}


const char* hiview_canvas_get_font(HCONTEXT c) 
{
    if(!c)
        return NULL;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return NULL;

    HiViewContext* hiViewContext = (HiViewContext*)c;
    hiViewContext->setFont(context->font());
    return hiViewContext->font();

}

void hiview_canvas_set_font(HCONTEXT c, const char* font) 
{
    if(!font)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;
    context->setFont(font);
}

void hiview_canvas_fill_text(HCONTEXT c, const char* text, float x, float y)
{
    if (!text)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->fillText(text, x, y);
}

void hiview_canvas_stroke_text(HCONTEXT c, const char* text, float x, float y)
{
    if (!text)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->strokeText(text, x, y);
}

float hiview_canvas_measure_text_width(HCONTEXT c, const char* text)
{
    if (!text)
        return 0;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->measureText(text)->width();
}

int hiview_canvas_get_image_data_width(HIMAGEDATA imgData)
{
    if (!imgData)
        return 0;

    ImageData* img = (ImageData*)imgData;
    return img ? img->width() : 0;
}

int hiview_canvas_get_image_data_height(HIMAGEDATA imgData)
{
    if (!imgData)
        return 0;

    ImageData* img = (ImageData*)imgData;
    return img ? img->height() : 0;
}

void hiview_canvas_set_image_data_content(HIMAGEDATA imgData, int index, int data)
{
    if (!imgData)
        return;

    ImageData* img = (ImageData*)imgData;
    if (img)
        img->data().set(index, data);
}

int hiview_canvas_get_image_data_content(HIMAGEDATA imgData, int index)
{
    if (!imgData)
        return 0;

    ImageData* img = (ImageData*)imgData;
    return img ? img->data().item(index) : 0;
}

HIMAGEDATA hiview_canvas_create_image_data(HCONTEXT c, float width, float height)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    ExceptionOr<Ref<ImageData>> e = context->createImageData(width, height, {});

    return (HIMAGEDATA)(e.releaseReturnValue().ptr());
}

HIMAGEDATA hiview_canvas_create_image_data_by_image_data(HCONTEXT c, HIMAGEDATA imgData)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    ImageData* img = (ImageData*) imgData;
    ExceptionOr<Ref<ImageData>> imgPtr = context->createImageData(*img);
    return (HIMAGEDATA) imgPtr.releaseReturnValue().ptr();
}

HIMAGEDATA hiview_canvas_get_image_data(HCONTEXT c, float sx, float sy, float sw, float sh)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    ExceptionOr<Ref<ImageData>> e = context->getImageData(sx, sy, sw, sh, {});
    return (HIMAGEDATA)(e.releaseReturnValue().ptr());
}

void hiview_canvas_put_image_data(HCONTEXT c, HIMAGEDATA imgData, float dx, float dy)
{
    if (!imgData)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->putImageData((*(ImageData*)imgData), dx, dy);
}

void hiview_canvas_put_image_data_with_dirty_info(HCONTEXT c, HIMAGEDATA imgData, float dx, float dy, float dirtyX, float dirtyY, float dirtyWidth, float dirtyHeight)
{
    if (!imgData)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->putImageData((*(ImageData*)imgData), dx, dy, dirtyX, dirtyY, dirtyWidth, dirtyHeight);
}

float hiview_canvas_get_global_alpha(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    return context->globalAlpha();
}


void hiview_canvas_set_global_alpha(HCONTEXT c, float alpha)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    context->setGlobalAlpha(alpha);
}

int hiview_canvas_get_global_composite_operation(HCONTEXT c)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return 0;

    String co = context->globalCompositeOperation();
    CompositeOperator op = CompositeOperator::SourceOver;
    BlendMode blendMode = BlendMode::Normal;
    if (!parseCompositeAndBlendOperator(co, op, blendMode))
        return 0;

    switch(op) {
    case CompositeOperator::Clear:
        return  COMPOSITE_CLEAR;
    case CompositeOperator::Copy:
        return  COMPOSITE_COPY;
    case CompositeOperator::SourceOver:
        return  COMPOSITE_SOURCE_OVER;
    case CompositeOperator::SourceIn:
        return  COMPOSITE_SOURCE_IN;
    case CompositeOperator::SourceOut:
        return  COMPOSITE_SOURCE_OUT;
    case CompositeOperator::SourceAtop:
        return  COMPOSITE_SOURCE_ATOP;
    case CompositeOperator::DestinationOver:
        return  COMPOSITE_DESTINATION_OVER;
    case CompositeOperator::DestinationIn:
        return  COMPOSITE_DESTINATION_IN;
    case CompositeOperator::DestinationOut:
        return  COMPOSITE_DESTINATION_OUT;
    case CompositeOperator::DestinationAtop:
        return  COMPOSITE_DESTINATION_ATOP;
    case CompositeOperator::XOR:
        return  COMPOSITE_XOR;
    case CompositeOperator::PlusDarker:
        return  COMPOSITE_DARKER;
    case CompositeOperator::PlusLighter:
        return  COMPOSITE_LIGHTER;
    case CompositeOperator::Difference:
        return  COMPOSITE_DIFFERENCE;
    }
    return  COMPOSITE_CLEAR;
}

void hiview_canvas_set_global_composite_operation(HCONTEXT c, int composite)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    CompositeOperator co = CompositeOperator::Clear;
    switch(composite) {
    case COMPOSITE_CLEAR:
        co = CompositeOperator::Clear;
        break;

    case COMPOSITE_COPY:
        co = CompositeOperator::Copy;
        break;

    case COMPOSITE_SOURCE_OVER:
        co = CompositeOperator::SourceOver;
        break;

    case COMPOSITE_SOURCE_IN:
        co = CompositeOperator::SourceIn;
        break;

    case COMPOSITE_SOURCE_OUT:
        co = CompositeOperator::SourceOut;
        break;

    case COMPOSITE_SOURCE_ATOP:
        co = CompositeOperator::SourceAtop;
        break;

    case COMPOSITE_DESTINATION_OVER:
        co = CompositeOperator::DestinationOver;
        break;

    case COMPOSITE_DESTINATION_IN:
        co = CompositeOperator::DestinationIn;
        break;

    case COMPOSITE_DESTINATION_OUT:
        co = CompositeOperator::DestinationOut;
        break;

    case COMPOSITE_DESTINATION_ATOP:
        co = CompositeOperator::DestinationAtop;
        break;

    case COMPOSITE_XOR:
        co = CompositeOperator::XOR;
        break;

    case COMPOSITE_DARKER:
        co = CompositeOperator::PlusDarker;
        break;

    case COMPOSITE_LIGHTER:
        co = CompositeOperator::PlusLighter;
        break;

    case COMPOSITE_DIFFERENCE:
        co = CompositeOperator::Difference;
        break;

    }

    String sco = compositeOperatorName(co, BlendMode::Normal);
    context->setGlobalCompositeOperation(sco);
}

static void scheduleTimerRemoval(HiViewContext* hiViewContext, Timer* timer)
{
    if (!hiViewContext || !timer)
        return;

    Ref<HiViewContext> protectedContext(*hiViewContext);
    Timer::schedule(Seconds(0), [protectedContext = WTFMove(protectedContext), timer] {
        protectedContext->removeTimer(timer);
    });
}

HTIMER hiview_canvas_start_one_shot_timer(HCONTEXT c, long intervalMilliseconds, void (*func)())
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    HiViewContext* hiViewContext = (HiViewContext*)c;
    auto timerSlot = std::make_shared<Timer*>(nullptr);
    auto timer = std::make_unique<Timer>([hiViewContext, timerSlot, func] {
        Ref<HiViewContext> protectedContext(*hiViewContext);
        if (func)
            func();
        scheduleTimerRemoval(protectedContext.ptr(), *timerSlot);
    });
    *timerSlot = timer.get();
    timer->startOneShot(Seconds::fromMilliseconds(intervalMilliseconds));
    HTIMER handle = reinterpret_cast<HTIMER>(timer.get());
    put_timer(c, WTFMove(timer));

    return handle;
}

HTIMER hiview_canvas_start_repeating_timer(HCONTEXT c, long intervalMilliseconds, void (*func)())
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return INVALID_HANDLE;

    auto timer = std::make_unique<Timer>(func);
    timer->startRepeating(Seconds::fromMilliseconds(intervalMilliseconds));
    HTIMER handle = reinterpret_cast<HTIMER>(timer.get());
    put_timer(c, WTFMove(timer));

    return handle;
}

void hiview_canvas_stop_timer(HCONTEXT c, HTIMER t)
{
    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    if (!t)
        return;

    Timer* timer = (Timer*)t;
    timer->stop();
    scheduleTimerRemoval((HiViewContext*)c, timer);
}

void hiview_canvas_re_render(HCONTEXT c)
{
    if (!c)
        return;

    HiViewContext* hiViewContext = (HiViewContext*)c;
    hiViewContext->getHiViewElement()->paintByRender();
}

double hiview_canvas_get_time_ms(HCONTEXT)
{
    return WallTime::now().secondsSinceEpoch().milliseconds();
}

double hiview_canvas_get_local_time_ms(HCONTEXT)
{
    double ct = WallTime::now().secondsSinceEpoch().milliseconds();
    int offset = calculateLocalTimeOffset(ct).offset / msPerMinute;
    return ct + offset * msPerMinute;
}

char* hiview_get_attribute(HVIEW v, const char* name)
{
    if (!name)
        return NULL;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return NULL;

    if (e->hasAttribute(name))
        return strdup(e->getAttribute(name).string().utf8().data());

    return NULL;
}

void hiview_set_attribute(HVIEW v, const char* name, const char* value)
{
    if (!name || !value)
        return;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return;

    e->setAttribute(name, value);
}

char* hiview_get_css_property(HVIEW v, const char* name)
{
    if (!name)
        return NULL;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return NULL;

    const StyleProperties*  sp = e->elementData()->inlineStyle();
    if (sp)
    {
        String value = sp->getPropertyValue(cssPropertyID(name));
        if (!value.isEmpty())
            return strdup((const char*)value.utf8().data());
    }

    return NULL;
}

void hiview_canvas_send_event(HVIEW v, const char* event, int isCanBubble, int isCancelable)
{
    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return;

    e->dispatchEvent(Event::create(event, isCanBubble? Event::CanBubble::Yes : Event::CanBubble::No, isCancelable ? Event::IsCancelable::No : Event::IsCancelable::Yes));
}

void hiview_canvas_send_hands_moved_event(HVIEW v, const char* info)
{
    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return;

    e->dispatchEvent(HandsMovedEvent::create(info));
}

char* hiview_get_param(HVIEW v, const char* name)
{
    if (!name)
        return NULL;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return NULL;

    String nameS(name);
    String valueS;
    bool ret = e->getParamByName(nameS, valueS);
    if (!ret)
        return NULL;

    return strdup(valueS.utf8().data());
}

HPARAM hiview_get_param_object(HVIEW v, const char* name)
{
    if (!name)
        return INVALID_HANDLE;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return INVALID_HANDLE;

    HTMLParamElement* param =  e->getParamByName(name);
    if (param)
        return (HPARAM)param;
    return INVALID_HANDLE;
}

HPARAM* hiview_get_all_param_object(HVIEW v, int* count)
{
    if (!v)
        return NULL;

    HVMLHiViewElement* e = getHiView(v);
    if (!e)
        return NULL;
    return e->getAllParams(count);
}

char* hiview_get_param_value(HPARAM p)
{
    if (!p)
        return NULL;

    HTMLParamElement* param = (HTMLParamElement*)p;
    String value = WebCore::stripLeadingAndTrailingHTMLSpaces(param->value());
    return strdup(value.utf8().data());
}

void hiview_param_create_audio(HPARAM param)
{
    if (!param)
        return;

    HTMLParamElement* p = (HTMLParamElement*)param;
    p->audioCreate();
}

void hiview_param_start_audio(HPARAM param)
{
    if (!param)
        return;

    HTMLParamElement* p = (HTMLParamElement*)param;
    p->startAudio();
}

void hiview_param_stop_audio(HPARAM param)
{
    if (!param)
        return;

    HTMLParamElement* p = (HTMLParamElement*)param;
    p->stopAudio();
}

void hiview_set_extra(HVIEW v, void* extra)
{
    if (!v)
        return;

    HVMLHiViewElement* hiview = (HVMLHiViewElement*)v;
    hiview->getHiViewContext()->setRenderExtra(extra);
}

void* hiview_get_extra(HVIEW v)
{
    if (!v)
        return NULL;

    HVMLHiViewElement* hiview = (HVMLHiViewElement*)v;
    return hiview->getHiViewContext()->getRenderExtra();
}

void hiview_canvas_draw_param_image(HVIEW v, HCONTEXT c, HPARAM param, float x, float y)
{
    if (!v || !c || !param)
        return;

    CanvasRenderingContext2D* context = getContext(c);
    if (!context)
        return;

    HVMLHiViewElement* hiview = (HVMLHiViewElement*)v;
    HTMLParamElement* p = (HTMLParamElement*) param;

    RefPtr<Image> image = p->imageLoader().image()->image();
    FloatRect imageRect = FloatRect(FloatPoint(), image->size());
    FloatRect srcRect(FloatPoint(0, 0), image->size());
    FloatRect dstRect(FloatPoint(x, y), image->size());

    context->drawImage(hiview->document(), p->imageLoader().image(), NULL, imageRect, srcRect, dstRect, context->state().globalComposite, context->state().globalBlend);
}

#endif // ENABLE(HIVIEW_ELEMENT)
