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

#if ENABLE(HIVIEW_ELEMENT)

#include "HVMLHiViewElement.h"
#include "HTMLParamElement.h"
#include "HiViewCanvas.h"
#include "WatchfaceRender.h"
#include "DisplayListDrawingContext.h"
#include "ElementChildIterator.h"
#include "CSSImageValue.h"
#include "CSSPropertyNames.h"
#include "CSSValueKeywords.h"
#include "CSSValuePool.h"
#include "CSSProperty.h"
#include "StyleProperties.h"
#include "RenderTable.h"
#include "Blob.h"
#include "BlobCallback.h"
#include "CanvasGradient.h"
#include "CanvasPattern.h"
#include "CanvasRenderingContext2D.h"
#include "Document.h"
#include "Frame.h"
#include "FrameLoaderClient.h"
#include "GPUBasedCanvasRenderingContext.h"
#include "GeometryUtilities.h"
#include "GraphicsContext.h"
#include "HTMLNames.h"
#include "HTMLParserIdioms.h"
#include "ImageBitmapRenderingContext.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "InspectorInstrumentation.h"
#include "JSDOMConvertDictionary.h"
#include "MIMETypeRegistry.h"
#include "RenderElement.h"
#include "RenderHVMLHiView.h"
#include "ResourceLoadObserver.h"
#include "RuntimeEnabledFeatures.h"
#include "ScriptController.h"
#include "Settings.h"
#include "StringAdaptors.h"
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <math.h>
#include <wtf/IsoMallocInlines.h>
#include <wtf/RAMSize.h>
#include <wtf/text/StringBuilder.h>

#if PLATFORM(COCOA)
#include "MediaSampleAVFObjC.h"
#include <pal/cf/CoreMediaSoftLink.h>
#endif

namespace WebCore {

WTF_MAKE_ISO_ALLOCATED_IMPL(HVMLHiViewElement);

using namespace PAL;
using namespace HTMLNames;

// These values come from the WhatWG/W3C HTML spec.
const int defaultWidth = 300;
const int defaultHeight = 150;

static std::optional<size_t> maxCanvasAreaForTesting;

static size_t maxActivePixelMemoryForTesting = 0;

#if 0
#define GLH_DEBUG(x...) fprintf(stderr,x)
#else
#define GLH_DEBUG(x...)
#endif

HVMLHiViewElement::HVMLHiViewElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
    , CanvasBase(IntSize(defaultWidth, defaultHeight)) 
    , m_hiViewContext(adoptRef(*new HiViewContext(this)))
    , m_hiViewRendererTimer(*this, &HVMLHiViewElement::paintByRender)
{
    ASSERT(hasTagName(hiviewTag));

    m_hiViewRendererManager.view = (HVIEW) this;
    m_hiViewRendererManager.context = hiview_canvas_get_context(m_hiViewRendererManager.view);
}

Ref<HVMLHiViewElement> HVMLHiViewElement::create(Document& document)
{
    auto canvas = adoptRef(*new HVMLHiViewElement(hiviewTag, document));
    return canvas;
}

Ref<HVMLHiViewElement> HVMLHiViewElement::create(const QualifiedName& tagName, Document& document)
{
    auto canvas = adoptRef(*new HVMLHiViewElement(tagName, document));
    return canvas;
}

HVMLHiViewElement::~HVMLHiViewElement()
{
    if (m_hiViewRendererManager.mode)
    {
        m_hiViewRendererManager.destroyRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context);
        m_hiViewRendererManager.terminateRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context);
    }

    notifyObserversCanvasDestroyed();

    m_context = nullptr; // Ensure this goes away before the ImageBuffer.
    setImageBuffer(nullptr);
}

String HVMLHiViewElement::type() const
{
    if (hasAttributeWithoutSynchronization(typeAttr))
    {
        return attributeWithoutSynchronization(typeAttr);
    }
    return "";
}

String HVMLHiViewElement::vendor() const
{
    if (hasAttributeWithoutSynchronization(vendorAttr))
    {
        return attributeWithoutSynchronization(vendorAttr);
    }
    return "";
}

String HVMLHiViewElement::design() const
{
    if (hasAttributeWithoutSynchronization(designAttr))
    {
        return attributeWithoutSynchronization(designAttr);
    }
    return "";
}

RenderPtr<RenderElement> HVMLHiViewElement::createElementRenderer(RenderStyle&& style, const RenderTreePosition& insertionPosition)
{
    m_hiViewContext->setContext(getContext2d("2d", { }));
    RenderPtr<RenderElement> ret = createRenderer<RenderHVMLHiView>(*this, WTFMove(style));
    loadHiViewRenderer();
    return ret;
}


void HVMLHiViewElement::parseAttribute(const QualifiedName& name, const AtomString& value)
{
    if (name == widthAttr || name == heightAttr)
        reset();

    if (m_hiViewRendererManager.mode)
    {
        m_hiViewRendererManager.onAttributeChangeRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context, (const char*)name.toString().utf8().data(), (const char*)value.string().utf8().data());
    }
    HTMLElement::parseAttribute(name, value);
}

void HVMLHiViewElement::setSize(const IntSize& newSize)
{
    if (newSize == size())
        return;

    m_ignoreReset = true;
    setWidth(newSize.width());
    setHeight(newSize.height());
    m_ignoreReset = false;
    reset();
}

bool HVMLHiViewElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    if (name == widthAttr
            || name == heightAttr
            || name == bgcolorAttr
            || name == backgroundAttr
            || name == valignAttr
            || name == vspaceAttr
            || name == hspaceAttr
            || name == cellspacingAttr
            || name == borderAttr
            || name == bordercolorAttr
            || name == frameAttr
            || name == rulesAttr
        )
        return true;
    return HTMLElement::hasPresentationalHintsForAttribute(name);
}

void HVMLHiViewElement::collectPresentationalHintsForAttribute(const QualifiedName& name, const AtomString& value, MutableStyleProperties& style)
{
    if (name == alignAttr) {
        if (equalLettersIgnoringASCIICase(value, "middle") || equalLettersIgnoringASCIICase(value, "center"))
            addPropertyToPresentationalHintStyle(style, CSSPropertyTextAlign, CSSValueWebkitCenter);
        else if (equalLettersIgnoringASCIICase(value, "left"))
            addPropertyToPresentationalHintStyle(style, CSSPropertyTextAlign, CSSValueWebkitLeft);
        else if (equalLettersIgnoringASCIICase(value, "right"))
            addPropertyToPresentationalHintStyle(style, CSSPropertyTextAlign, CSSValueWebkitRight);
        else
            addPropertyToPresentationalHintStyle(style, CSSPropertyTextAlign, value);
    }
    else if (name == widthAttr)
        addHTMLLengthToStyle(style, CSSPropertyWidth, value);
    else if (name == heightAttr)
        addHTMLLengthToStyle(style, CSSPropertyHeight, value);
    else if (name == backgroundAttr) {
        String url = stripLeadingAndTrailingHTMLSpaces(value);
        if (!url.isEmpty())
            style.setProperty(CSSProperty(CSSPropertyBackgroundImage, CSSImageValue::create(document().completeURL(url), LoadedFromOpaqueSource::No)));
    }
    else
        HTMLElement::collectPresentationalHintsForAttribute(name, value, style);
}

void HVMLHiViewElement::addSubresourceAttributeURLs(ListHashSet<URL>& urls) const
{
    HTMLElement::addSubresourceAttributeURLs(urls);

    addSubresourceURL(urls, document().completeURL(attributeWithoutSynchronization(backgroundAttr)));
}

void HVMLHiViewElement::childrenChanged(const ChildChange& change)
{
    GLH_DEBUG("HVMLHiViewElement::childrenChanged\n");
    switch (change.type)
    {
        case ChildChange::Type::ElementInserted:
        case ChildChange::Type::NonContentsChildInserted:
        case ChildChange::Type::AllChildrenReplaced:
        case ChildChange::Type::ElementRemoved:
        case ChildChange::Type::AllChildrenRemoved:
        case ChildChange::Type::NonContentsChildRemoved:
            updateParamCategories();
            break;
        default:
            break;
    }
}

bool HVMLHiViewElement::getParamByName(const String &paramname, String &value)
{
    for (auto& param : childrenOfType<HTMLParamElement>(*this)) {
        String name = param.name();
        if (name.isEmpty())
            continue;
        if( name == paramname ){
            value = stripLeadingAndTrailingHTMLSpaces(param.value());
            return true;
        }
    }
    return false;
}

HTMLParamElement* HVMLHiViewElement::getParamByName(const String &paramname)
{
    for (auto& param : childrenOfType<HTMLParamElement>(*this)) {
        String name = param.name();
        if (name.isEmpty())
            continue;

        if( name == paramname ){
            return &param;
        }
    }
    return NULL;
}

Vector<Ref<HTMLParamElement>> HVMLHiViewElement::getParamByCategory(const AtomString& category)
{
    Vector<Ref<HTMLParamElement>> elements;

    if (category.isEmpty())
        return elements;

    for (auto& param : childrenOfType<HTMLParamElement>(*this)) {
        String attribute = param.category();
        if (attribute.isEmpty())
            continue;

        if(attribute == category)
        {
            elements.uncheckedAppend(param);
        }
    }
    return elements;
}

HPARAM* HVMLHiViewElement::getAllParams(int* count)
{
    if (!count)
        return NULL;

    Vector<HPARAM> elements;
    for (auto& param : childrenOfType<HTMLParamElement>(*this)) {
        elements.append((HPARAM)&param);
    }

    *count = elements.size();
    if (!*count)
        return nullptr;

    HPARAM* h = static_cast<HPARAM*>(malloc(*count * sizeof(HPARAM)));
    if (!h) {
        *count = 0;
        return nullptr;
    }
    for (int i = 0; i < *count; i++)
        h[i] = elements[i];
    return h;
}

void HVMLHiViewElement::updateParamCategories()
{
    Vector<String> paramCategories;
    for (auto& param : childrenOfType<HTMLParamElement>(*this)) {
        String attribute = param.category();
        if (attribute.isEmpty() || paramCategories.contains(attribute))
            continue;

        paramCategories.append(attribute);
    }

    if (m_paramCategories != paramCategories)
    {
        m_paramCategories = paramCategories;
    }
}

void HVMLHiViewElement::updateHVMLViewRender(void)
{
     auto* renderer = this->renderer();
     if (!renderer)
        return;

    if (is<RenderHVMLHiView>(*renderer)) {
            downcast<RenderHVMLHiView>(*renderer).updateFromElement();
    }
}

bool HVMLHiViewElement::canContainRangeEndPoint() const
{
    return false;
}

bool HVMLHiViewElement::canStartSelection() const
{
    return false;
}

ExceptionOr<void> HVMLHiViewElement::setHeight(unsigned value)
{
    if (m_context && m_context->isPlaceholder())
        return Exception { InvalidStateError };
    setAttributeWithoutSynchronization(heightAttr, AtomString::number(limitToOnlyHTMLNonNegative(value, defaultHeight)));
    return { };
}

ExceptionOr<void> HVMLHiViewElement::setWidth(unsigned value)
{
    if (m_context && m_context->isPlaceholder())
        return Exception { InvalidStateError };
    setAttributeWithoutSynchronization(widthAttr, AtomString::number(limitToOnlyHTMLNonNegative(value, defaultWidth)));
    return { };
}

static inline size_t maxActivePixelMemory()
{
    if (maxActivePixelMemoryForTesting)
        return maxActivePixelMemoryForTesting;

    static size_t maxPixelMemory;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
#if PLATFORM(IOS_FAMILY)
        maxPixelMemory = ramSize() / 4;
#else
        maxPixelMemory = std::max(ramSize() / 4, 2151 * MB);
#endif
    });

    return maxPixelMemory;
}

bool HVMLHiViewElement::is2dType(const String& type)
{
    return type == "2d";
}

CanvasRenderingContext2D* HVMLHiViewElement::createContext2d(const String& type, CanvasRenderingContext2DSettings&& settings)
{
    ASSERT_UNUSED(HVMLHiViewElement::is2dType(type), type);
    ASSERT(!m_context);

    // Make sure we don't use more pixel memory than the system can support.
    size_t requestedPixelMemory = 4 * width() * height();
    if (activePixelMemory() + requestedPixelMemory > maxActivePixelMemory()) {
        auto message = makeString("Total canvas memory use exceeds the maximum limit (", maxActivePixelMemory() / 1024 / 1024, " MB).");
        document().addConsoleMessage(MessageSource::JS, MessageLevel::Warning, message);
        return nullptr;
    }

    m_context = CanvasRenderingContext2D::create(*this, WTFMove(settings), document().inQuirksMode());

#if USE(IOSURFACE_CANVAS_BACKING_STORE)
    // Need to make sure a RenderLayer and compositing layer get created for the Canvas.
    invalidateStyleAndLayerComposition();
#endif

    return static_cast<CanvasRenderingContext2D*>(m_context.get());
}

CanvasRenderingContext2D* HVMLHiViewElement::getContext2d(const String& type, CanvasRenderingContext2DSettings&& settings)
{
    ASSERT_UNUSED(HVMLHiViewElement::is2dType(type), type);

    if (m_context && !m_context->is2d())
        return nullptr;

    if (!m_context)
        return createContext2d(type, WTFMove(settings));
    return static_cast<CanvasRenderingContext2D*>(m_context.get());
}

void HVMLHiViewElement::didDraw(const std::optional<FloatRect>& rect)
{
    clearCopiedImage();

    if (!rect) {
        notifyObserversCanvasChanged(std::nullopt);
        return;
    }

    auto dirtyRect = rect.value();
    if (auto* renderer = renderBox()) {
        FloatRect destRect;
        if (is<RenderReplaced>(renderer))
            destRect = downcast<RenderReplaced>(renderer)->replacedContentRect();
        else
            destRect = renderer->contentBoxRect();

        // Inflate dirty rect to cover antialiasing on image buffers.
        if (drawingContext() && drawingContext()->shouldAntialias())
            dirtyRect.inflate(1);

        FloatRect r = mapRect(dirtyRect, FloatRect(0, 0, size().width(), size().height()), destRect);
        r.intersect(destRect);

        if (!r.isEmpty())
            renderer->repaintRectangle(enclosingIntRect(r));
    }
    notifyObserversCanvasChanged(dirtyRect);
}

void HVMLHiViewElement::reset()
{
    if (m_ignoreReset)
        return;

    bool hadImageBuffer = hasCreatedImageBuffer();

    int w = limitToOnlyHTMLNonNegative(attributeWithoutSynchronization(widthAttr), defaultWidth);
    int h = limitToOnlyHTMLNonNegative(attributeWithoutSynchronization(heightAttr), defaultHeight);

    resetGraphicsContextState();

    if (is<CanvasRenderingContext2D>(m_context.get()))
        downcast<CanvasRenderingContext2D>(*m_context).reset();

    IntSize oldSize = size();
    IntSize newSize(w, h);

    if (m_hasCreatedImageBuffer && oldSize == newSize && m_context && m_context->is2d()) {
        if (!m_didClearImageBuffer)
            clearImageBuffer();
        return;
    }

    setSurfaceSize(newSize);

    if (isGPUBased() && oldSize != size())
        downcast<GPUBasedCanvasRenderingContext>(*m_context).reshape(width(), height());

    auto renderer = this->renderer();
    if (is<RenderHVMLHiView>(renderer)) {
        auto& canvasRenderer = downcast<RenderHVMLHiView>(*renderer);
        if (oldSize != size()) {
            canvasRenderer.canvasSizeChanged();
            if (canvasRenderer.hasAcceleratedCompositing())
                canvasRenderer.contentChanged(CanvasChanged);
        }
        if (hadImageBuffer)
            canvasRenderer.repaint();
    }

    notifyObserversCanvasResized();
}

bool HVMLHiViewElement::paintsIntoCanvasBuffer() const
{
    ASSERT(m_context);
#if USE(IOSURFACE_CANVAS_BACKING_STORE)
    if (m_context->is2d() || m_context->isBitmapRenderer())
        return true;
#endif

    if (!m_context->isAccelerated())
        return true;

    if (renderBox() && renderBox()->hasAcceleratedCompositing())
        return false;

    return true;
}


void HVMLHiViewElement::paint(GraphicsContext& context, const LayoutRect& r)
{
    if (m_context)
        m_context->clearAccumulatedDirtyRect();

    if (!context.paintingDisabled()) {
        bool shouldPaint = true;

        if (m_context) {
            shouldPaint = paintsIntoCanvasBuffer() || document().printing();
            if (shouldPaint) {
                m_context->prepareForDisplayWithPaint();
                m_context->paintRenderingResultsToCanvas();
            }
        }

        if (shouldPaint) {
            if (hasCreatedImageBuffer()) {
                if (ImageBuffer* imageBuffer = buffer())
                    context.drawImageBuffer(*imageBuffer, snappedIntRect(r));
            }
        }
    }

    if (UNLIKELY(m_context && m_context->hasActiveInspectorCanvasCallTracer()))
        InspectorInstrumentation::didFinishRecordingCanvasFrame(*m_context);
}

bool HVMLHiViewElement::isGPUBased() const
{
    return m_context && m_context->isGPUBased();
}

void HVMLHiViewElement::makePresentationCopy()
{
    if (!m_presentedImage) {
        // The buffer contains the last presented data, so save a copy of it.
        m_presentedImage = buffer()->copyImage(CopyBackingStore, PreserveResolution::Yes);
    }
}

void HVMLHiViewElement::clearPresentationCopy()
{
    m_presentedImage = nullptr;
}

void HVMLHiViewElement::setSurfaceSize(const IntSize& size)
{
    CanvasBase::setSize(size);
    m_hasCreatedImageBuffer = false;
    setImageBuffer(nullptr);
    clearCopiedImage();
}

SecurityOrigin* HVMLHiViewElement::securityOrigin() const
{
    return &document().securityOrigin();
}

bool HVMLHiViewElement::shouldAccelerate(const IntSize& size) const
{
    auto checkedArea = size.area<RecordOverflow>();
    if (checkedArea.hasOverflowed())
        return false;

    return shouldAccelerate(checkedArea.value());
}

bool HVMLHiViewElement::shouldAccelerate(unsigned area) const
{
    auto& settings = document().settings();

    if (area > settings.maximumAccelerated2dCanvasSize())
        return false;

#if USE(IOSURFACE_CANVAS_BACKING_STORE)
    return settings.canvasUsesAcceleratedDrawing();
#else
    return false;
#endif
}

static inline size_t maxCanvasArea()
{
    if (maxCanvasAreaForTesting)
        return *maxCanvasAreaForTesting;

    // Firefox limits width/height to 32767 pixels, but slows down dramatically before it
    // reaches that limit. We limit by area instead, giving us larger maximum dimensions,
    // in exchange for a smaller maximum canvas size. The maximum canvas size is in device pixels.
#if PLATFORM(IOS_FAMILY)
    return 4096 * 4096;
#else
    return 16384 * 16384;
#endif
}


void HVMLHiViewElement::createImageBuffer() const
{
    ASSERT(!hasCreatedImageBuffer());

    m_hasCreatedImageBuffer = true;
    m_didClearImageBuffer = true;

    auto checkedArea = size().area<RecordOverflow>();

    if (checkedArea.hasOverflowed() || checkedArea > maxCanvasArea()) {
        auto message = makeString("Canvas area exceeds the maximum limit (width * height > ", maxCanvasArea(), ").");
        document().addConsoleMessage(MessageSource::JS, MessageLevel::Warning, message);
        return;
    }

    // Make sure we don't use more pixel memory than the system can support.
    auto checkedRequestedPixelMemory = (4 * checkedArea) + activePixelMemory();
    if (checkedRequestedPixelMemory.hasOverflowed() || checkedRequestedPixelMemory > maxActivePixelMemory()) {
        auto message = makeString("Total canvas memory use exceeds the maximum limit (", maxActivePixelMemory() / 1024 / 1024, " MB).");
        document().addConsoleMessage(MessageSource::JS, MessageLevel::Warning, message);
        return;
    }

    unsigned area = checkedArea.value();
    if (!area)
        return;

    auto hostWindow = (document().view() && document().view()->root()) ? document().view()->root()->hostWindow() : nullptr;

    auto renderingMode = shouldAccelerate(area) ? RenderingMode::Accelerated : RenderingMode::Unaccelerated;
    // FIXME: Add a new setting for DisplayList drawing on canvas.
    auto useDisplayList = m_usesDisplayListDrawing.value_or(document().settings().displayListDrawingEnabled()) ? ShouldUseDisplayList::Yes : ShouldUseDisplayList::No;

    auto [colorSpace, pixelFormat] = [&] {
        if (m_context)
            return std::pair { m_context->colorSpace(), m_context->pixelFormat() };
        return std::pair { DestinationColorSpace::SRGB(), PixelFormat::BGRA8 };
    }();

    setImageBuffer(ImageBuffer::create(size(), renderingMode, useDisplayList, RenderingPurpose::Canvas, 1, colorSpace, pixelFormat, hostWindow));

    if (buffer() && buffer()->drawingContext())
        buffer()->drawingContext()->setTracksDisplayListReplay(m_tracksDisplayListReplay);

#if USE(IOSURFACE_CANVAS_BACKING_STORE)
    if (m_context && m_context->is2d()) {
        // Recalculate compositing requirements if acceleration state changed.
        const_cast<HVMLHiViewElement*>(this)->invalidateStyleAndLayerComposition();
    }
#endif

    if (m_context && buffer() && buffer()->prefersPreparationForDisplay())
        const_cast<HVMLHiViewElement*>(this)->addObserver(document());
}

Image* HVMLHiViewElement::copiedImage() const
{
    if (!m_copiedImage && buffer()) {
        if (m_context)
            m_context->paintRenderingResultsToCanvas();
        m_copiedImage = buffer()->copyImage(CopyBackingStore, PreserveResolution::Yes);
    }
    return m_copiedImage.get();
}

void HVMLHiViewElement::clearImageBuffer() const
{
    ASSERT(m_hasCreatedImageBuffer);
    ASSERT(!m_didClearImageBuffer);
    ASSERT(m_context);

    m_didClearImageBuffer = true;

    if (is<CanvasRenderingContext2D>(*m_context)) {
        // No need to undo transforms/clip/etc. because we are called right after the context is reset.
        downcast<CanvasRenderingContext2D>(*m_context).clearRect(0, 0, width(), height());
    }
}

void HVMLHiViewElement::clearCopiedImage() const
{
    m_copiedImage = nullptr;
    m_didClearImageBuffer = false;
}

void HVMLHiViewElement::paintByRender()
{
    if (m_hiViewRendererManager.mode)
    {
        int ret = m_hiViewRendererManager.preRenderRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context);
        if (!ret)
            return;

        if (drawingContext())
            getContext2d("2d", {})->clearRect(0, 0, size().width(), size().height());
        m_hiViewRendererManager.renderRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context, 0, 0, size().width(), size().height());
        m_hiViewRendererManager.postRenderRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context);
    }
}

void HVMLHiViewElement::loadHiViewRenderer()
{

    m_hiViewRendererManager.loadRenderer(type(), design(), vendor());

    m_hiViewRendererManager.initializeRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context);
    m_hiViewRendererManager.mode = m_hiViewRendererManager.createRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context, &m_hiViewRendererManager.activeModeIntervalMs);
    switch(m_hiViewRendererManager.mode)
    {
        case ACTIVE_MODE:
        case MIXED_MODE:
            m_hiViewRendererManager.activeModeIntervalMs =  m_hiViewRendererManager.activeModeIntervalMs <= 0 ? DEFAULT_INTERVAL : m_hiViewRendererManager.activeModeIntervalMs;
            m_hiViewRendererTimer.startRepeating(Seconds::fromMilliseconds(m_hiViewRendererManager.activeModeIntervalMs));
            break;
    }
}

void HVMLHiViewElement::onParamChange(const String& name, const String& value)
{
    if (m_hiViewRendererManager.mode)
    {
        m_hiViewRendererManager.onParamChangeRenderer(m_hiViewRendererManager.view, m_hiViewRendererManager.context, (const char*)name.utf8().data(), (const char*)value.utf8().data());
    }
}

}

#endif // ENABLE(HIVIEW_ELEMENT)
