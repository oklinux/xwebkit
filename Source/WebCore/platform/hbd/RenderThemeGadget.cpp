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

#include "config.h"
#include <cmath>
#include "RenderThemeGadget.h"
#include <cairo.h>

#include "FloatRect.h"
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include <HBDX11.h>
#include "NotImplemented.h"

namespace WebCore {

std::unique_ptr<RenderThemeGadget> RenderThemeGadget::create(const RenderThemeGadget::Info& info, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position)
{
    switch (info.type) {
    case RenderThemeGadget::Type::Generic:
        return makeUnique<RenderThemeGadget>(info, parent, siblings, position);
    case RenderThemeGadget::Type::Scrollbar:
        return makeUnique<RenderThemeScrollbarGadget>(info, parent, siblings, position);
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

RenderThemeGadget::RenderThemeGadget(const RenderThemeGadget::Info& info, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position)
{
    setMarginBox(0, 0, 0, 0);
    setBorderBox(0, 0, 0, 0);
    setPaddingBox(0, 0, 0, 0);
}

RenderThemeGadget::~RenderThemeGadget() = default;

void RenderThemeGadget::setMarginBox(int left, int top, int right, int bottom)
{
    m_marginBox.left = left;
    m_marginBox.top = top;
    m_marginBox.right = right;
    m_marginBox.bottom = bottom;
}

RECT RenderThemeGadget::marginBox() const
{
    return m_marginBox;
}

void RenderThemeGadget::setBorderBox(int left, int top, int right, int bottom)
{
    m_borderBox.left = left;
    m_borderBox.top = top;
    m_borderBox.right = right;
    m_borderBox.bottom = bottom;
}

RECT RenderThemeGadget::borderBox() const
{
    return m_borderBox;
}

void RenderThemeGadget::setPaddingBox(int left, int top, int right, int bottom)
{
    m_paddingBox.left = left;
    m_paddingBox.top = top;
    m_paddingBox.right = right;
    m_paddingBox.bottom = bottom;
}

RECT RenderThemeGadget::paddingBox() const
{
    return m_paddingBox;
}

RECT RenderThemeGadget::contentsBox() const
{
    auto margin = marginBox();
    auto border = borderBox();
    auto padding = paddingBox();
    padding.left += margin.left + border.left;
    padding.right += margin.right + border.right;
    padding.top += margin.top + border.top;
    padding.bottom += margin.bottom + border.bottom;
    return padding;
}

void RenderThemeGadget::setColor(Color color)
{
    m_color = color;
}

Color RenderThemeGadget::color() const
{
    return m_color;
}

void RenderThemeGadget::setBackgroundColor(Color color)
{
    m_backgroundColor = color;
}

Color RenderThemeGadget::backgroundColor() const
{
    return m_backgroundColor;
}

void RenderThemeGadget::setOpacity(double opacity)
{
    m_opacity = opacity;
}

double RenderThemeGadget::opacity() const
{
    return m_opacity;
}

HbdStateFlags RenderThemeGadget::state() const
{
    return m_state;
}

void RenderThemeGadget::setState(HbdStateFlags state)
{
    m_state = state;
}

void RenderThemeGadget::setMinmumSize(int width, int height)
{
    m_minimumSize.setWidth(width);
    m_minimumSize.setHeight(height);
}

IntSize RenderThemeGadget::minimumSize() const
{
    return m_minimumSize; 
}

IntSize RenderThemeGadget::preferredSize() const
{
    auto margin = marginBox();
    auto border = borderBox();
    auto padding = paddingBox();
    auto minSize = minimumSize();
    minSize.expand(margin.left + margin.right + border.left + border.right + padding.left + padding.right,
        margin.top + margin.bottom + border.top + border.bottom + padding.top + padding.bottom);
    return minSize;
}

bool RenderThemeGadget::render(cairo_t* cr, const FloatRect& paintRect, FloatRect* contentsRect)
{
    FloatRect rect = paintRect;
    auto margin = marginBox();
    rect.move(margin.left, margin.top);
    rect.contract(margin.left + margin.right, margin.top + margin.bottom);

    auto minSize = minimumSize();
    rect.setWidth(std::max<float>(rect.width(), minSize.width()));
    rect.setHeight(std::max<float>(rect.height(), minSize.height()));

    Color backcolor = backgroundColor();
    cairo_save(cr);
    cairo_translate(cr, rect.x(), rect.y());

    cairo_set_line_width(cr, 1);  
    cairo_set_source_rgb(cr, (float)backcolor.tryGetAsSRGBABytes()->red / 255.0, (float)backcolor.tryGetAsSRGBABytes()->green / 255.0, (float)backcolor.tryGetAsSRGBABytes()->blue / 255.0);  
    cairo_rectangle(cr, 0, 0, rect.width(), rect.height());  
    cairo_fill(cr);

    Color forecolor = color();
    if(forecolor.tryGetAsSRGBABytes()->red == 0)
    {
        cairo_set_source_rgb(cr, (float)forecolor.tryGetAsSRGBABytes()->red / 255.0, (float)forecolor.tryGetAsSRGBABytes()->green / 255.0, (float)forecolor.tryGetAsSRGBABytes()->blue / 255.0);  
        cairo_rectangle(cr, 0, 0, rect.width(), rect.height());  
        cairo_stroke(cr);
    }
    cairo_restore(cr);

    if (contentsRect) {
        auto border = borderBox();
        auto padding = paddingBox();
        *contentsRect = rect;
        contentsRect->move(border.left + padding.left, border.top + padding.top);
        contentsRect->contract(border.left + border.right + padding.left + padding.right, border.top + border.bottom + padding.top + padding.bottom);
    }
    return true;
}

void RenderThemeGadget::renderFocus(cairo_t* cr, const FloatRect& focusRect)
{
    FloatRect rect = focusRect;
    auto margin = marginBox();
    rect.move(margin.left, margin.top);
    rect.contract(margin.left + margin.right, margin.top + margin.bottom);

    // draw dash rectangle
    Color linecolor = color();
    cairo_save(cr);
    cairo_translate(cr, rect.x(), rect.y());

    double dashed1[] = {1.0, 1.0};
    int len1 = sizeof (dashed1) / sizeof (dashed1[0]);

    cairo_set_dash (cr, dashed1, len1, 0);
    cairo_set_line_width(cr, 1);  
    cairo_set_source_rgb(cr, (float)linecolor.tryGetAsSRGBABytes()->red / 255.0, (float)linecolor.tryGetAsSRGBABytes()->green / 255.0, (float)linecolor.tryGetAsSRGBABytes()->blue / 255.0);  
    cairo_rectangle(cr, 0, 0, rect.width(), rect.height());  

//    cairo_fill(cr);
    cairo_stroke (cr);

    cairo_restore(cr);
}

RenderThemeBoxGadget::RenderThemeBoxGadget(const RenderThemeGadget::Info& info, HbdOrientation orientation, const Vector<RenderThemeGadget::Info> children, RenderThemeGadget* parent)
    : RenderThemeGadget(info, parent, Vector<RenderThemeGadget::Info>(), 0)
    , m_orientation(orientation)
{
    m_children.reserveCapacity(children.size());
    unsigned index = 0;
    for (const auto& childInfo : children)
        m_children.uncheckedAppend(RenderThemeGadget::create(childInfo, this, children, index++));
}

IntSize RenderThemeBoxGadget::preferredSize() const
{
    IntSize childrenSize;
    for (const auto& child : m_children) {
        IntSize childSize = child->preferredSize();
        switch (m_orientation) {
        case HBD_ORIENTATION_HORIZONTAL:
            childrenSize.setWidth(childrenSize.width() + childSize.width());
            childrenSize.setHeight(std::max(childrenSize.height(), childSize.height()));
            break;
        case HBD_ORIENTATION_VERTICAL:
            childrenSize.setWidth(std::max(childrenSize.width(), childSize.width()));
            childrenSize.setHeight(childrenSize.height() + childSize.height());
            break;
        }
    }
    return RenderThemeGadget::preferredSize().expandedTo(childrenSize);
}

RenderThemeScrollbarGadget::RenderThemeScrollbarGadget(const RenderThemeGadget::Info& info, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position)
    : RenderThemeGadget(info, parent, siblings, position)
{
    gboolean hasBackward = false, hasForward = false, hasSecondaryBackward = false, hasSecondaryForward = false;
    if (hasBackward)
        m_steppers.add(Steppers::Backward);
    if (hasForward)
        m_steppers.add(Steppers::Forward);
    if (hasSecondaryBackward)
        m_steppers.add(Steppers::SecondaryBackward);
    if (hasSecondaryForward)
        m_steppers.add(Steppers::SecondaryForward);
}

void RenderThemeScrollbarGadget::renderStepper(cairo_t* cr, const FloatRect& paintRect, RenderThemeGadget* stepperGadget, HbdOrientation orientation, Steppers stepper)
{
    FloatRect contentsRect;
    stepperGadget->render(cr, paintRect, &contentsRect);
    double angle;
    switch (stepper) {
    case Steppers::Backward:
    case Steppers::SecondaryBackward:
        angle = orientation == HBD_ORIENTATION_VERTICAL ? 0 : 3 * (M_PI / 2);
        break;
    case Steppers::Forward:
    case Steppers::SecondaryForward:
        angle = orientation == HBD_ORIENTATION_VERTICAL ? M_PI / 2 : M_PI;
        break;
    }

    int stepperSize = std::max(contentsRect.width(), contentsRect.height());
//    gtk_render_arrow(stepperGadget->context(), cr, angle, contentsRect.x() + (contentsRect.width() - stepperSize) / 2,
//        contentsRect.y() + (contentsRect.height() - stepperSize) / 2, stepperSize);
}

#if 0
void RenderThemeScrollbarGadget::setState(HbdStateFlags state)
{
    m_state = state;
    if(m_orientation == HBD_ORIENTATION_VERTICAL)
    {
        setMarginBox(0, 0, 0, 0);
        setBorderBox(0, 0, 0, 0);
        setPaddingBox(0, 0, 0, 0);
    }
    else
    {
        if(state == HBD_STATE_FLAG_NORMAL)
        {
            setMarginBox(0, 7, 0, 0);
            setBorderBox(0, 0, 0, 0);
            setPaddingBox(0, 0, 0, 0);
        }
        else if(state == HBD_STATE_FLAG_PRELIGHT)
        {
            setMarginBox(0, 2, 0, 0);
            setBorderBox(0, 0, 0, 0);
            setPaddingBox(0, 0, 0, 0);
        }
        else
        {
            setMarginBox(0, 0, 0, 0);
            setBorderBox(0, 0, 0, 0);
            setPaddingBox(0, 0, 0, 0);
        }
    }
}
#endif
} // namespace WebCore
