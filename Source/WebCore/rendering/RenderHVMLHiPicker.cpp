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

#if ENABLE(HIPICKER_ELEMENT)

#include "RenderHVMLHiPicker.h"

#include "AXObjectCache.h"
#include "CSSFontSelector.h"
#include "DeprecatedGlobalSettings.h"
#include "Document.h"
#include "EventHandler.h"
#include "FocusController.h"
#include "Frame.h"
#include "FrameSelection.h"
#include "FrameView.h"
#include "GraphicsContext.h"
#include "HTMLNames.h"
#include "HVMLHiItemElement.h"
#include "HTMLOptGroupElement.h"
#include "HVMLHiPickerElement.h"
#include "HitTestResult.h"
#include "NodeRenderStyle.h"
#include "Page.h"
#include "PaintInfo.h"
#include "RenderLayer.h"
#include "RenderLayoutState.h"
#include "RenderScrollbar.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "ScrollAnimator.h"
#include "Scrollbar.h"
#include "ScrollbarTheme.h"
#include "Settings.h"
#include "SpatialNavigation.h"
#include "StyleResolver.h"
#include "StyleTreeResolver.h"
#include "ContentData.h"
#include "EventNames.h"
#include "Gradient.h"
#include <math.h>
#include <wtf/IsoMallocInlines.h>
#include <wtf/StackStats.h>

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_ISO_ALLOCATED_IMPL(RenderHVMLHiPicker);
 
const int rowSpacing = 1;

const int optionsSpacingHorizontal = 2;
const float baseDegree = 20.0f;
const float splitStep = 2.0f;
const float degreeStep = baseDegree / splitStep;
const float autoScrollTime = 1500; // ms
const float autoScrollTimerRepeating = 20; //ms
const int minAnimFrames = autoScrollTime / autoScrollTimerRepeating / 3;
const float scrollTime = 150; // ms
const float baseDeceleration = 0.00003;
const float maxFactor = 3000.0;
const float minFactor = 1.0;
const int endtoendLimit = 9;

RenderHVMLHiPicker::RenderHVMLHiPicker(HVMLHiPickerElement& element, RenderStyle&& style)
    : RenderBlockFlow(element, WTFMove(style))
    , m_hiPickerItems(9)
    , m_moveOffset(0)
    , m_layoutOffset(0)
    , m_endToEnd(false)
    , m_autoScrollTimer(*this, &RenderHVMLHiPicker::autoScrollTimerFired)
    , m_stopAudioTimer(*this, &RenderHVMLHiPicker::stopTimerFired)
    , m_timingFunction(CubicBezierTimingFunction::create(0.17, 0.89, 0.45, 1.0))
{
}

HVMLHiPickerElement& RenderHVMLHiPicker::selectElement() const
{
    return downcast<HVMLHiPickerElement>(nodeForNonAnonymous());
}

void RenderHVMLHiPicker::updateFromElement()
{
    repaint();
}

void RenderHVMLHiPicker::selectionChanged()
{
    int selectedIndex = selectElement().selectedIndex();
    int offset = - (int)(itemHeight() * selectedIndex);
    if (offset != (int)m_layoutOffset)
    {
        doScroll(offset - m_layoutOffset);
    }
}

LayoutUnit RenderHVMLHiPicker::itemHeight() const
{
    HVMLHiPickerElement& element = selectElement();

    const RenderStyle* pseudoSelectedStyle = element.getPseudoSelectedRenderStyle();
    int selectedFontH = pseudoSelectedStyle ? pseudoSelectedStyle->fontMetrics().height() : 0;

    const RenderStyle* pseudoItemStyle = element.getPseudoItemRenderStyle();
    int itemFontH = pseudoItemStyle ? pseudoItemStyle->fontMetrics().height() : 0;
    int iH = std::max(selectedFontH, itemFontH); 
    int rH = style().fontMetrics().height();
    return std::max(iH, rH) + rowSpacing;
}

LayoutRect RenderHVMLHiPicker::controlClipRect(const LayoutPoint& additionalOffset) const
{
    // Clip against the padding box, to give <option>s and overlay scrollbar some extra space
    // to get painted.
    LayoutRect clipRect = paddingBoxRect();
    clipRect.moveBy(additionalOffset);
    return clipRect;
}

int RenderHVMLHiPicker::numVisibleItems(ConsiderPadding considerPadding) const
{
    // Only count fully visible rows. But don't return 0 even if only part of a row shows.
    int visibleItemsExcludingPadding = std::max<int>(1, (contentHeight() + rowSpacing) / itemHeight());
    if (considerPadding == ConsiderPadding::No)
        return visibleItemsExcludingPadding < m_hiPickerItems ? visibleItemsExcludingPadding : m_hiPickerItems;

    int items = visibleItemsExcludingPadding;
    return items < m_hiPickerItems ? items : m_hiPickerItems;
}

int RenderHVMLHiPicker::numItems() const
{
    return selectElement().listItems().size();
}

void RenderHVMLHiPicker::scrollFrom(const IntPoint& point)
{
    FloatPoint absPoint = localToAbsolute(FloatPoint(point.x(), point.y()));

    const Vector<HTMLElement*>& listItems = selectElement().listItems();
    int size = listItems.size();
    for (int i = 0; i < size; i++)
    {
        if (is<HVMLHiItemElement>(*listItems[i]))
        {
            FloatRect rect = downcast<HVMLHiItemElement>(*listItems[i]).layoutRect();
            if (rect.contains(absPoint))
            {
                int offset = - (int)(itemHeight() * i);
                if (offset != (int)m_layoutOffset)
                {
                    doScroll(offset - m_layoutOffset);
                }
            }
        }
    }
}

LayoutRect RenderHVMLHiPicker::itemBoundingBoxRect(const LayoutPoint& additionalOffset, int index)
{
    LayoutUnit x = additionalOffset.x() + borderLeft() + paddingLeft();

    int visibileItems = numVisibleItems(ConsiderPadding::Yes);
    int selectedIndex = selectElement().selectedIndex();
    int topSize = (visibileItems - 1) / 2;
    int firstI = selectedIndex <= 0 ? 0 : (selectedIndex - topSize);
    firstI = firstI <= 0 ? 0 : firstI;

    LayoutUnit y = additionalOffset.y() + borderTop() + paddingTop() + itemHeight() * (topSize + (index - selectedIndex));
    return LayoutRect(x, y, contentWidth(), itemHeight());
}

void RenderHVMLHiPicker::paintObject(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    m_paintOffset = paintOffset;
    int listItemsSize = numItems();
    m_endToEnd = selectElement().hasAttribute("endtoend") && listItemsSize >= endtoendLimit;

    if (style().visibility() != Visibility::Visible)
        return;
    
    switch (paintInfo.phase) {
        case PaintPhase::Foreground:
            paintItem(paintInfo, paintOffset);
            paintItemMask(paintInfo, paintOffset);
            paintSelectedItemBeforeAfter(paintInfo, paintOffset);
            paintSelectedItemBorder(paintInfo, paintOffset);
            break;

        case PaintPhase::ChildBlockBackgrounds: 
            paintItemBackground(paintInfo, paintOffset);
            break;

        default:
            break;
    }

    // Paint the children.
    RenderBlockFlow::paintObject(paintInfo, paintOffset);
}

static LayoutSize itemOffsetForAlignment(TextRun textRun, const RenderStyle* itemStyle, FontCascade itemFont, LayoutRect itemBoudingBox)
{
    TextAlignMode actualAlignment = itemStyle->textAlign();
    // FIXME: Firefox doesn't respect TextAlignMode::Justify. Should we?
    // FIXME: Handle TextAlignMode::End here
    if (actualAlignment == TextAlignMode::Start || actualAlignment == TextAlignMode::Justify)
        actualAlignment = itemStyle->isLeftToRightDirection() ? TextAlignMode::Left : TextAlignMode::Right;

    LayoutSize offset = LayoutSize(0, itemFont.fontMetrics().ascent());
    if (actualAlignment == TextAlignMode::Right || actualAlignment == TextAlignMode::WebKitRight) {
        float textWidth = itemFont.width(textRun);
        offset.setWidth(itemBoudingBox.width() - textWidth - optionsSpacingHorizontal);
    } else if (actualAlignment == TextAlignMode::Center || actualAlignment == TextAlignMode::WebKitCenter) {
        float textWidth = itemFont.width(textRun);
        offset.setWidth((itemBoudingBox.width() - textWidth) / 2);
    } else {
        offset.setWidth(optionsSpacingHorizontal);
    }
    return offset;
}

void RenderHVMLHiPicker::paintItemBackground(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    float maskH = contentHeight() / 2.0f - itemHeight() / 2.0f;
    HVMLHiPickerElement& element = selectElement();

    LayoutUnit x = paintOffset.x() + borderLeft() + paddingLeft();
    LayoutUnit y = paintOffset.y() + borderTop() + paddingTop();
    LayoutRect itemRect = LayoutRect(x, y, contentWidth(), maskH);

    const RenderStyle * pseudoItemStyle = element.getPseudoItemRenderStyle();
    if(pseudoItemStyle)
    {
        Color color = pseudoItemStyle->backgroundColor();
        paintInfo.context().fillRect(snappedIntRect(itemRect), color);

        itemRect = LayoutRect(x, y + maskH + itemHeight(), contentWidth(), maskH);
        paintInfo.context().fillRect(snappedIntRect(itemRect), color);
    }


    const RenderStyle * pseudoSelectedStyle = element.getPseudoSelectedRenderStyle();
    if(pseudoSelectedStyle)
    {
        Color color = pseudoSelectedStyle->backgroundColor();
        itemRect = LayoutRect(x, y + maskH, contentWidth(), itemHeight());
        paintInfo.context().fillRect(snappedIntRect(itemRect), color);
    }
}

void RenderHVMLHiPicker::paintItemMask(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    float maskH = contentHeight() / 2.0f - itemHeight() / 2.0f;

    LayoutUnit x = paintOffset.x() + borderLeft() + paddingLeft();
    LayoutUnit y = paintOffset.y() + borderTop() + paddingTop();
    LayoutRect itemRect = LayoutRect(x, y, contentWidth(), maskH);

    HVMLHiPickerElement& element = selectElement();
    const RenderStyle * pseudoItemStyle = element.getPseudoItemRenderStyle();
    Color color = Color::white;
    if(pseudoItemStyle && pseudoItemStyle->hasBackground())
    {
        color = pseudoItemStyle->backgroundColor();
    }

    Ref<Gradient> gradient = Gradient::create(Gradient::LinearData{FloatPoint(x, y), FloatPoint(x, y + maskH)});
    gradient->addColorStop({0.8, color.colorWithAlpha(0.8)});
    gradient->addColorStop({1.0, color.colorWithAlpha(0.4)});
    Gradient& gr  = gradient;

    itemRect.intersect(controlClipRect(paintOffset));
    paintInfo.context().setFillGradient(gr);
    paintInfo.context().fillRect(snappedIntRect(itemRect));

    itemRect = LayoutRect(x, y + maskH + itemHeight(), contentWidth(), maskH);

    Ref<Gradient> gradient2 = Gradient::create(Gradient::LinearData{FloatPoint(x, y), FloatPoint(x, y + maskH)});
    gradient2->addColorStop({0.2, color.colorWithAlpha(0.4)});
    gradient2->addColorStop({1.0, color.colorWithAlpha(0.8)});
    Gradient& gr2  = gradient2;
    paintInfo.context().setFillGradient(gr2);
    paintInfo.context().fillRect(snappedIntRect(itemRect));
}

void RenderHVMLHiPicker::paintSelectedItemBeforeAfter(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    float maskH = contentHeight() / 2.0f - itemHeight() / 2.0f;

    LayoutUnit x = paintOffset.x() + borderLeft() + paddingLeft();
    LayoutUnit y = paintOffset.y() + borderTop() + paddingTop();
    float w =  contentWidth() / 3;

    HVMLHiPickerElement& element = selectElement();
    const RenderStyle * pseudoAfterStyle = element.getPseudoAfterRenderStyle();
    if(pseudoAfterStyle)
    {
        Color color = pseudoAfterStyle->backgroundColor();
        if (pseudoAfterStyle->hasContent())
        {
            const ContentData* contentData = pseudoAfterStyle->contentData();
            if (contentData->isText())
            {
                auto& tcd = downcast<TextContentData>(*contentData);
                const String& text = tcd.text();
                TextRun textRun(text, 0, 0, AllowRightExpansion, pseudoAfterStyle->direction(), isOverride(pseudoAfterStyle->unicodeBidi()), true);
                FontCascade itemFont = pseudoAfterStyle->fontCascade();
                float textWidth = itemFont.width(textRun);

                Color textColor = pseudoAfterStyle->visitedDependentColorWithColorFilter(CSSPropertyColor);

                float posX = textWidth < w ? x + contentWidth().toFloat() - textWidth - (w - textWidth) / 2 : x + contentWidth().toFloat() - w;
                float posY = y + maskH + itemFont.fontMetrics().ascent();
                FloatRect rect(x + contentWidth() - w, y + maskH, w, itemHeight());
                paintInfo.context().save();
                paintInfo.context().clip(rect);
                paintInfo.context().fillRect(rect, color);
                paintInfo.context().setFillColor(textColor);
                paintInfo.context().drawBidiText(itemFont, textRun, FloatPoint(posX, posY));
                paintInfo.context().restore();
            }
        }
    }

    const RenderStyle * pseudoBeforeStyle = element.getPseudoBeforeRenderStyle();
    if(pseudoBeforeStyle)
    {
        Color color = pseudoBeforeStyle->backgroundColor();
        if (pseudoBeforeStyle->hasContent())
        {
            const ContentData* contentData = pseudoBeforeStyle->contentData();
            if (contentData->isText())
            {
                auto& tcd = downcast<TextContentData>(*contentData);
                const String& text = tcd.text();
                TextRun textRun(text, 0, 0, AllowRightExpansion, pseudoBeforeStyle->direction(), isOverride(pseudoBeforeStyle->unicodeBidi()), true);
                FontCascade itemFont = pseudoAfterStyle->fontCascade();
                float textWidth = itemFont.width(textRun);

                Color textColor = pseudoAfterStyle->visitedDependentColorWithColorFilter(CSSPropertyColor);

                float posX = textWidth < w ? x + (w - textWidth) / 2 : x.toFloat();
                float posY = y + maskH + itemFont.fontMetrics().ascent();
                FloatRect rect(x, y + maskH, w, itemHeight());
                paintInfo.context().save();
                paintInfo.context().clip(rect);
                paintInfo.context().fillRect(rect, color);
                paintInfo.context().setFillColor(textColor);
                paintInfo.context().drawBidiText(itemFont, textRun, FloatPoint(posX, posY));
                paintInfo.context().restore();
            }
        }

    }
}

void RenderHVMLHiPicker::paintSelectedItemBorder(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    float maskH = contentHeight() / 2.0f - itemHeight() / 2.0f;

    LayoutUnit baseX = paintOffset.x() + borderLeft() + paddingLeft();
    LayoutUnit baseY = paintOffset.y() + borderTop() + paddingTop();
    HVMLHiPickerElement& element = selectElement();

    const RenderStyle * pseudoSelectedStyle = element.getPseudoSelectedRenderStyle();

    bool hasCSSBorder = false;
    if(pseudoSelectedStyle)
    {
        Color color = pseudoSelectedStyle->backgroundColor();
        if (pseudoSelectedStyle->hasBorder())
        {
            hasCSSBorder = true;
            BackgroundBleedAvoidance bleedAvoidance = determineBackgroundBleedAvoidance(paintInfo.context());
            paintBorder(paintInfo, LayoutRect(baseX, baseY + maskH, contentWidth(), itemHeight()), *pseudoSelectedStyle, bleedAvoidance);
        }
    }

    if (!hasCSSBorder)
    {
        paintInfo.context().fillRect(IntRect(baseX, baseY + maskH, contentWidth(), 1), Color::gray);
        paintInfo.context().fillRect(IntRect(baseX, baseY + maskH + itemHeight(), contentWidth(), 1), Color::gray);
    }
}

void RenderHVMLHiPicker::paintItem(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    float maskH = contentHeight() / 2.0f - itemHeight() / 2.0f;
    int listItemsSize = numItems();
    int visibileItems = numVisibleItems(ConsiderPadding::Yes);
    int selectedIndex = selectElement().selectedIndex();
    int topSize = (visibileItems - 1) / 2;
    int firstI = selectedIndex <= 0 ? 0 : (selectedIndex - topSize);
    firstI = firstI <= 0 ? 0 : firstI;

    if ((int)m_layoutOffset == 0 && selectedIndex != 0 && !m_isAutoScroll)
    {
        m_layoutOffset = - (int)(itemHeight() * selectedIndex);
    }

    if (listItemsSize <= 0)
    {
        return;
    }

    const Vector<HTMLElement*>& listItems = selectElement().listItems();
    LayoutRect lr;
    for (int i = 0; i < listItemsSize; i++)
    {
        downcast<HVMLHiItemElement>(*listItems[i]).setLayoutRect(lr);
    }

    LayoutUnit baseX = paintOffset.x() + borderLeft() + paddingLeft();
    LayoutUnit baseY = paintOffset.y() + borderTop() + paddingTop();

    TransformationMatrix tmm;

    float topY = baseY;
    float limitH = (topSize * 2 + 1) * itemHeight().toFloat();
    float selectItemY = baseY + maskH;
    m_selectItemY = maskH;
    FloatRect rectLimit(baseX, topY, contentWidth(), limitH);
    FloatRect selectedRect(baseX, selectItemY, contentWidth(), itemHeight());
    FloatRect audioRect(baseX, selectItemY + itemHeight() / 4, contentWidth(), itemHeight() / 2);


    HVMLHiPickerElement& element = selectElement();
    const RenderStyle* pseudoSelectedStyle = element.getPseudoSelectedRenderStyle();
    const RenderStyle* pseudoItemStyle = element.getPseudoItemRenderStyle();

    paintInfo.context().save();
    paintInfo.context().clip(rectLimit);

    float calcLayoutOffset = m_layoutOffset + selectItemY;

    if (m_endToEnd && calcLayoutOffset >= topY && calcLayoutOffset < (rectLimit.y() + rectLimit.height()) && listItemsSize > 1)
    {
        int offset = (int)(calcLayoutOffset - itemHeight().toInt());

        int i = listItemsSize - 1;
        while(offset >= topY && i >= 0)
        {
            LayoutUnit x = baseX;
            LayoutUnit y = offset;
            LayoutUnit w = contentWidth();
            LayoutUnit h = itemHeight();

            offset -= itemHeight().toInt();;

            LayoutRect r(x, y, w, h);
            LayoutPoint lp = r.location();
            if (!rectLimit.contains(lp))
            {
                i--;
                continue;
            }

            float ah = fabs(r.y() - selectItemY);
            float degree = degreeStep * ((int)ah / (itemHeight() / splitStep));

            playAudio(audioRect, lp, i);
            paintInfo.context().save();

            HTMLElement* listItemElement = listItems[i];
            if (is<HVMLHiItemElement>(*listItemElement))
                downcast<HVMLHiItemElement>(*listItemElement).setLayoutRect(r);
            if (degree > 0)
            {
                paintInfo.context().translate(FloatPoint(lp.x(), lp.y() + r.height()));
                r.setLocation(LayoutPoint(FloatPoint(0, -r.height())));
            }
            else
            {
                paintInfo.context().translate(lp);
                r.setLocation(LayoutPoint(FloatPoint(0, 0)));
            }

            tmm.makeIdentity();
            tmm.rotate3d(degree, 0, 0);
            paintItemForeground(paintInfo, i, tmm.toAffineTransform(), r, degree, pseudoItemStyle);

            paintInfo.context().restore();
            i--;
        }
    }

    for (int i = 0; i < listItemsSize; i++)
    {
        LayoutUnit x = baseX;
        LayoutUnit y = LayoutUnit(calcLayoutOffset);
        LayoutUnit w = contentWidth();
        LayoutUnit h = itemHeight();

        calcLayoutOffset += h;

        LayoutRect r(x, y, w, h);
        LayoutPoint lp = r.location();

        if (!rectLimit.contains(lp))
        {
            continue;
        }

        playAudio(audioRect, lp, i);
        const RenderStyle* style = selectedRect.contains(r) ? pseudoSelectedStyle : pseudoItemStyle; 

        float ah = y.toFloat() - selectItemY;
        float degree = - degreeStep * ((int)ah / (itemHeight() / splitStep));

        paintInfo.context().save();

        HTMLElement* listItemElement = listItems[i];
        if (is<HVMLHiItemElement>(*listItemElement))
            downcast<HVMLHiItemElement>(*listItemElement).setLayoutRect(r);
        if (degree > 0)
        {
            paintInfo.context().translate(FloatPoint(lp.x(), lp.y() + r.height()));
            r.setLocation(LayoutPoint(FloatPoint(0, -r.height())));
        }
        else
        {
            paintInfo.context().translate(lp);
            r.setLocation(LayoutPoint(FloatPoint(0, 0)));
        }

        tmm.makeIdentity();
        tmm.rotate3d(degree, 0, 0);

        paintItemForeground(paintInfo, i, tmm.toAffineTransform(), r, degree, style);

        paintInfo.context().restore();
    }

    float end = rectLimit.y() + rectLimit.height();
    if (m_endToEnd && calcLayoutOffset < end && listItemsSize > 1)
    {
        int offset = (int)calcLayoutOffset;
        int i = 0;
        while(offset < end && i < listItemsSize)
        {
            LayoutUnit x = baseX;
            LayoutUnit y = offset;
            LayoutUnit w = contentWidth();
            LayoutUnit h = itemHeight();

            offset += itemHeight().toInt();;

            LayoutRect r(x, y, w, h);
            LayoutPoint lp = r.location();
            if (!rectLimit.contains(lp))
            {
                i++;
                continue;
            }

            float ah = y.toFloat() - selectItemY;
            float degree = - degreeStep * ((int)ah / (itemHeight() / splitStep));

            playAudio(audioRect, lp, i);
            paintInfo.context().save();

            HTMLElement* listItemElement = listItems[i];
            if (is<HVMLHiItemElement>(*listItemElement))
                downcast<HVMLHiItemElement>(*listItemElement).setLayoutRect(r);
            if (degree > 0)
            {
                paintInfo.context().translate(FloatPoint(lp.x(), lp.y() + r.height()));
                r.setLocation(LayoutPoint(FloatPoint(0, -r.height())));
            }
            else
            {
                paintInfo.context().translate(lp);
                r.setLocation(LayoutPoint(FloatPoint(0, 0)));
            }

            tmm.makeIdentity();
            tmm.rotate3d(degree, 0, 0);
            paintItemForeground(paintInfo, i, tmm.toAffineTransform(), r, degree, pseudoItemStyle);

            paintInfo.context().restore();
            i++;
        }
    }
    paintInfo.context().restore();
}

void RenderHVMLHiPicker::paintItemForeground(PaintInfo& paintInfo, int listIndex, const AffineTransform& transform, const LayoutRect& layoutRect, float degree, const RenderStyle* iStyle)
{
    const Vector<HTMLElement*>& listItems = selectElement().listItems();
    HTMLElement* listItemElement = listItems[listIndex];

    auto& itemStyle = iStyle ? *iStyle : *listItemElement->computedStyle();

    if (itemStyle.visibility() == Visibility::Hidden)
        return;

    String itemText;
    bool isOptionElement = is<HVMLHiItemElement>(*listItemElement);
    if (isOptionElement)
        itemText = downcast<HVMLHiItemElement>(*listItemElement).textIndentedToRespectGroupLabel();
    else if (is<HTMLOptGroupElement>(*listItemElement))
        itemText = downcast<HTMLOptGroupElement>(*listItemElement).groupLabelText();
    itemText = applyTextTransform(style(), itemText, ' ');

    if (itemText.isNull())
        return;

    Color textColor = itemStyle.visitedDependentColorWithColorFilter(CSSPropertyColor);
    paintInfo.context().setFillColor(textColor);

    TextRun textRun(itemText, 0, 0, AllowRightExpansion, itemStyle.direction(), isOverride(itemStyle.unicodeBidi()), true);
    FontCascade itemFont = style().fontCascade();
    LayoutRect r = layoutRect;
#if 0
            const RenderStyle* pseudoSelectedStyle = selectElement().getPseudoSelectedRenderStyle();
            BackgroundBleedAvoidance bleedAvoidance = determineBackgroundBleedAvoidance(paintInfo.context());
            paintBorder(paintInfo, r, *pseudoSelectedStyle, bleedAvoidance);
#endif
    LayoutSize size = itemOffsetForAlignment(textRun, &itemStyle, itemFont, r);
    r.move(size);
    float h = (r.height() - size.height()) / 2.0f;

    paintInfo.context().save();
    if (degree >= 0)
    {
        paintInfo.context().translate(FloatPoint(0, h * fabs(degree) / baseDegree));
    }
    else 
    {
        paintInfo.context().translate(FloatPoint(0, -h * fabs(degree) / baseDegree));
    }

    paintInfo.context().concatCTM(transform);
    paintInfo.context().drawBidiText(itemFont, textRun, roundedIntPoint(r.location()));
    paintInfo.context().restore();
}

void RenderHVMLHiPicker::wheelMove(float offset)
{
    int listItemsSize = numItems();
    int selectedIndex = selectElement().selectedIndex();
    if (offset > 0)
    {
        if (selectedIndex == listItemsSize - 1) 
        {
            if (m_endToEnd)
            {
                selectElement().startAudio();
                m_stopAudioTimer.startRepeating(0.2_s);
                m_layoutOffset = 0;
                selectElement().setSelectedIndex(0);
            }
            else
            {
                return;
            }
        }
        else
        {
            selectElement().startAudio();
            m_stopAudioTimer.startRepeating(0.2_s);
            m_layoutOffset = -(selectedIndex + 1) * itemHeight().toInt();
            selectElement().setSelectedIndex(selectedIndex + 1);
        }
    }
    else if (offset < 0)
    {
        if (selectedIndex <= 0)
        {
            if (m_endToEnd)
            {
                selectElement().startAudio();
                m_stopAudioTimer.startRepeating(0.2_s);
                m_layoutOffset = - (listItemsSize - 1) * itemHeight().toInt();
                selectElement().setSelectedIndex(listItemsSize - 1);
            }
            else
            {
                return;
            }
        }
        else
        {
            selectElement().startAudio();
            m_stopAudioTimer.startRepeating(0.2_s);
            m_layoutOffset = -(selectedIndex - 1) * itemHeight().toInt();
            selectElement().setSelectedIndex(selectedIndex - 1);
        }
    }
}

void RenderHVMLHiPicker::keyMove(float offset)
{
    int listItemsSize = numItems();
    int selectedIndex = selectElement().selectedIndex();
    if (offset > 0)
    {
        if (selectedIndex == listItemsSize - 1)
        {
            if (m_endToEnd)
            {
                selectElement().startAudio();
                m_stopAudioTimer.startRepeating(0.2_s);
                doScroll(-itemHeight().toInt());
            }
            else
            {
                return;
            }
        }
        else
        {
            selectElement().startAudio();
            m_stopAudioTimer.startRepeating(0.2_s);
            doScroll(-itemHeight().toInt());
        }
    }
    else if (offset < 0)
    {
        if (selectedIndex <= 0)
        {
            if (m_endToEnd)
            {
                selectElement().startAudio();
                m_stopAudioTimer.startRepeating(0.2_s);
                int offset = - (int)(itemHeight() * (listItemsSize - 1));
                doScroll(itemHeight().toInt());
            }
            else
            {
                return;
            }
        }
        else
        {
            selectElement().startAudio();
            m_stopAudioTimer.startRepeating(0.2_s);
            doScroll(itemHeight().toInt());
        }
    }
}

void RenderHVMLHiPicker::dragMove(float offset)
{
    int listItemsSize = numItems();
    int start = 0;
    int end = - (listItemsSize - 1) * itemHeight().toInt();

    float op = fabs(offset);

    if (offset < 0)
    {
        int next = m_layoutOffset - op;
        int eee = m_endToEnd ? (end - itemHeight().toInt()) : end;
        if (next <= eee)
        {
            if (m_endToEnd)
            {
                m_layoutOffset = start;
            }
            else
            {
                stopAutoScroll();
                stopDrag();
                return;
            }
        }
        else
        {
            m_layoutOffset -= op;
        }
    }
    else if (offset > 0)
    {
        int next = m_layoutOffset + op;
        int bbb = m_endToEnd ? (start + itemHeight().toInt()) : start;
        if (next >= bbb)
        {
            if (m_endToEnd)
            {
                m_layoutOffset = end;
            }
            else
            {
                stopAutoScroll();
                stopDrag();
                return;
            }
        }
        else
        {
            m_layoutOffset += op;
        }
    }
    repaint();
}

void RenderHVMLHiPicker::stopDrag()
{
    int listItemsSize = numItems();

    int cc = abs((int)m_layoutOffset  / itemHeight().toInt());
    int cs = abs((int)m_layoutOffset % itemHeight().toInt());
    int step = itemHeight().toInt() / 2;
    int next = (cs > step)? cc + 1 : cc;
    if (m_endToEnd)
    {
        if (m_layoutOffset > 0)
        {
            next = (cs > step)? listItemsSize - 1 : cc;
        }
        else if (next > listItemsSize -1)
        {
            next =  0;
        }
    }

    m_layoutOffset = -next * itemHeight().toInt();
    selectElement().setSelectedIndex(next);
    selectElement().stopAudio();
}

void RenderHVMLHiPicker::stopAutoScroll()
{
    if (m_autoScrollTimer.isActive())
    {
        m_autoScrollTimer.stop();
        selectElement().dispatchEvent(Event::create(eventNames().pickendEvent, Event::CanBubble::No, Event::IsCancelable::No));
    }
    m_isAutoScroll = false;
}

void RenderHVMLHiPicker::doAutoScroll(float speed, int direct)
{
    int listItemsSize = numItems();
    if (listItemsSize <= 1)
    {
        return;
    }

    float factor = style().hiPickerDampingFactor();
    factor = factor <= 0.0 ? minFactor : (factor > maxFactor ? maxFactor : factor); 
    float deceleration = baseDeceleration * factor;
    float offset = (speed > 1 ?  speed / deceleration : std::pow(speed, 2) / deceleration) * (direct > 0 ? 1 : -1);

    m_counter = 0;
    m_autoScrollStartTime = MonotonicTime::now();
    m_autoScrollStopTime = m_autoScrollStartTime + Seconds::fromMilliseconds(autoScrollTime); 

    int c = (int)fabs(offset) / itemHeight().toInt();

    float cOffset = itemHeight().toInt() * c  * (offset > 0 ? 1 : -1);

    m_autoScrollOffset = cOffset;
    m_autoScrollLastPos = 0;
    m_autoScrollTimer.startRepeating(Seconds::fromMilliseconds(autoScrollTimerRepeating));
    m_isAutoScroll = true;
    stopDrag();
    selectElement().dispatchEvent(Event::create(eventNames().pickstartEvent, Event::CanBubble::No, Event::IsCancelable::No));

    autoScrollTimerFired();
}

void RenderHVMLHiPicker::doScroll(float offset)
{
    m_counter = 0;
    m_autoScrollStartTime = MonotonicTime::now();
    m_autoScrollStopTime = m_autoScrollStartTime + Seconds::fromMilliseconds(scrollTime); 
    m_autoScrollOffset = offset;
    m_autoScrollLastPos = 0;
    m_autoScrollTimer.startRepeating(0.005_s);
    m_isAutoScroll = true;
    stopDrag();
    selectElement().dispatchEvent(Event::create(eventNames().pickstartEvent, Event::CanBubble::No, Event::IsCancelable::No));

    autoScrollTimerFired();
}

void RenderHVMLHiPicker::autoScrollTimerFired()
{
    m_counter++;
    MonotonicTime nowS = MonotonicTime::now();
    float elapsedTime = (nowS - m_autoScrollStartTime).value();
    float duration = Seconds::fromMilliseconds(autoScrollTime).value();
    float inputTime = elapsedTime / duration; 
    double trans = m_timingFunction->transformTime(inputTime, duration);
    float pos = m_autoScrollOffset * trans; 
    float move = pos - m_autoScrollLastPos;
    m_autoScrollLastPos = pos;
    dragMove(move);

    if (nowS > m_autoScrollStopTime || (m_counter > minAnimFrames && (roundf(fabs(move)) < 1)))
    {
        stopAutoScroll();
        float move = m_autoScrollOffset - m_autoScrollLastPos;
        dragMove(move);
        stopDrag();
    }
}

void RenderHVMLHiPicker::stopTimerFired()
{
    selectElement().stopAudio();
}

void RenderHVMLHiPicker::playAudio(FloatRect rect, LayoutPoint point, int index)
{
    if (rect.contains(point) && m_currentIndex != index)
    {
        selectElement().stopAudio();
        selectElement().startAudio();
        m_currentIndex = index;
    }
}

} // namespace WebCore

#endif // ENABLE(HIPICKER_ELEMENT)
