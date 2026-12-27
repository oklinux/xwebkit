/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Stefan Schimanski (1Stein@gmx.de)
 * Copyright (C) 2004, 2005, 2006, 2008, 2010 Apple Inc. All rights reserved.
 * Copyright (C) 2019 ~ 2020, Beijing FMSoft Technologies Co., Ltd.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "ActiveDOMObject.h"
#include "HTMLParamElement.h"

#if ENABLE(HIVIEW_ELEMENT)
#include "HVMLHiViewElement.h"
#include "RenderHVMLHiView.h"
#endif // ENABLE(HIVIEW_ELEMENT)

#include "HTMLAudioElement.h"
#include "HTMLParserIdioms.h"

#include "Document.h"
#include "HTMLNames.h"
#include <wtf/IsoMallocInlines.h>

namespace WebCore {

WTF_MAKE_ISO_ALLOCATED_IMPL(HTMLParamElement);

using namespace HTMLNames;

inline HTMLParamElement::HTMLParamElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
//    , m_imageLoader(*this)
{
    m_paramLoader = NULL;
    m_imageLoader = NULL;
    m_saveResource = false;
#if ENABLE(VIDEO)
    m_player = nullptr;
#endif // ENABLE(VIDEO)
    m_playAudio = false;

    ASSERT(hasTagName(paramTag));
}

Ref<HTMLParamElement> HTMLParamElement::create(const QualifiedName& tagName, Document& document)
{
    return adoptRef(*new HTMLParamElement(tagName, document));
}

String HTMLParamElement::name() const
{
    if (hasName())
        return getNameAttribute();
    return document().isHTMLDocument() ? emptyAtom() : getIdAttribute();
}

String HTMLParamElement::value() const
{
    return attributeWithoutSynchronization(valueAttr);
}

String HTMLParamElement::category() const
{
    return attributeWithoutSynchronization(categoryAttr);
}

bool HTMLParamElement::isURLParameter(const String& name)
{
    return equalLettersIgnoringASCIICase(name, "data") || equalLettersIgnoringASCIICase(name, "movie") || equalLettersIgnoringASCIICase(name, "src");
}

bool HTMLParamElement::isURLAttribute(const Attribute& attribute) const
{
    if (attribute.name() == valueAttr && isURLParameter(name()))
        return true;
    return HTMLElement::isURLAttribute(attribute);
}

void HTMLParamElement::addSubresourceAttributeURLs(ListHashSet<URL>& urls) const
{
    HTMLElement::addSubresourceAttributeURLs(urls);

    if (!isURLParameter(name()))
        return;

    addSubresourceURL(urls, document().completeURL(value()));
}

HTMLImageLoader& HTMLParamElement::imageLoader(void)
{
    if(!m_imageLoader)
    {
        m_imageLoader = std::make_unique<HTMLImageLoader>(*this);
        m_imageLoader->updateFromElementIgnoringPreviousError();
    }

    return * m_imageLoader;
}

const char* HTMLParamElement::activeDOMObjectName() const
{
    return "HTMLParamElement";
}

bool HTMLParamElement::canSuspendForDocumentSuspension() const
{
    return true;
}

void HTMLParamElement::suspend(ReasonForSuspension reason)
{
#if ENABLE(VIDEO)
    switch (reason) {
    case ReasonForSuspension::BackForwardCache:
        if(m_player)
            m_player->pause();
        break;
    case ReasonForSuspension::PageWillBeSuspended:
    case ReasonForSuspension::JavaScriptDebuggerPaused:
    case ReasonForSuspension::WillDeferLoading:
        // Do nothing, we don't pause media playback in these cases.
        break;
    }
#endif // ENABLE(VIDEO)
}

void HTMLParamElement::stop()
{
}

void HTMLParamElement::resume()
{
#if ENABLE(VIDEO)
    if(m_player && m_playAudio)
        m_player->play();
#endif // ENABLE(VIDEO)
}

void HTMLParamElement::audioCreate()
{
#if ENABLE(VIDEO)
    if(!m_player)
    {
        m_player = MediaPlayer::create(*this);
        m_player->setPreload(MediaPlayerEnums::Preload::Auto);
    //    m_player->setBufferingPolicy(BufferingPolicy::Default);
        ContentType contentType;
        String string;
        m_player->load(m_url, contentType, string);
        m_player->setShouldDisableSleep(false);
        m_player->play();
        m_playAudio = true;
    }
#endif // ENABLE(VIDEO)
}

void HTMLParamElement::stopAudio()
{
#if ENABLE(VIDEO)
    if(m_player && m_playAudio)
    {
        m_player->pause();
        m_playAudio = false;
    }
#endif // ENABLE(VIDEO)
}

void HTMLParamElement::startAudio()
{
#if ENABLE(VIDEO)
    if(m_player)
    {
        m_player->play();
        m_playAudio = true;
    }
    else
    {
        m_player = MediaPlayer::create(*this);
        m_player->setPreload(MediaPlayerEnums::Preload::Auto);
    //    m_player->setBufferingPolicy(BufferingPolicy::Default);
        ContentType contentType;
        String string;
        m_player->load(m_url, contentType, string);
        m_player->setShouldDisableSleep(false);
        m_player->play();
        m_playAudio = true;
    }
#endif // ENABLE(VIDEO)
}

#if ENABLE(VIDEO)
void HTMLParamElement::mediaPlayerPlaybackStateChanged(MediaPlayer*)
{
}

void HTMLParamElement::mediaPlayerTimeChanged(MediaPlayer* player)
{
    if(player)
        player->play();
}

const Vector<ContentType>& HTMLParamElement::mediaContentTypesRequiringHardwareSupport() const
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

const Logger& HTMLParamElement::mediaPlayerLogger()
{
    if (!nullLogger().get()) {
        nullLogger() = Logger::create(this);
        nullLogger()->setEnabled(this, false);
    }

    return *nullLogger().get();
}
#endif

#endif // ENABLE(VIDEO)

void HTMLParamElement::parseAttribute(const QualifiedName& name, const AtomString& value)
{
    if (name == srcAttr)
    {
        if(!m_paramLoader)
        {
            AtomString attr = imageSourceURL();
            m_url = document().completeURL(stripLeadingAndTrailingHTMLSpaces(attr));
            m_paramLoader = std::make_unique<HTMLParamLoader>(*(document().loader()), m_url, *this);
            m_paramLoader->startLoading();
        }
//        m_imageLoader.updateFromElementIgnoringPreviousError();
    }
 
#if ENABLE(HIVIEW_ELEMENT)
    Element * node = parentElement();
    if(node)
    {
        String tagName = node->tagName();
        if(equalIgnoringASCIICase(tagName, "hiview"))
        {
            tagName = name.localName();
            if(equalIgnoringASCIICase(tagName, "value") && (equalIgnoringASCIICase(value, "reset") || equalIgnoringASCIICase(value, "start") || equalIgnoringASCIICase(value, "stop") || equalIgnoringASCIICase(value, "pause") || equalIgnoringASCIICase(value, "new")))
            {
                RenderHVMLHiView * renderer = (RenderHVMLHiView *)((HVMLHiViewElement *)node)->renderer();
                if(renderer)
                {
                    renderer->updateViewParam(this->name(), value.string());
                }
            }

        }
    }
#endif // ENABLE(HIVIEW_ELEMENT)

    HTMLElement::parseAttribute(name, value);
}

Node::InsertedIntoAncestorResult HTMLParamElement::insertedIntoAncestor(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    return HTMLElement::insertedIntoAncestor(insertionType, parentOfInsertedTree);
}

void HTMLParamElement::didMoveToNewDocument(Document& oldDocument, Document& newDocument)
{
    if(m_imageLoader)
    {
        m_imageLoader->elementDidMoveToNewDocument(oldDocument);
        HTMLElement::didMoveToNewDocument(oldDocument, newDocument);
    }
}

const AtomString& HTMLParamElement::imageSourceURL() const
{
    return attributeWithoutSynchronization(srcAttr);
}

}
