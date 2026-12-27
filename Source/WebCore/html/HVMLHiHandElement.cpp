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

#if ENABLE(HIHAND_ELEMENT)

#include "HVMLHiHandElement.h"
#include "RenderHVMLHiHand.h"

#include "Document.h"
#include "HTMLNames.h"
#include "StyleProperties.h"
#include <wtf/IsoMallocInlines.h>

#include "DOMFormData.h"
#include "Attribute.h"
#include "ElementIterator.h"
#include "HTMLDivElement.h"
#include "HTMLFormElement.h"
#include "HTMLParserIdioms.h"
#include "HTMLStyleElement.h"
#include "Page.h"
#include "RenderTheme.h"
#include "ShadowRoot.h"
#include "UserAgentStyleSheets.h"
#include <wtf/StdLibExtras.h>
#include <wtf/SetForScope.h>

namespace WebCore {

WTF_MAKE_ISO_ALLOCATED_IMPL(HVMLHiHandElement);

using namespace HTMLNames;

inline HVMLHiHandElement::HVMLHiHandElement(const QualifiedName& tagName, Document& document, HTMLFormElement* form)
    : HTMLFormControlElement(tagName, document, form)
    , m_type(SUBMIT)
    , m_imageLoader(*this)
{
//    : HTMLElement(tagName, document)
    ASSERT(hasTagName(hihandTag));
    setHasCustomStyleResolveCallbacks();
}

//Ref<HVMLHiHandElement> HVMLHiHandElement::create(const QualifiedName& tagName, Document& document)
Ref<HVMLHiHandElement> HVMLHiHandElement::create(const QualifiedName& tagName, Document& document, HTMLFormElement* form)
{
    Ref<HVMLHiHandElement> hihand = adoptRef(*new HVMLHiHandElement(tagName, document, form));
    hihand->ensureUserAgentShadowRoot();
    return hihand;
}

//String HVMLHiHandElement::name() const
//{
//    if (hasName())
//        return getNameAttribute();
//    return document().isHTMLDocument() ? emptyAtom() : getIdAttribute();
//}

const AtomString& HVMLHiHandElement::value() const
{
    return attributeWithoutSynchronization(valueAttr);
}

bool HVMLHiHandElement::isURLParameter(const String& name)
{
    return equalLettersIgnoringASCIICase(name, "data") || equalLettersIgnoringASCIICase(name, "movie") || equalLettersIgnoringASCIICase(name, "src");
}

bool HVMLHiHandElement::isURLAttribute(const Attribute& attribute) const
{
    if (attribute.name() == valueAttr && isURLParameter(name()))
        return true;
    return HTMLElement::isURLAttribute(attribute);
}

void HVMLHiHandElement::addSubresourceAttributeURLs(ListHashSet<URL>& urls) const
{
    HTMLElement::addSubresourceAttributeURLs(urls);

    if (!isURLParameter(name()))
        return;

    addSubresourceURL(urls, document().completeURL(value()));
}

RenderPtr<RenderElement> HVMLHiHandElement::createElementRenderer(RenderStyle&& style, const RenderTreePosition&)
{
    return createRenderer<RenderHVMLHiHand>(*this, WTFMove(style));
}

void HVMLHiHandElement::didAttachRenderers()
{
    if (!is<RenderHVMLHiHand>(renderer()))
        return;

    if (m_imageLoader.hasPendingBeforeLoadEvent())
        return;

    auto& renderImage = downcast<RenderHVMLHiHand>(*renderer());
    RenderImageResource& renderImageResource = renderImage.imageResource();
    if (renderImageResource.cachedImage())
        return;

    renderImageResource.setCachedImage(m_imageLoader.image());
}

void HVMLHiHandElement::parseAttribute(const QualifiedName& name, const AtomString& value)
{
    if (name == srcAttr)
    {
        m_imageLoader.updateFromElementIgnoringPreviousError();
    }
    else if (name == valueAttr || name == maxAttr || name == minAttr || name == lowAttr || name == highAttr || name == optimumAttr)
    {
        didElementStateChange();

        auto& eventName = HTMLElement::eventNameForEventHandlerAttribute(name);
        if (!eventName.isNull()) {
            setAttributeEventListener(eventName, name, value);
            return;
        }
    }
    else
        HTMLElement::parseAttribute(name, value);
}

void HVMLHiHandElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == widthAttr)
        addHTMLLengthToStyle(style, CSSPropertyWidth, value);
    else if (name == heightAttr)
        addHTMLLengthToStyle(style, CSSPropertyHeight, value);
    else if (name == minAttr)
        addPropertyToPresentationalHintStyle(style, CSSPropertyHiMin, value);
    else if (name == maxAttr)
        addPropertyToPresentationalHintStyle(style, CSSPropertyHiMax, value);
    else if (name == valueAttr)
        addPropertyToPresentationalHintStyle(style, CSSPropertyHiValue, value);
    else
        HTMLElement::collectPresentationalHintsForAttribute(name, value, style);
}

bool HVMLHiHandElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == widthAttr || name == heightAttr || name == minAttr || name == maxAttr || name == valueAttr)
        return true;
    return HTMLElement::hasPresentationalHintsForAttribute(name);
}

void HVMLHiHandElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    m_imageLoader.elementDidMoveToNewDocument(oldDocument);
    HTMLElement::didMoveToNewDocument(oldDocument, newDocument);
}

const AtomString& HVMLHiHandElement::imageSourceURL() const
{
    return attributeWithoutSynchronization(srcAttr);
}


double HVMLHiHandElement::min() const
{
    return parseToDoubleForNumberType(attributeWithoutSynchronization(minAttr), 0);
}

void HVMLHiHandElement::setMin(double min)
{
    setAttributeWithoutSynchronization(minAttr, AtomString::number(min));
}

double HVMLHiHandElement::max() const
{
    return std::max(parseToDoubleForNumberType(attributeWithoutSynchronization(maxAttr), std::max(1.0, min())), min());
}

void HVMLHiHandElement::setMax(double max)
{
    setAttributeWithoutSynchronization(maxAttr, AtomString::number(max));
}

double HVMLHiHandElement::valuenow() const
{
    double value = parseToDoubleForNumberType(attributeWithoutSynchronization(valueAttr), 0);
    return std::min(std::max(value, min()), max());
}

void HVMLHiHandElement::setValue(double value)
{
    setAttributeWithoutSynchronization(valueAttr, AtomString::number(value));
}

double HVMLHiHandElement::low() const
{
    double low = parseToDoubleForNumberType(attributeWithoutSynchronization(lowAttr), min());
    return std::min(std::max(low, min()), max());
}

void HVMLHiHandElement::setLow(double low)
{
    setAttributeWithoutSynchronization(lowAttr, AtomString::number(low));
}

double HVMLHiHandElement::high() const
{
    double high = parseToDoubleForNumberType(attributeWithoutSynchronization(highAttr), max());
    return std::min(std::max(high, low()), max());
}

void HVMLHiHandElement::setHigh(double high)
{
    setAttributeWithoutSynchronization(highAttr, AtomString::number(high));
}

double HVMLHiHandElement::optimum() const
{
    double optimum = parseToDoubleForNumberType(attributeWithoutSynchronization(optimumAttr), (max() + min()) / 2);
    return std::min(std::max(optimum, min()), max());
}

void HVMLHiHandElement::setOptimum(double optimum)
{
    setAttributeWithoutSynchronization(optimumAttr, AtomString::number(optimum));
}

const RenderStyle * HVMLHiHandElement::getPseudoRenderStyle() 
{
    const RenderStyle * style = NULL;
    if(m_value)
    {
        style = m_value->computedStyle();
    }
    return style;
}

HVMLHiHandElement::GaugeRegion HVMLHiHandElement::gaugeRegion() const
{
    double lowValue = low();
    double highValue = high();
    double theValue = valuenow();
    double optimumValue = optimum();

    if (optimumValue < lowValue) {
        // The optimum range stays under low
        if (theValue <= lowValue)
            return GaugeRegionOptimum;
        if (theValue <= highValue)
            return GaugeRegionSuboptimal;
        return GaugeRegionEvenLessGood;
    }
    
    if (highValue < optimumValue) {
        // The optimum range stays over high
        if (highValue <= theValue)
            return GaugeRegionOptimum;
        if (lowValue <= theValue)
            return GaugeRegionSuboptimal;
        return GaugeRegionEvenLessGood;
    }

    // The optimum range stays between high and low.
    // According to the standard, <meter> never show GaugeRegionEvenLessGood in this case
    // because the value is never less or greater than min or max.
    if (lowValue <= theValue && theValue <= highValue)
        return GaugeRegionOptimum;
    return GaugeRegionSuboptimal;
}

double HVMLHiHandElement::valueRatio() const
{
    double min = this->min();
    double max = this->max();
    double value = this->valuenow();

    if (max <= min)
        return 0;
    return (value - min) / (max - min);
}

bool HVMLHiHandElement::childShouldCreateRenderer(const Node& child) const
{
    return !is<RenderHVMLHiHand>(renderer()) && HTMLElement::childShouldCreateRenderer(child);
}

void HVMLHiHandElement::didElementStateChange()
{
    switch (gaugeRegion()) 
    {
        case HVMLHiHandElement::GaugeRegionOptimum:
            m_value = m_value0;
            break;;
        case HVMLHiHandElement::GaugeRegionSuboptimal:
            m_value = m_value1;
            break;;
        case HVMLHiHandElement::GaugeRegionEvenLessGood:
            m_value = m_value2;
            break;
            default:
            ASSERT_NOT_REACHED();
    }
    if (RenderHVMLHiHand * render = renderHiHand())
        render->updateFromElement();
}

RenderHVMLHiHand * HVMLHiHandElement::renderHiHand() const
{
    if (is<RenderHVMLHiHand>(renderer()))
        return downcast<RenderHVMLHiHand>(renderer());
    return nullptr;
}

void HVMLHiHandElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    ASSERT(!m_value);

    auto style = HTMLStyleElement::create(HTMLNames::styleTag, document(), false);
    root.appendChild(style);
    m_value0 = HTMLDivElement::create(document());
    m_value1 = HTMLDivElement::create(document());
    m_value2 = HTMLDivElement::create(document());

    root.appendChild(*m_value0);
    root.appendChild(*m_value1);
    root.appendChild(*m_value2);

    m_value0->setPseudo("-hihand-optimum-value");
    m_value1->setPseudo("-hihand-suboptimum-value");
    m_value2->setPseudo("-hihand-even-less-good-value");

    // Pseudos are set to allow author styling.
    didElementStateChange();
}

const AtomString& HVMLHiHandElement::formControlType() const
{
    static NeverDestroyed<const AtomString> submit("submit", AtomString::ConstructFromLiteral);
    return submit;
}

bool HVMLHiHandElement::appendFormData(DOMFormData& formData, bool)
{
    formData.append(name(), value());
    return true;
}

bool HVMLHiHandElement::computeWillValidate() const
{
    return true;
}


}

#endif // ENABLE(HIHAND_ELEMENT)
