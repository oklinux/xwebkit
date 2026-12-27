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

#include "HTMLFormControlElementWithState.h"
#include "MediaPlayer.h"

namespace WebCore {


#if ENABLE(VIDEO)
class HVMLHiPickerElement : public HTMLFormControlElementWithState, private MediaPlayerClient {
#else
class HVMLHiPickerElement : public HTMLFormControlElementWithState {
#endif
    WTF_MAKE_ISO_ALLOCATED(HVMLHiPickerElement);
public:
    static Ref<HVMLHiPickerElement> create(const QualifiedName&, Document&, HTMLFormElement*);

    WEBCORE_EXPORT int selectedIndex() const;
    WEBCORE_EXPORT void setSelectedIndex(int);

    WEBCORE_EXPORT unsigned length() const;
    ExceptionOr<void> setLength(unsigned);

    using OptionOrOptGroupElement = Variant<RefPtr<HVMLHiItemElement>, RefPtr<HTMLOptGroupElement>>;
    using HTMLElementOrInt = Variant<RefPtr<HTMLElement>, int>;
    WEBCORE_EXPORT ExceptionOr<void> add(const OptionOrOptGroupElement&, const std::optional<HTMLElementOrInt>& before);
    using Node::remove;
    WEBCORE_EXPORT void remove(int);

    WEBCORE_EXPORT String value() const;
    WEBCORE_EXPORT void setValue(const String&);

    int min() const;
    void setMin(int);

    int max() const;
    void setMax(int);

    int step() const;
    void setStep(int);

    void optionElementChildrenChanged();

    void setRecalcListItems();
    void invalidateSelectedItems();
    void updateListItemSelectedStates();

    const Vector<HTMLElement*>& listItems() const;

    // for pesudo element
    const RenderStyle * getPseudoBeforeRenderStyle();
    const RenderStyle * getPseudoAfterRenderStyle();
    const RenderStyle * getPseudoSelectedRenderStyle();
    const RenderStyle * getPseudoItemRenderStyle();

    void scrollToSelection();

    void listBoxOnChange();
    int optionToListIndex(int optionIndex) const;

    // For use in the implementation of HVMLHiItemElement.
    void optionSelectionStateChanged(HVMLHiItemElement&, bool optionIsSelected);
    bool allowsNonContiguousSelection() const { return m_allowsNonContiguousSelection; };
    bool isDrag() { return m_isDrag; }

    void audioCreate();     // create audio element
    void stopAudio();
    void startAudio();

#if ENABLE(VIDEO)
    const Vector<ContentType>& mediaContentTypesRequiringHardwareSupport() const;
#if !RELEASE_LOG_DISABLED
    const Logger& mediaPlayerLogger();
#endif
#endif // ENABLE(VIDEO)
protected:
    HVMLHiPickerElement(const QualifiedName&, Document&, HTMLFormElement*);

private:
    const AtomString& formControlType() const final;
    
    bool isKeyboardFocusable(KeyboardEvent*) const final;
    bool isMouseFocusable() const final;

    bool canStartSelection() const final { return false; }

    bool isEnumeratable() const final { return true; }
    bool supportLabels() const final { return true; }

    FormControlState saveFormControlState() const final;
    void restoreFormControlState(const FormControlState&) final;

    void parseAttribute(const QualifiedName&, const AtomString&) final;
    bool hasPresentationalHintsForAttribute(const QualifiedName&) const final;
    void collectPresentationalHintsForAttribute(const QualifiedName&, const AtomString&, MutableStyleProperties&) final;


    bool childShouldCreateRenderer(const Node&) const final;
    RenderPtr<RenderElement> createElementRenderer(RenderStyle&&, const RenderTreePosition&) final;
    bool appendFormData(DOMFormData&, bool) final;

    void reset() final;

    void defaultEventHandler(Event&) final;
    bool willRespondToMouseClickEvents() final;

    void didRecalcStyle(Style::Change) final;

    void recalcListItems(bool updateSelectedStates = true) const;

    void deselectItems(HVMLHiItemElement* excludeElement = nullptr);
    void typeAheadFind(KeyboardEvent&);

    InsertedIntoAncestorResult insertedIntoAncestor(InsertionType, ContainerNode&) final;

    bool isOptionalFormControl() const final { return !isRequiredFormControl(); }
    bool isRequiredFormControl() const final;

    enum SelectOptionFlag {
        DeselectOtherOptions = 1 << 0,
        DispatchChangeEvent = 1 << 1,
        UserDriven = 1 << 2,
    };
    typedef unsigned SelectOptionFlags;
    void selectOption(int optionIndex, SelectOptionFlags = 0);
    void deselectItemsWithoutValidation(HTMLElement* elementToExclude = nullptr);
    void menuListDefaultEventHandler(Event&);
    bool platformHandleKeydownEvent(KeyboardEvent*);
    void listBoxDefaultEventHandler(Event&);
    void handleTouchEvent(TouchEvent&);
    void setOptionsChangedOnRenderer();
    size_t searchOptionsForValue(const String&, size_t listIndexStart, size_t listIndexEnd) const;

    enum SkipDirection { SkipBackwards = -1, SkipForwards = 1 };
    int nextValidIndex(int listIndex, SkipDirection, int skip) const;
    int nextSelectableListIndex(int startIndex) const;

    void childrenChanged(const ChildChange&) final;


    // m_listItems contains HVMLHiItemElement, HTMLOptGroupElement, and HTMLHRElement objects.
    mutable Vector<HTMLElement*> m_listItems;
    Vector<bool> m_lastOnChangeSelection;
    Vector<bool> m_cachedStateForActiveSelection;
    int m_lastOnChangeIndex;
    int m_activeSelectionAnchorIndex;
    int m_activeSelectionEndIndex;
    bool m_isProcessingUserDrivenChange;
    bool m_activeSelectionState;
    bool m_allowsNonContiguousSelection;
    mutable bool m_shouldRecalcListItems;

    String m_defaultValue;

    // for pesudo element
    void didElementStateChange();
    void didAddUserAgentShadowRoot(ShadowRoot&) final;

    RefPtr<HTMLElement> m_before;
    RefPtr<HTMLElement> m_after;
    RefPtr<HTMLElement> m_selected;
    RefPtr<HTMLElement> m_item;
    IntPoint m_lastMouseOffset;
    bool m_isDrag;

    MonotonicTime m_animationStartTime;
    IntPoint m_animationStartOffset;
    bool m_updateAttribute;

    URL m_url;
#if ENABLE(VIDEO)
    RefPtr<MediaPlayer> m_player;
#endif // ENABLE(VIDEO)
    bool m_saveResource;
    bool m_playAudio;
};

} // namespace

#endif // ENABLE(HIPICKER_ELEMENT)
