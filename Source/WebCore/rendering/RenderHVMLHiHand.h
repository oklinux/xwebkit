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

#if ENABLE(HIHAND_ELEMENT)

#include "RenderReplaced.h"
#include "RenderImageResource.h"

namespace WebCore {

class HVMLHiHandElement;

class RenderHVMLHiHand final : public RenderReplaced {
    WTF_MAKE_ISO_ALLOCATED(RenderHVMLHiHand);
public:
    RenderHVMLHiHand(HVMLHiHandElement&, RenderStyle&&);

    struct ColorStop {
        float offset { 0 };
        Color color;

        ColorStop() = default;
        ColorStop(float offset, const Color& color)
            : offset(offset)
            , color(color)
        {
        }
    };

    HVMLHiHandElement& handElement() const;

//    bool canHaveChildren() const override{ return true; }
//    bool canHaveGeneratedChildren() const override{ return canHaveChildren(); }
    RenderImageResource& imageResource() { return *m_imageResource; }
    const RenderImageResource& imageResource() const { return *m_imageResource; }
    CachedImage* cachedImage() const { return imageResource().cachedImage(); }
private:
    bool requiresLayer() const override;
    bool isHiHand() const override { return true; }
    const char* renderName() const override { return "RenderHVMLHiHand"; }
    void paintReplaced(PaintInfo&, const LayoutPoint&) override;

    void paintHandDefault(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float angleInDegree, float needleAnchorX, float needleAnchorY);
    void paintHandByImage(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float angleInDegree, float needleAnchorX, float needleAnchorY);
    void paintHandStripe(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float endInDegree,float angleInDegree, bool isClockwise);
    void paintHandStripeByImage(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise);
    void paintHandStripeBySolid(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise, Color& solidColor);
    void paintHandStripeByGradient(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise, RefPtr<Gradient>& gradient);

	void styleDidChange(StyleDifference, const RenderStyle* oldStyle) override;
    void styleWillChange(StyleDifference, const RenderStyle& newStyle) override;

    bool startAnimation(double timeOffset, const Animation&, const KeyframeList&) override;
    void animationPaused(double timeOffset, const String& name) override;
    void animationFinished(const String& name) override;

    void suspendAnimations(MonotonicTime = MonotonicTime()) override;
private:
    std::unique_ptr<RenderImageResource> m_imageResource;
    bool m_isAnimation;
    ColorStop m_colorStops[4];
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderHVMLHiHand, isHiHand())

#endif // ENABLE(HIHAND_ELEMENT)
