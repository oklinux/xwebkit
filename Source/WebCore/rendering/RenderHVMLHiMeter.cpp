/* 
 * Copyright (C) 2019 ~ 2020, Beijing FMSoft Technologies Co., Ltd.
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

#if ENABLE(HIMETER_ELEMENT)

#include "RenderHVMLHiMeter.h"

#include "CanvasRenderingContext.h"
#include "Document.h"
#include "Frame.h"
#include "FrameView.h"
#include "GraphicsContext.h"
#include "HVMLHiMeterElement.h"
#include "HTMLNames.h"
#include "ImageQualityController.h"
#include "Page.h"
#include "PaintInfo.h"
#include "RenderView.h"
#include <wtf/IsoMallocInlines.h>

#define M_PI           3.14159265358979323846

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_ISO_ALLOCATED_IMPL(RenderHVMLHiMeter);

RenderHVMLHiMeter::RenderHVMLHiMeter(Element& element, RenderStyle&& style, BaseTypeFlags baseTypeFlags)
    : RenderElement(element, WTFMove(style), baseTypeFlags | RenderLayerModelObjectFlag)
{
    // Actual size is not known yet, report the default intrinsic size.
//    view().frameView().incrementVisuallyNonEmptyPixelCount(roundedIntSize(intrinsicSize()));
//	setNormalChildNeedsLayoutBit(true);
	setNeedsLayout();
}

HVMLHiMeterElement& RenderHVMLHiMeter::arcmeterElement() const
{
    return downcast<HVMLHiMeterElement>(nodeForNonAnonymous());
}

#if 0
bool RenderHVMLHiMeter::requiresLayer() const
{
    if (RenderReplaced::requiresLayer())
        return true;

    return false;
}

void RenderHVMLHiMeter::paintReplaced(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
#if 0
	RenderBox * child = lastChildBox();

	while(child)
	{
		printf("============================================================================================================================= render is %s\n", child->element()->nodeName().characters8());
		child = child->previousSiblingBox();
		printf("============================================================================================================================= get next box is %p\n", child);
	}
#endif
    auto contentSize = this->contentSize();
    auto leftBorder = borderLeft();
    auto topBorder = borderTop();
    auto leftPadding = paddingLeft();
    auto topPadding = paddingTop();
    
    float deviceScaleFactor = document().deviceScaleFactor();
    LayoutUnit borderWidth(1 / deviceScaleFactor);

    FloatRect rect = snapRectToDevicePixels(LayoutRect({ paintOffset.x() + leftBorder + leftPadding, paintOffset.y() + topBorder + topPadding }, contentSize), document().deviceScaleFactor());

    float length =  style().hiHandPosition();
    printf("======================================================================================================================= Length is %f\n", length);

    float angleInDegree = 0;
#if 0
    const Length& cx = style().cx();
    const Length& cy = style().cy();
    const Length& orr = style().r();
#else
    Length cx(0.5, Auto);
    Length cy(0.5, Auto);
    Length orr(std::min(rect.width() / 2.0, rect.height() / 2.0), Auto);
#endif

    float r = orr.value();
    float cxv = cx.isPercent() ? cx.value() / 100.0 : cx.value();
    float cyv = cy.isPercent() ? cy.value() / 100.0 : cy.value();
    FloatPoint circleCenter(rect.x() + rect.width() * cxv,  rect.y() + rect.height() * cyv);

    GraphicsContext& context = paintInfo.context();
    context.setShouldAntialias(true);
    paintHand(context, circleCenter, r,  angleInDegree);

#if 0
     for (auto& child : childrenOfType<HTMLHandElement>(arcmeterElement()))
     {
         printf("................................................child..........style=%p\n", &(child.renderer()->style()));
         printf("................................................child..........before get cx\n");
         Length cx = child.renderer()->style().cx();
         printf("................................................child..........after get cx\n");
         printf("................................................child..........cx=%f\n", cx.value());
     }
#endif
}

void RenderHVMLHiMeter::paintHand(GraphicsContext& context, FloatPoint& circleCenter, float r, float angleInDegree)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    path.addRect(FloatRect(x - r * 0.90f, y - r * 0.005f, r * 1.09f, r * 0.01f));
    path.addArc(FloatPoint(x, y), r * 0.016f, 0, 360 * M_PI/180, false);

    atm.translate(circleCenter);
    atm.rotate(angleInDegree);
    path.transform(atm);
    path.closeSubpath();

    context.setFillColor(Color(0xff, 0, 0));
    context.fillPath(path);

    path.clear();
    atm.makeIdentity();
    path.addArc(FloatPoint(x, y), r * 0.01f, 0, 360 * M_PI/180, false);
    atm.translate(circleCenter);
    path.transform(atm);
    path.closeSubpath();

    context.setFillColor(Color::black);
}
#endif
} // namespace WebCore

#endif // ENABLE(HIMETER_ELEMENT)
