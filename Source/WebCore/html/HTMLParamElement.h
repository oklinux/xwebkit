/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 * Copyright (C) 2004, 2006, 2010 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include "HTMLElement.h"
#include "HTMLImageLoader.h"
#include "HTMLParamLoader.h"
#if ENABLE(VIDEO)
#include "MediaPlayer.h"
#endif

namespace WebCore {

#if ENABLE(VIDEO)
class HTMLParamElement final : public HTMLElement, private MediaPlayerClient {
#else
class HTMLParamElement final : public HTMLElement {
#endif // ENABLE(VIDEO)
    WTF_MAKE_ISO_ALLOCATED(HTMLParamElement);
public:
    static Ref<HTMLParamElement> create(const QualifiedName&, Document&);

    String name() const;
    String value() const;
    String category() const;

    static bool isURLParameter(const String&);

    HTMLImageLoader& imageLoader(); 
    void audioCreate();     // create audio element

    void setSaveResource(bool save) { m_saveResource = save; }
#if ENABLE(VIDEO)
    void mediaPlayerPlaybackStateChanged(MediaPlayer*);
    void mediaPlayerTimeChanged(MediaPlayer*);
    const Vector<ContentType>& mediaContentTypesRequiringHardwareSupport() const;
#if !RELEASE_LOG_DISABLED
    const Logger& mediaPlayerLogger();
#endif
#endif // ENABLE(VIDEO)
    const char* activeDOMObjectName() const;
    bool canSuspendForDocumentSuspension() const;
    void suspend(ReasonForSuspension);
    void resume();
    void stop();
    void stopAudio();
    void startAudio();

private:
    HTMLParamElement(const QualifiedName&, Document&);

    bool isURLAttribute(const Attribute&) const final;
    void addSubresourceAttributeURLs(ListHashSet<URL>&) const final;
    void parseAttribute(const QualifiedName&, const AtomString&) final;
    InsertedIntoAncestorResult insertedIntoAncestor(InsertionType, ContainerNode&) final;

    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;
    const AtomString& imageSourceURL() const final;

private:
//    HTMLImageLoader m_imageLoader;
    std::unique_ptr<HTMLParamLoader> m_paramLoader;
    std::unique_ptr<HTMLImageLoader> m_imageLoader;
#if ENABLE(VIDEO)
    RefPtr<MediaPlayer> m_player;
#endif // ENABLE(VIDEO)
    URL m_url;
    bool m_saveResource;
    
    bool m_playAudio;
};

} // namespace WebCore
