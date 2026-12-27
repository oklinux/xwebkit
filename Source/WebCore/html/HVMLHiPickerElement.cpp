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

#include "HVMLHiPickerElement.h"

#include "AXObjectCache.h"
#include "DOMFormData.h"
#include "ElementTraversal.h"
#include "EventHandler.h"
#include "EventNames.h"
#include "FormController.h"
#include "Frame.h"
#include "GenericCachedHTMLCollection.h"
#include "HTMLFormElement.h"
#include "HTMLHRElement.h"
#include "HTMLNames.h"
#include "HTMLOptGroupElement.h"
#include "HVMLHiItemElement.h"
#include "HTMLParserIdioms.h"
#include "KeyboardEvent.h"
#include "LocalizedStrings.h"
#include "MouseEvent.h"
#include "WheelEvent.h"
#include "NodeRareData.h"
#include "Page.h"
#include "PlatformMouseEvent.h"
#include "RenderHVMLHiPicker.h"
#include "RenderTheme.h"
#include "Settings.h"
#include "SpatialNavigation.h"
#include "EventNames.h"
#include "HTMLStyleElement.h"
#include "ShadowRoot.h"
#include "HTMLDivElement.h"
#include "Touch.h"
#include "TouchEvent.h"
#include "TouchList.h"


#include <wtf/IsoMallocInlines.h>
#include <wtf/text/StringConcatenateNumbers.h>

namespace WebCore {

WTF_MAKE_ISO_ALLOCATED_IMPL(HVMLHiPickerElement);

using namespace WTF::Unicode;

using namespace HTMLNames;

// Upper limit agreed upon with representatives of Opera and Mozilla.
static const unsigned maxSelectItems = 10000;
static const double timeThreshold = 300; //ms
static const double offsetThreshold = 15;  //px

HVMLHiPickerElement::HVMLHiPickerElement(const QualifiedName& tagName, Document& document, HTMLFormElement* form)
    : HTMLFormControlElementWithState(tagName, document, form)
    , m_lastOnChangeIndex(-1)
    , m_activeSelectionAnchorIndex(-1)
    , m_activeSelectionEndIndex(-1)
    , m_isProcessingUserDrivenChange(false)
    , m_activeSelectionState(false)
    , m_allowsNonContiguousSelection(false)
    , m_shouldRecalcListItems(false)
    , m_isDrag(false)
    , m_updateAttribute(false)
#if ENABLE(VIDEO)
    , m_player(nullptr)
#endif // ENABLE(VIDEO)
    , m_saveResource(false)
    , m_playAudio(false)
{
    ASSERT(hasTagName(hipickerTag));
    setHasCustomStyleResolveCallbacks();
}

Ref<HVMLHiPickerElement> HVMLHiPickerElement::create(const QualifiedName& tagName, Document& document, HTMLFormElement* form)
{
    ASSERT(tagName.matches(hipickerTag));

    Ref<HVMLHiPickerElement> hipicker = adoptRef(*new HVMLHiPickerElement(tagName, document, form));
    hipicker->ensureUserAgentShadowRoot();
    return hipicker;
}

void HVMLHiPickerElement::didRecalcStyle(Style::Change styleChange)
{
    // Even though the options didn't necessarily change, we will call setOptionsChangedOnRenderer for its side effect
    // of recomputing the width of the element. We need to do that if the style change included a change in zoom level.
    if (m_updateAttribute) {
        m_updateAttribute = false;
        int minV = min();
        int maxV = max();
        int stepV = step();
        for (int i = minV; i <= maxV; i = i + stepV)
        {
            Ref<HVMLHiItemElement> element = HVMLHiItemElement::create(document());
            auto result = add(element.ptr(), std::nullopt);
            if (result.hasException())
            {
                continue;
            }

            element->setValue(AtomString::number(i));
            element->setText(AtomString::number(i));
        }
    }
    setOptionsChangedOnRenderer();
    HTMLFormControlElement::didRecalcStyle(styleChange);
}

const AtomString& HVMLHiPickerElement::formControlType() const
{
    static NeverDestroyed<const AtomString> selectOne("select-one", AtomString::ConstructFromLiteral);
    return selectOne;
}

void HVMLHiPickerElement::deselectItems(HVMLHiItemElement* excludeElement)
{
    deselectItemsWithoutValidation(excludeElement);
    updateValidity();
}

ExceptionOr<void> HVMLHiPickerElement::add(const OptionOrOptGroupElement& element, const std::optional<HTMLElementOrInt>&)
{
    RefPtr<HTMLElement> beforeElement;
    HTMLElement& toInsert = WTF::switchOn(element,
        [](const auto& htmlElement) -> HTMLElement& { return *htmlElement; }
    );

    return insertBefore(toInsert, beforeElement.get());
}

void HVMLHiPickerElement::remove(int optionIndex)
{
    int listIndex = optionToListIndex(optionIndex);
    if (listIndex < 0)
        return;

    listItems()[listIndex]->remove();
}

String HVMLHiPickerElement::value() const
{
    for (auto* item : listItems()) {
        if (is<HVMLHiItemElement>(*item)) {
            HVMLHiItemElement& option = downcast<HVMLHiItemElement>(*item);
            if (option.selected())
                return option.value();
        }
    }
    return emptyString();
}

void HVMLHiPickerElement::setValue(const String& value)
{
    // Find the option with value() matching the given parameter and make it the current selection.
    unsigned optionIndex = 0;
    for (auto* item : listItems()) {
        if (is<HVMLHiItemElement>(*item)) {
            if (downcast<HVMLHiItemElement>(*item).value() == value) {
                setSelectedIndex(optionIndex);
                return;
            }
            ++optionIndex;
        }
    }

    setSelectedIndex(-1);
}

bool HVMLHiPickerElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == typeAttr
        || name == nameAttr
        || name == valueAttr
        || name == widthAttr
        || name == heightAttr
        || name == soundAttr
        || name == endtoendAttr)
        return true;
    else if (name == alignAttr) {
        // Don't map 'align' attribute. This matches what Firefox, Opera and IE do.
        // See http://bugs.webkit.org/show_bug.cgi?id=12072
        return false;
    }

    return HTMLFormControlElementWithState::hasPresentationalHintsForAttribute(name);
}


void HVMLHiPickerElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == widthAttr)
        addHTMLLengthToStyle(style, CSSPropertyWidth, value);
    else if (name == heightAttr)
        addHTMLLengthToStyle(style, CSSPropertyHeight, value);
    else if (name == valueAttr)
        m_defaultValue = value;
    else
        HTMLElement::collectPresentationalHintsForAttribute(name, value, style);
}

void HVMLHiPickerElement::parseAttribute(const QualifiedName& name, const AtomString& value)
{
    if (name == soundAttr)
    {
        m_url = document().completeURL(stripLeadingAndTrailingHTMLSpaces(value));
        audioCreate();
    }

    didElementStateChange();
    HTMLFormControlElementWithState::parseAttribute(name, value);

    if (name == minAttr)
    {
        m_updateAttribute = true;
    }
}

bool HVMLHiPickerElement::isKeyboardFocusable(KeyboardEvent* event) const
{
    if (renderer())
        return isFocusable();
    return HTMLFormControlElementWithState::isKeyboardFocusable(event);
}

bool HVMLHiPickerElement::isMouseFocusable() const
{
    if (renderer())
        return isFocusable();
    return HTMLFormControlElementWithState::isMouseFocusable();
}

RenderPtr<RenderElement> HVMLHiPickerElement::createElementRenderer(RenderStyle&& style, const RenderTreePosition&)
{
    return createRenderer<RenderHVMLHiPicker>(*this, WTFMove(style));
}

bool HVMLHiPickerElement::childShouldCreateRenderer(const Node&) const
{
    return false;
}

void HVMLHiPickerElement::updateListItemSelectedStates()
{
    if (m_shouldRecalcListItems)
    {
        recalcListItems();
    }
}

void HVMLHiPickerElement::childrenChanged(const ChildChange& change)
{
    setRecalcListItems();
    updateValidity();
    m_lastOnChangeSelection.clear();

    HTMLFormControlElementWithState::childrenChanged(change);
}

void HVMLHiPickerElement::optionElementChildrenChanged()
{
    setRecalcListItems();
    updateValidity();
    if (auto* cache = document().existingAXObjectCache())
        cache->childrenChanged(this);
}


bool HVMLHiPickerElement::isRequiredFormControl() const
{
    return isRequired();
}

bool HVMLHiPickerElement::willRespondToMouseClickEvents()
{
#if PLATFORM(IOS_FAMILY)
    return !isDisabledFormControl();
#else
    return HTMLFormControlElementWithState::willRespondToMouseClickEvents();
#endif
}

// Returns the 1st valid item |skip| items from |listIndex| in direction |direction| if there is one.
// Otherwise, it returns the valid item closest to that boundary which is past |listIndex| if there is one.
// Otherwise, it returns |listIndex|.
// Valid means that it is enabled and an option element.
int HVMLHiPickerElement::nextValidIndex(int listIndex, SkipDirection direction, int skip) const
{
    ASSERT(direction == -1 || direction == 1);
    auto& listItems = this->listItems();
    int lastGoodIndex = listIndex;
    int size = listItems.size();
    for (listIndex += direction; listIndex >= 0 && listIndex < size; listIndex += direction) {
        --skip;
        if (!listItems[listIndex]->isDisabledFormControl() && is<HVMLHiItemElement>(*listItems[listIndex])) {
            lastGoodIndex = listIndex;
            if (skip <= 0)
                break;
        }
    }
    return lastGoodIndex;
}

int HVMLHiPickerElement::nextSelectableListIndex(int startIndex) const
{
    return nextValidIndex(startIndex, SkipForwards, 1);
}

void HVMLHiPickerElement::listBoxOnChange()
{
    auto& items = listItems();

    // If the cached selection list is empty, or the size has changed, then fire
    // dispatchFormControlChangeEvent, and return early.
    if (m_lastOnChangeSelection.isEmpty() || m_lastOnChangeSelection.size() != items.size()) {
        dispatchFormControlChangeEvent();
        return;
    }

    // Update m_lastOnChangeSelection and fire dispatchFormControlChangeEvent.
    bool fireOnChange = false;
    for (unsigned i = 0; i < items.size(); ++i) {
        auto& element = *items[i];
        bool selected = is<HVMLHiItemElement>(element) && downcast<HVMLHiItemElement>(element).selected();
        if (selected != m_lastOnChangeSelection[i])
            fireOnChange = true;
        m_lastOnChangeSelection[i] = selected;
    }

    if (fireOnChange) {
        dispatchInputEvent();
        dispatchFormControlChangeEvent();
    }
}

void HVMLHiPickerElement::scrollToSelection()
{
#if !PLATFORM(IOS_FAMILY)
    auto* renderer = this->renderer();
    if (!is<RenderHVMLHiPicker>(renderer))
        return;
    downcast<RenderHVMLHiPicker>(*renderer).selectionChanged();
#else
    if (auto* renderer = this->renderer())
        renderer->repaint();
#endif
}

void HVMLHiPickerElement::setOptionsChangedOnRenderer()
{
    if (auto* renderer = this->renderer()) {
        renderer->repaint();
    }
}

const Vector<HTMLElement*>& HVMLHiPickerElement::listItems() const
{
    if (m_shouldRecalcListItems)
    {
        recalcListItems();
    }
    else {
#if !ASSERT_DISABLED
        Vector<HTMLElement*> items = m_listItems;
        recalcListItems(false);
        ASSERT(items == m_listItems);
#endif
    }

    return m_listItems;
}

void HVMLHiPickerElement::invalidateSelectedItems()
{
    if (HTMLCollection* collection = cachedHTMLCollection(SelectedOptions))
        collection->invalidateCache();
}

void HVMLHiPickerElement::setRecalcListItems()
{
    m_shouldRecalcListItems = true;
    // Manual selection anchor is reset when manipulating the select programmatically.
    m_activeSelectionAnchorIndex = -1;
    setOptionsChangedOnRenderer();
    invalidateStyleForSubtree();
    if (!isConnected()) {
        if (HTMLCollection* collection = cachedHTMLCollection(SelectOptions))
            collection->invalidateCache();
    }
    if (!isConnected())
        invalidateSelectedItems();
    if (auto* cache = document().existingAXObjectCache())
        cache->childrenChanged(this);
}

int HVMLHiPickerElement::step() const
{
    return parseToDoubleForNumberType(attributeWithoutSynchronization(stepAttr), 0);
}

void HVMLHiPickerElement::setStep(int step)
{
    setAttributeWithoutSynchronization(stepAttr, AtomString::number(step));
}

int HVMLHiPickerElement::min() const
{
    return (int)parseToDoubleForNumberType(attributeWithoutSynchronization(minAttr), 0);
}

void HVMLHiPickerElement::setMin(int min)
{
    setAttributeWithoutSynchronization(minAttr, AtomString::number(min));
}

int HVMLHiPickerElement::max() const
{
    return std::max((int)parseToDoubleForNumberType(attributeWithoutSynchronization(maxAttr), std::max(0, (int)min())), (int)min());
}

void HVMLHiPickerElement::setMax(int max)
{
    setAttributeWithoutSynchronization(maxAttr, AtomString::number(max));
}

void HVMLHiPickerElement::recalcListItems(bool updateSelectedStates) const
{
    m_listItems.clear();


    m_shouldRecalcListItems = false;

    bool hasDefaultValue = !m_defaultValue.isEmpty();

    RefPtr<HVMLHiItemElement> foundSelected;
    RefPtr<HVMLHiItemElement> firstOption;
    RefPtr<HVMLHiItemElement> defaultOption;
    for (RefPtr<Element> currentElement = ElementTraversal::firstWithin(*this); currentElement; ) {
        if (!is<HTMLElement>(*currentElement)) {
            currentElement = ElementTraversal::nextSkippingChildren(*currentElement, this);
            continue;
        }
        HTMLElement& current = downcast<HTMLElement>(*currentElement);

        // Only consider optgroup elements that are direct children of the select element.
        if (is<HTMLOptGroupElement>(current) && current.parentNode() == this) {
            m_listItems.append(&current);
            if (RefPtr<Element> nextElement = ElementTraversal::firstWithin(current)) {
                currentElement = nextElement;
                continue;
            }
        }

        if (is<HVMLHiItemElement>(current)) {
            m_listItems.append(&current);
            if (updateSelectedStates) {
                HVMLHiItemElement& option = downcast<HVMLHiItemElement>(current);
                if (!firstOption)
                    firstOption = &option;
                if (option.selected()) {
                    if (foundSelected)
                        foundSelected->setSelectedState(false);
                    foundSelected = &option;
                } 
                if (hasDefaultValue)
                {
                    if (option.value() == m_defaultValue)
                    {
                        defaultOption = &option;
                    }
                }
            }
        }

        if (current.hasTagName(hrTag))
            m_listItems.append(&current);

        // In conforming HTML code, only <optgroup> and <option> will be found
        // within a <select>. We call NodeTraversal::nextSkippingChildren so that we only step
        // into those tags that we choose to. For web-compat, we should cope
        // with the case where odd tags like a <div> have been added but we
        // handle this because such tags have already been removed from the
        // <select>'s subtree at this point.
        currentElement = ElementTraversal::nextSkippingChildren(*currentElement, this);
    }

    if (!foundSelected)
    {
        if (defaultOption)
        {
            defaultOption->setSelectedState(true);
        }
        else if (firstOption)
        {
            firstOption->setSelectedState(true);
        }
    }

}

int HVMLHiPickerElement::selectedIndex() const
{
    unsigned index = 0;

    // Return the number of the first option selected.
    for (auto& element : listItems()) {
        if (is<HVMLHiItemElement>(*element)) {
            if (downcast<HVMLHiItemElement>(*element).selected())
            {
                return index;
            }
            ++index;
        }
    }

    return -1;
}

void HVMLHiPickerElement::setSelectedIndex(int index)
{
    selectOption(index, DeselectOtherOptions);
    dispatchEvent(Event::create(eventNames().changeEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void HVMLHiPickerElement::optionSelectionStateChanged(HVMLHiItemElement& option, bool optionIsSelected)
{
    ASSERT(option.ownerSelectElement() == this);
    if (optionIsSelected)
        selectOption(option.index());
    else
        selectOption(nextSelectableListIndex(-1));
}

void HVMLHiPickerElement::selectOption(int optionIndex, SelectOptionFlags)
{
    bool shouldDeselect = true;

    auto& items = listItems();
    int listIndex = optionToListIndex(optionIndex);

    RefPtr<HTMLElement> element;
    if (listIndex >= 0)
        element = items[listIndex];

    if (shouldDeselect)
        deselectItemsWithoutValidation(element.get());

    if (is<HVMLHiItemElement>(element)) {
        downcast<HVMLHiItemElement>(*element).setSelectedState(true);
    }

    updateValidity();

    // For the menu list case, this is what makes the selected element appear.
    if (auto* renderer = this->renderer())
        renderer->updateFromElement();

    scrollToSelection();
}

int HVMLHiPickerElement::optionToListIndex(int optionIndex) const
{
    auto& items = listItems();
    int listSize = static_cast<int>(items.size());
    if (optionIndex < 0 || optionIndex >= listSize)
        return -1;

    int optionIndex2 = -1;
    for (int listIndex = 0; listIndex < listSize; ++listIndex) {
        if (is<HVMLHiItemElement>(*items[listIndex])) {
            ++optionIndex2;
            if (optionIndex2 == optionIndex)
                return listIndex;
        }
    }

    return -1;
}

void HVMLHiPickerElement::deselectItemsWithoutValidation(HTMLElement* excludeElement)
{
    for (auto& element : listItems()) {
        if (element != excludeElement && is<HVMLHiItemElement>(*element))
            downcast<HVMLHiItemElement>(*element).setSelectedState(false);
    }
}

FormControlState HVMLHiPickerElement::saveFormControlState() const
{
    FormControlState state;
    auto& items = listItems();
    state.reserveInitialCapacity(items.size());
    for (auto& element : items) {
        if (!is<HVMLHiItemElement>(*element))
            continue;
        auto& option = downcast<HVMLHiItemElement>(*element);
        if (!option.selected())
            continue;
        state.uncheckedAppend(option.value());
        break;
    }
    return state;
}

size_t HVMLHiPickerElement::searchOptionsForValue(const String& value, size_t listIndexStart, size_t listIndexEnd) const
{
    auto& items = listItems();
    size_t loopEndIndex = std::min(items.size(), listIndexEnd);
    for (size_t i = listIndexStart; i < loopEndIndex; ++i) {
        if (!is<HVMLHiItemElement>(*items[i]))
            continue;
        if (downcast<HVMLHiItemElement>(*items[i]).value() == value)
            return i;
    }
    return notFound;
}

void HVMLHiPickerElement::restoreFormControlState(const FormControlState& state)
{
    recalcListItems();

    auto& items = listItems();
    size_t itemsSize = items.size();
    if (!itemsSize)
        return;

    for (auto& element : items) {
        if (!is<HVMLHiItemElement>(*element))
            continue;
        downcast<HVMLHiItemElement>(*element).setSelectedState(false);
    }

    size_t foundIndex = searchOptionsForValue(state[0], 0, itemsSize);
    if (foundIndex != notFound)
        downcast<HVMLHiItemElement>(*items[foundIndex]).setSelectedState(true);

    setOptionsChangedOnRenderer();
    updateValidity();
}

bool HVMLHiPickerElement::appendFormData(DOMFormData& formData, bool)
{
    const AtomString& name = this->name();
    if (name.isEmpty())
        return false;

    bool successful = false;
    for (auto& element : listItems()) {
        if (is<HVMLHiItemElement>(*element) && downcast<HVMLHiItemElement>(*element).selected() && !downcast<HVMLHiItemElement>(*element).isDisabledFormControl()) {
            formData.append(name, downcast<HVMLHiItemElement>(*element).value());
            successful = true;
        }
    }

    // It's possible that this is a menulist with multiple options and nothing
    // will be submitted (!successful). We won't send a unselected non-disabled
    // option as fallback. This behavior matches to other browsers.
    return successful;
} 

void HVMLHiPickerElement::reset()
{
    RefPtr<HVMLHiItemElement> firstOption;
    RefPtr<HVMLHiItemElement> selectedOption;

    for (auto& element : listItems()) {
        if (!is<HVMLHiItemElement>(*element))
            continue;

        HVMLHiItemElement& option = downcast<HVMLHiItemElement>(*element);
        if (option.hasAttributeWithoutSynchronization(selectedAttr)) {
            if (selectedOption)
                selectedOption->setSelectedState(false);
            option.setSelectedState(true);
            selectedOption = &option;
        } else
            option.setSelectedState(false);

        if (!firstOption)
            firstOption = &option;
    }

    setOptionsChangedOnRenderer();
    invalidateStyleForSubtree();
    updateValidity();
}

void HVMLHiPickerElement::listBoxDefaultEventHandler(Event& event)
{
    auto* render = this->renderer();
    auto* style = render ? &render->mutableStyle() : nullptr;

    if (event.type() == eventNames().mousedownEvent && is<MouseEvent>(event) && downcast<MouseEvent>(event).button() == LeftButton) {
        focus();

        m_isDrag = true;
        if (style)
        {
            style->setCursor(CursorType::Pointer);
            document().frame()->eventHandler().updateCursor();
        }

        // Calling focus() may remove or change our renderer, in which case we don't want to handle the event further.
        auto* renderer = this->renderer();
        if (!is<RenderHVMLHiPicker>(renderer))
            return;

        auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer);
        renderListBox.stopAutoScroll();

        // Convert to coords relative to the list box if needed.
        MouseEvent& mouseEvent = downcast<MouseEvent>(event);
        IntPoint localOffset = roundedIntPoint(renderListBox.absoluteToLocal(mouseEvent.absoluteLocation(), UseTransforms));
        m_lastMouseOffset = localOffset;
        m_animationStartOffset = localOffset;
        m_animationStartTime = MonotonicTime::now();

        downcast<RenderHVMLHiPicker>(*renderer).scrollFrom(localOffset);
        if (RefPtr<Frame> frame = document().frame())
            frame->eventHandler().setMouseDownMayStartAutoscroll();

        mouseEvent.setDefaultHandled();
    } else if (event.type() == eventNames().mousemoveEvent && is<MouseEvent>(event)) {
        MouseEvent& mouseEvent = downcast<MouseEvent>(event);
        if (mouseEvent.button() != LeftButton || !mouseEvent.buttonDown())
            return;

        if (!m_isDrag)
        {
            return;
        }
        int listItemsSize = m_listItems.size();
        if (listItemsSize <= 1)
        {
            return;
        }

        if (style)
        {
            style->setCursor(CursorType::Pointer);
            document().frame()->eventHandler().updateCursor();
        }
        auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());
        IntPoint localOffset = roundedIntPoint(renderListBox.absoluteToLocal(mouseEvent.absoluteLocation(), UseTransforms));
        int diff = localOffset.y() - m_lastMouseOffset.y();
        m_lastMouseOffset = localOffset;

        MonotonicTime c = MonotonicTime::now();
        if ((c - m_animationStartTime).milliseconds() > timeThreshold)
        {
            m_animationStartOffset = localOffset;
            m_animationStartTime = c;
        }

        renderListBox.dragMove(diff);
        mouseEvent.setDefaultHandled();
    } else if ((event.type() == eventNames().mouseupEvent || event.type() == eventNames().mouseoutEvent) 
            && is<MouseEvent>(event) && downcast<MouseEvent>(event).button() == LeftButton) {
        MouseEvent& mouseEvent = downcast<MouseEvent>(event);
        auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());

        IntPoint localOffset = roundedIntPoint(renderListBox.absoluteToLocal(mouseEvent.absoluteLocation(), UseTransforms));
        MonotonicTime c = MonotonicTime::now();
        float diffTime = (c - m_animationStartTime).milliseconds();
        float diffOffset = localOffset.y() - m_animationStartOffset.y();
        if (m_isDrag)
        {
            m_isDrag = false;
            if(diffTime < timeThreshold && fabs(diffOffset) > offsetThreshold)
            {
                float v = 2 * fabs(diffOffset) / diffTime;
                renderListBox.doAutoScroll(v, (int)diffOffset);
            }
            else
            {
                renderListBox.stopDrag();
            }
        }

        if (style)
        {
            style->setCursor(CursorType::Auto);
            document().frame()->eventHandler().updateCursor();
        }

        // This click or drag event was not over any of the options.
        if (m_lastOnChangeSelection.isEmpty())
            return;
        // This makes sure we fire dispatchFormControlChangeEvent for a single
        // click. For drag selection, onChange will fire when the autoscroll
        // timer stops.
        listBoxOnChange();
    } else if (event.type() == eventNames().keydownEvent) {
        if (!is<KeyboardEvent>(event))
            return;

        KeyboardEvent& keyboardEvent = downcast<KeyboardEvent>(event);
        const String& keyIdentifier = keyboardEvent.keyIdentifier();

        auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());
        if (keyIdentifier == "Down") 
        {
            renderListBox.keyMove(1);
        } 
        else if (keyIdentifier == "Up") 
        {
            renderListBox.keyMove(-1);
        }

        keyboardEvent.setDefaultHandled();
    } else if (event.type() == eventNames().keypressEvent) {
        if (!is<KeyboardEvent>(event))
            return;
        KeyboardEvent& keyboardEvent = downcast<KeyboardEvent>(event);
        int keyCode = keyboardEvent.keyCode();

        if (keyCode == '\r') {
            if (form())
                form()->submitImplicitly(keyboardEvent, false);
            keyboardEvent.setDefaultHandled();
        } 
    } else if (event.type() == eventNames().wheelEvent) {
        WheelEvent& wheelEvent = downcast<WheelEvent>(event);
        double y = wheelEvent.deltaY();
        auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());
        renderListBox.wheelMove(y);
        wheelEvent.setDefaultHandled();
    } else if (event.type() == eventNames().mouseoverEvent) {
        MouseEvent& mouseEvent = downcast<MouseEvent>(event);
        if (mouseEvent.button() != LeftButton || !mouseEvent.buttonDown())
        {
            if (style)
            {
                style->setCursor(CursorType::Auto);
                document().frame()->eventHandler().updateCursor();
            }
            if (m_isDrag)
            {
                m_isDrag = false;
                auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());
                renderListBox.stopDrag();
            }
        }
    }
}

void HVMLHiPickerElement::handleTouchEvent(TouchEvent& event)
{
    auto* render = this->renderer();
    auto* style = render ? &render->mutableStyle() : nullptr;
    RefPtr<TouchList> touches = event.targetTouches();

    auto& renderListBox = downcast<RenderHVMLHiPicker>(*renderer());

    if (event.type() == eventNames().touchstartEvent) {
        if (touches->length() != 1) {
            return;
        }
        IntPoint localOffset = roundedIntPoint(renderListBox.absoluteToLocal(touches->item(0)->absoluteLocation(), UseTransforms));
        focus();

        m_isDrag = true;
        if (style) {
            style->setCursor(CursorType::Pointer);
            document().frame()->eventHandler().updateCursor();
        }

        renderListBox.stopAutoScroll();

        m_lastMouseOffset = localOffset;
        m_animationStartOffset = localOffset;
        m_animationStartTime = MonotonicTime::now();

        renderListBox.scrollFrom(localOffset);
        if (RefPtr<Frame> frame = document().frame())
            frame->eventHandler().setMouseDownMayStartAutoscroll();
        event.setDefaultHandled();
    }
    else  if (event.type() == eventNames().touchmoveEvent) {
        if (touches->length() != 1) {
            return;
        }
        if (!m_isDrag) {
            return;
        }
        int listItemsSize = m_listItems.size();
        if (listItemsSize <= 1) {
            return;
        }

        if (style) {
            style->setCursor(CursorType::Pointer);
            document().frame()->eventHandler().updateCursor();
        }

        IntPoint localOffset = roundedIntPoint(renderListBox.absoluteToLocal(touches->item(0)->absoluteLocation(), UseTransforms));
        int diff = localOffset.y() - m_lastMouseOffset.y();
        m_lastMouseOffset = localOffset;

        MonotonicTime c = MonotonicTime::now();
        if ((c - m_animationStartTime).milliseconds() > timeThreshold) {
            m_animationStartOffset = localOffset;
            m_animationStartTime = c;
        }
        renderListBox.dragMove(diff);
        event.setDefaultHandled();
    }
    else  if (event.type() == eventNames().touchendEvent) {
        MonotonicTime c = MonotonicTime::now();
        float diffTime = (c - m_animationStartTime).milliseconds();
        float diffOffset = m_lastMouseOffset.y() - m_animationStartOffset.y();
        if (m_isDrag) {
            m_isDrag = false;
            if(diffTime < timeThreshold && fabs(diffOffset) > offsetThreshold) {
                float v = 2 * fabs(diffOffset) / diffTime;
                renderListBox.doAutoScroll(v, (int)diffOffset);
            }
            else
            {
                renderListBox.stopDrag();
            }
        }

        if (style) {
            style->setCursor(CursorType::Auto);
            document().frame()->eventHandler().updateCursor();
        }

        // This click or drag event was not over any of the options.
        if (m_lastOnChangeSelection.isEmpty())
            return;
        // This makes sure we fire dispatchFormControlChangeEvent for a single
        // click. For drag selection, onChange will fire when the autoscroll
        // timer stops.
        listBoxOnChange();
    }

}

void HVMLHiPickerElement::defaultEventHandler(Event& event)
{
    auto* renderer = this->renderer();
    if (!renderer)
        return;

#if !PLATFORM(IOS_FAMILY)
    if (isDisabledFormControl()) {
        HTMLFormControlElementWithState::defaultEventHandler(event);
        return;
    }

    if (is<TouchEvent>(event)) {
        handleTouchEvent(downcast<TouchEvent>(event));
    }
    else {
        listBoxDefaultEventHandler(event);
    }

#endif
    if (event.defaultHandled())
        return;

    if (event.type() == eventNames().keypressEvent && is<KeyboardEvent>(event)) {
        KeyboardEvent& keyboardEvent = downcast<KeyboardEvent>(event);
        if (!keyboardEvent.ctrlKey() && !keyboardEvent.altKey() && !keyboardEvent.metaKey() && u_isprint(keyboardEvent.charCode())) {
            event.setDefaultHandled();
            return;
        }
    }
    HTMLFormControlElementWithState::defaultEventHandler(event);
}

Node::InsertedIntoAncestorResult HVMLHiPickerElement::insertedIntoAncestor(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    // When the element is created during document parsing, it won't have any
    // items yet - but for innerHTML and related methods, this method is called
    // after the whole subtree is constructed.
    recalcListItems();
    return HTMLFormControlElementWithState::insertedIntoAncestor(insertionType, parentOfInsertedTree);
}

void HVMLHiPickerElement::didElementStateChange()
{
    (*m_before).setAttribute(HTMLNames::classAttr, "selectedbefore");
    (*m_before).setPseudo("-hi-picker-selected-before"); 

    (*m_after).setAttribute(HTMLNames::classAttr, "selectedafter");
    (*m_after).setPseudo("-hi-picker-selected-after"); 


    (*m_selected).setAttribute(HTMLNames::classAttr, "selected");
    (*m_selected).setPseudo("-hi-picker-selected"); 


    (*m_item).setAttribute(HTMLNames::classAttr, "item");
    (*m_item).setPseudo("-hi-picker-items"); 

    if (auto* renderer = this->renderer())
        renderer->updateFromElement();
}

void HVMLHiPickerElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    ASSERT(!m_before);
    ASSERT(!m_after);
    ASSERT(!m_selected);
    ASSERT(!m_item);

    auto style = HTMLStyleElement::create(HTMLNames::styleTag, document(), false);
    root.appendChild(style);
    m_before = HTMLDivElement::create(document());
    m_before->setIdAttribute("before");
    root.appendChild(*m_before);

    m_after = HTMLDivElement::create(document());
    m_after->setIdAttribute("after");
    root.appendChild(*m_after);

    m_selected = HTMLDivElement::create(document());
    m_selected->setIdAttribute("selected");
    root.appendChild(*m_selected);

    m_item = HTMLDivElement::create(document());
    m_item->setIdAttribute("item");
    root.appendChild(*m_item);
    // Pseudos are set to allow author styling.
    didElementStateChange();
}

const RenderStyle * HVMLHiPickerElement::getPseudoBeforeRenderStyle() 
{
    const RenderStyle * style = NULL;
    if(m_before)
        style = m_before->computedStyle();
    return style;
}

const RenderStyle * HVMLHiPickerElement::getPseudoAfterRenderStyle() 
{
    const RenderStyle * style = NULL;
    if(m_after)
        style = m_after->computedStyle();
    return style;
}

const RenderStyle * HVMLHiPickerElement::getPseudoSelectedRenderStyle() 
{
    const RenderStyle * style = NULL;
    if(m_selected)
        style = m_selected->computedStyle();
    return style;
}

const RenderStyle * HVMLHiPickerElement::getPseudoItemRenderStyle() 
{
    const RenderStyle * style = NULL;
    if(m_item)
        style = m_item->computedStyle();
    return style;
}

void HVMLHiPickerElement::audioCreate()
{
#if ENABLE(VIDEO)
    if(!m_player)
    {
        m_player = MediaPlayer::create(*this);
        m_player->setPreload(MediaPlayerEnums::Preload::Auto);

        ContentType contentType;
        String string;
        m_player->load(m_url, contentType, string);
        m_player->setShouldDisableSleep(false);
    }
#endif // ENABLE(VIDEO)
}

void HVMLHiPickerElement::stopAudio()
{
#if ENABLE(VIDEO)
    if(m_player && m_playAudio)
    {
        m_player->pause();
        m_playAudio = false;
    }
#endif // ENABLE(VIDEO)
}

void HVMLHiPickerElement::startAudio()
{
#if ENABLE(VIDEO)
    if (!m_player)
    {
        audioCreate();
    }

    m_player->play();
    m_playAudio = true;
#endif // ENABLE(VIDEO)
}

unsigned HVMLHiPickerElement::length() const
{
    unsigned options = 0;

    auto& items = listItems();
    for (unsigned i = 0; i < items.size(); ++i) {
        if (is<HVMLHiItemElement>(*items[i]))
            ++options;
    }

    return options;
}

ExceptionOr<void> HVMLHiPickerElement::setLength(unsigned newLength)
{
    if (newLength > length() && newLength > maxSelectItems) {
        document().addConsoleMessage(MessageSource::Other, MessageLevel::Warning, makeString("Blocked attempt to expand the item list to ", newLength, " items. The maximum number of items allowed is ", maxSelectItems, '.'));
        return { };
    }

    int diff = length() - newLength;

    if (diff < 0) { // Add dummy elements.
        do {
            auto result = add(HVMLHiItemElement::create(document()).ptr(), std::nullopt);
            if (result.hasException())
                return result;
        } while (++diff);
    } else {
        auto& items = listItems();

        // Removing children fires mutation events, which might mutate the DOM further, so we first copy out a list
        // of elements that we intend to remove then attempt to remove them one at a time.
        Vector<Ref<HVMLHiItemElement>> itemsToRemove;
        size_t optionIndex = 0;
        for (auto& item : items) {
            if (is<HVMLHiItemElement>(*item) && optionIndex++ >= newLength) {
                ASSERT(item->parentNode());
                itemsToRemove.append(downcast<HVMLHiItemElement>(*item));
            }
        }

        // FIXME: Clients can detect what order we remove the options in; is it good to remove them in ascending order?
        // FIXME: This ignores exceptions. A previous version passed through the exception only for the last item removed.
        // What exception behavior do we want?
        for (auto& item : itemsToRemove)
            item->remove();
    }
    return { };
}

#if ENABLE(VIDEO)
const Vector<ContentType>& HVMLHiPickerElement::mediaContentTypesRequiringHardwareSupport() const
{
    static NeverDestroyed<Vector<ContentType>> contentTypes;
    return contentTypes;
}

#if !RELEASE_LOG_DISABLED
static RefPtr<Logger>& nullLogger()
{
    static NeverDestroyed<RefPtr<Logger>> logger;
    return logger;
}

const Logger& HVMLHiPickerElement::mediaPlayerLogger()
{
    if (!nullLogger().get()) {
        nullLogger() = Logger::create(this);
        nullLogger()->setEnabled(this, false);
    }

    return *nullLogger().get();
}
#endif
#endif // ENABLE(VIDEO)
} // namespace

#endif // ENABLE(HIPICKER_ELEMENT)
