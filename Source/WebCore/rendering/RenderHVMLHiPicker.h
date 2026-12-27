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

#pragma once

#if ENABLE(HIPICKER_ELEMENT)

#include "RenderBlockFlow.h"
#include "ScrollableArea.h"

namespace WebCore {

class HVMLHiPickerElement;

class RenderHVMLHiPicker final : public RenderBlockFlow {
    WTF_MAKE_ISO_ALLOCATED(RenderHVMLHiPicker);
public:
    RenderHVMLHiPicker(HVMLHiPickerElement&, RenderStyle&&);

    HVMLHiPickerElement& selectElement() const;

    void selectionChanged();

    void scrollFrom(const IntPoint& point);
    LayoutRect itemBoundingBoxRect(const LayoutPoint&, int index);
    void wheelMove(float offset);
    void keyMove(float offset);
    void dragMove(float offset);
    void stopDrag();
    bool isAutoScroll() { return m_isAutoScroll; }
    void doAutoScroll(float speed, int direct);
    void doScroll(float offset);
    void stopAutoScroll();

private:
    void element() const = delete;

    const char* renderName() const override { return "RenderHVMLHiPicker"; }

    bool isHiPicker() const override { return true; }

    void updateFromElement() override;
    bool hasControlClip() const override { return true; }
    void paintObject(PaintInfo&, const LayoutPoint&) override;
    LayoutRect controlClipRect(const LayoutPoint&) const override;

    LayoutUnit itemHeight() const;

    enum class ConsiderPadding { Yes, No };
    int numVisibleItems(ConsiderPadding = ConsiderPadding::No) const;
    int numItems() const;

    void paintItem(PaintInfo&, const LayoutPoint&);
    void paintItemBackground(PaintInfo&, const LayoutPoint&);
    void paintItemMask(PaintInfo&, const LayoutPoint&);
    void paintSelectedItemBeforeAfter(PaintInfo&, const LayoutPoint&);
    void paintSelectedItemBorder(PaintInfo&, const LayoutPoint&);
    void paintItemForeground(PaintInfo&, int listIndex, const AffineTransform& transform, const LayoutRect& layoutRect, float degree, const RenderStyle* style);
    void autoScrollTimerFired();
    void stopTimerFired();
    void playAudio(FloatRect rect, LayoutPoint point, int index);

    int m_hiPickerItems;
    LayoutPoint m_paintOffset;
    int m_moveOffset;
    float m_layoutOffset;
    bool m_endToEnd;
    bool m_isAutoScroll;
    Timer m_autoScrollTimer;
    Timer m_stopAudioTimer;
    RefPtr<TimingFunction> m_timingFunction;
    MonotonicTime m_autoScrollStartTime;
    MonotonicTime m_autoScrollStopTime;
    int m_counter;
    float m_autoScrollOffset;
    float m_autoScrollLastPos;
    int m_currentIndex;
    float m_selectItemY;
};

} // namepace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderHVMLHiPicker, isHiPicker())

#endif // ENABLE(HIPICKER_ELEMENT)
