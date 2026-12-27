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

#include "HTMLFormControlElement.h"
#include "HTMLElement.h"
#include "RenderHVMLHiHand.h"
#include "HTMLImageLoader.h"

namespace WebCore {

class HVMLHiHandElement final : public HTMLFormControlElement{
    WTF_MAKE_ISO_ALLOCATED(HVMLHiHandElement);
public:
    static Ref<HVMLHiHandElement> create(const QualifiedName&, Document&, HTMLFormElement*);

    const AtomString& value() const;

    static bool isURLParameter(const String&);

    enum GaugeRegion {
        GaugeRegionOptimum,
        GaugeRegionSuboptimal,
        GaugeRegionEvenLessGood
    };

    double min() const;
    void setMin(double);

    double max() const;
    void setMax(double);

    double valuenow() const;
    void setValue(double);

    double low() const;
    void setLow(double);

    double high() const;
    void setHigh(double);

    double optimum() const;
    void setOptimum(double);

    double valueRatio() const;
    GaugeRegion gaugeRegion() const;
    const RenderStyle * getPseudoRenderStyle();

    bool canContainRangeEndPoint() const final { return false; }
private:
    void parseAttribute(const QualifiedName&, const AtomString&) final;
//    HVMLHiHandElement(const QualifiedName&, Document&);
    HVMLHiHandElement(const QualifiedName& tagName, Document&, HTMLFormElement*);
    enum Type { SUBMIT, RESET, BUTTON };
    RenderPtr<RenderElement> createElementRenderer(RenderStyle&&, const RenderTreePosition&) override;
    void didAttachRenderers() override;
    RenderHVMLHiHand* renderHiHand() const;

    bool isURLAttribute(const Attribute&) const final;
    void addSubresourceAttributeURLs(ListHashSet<URL>&) const final;
    void collectPresentationalHintsForAttribute(const QualifiedName&, const AtomString&, MutableStyleProperties&) final;
    bool hasPresentationalHintsForAttribute(const QualifiedName&) const final;
    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;
    const AtomString& imageSourceURL() const final;

    bool childShouldCreateRenderer(const Node&) const final;
    void didElementStateChange();
    void didAddUserAgentShadowRoot(ShadowRoot&) final;

    const AtomString& formControlType() const final;
    bool appendFormData(DOMFormData&, bool) final;
    bool computeWillValidate() const final;
private:
    Type m_type;
    HTMLImageLoader m_imageLoader;
    RefPtr<HTMLElement> m_value0;
    RefPtr<HTMLElement> m_value1;
    RefPtr<HTMLElement> m_value2;
    RefPtr<HTMLElement> m_value;
};

} // namespace WebCore

#endif // ENABLE(HIHAND_ELEMENT)
