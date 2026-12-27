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

#include "RenderHVMLHiHand.h"

#include "CanvasRenderingContext.h"
#include "Document.h"
#include "Frame.h"
#include "FrameView.h"
#include "GraphicsContext.h"
#include "HVMLHiHandElement.h"
#include "HTMLNames.h"
#include "ImageQualityController.h"
#include "Page.h"
#include "PaintInfo.h"
#include "RenderView.h"
#include <wtf/IsoMallocInlines.h>
#include "TransformOperation.h"
#include "ScaleTransformOperation.h"
#include "RotateTransformOperation.h"
#include "TranslateTransformOperation.h"
#include "SkewTransformOperation.h"
#include "TransformationMatrix.h"
#include "MatrixTransformOperation.h"
#include "Matrix3DTransformOperation.h"
#include "PerspectiveTransformOperation.h"
#include "GradientImage.h"
#include "CSSImageGeneratorValue.h"
#include "StyleGeneratedImage.h"
#include "CSSGradientValue.h"

#define M_PI           3.14159265358979323846

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_ISO_ALLOCATED_IMPL(RenderHVMLHiHand);

RenderHVMLHiHand::RenderHVMLHiHand(HVMLHiHandElement& element, RenderStyle&& style)
    : RenderReplaced(element, WTFMove(style), IntSize())
    , m_imageResource(std::make_unique<RenderImageResource>())
    , m_isAnimation(false)
{
    // Actual size is not known yet, report the default intrinsic size.
    view().frameView().incrementVisuallyNonEmptyPixelCount(roundedIntSize(intrinsicSize()));
    setNeedsLayout(MarkOnlyThis);
}

HVMLHiHandElement& RenderHVMLHiHand::handElement() const
{
    return downcast<HVMLHiHandElement>(nodeForNonAnonymous());
}

bool RenderHVMLHiHand::requiresLayer() const
{
    if (RenderReplaced::requiresLayer())
        return true;

    return false;
}

void RenderHVMLHiHand::styleDidChange(StyleDifference diff, const RenderStyle* oldStyle)
{
    RenderBox::styleDidChange(diff, oldStyle);
    intrinsicSizeChanged();
}

void RenderHVMLHiHand::styleWillChange(StyleDifference diff, const RenderStyle& newStyle)
{
    if (!hasInitializedStyle())
        imageResource().initialize(*this);
    RenderReplaced::styleWillChange(diff, newStyle);

    printf("......................................................................................styleWillChange \n");

    HVMLHiHandElement& element = handElement();

	AtomString minP = AtomString::number(newStyle.hiMin());
	AtomString maxP = AtomString::number(newStyle.hiMax());
	AtomString valueP = AtomString::number(newStyle.hiValue());

    const AtomString& minA = element.getAttribute("min");
    const AtomString& maxA = element.getAttribute("max");
    const AtomString& valueA = element.getAttribute("value");

    printf("......................................................................................styleWillChange minA=%s|maxA=%s|valueA=%s\n", minA.string().characters8(), maxA.string().characters8(), valueA.string().characters8());
    printf("......................................................................................styleWillChange minP=%s|maxP=%s|valueP=%s\n", minP.string().characters8(), maxP.string().characters8(), valueP.string().characters8());
    if (m_isAnimation)
    {
        printf("@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ isAnimation do nothing..........................\n");
    }
    else
    {
        printf("%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%% is  not Animation do sync..........................\n");
        if (minP != minA)
        {
            element.setAttribute("min", minP);
        }
        if (maxP != maxA)
        {
            element.setAttribute("max", maxP);
        }
        if (valueP != valueA)
        {
            element.setAttribute("value", valueP);
        }
    }
}

void RenderHVMLHiHand::paintReplaced(PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    double sx = 1.0;
    double sy = 1.0;
    double sz = 1.0;

    double rotate_x = 0.0;
    double rotate_y = 0.0;
    double rotate_z = 0.0;
    double rotate_angle = 0.0;

    Length translate_x;
    Length translate_y;
    Length translate_z;

    double skew_x = 0.0;
    double skew_y = 0.0;

    TransformationMatrix matrix;
    TransformationMatrix matrix3d;
    
    Length perspective;

    TransformOperations operations = style().hiHandTransform();
    size_t transform_size = operations.size();
    if(transform_size != 0)
    {
        const TransformOperation * function = NULL;
        for(size_t i = 0; i < transform_size; i++)
        {
            function = operations.at(i);
            switch(function->type())
            {
                case TransformOperation::SCALE:
                case TransformOperation::SCALE_X:
                case TransformOperation::SCALE_Y:
                case TransformOperation::SCALE_Z:
                case TransformOperation::SCALE_3D:
                    sx = ((ScaleTransformOperation *)function)->x();
                    sy = ((ScaleTransformOperation *)function)->y();
                    sz = ((ScaleTransformOperation *)function)->z();
                    break;
                case TransformOperation::TRANSLATE:
                case TransformOperation::TRANSLATE_X:
                case TransformOperation::TRANSLATE_Y:
                case TransformOperation::TRANSLATE_Z:
                case TransformOperation::TRANSLATE_3D:
                    translate_x = ((TranslateTransformOperation *)function)->x();
                    translate_y = ((TranslateTransformOperation *)function)->y();
                    translate_z = ((TranslateTransformOperation *)function)->z();
                    break;
                case TransformOperation::ROTATE_X:
                case TransformOperation::ROTATE_Y:
                case TransformOperation::ROTATE_3D:
                case TransformOperation::ROTATE:
                //case TransformOperation::ROTATE_Z:
                    rotate_x = ((RotateTransformOperation *)function)->x();
                    rotate_y = ((RotateTransformOperation *)function)->y();
                    rotate_z = ((RotateTransformOperation *)function)->z();
                    rotate_angle = ((RotateTransformOperation *)function)->angle(); 
                    break;
                case TransformOperation::SKEW:
                case TransformOperation::SKEW_X:
                case TransformOperation::SKEW_Y:
                    skew_x = ((SkewTransformOperation *)function)->angleX();
                    skew_y = ((SkewTransformOperation *)function)->angleY();
                    break;
                case TransformOperation::MATRIX:
                    matrix = ((MatrixTransformOperation *)function)->matrix();
                    break;
                case TransformOperation::MATRIX_3D:
                    matrix = ((Matrix3DTransformOperation *)function)->matrix();
                    break;
                case TransformOperation::PERSPECTIVE:
                    perspective = ((PerspectiveTransformOperation *)function)->perspective();
                    break;
                default:
                    break;
            }
        }
        printf("scaler     : sx     = %lf,   sy     = %lf,    sz  = %lf\n", sx, sy, sz);
        printf("roate      : r_x    = %lf,   r_y    = %lf,    r_z = %lf,    angle = %lf \n", rotate_x, rotate_y, rotate_z, rotate_angle);
        printf("translate  : t_x    = %lf,   t_y    = %lf,    t_z = %lf\n", translate_x.value(), translate_y.value(), translate_z.value());
        printf("skew       : skew_x = %lf,   skew_y = %lf\n", skew_x, skew_y);
        printf("perspective: perspc = %lf\n", perspective.value());
        printf("matrix     : a      = %lf,   b      = %lf,    c   = %lf,    d = %lf,     e = %lf,    f = %lf\n", matrix.a(), matrix.b(), matrix.c(), matrix.d(), matrix.e(), matrix.f());
        printf("3dmatrix   : %lf,  %lf,  %lf,   %lf\n", matrix.m11(), matrix.m12(), matrix.m13(), matrix.m14());
        printf("           : %lf,  %lf,  %lf,   %lf\n", matrix.m21(), matrix.m22(), matrix.m23(), matrix.m24());
        printf("           : %lf,  %lf,  %lf,   %lf\n", matrix.m31(), matrix.m32(), matrix.m33(), matrix.m34());
        printf("           : %lf,  %lf,  %lf,   %lf\n", matrix.m41(), matrix.m42(), matrix.m43(), matrix.m44());
    }

    auto contentSize = this->contentSize();
    auto leftBorder = borderLeft();
    auto topBorder = borderTop();
    auto leftPadding = paddingLeft();
    auto topPadding = paddingTop();
    
    float deviceScaleFactor = document().deviceScaleFactor();
    LayoutUnit borderWidth(1 / deviceScaleFactor);

    FloatRect rect = snapRectToDevicePixels(LayoutRect({ paintOffset.x() + leftBorder + leftPadding, paintOffset.y() + topBorder + topPadding }, contentSize), document().deviceScaleFactor());

    float startAngle = style().hiHandStartingAngle();
    float endAngle = style().hiHandEndAngle();


	float minValue = style().hiMin();
	float maxValue = style().hiMax();
	float currValue = style().hiValue();
    float totalValue = fabs(maxValue - minValue);
    float pos = totalValue > 0 ? (currValue - minValue) / totalValue : 0;

    float handSize = std::min(rect.width(), rect.height()) / 2.0f;
    float needleAnchorX = 0.0f;
    float needleAnchorY = 0.0f;

    Length length = style().hiNeedleAnchorX();
    if(length.isPercent())
    {
        needleAnchorX = length.value() / 100.0f * handSize;
    }
    else if(length.isFixed())
    {
        needleAnchorX = length.value();
    }
    else
    {
        needleAnchorX = 0.5f * handSize;
    }

    length = style().hiNeedleAnchorY();
    if(length.isPercent())
    {
        needleAnchorY = length.value() / 100.0f * handSize;
    }
    else if(length.isFixed())
    {
        needleAnchorY = length.value();
    }
    else
    {
        needleAnchorY = 0.5f * handSize;
    }


    float handCenterX = rect.x() + handSize;
    float handCenterY = rect.y() + handSize;
    length = style().hiHandCenterX(); 
    if(length.isPercent())
    {
        handCenterX = rect.x() + length.value() / 100.0f * rect.width();
    }
    else if(length.isFixed())
    {
        handCenterX = rect.x() + length.value();
    }
    else
    {
        handCenterX = rect.x() + handSize;
    }

    length = style().hiHandCenterY(); 
    if(length.isPercent())
    {
        handCenterY = rect.y() + length.value() / 100.0f * rect.width();
    }
    else if(length.isFixed())
    {
        handCenterY = rect.y() + length.value();
    }
    else
    {
        handCenterY = rect.y() + handSize;
    }

    // get color from style
    Color colorLow(SRGBA<uint8_t> {0x00, 0xff, 0xff, 128});
    float offsetLow= 0.3f;

    Color colorMid(SRGBA<uint8_t> {0xff, 0xff, 0x00, 128});
    float offsetMid = 0.7f;

    Color colorHigh(SRGBA<uint8_t> {0xff, 0x00, 0x00, 255});

    bool isClockwise = endAngle > startAngle;
    float positionAngle = isClockwise ? startAngle + pos * fabs(endAngle - startAngle) : startAngle - pos * fabs(endAngle - startAngle);

    HiHandType handType = style().hiHandType();
    float angleInDegree = positionAngle;
    FloatPoint circleCenter(handCenterX, handCenterY);

    GraphicsContext& context = paintInfo.context();
    context.setShouldAntialias(true);

    if (handType == HiHandType::Stripe)
    {
        if (imageResource().cachedImage() || imageResource().errorOccurred()) 
        {
            paintHandStripeByImage(context, circleCenter, handSize,  startAngle, angleInDegree, isClockwise);
        }
        else
        {
            m_colorStops[0].offset = 0;
            m_colorStops[0].color = colorLow;

            m_colorStops[1].offset = offsetLow;
            m_colorStops[1].color = colorLow;

            m_colorStops[2].offset = offsetMid;
            m_colorStops[2].color = colorMid;

            m_colorStops[3].offset = 1.0f;
            m_colorStops[3].color = colorHigh;

            // for example: get pseudo element backgroundcolor   <<<<<<<<<<
            HiHandFillStyle handfillstyle = style().hiHandFillStyle();
            HVMLHiHandElement& element = handElement();
            const RenderStyle * pseudoStyle = element.getPseudoRenderStyle();
            if(handfillstyle == HiHandFillStyle::Solid)
            {
                // get the background color
                Color color = pseudoStyle ? pseudoStyle->backgroundColor() : SRGBA<uint8_t> { 0x00, 0xff, 0xff, 128 };
                paintHandStripeBySolid(context, circleCenter, handSize,  startAngle, endAngle, isClockwise, color);
            }
            else
            {
                RefPtr<Gradient> pseudoGradient;
                if(pseudoStyle)
                {
                    // get the gradient type and color
                    const FillLayer * child = &(pseudoStyle->backgroundLayers());
                    for(; child && child->isImageSet(); child = child->next())
                    {
                        StyleGeneratedImage * image = (StyleGeneratedImage *)(child->image());
                        if(image)
                        {
                            CSSGradientValue&  value = downcast<CSSGradientValue>((image->imageValue()));
                            switch(value.gradientType())
                            {
                                case CSSDeprecatedLinearGradient:
                                    break;
                                case CSSDeprecatedRadialGradient:
                                    break;
                                case CSSPrefixedLinearGradient:
                                    break;
                                case CSSPrefixedRadialGradient:
                                    break;
                                case CSSLinearGradient:
                                    break;
                                case CSSRadialGradient:
                                    break;
                                case CSSConicGradient:
                                    break;
                            }

                            FloatSize floatSize(handSize, handSize);
                            FloatSize &floatsize = floatSize;
                            if (is<CSSLinearGradientValue>(value))
                            {
                                pseudoGradient = downcast<CSSLinearGradientValue>(value).createGradient(*((RenderElement *)this), floatsize);
                            }
                            if (is<CSSRadialGradientValue>(value))
                            {
                                pseudoGradient = downcast<CSSRadialGradientValue>(value).createGradient(*((RenderElement *)this), floatsize);
                            }
                        }
                    }
                }
                if (pseudoGradient)
                {
                    paintHandStripeByGradient(context, circleCenter, handSize,  startAngle, angleInDegree, isClockwise, pseudoGradient);
                }
                else
                {
                    paintHandStripe(context, circleCenter, handSize,  startAngle, endAngle, angleInDegree, isClockwise);
                }
            }
        }
    }
    else
    {
        if (imageResource().cachedImage() || imageResource().errorOccurred()) {
            paintHandByImage(context, circleCenter, handSize,  angleInDegree, needleAnchorX, needleAnchorY);
        }
        else
        {
            paintHandDefault(context, circleCenter, handSize,  angleInDegree, needleAnchorX, needleAnchorY);
        }
    }
}

void RenderHVMLHiHand::paintHandStripe(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float endInDegree, float angleInDegree, bool isClockwise)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    float angleRange = fabs(startInDegree - endInDegree);

    Path p;
    atm.makeIdentity();
    atm.translate(circleCenter);
    p.addArc(FloatPoint(x, y), 0.87 * handSize, 0, 2 * M_PI, false);
    p.addArc(FloatPoint(x, y), 0.76 * handSize, 0, 2 * M_PI, false);
    p.transform(atm);
    p.closeSubpath();

    atm.makeIdentity();
    atm.translate(circleCenter);
    atm.rotate(startInDegree);

    context.save();
    context.setShouldAntialias(true);
    context.clipPath(p);
    context.concatCTM(atm);

    int stopIndex = 0;
    ColorStop* stop = &m_colorStops[stopIndex];
    ColorStop* prevStop = NULL;
    int r = 0;
    int g = 0;
    int b = 0;
    int a = 0;
    float step = 0.5f;
    float drawRange = fabs(startInDegree - angleInDegree);
    for (float i = 0.0f; i < angleRange && i < drawRange; i = i+step)
    {
        if (i / angleRange + 0.00001f >= stop->offset) {
            // Switch color stop
            do {
                prevStop = stop;

                stopIndex++;
                stop = &m_colorStops[stopIndex];
                // Continue while point is behind current position (i)
            } while(stop && stop != prevStop && i/angleRange + 0.00001f >= stop->offset);

            if (!stop) {
                break;
            }

            r = stop->color.tryGetAsSRGBABytes()->red - prevStop->color.tryGetAsSRGBABytes()->red;
            g = stop->color.tryGetAsSRGBABytes()->green - prevStop->color.tryGetAsSRGBABytes()->green;
            b = stop->color.tryGetAsSRGBABytes()->blue - prevStop->color.tryGetAsSRGBABytes()->blue;
            a = stop->color.tryGetAsSRGBABytes()->alpha - prevStop->color.tryGetAsSRGBABytes()->alpha;
        }


        float t = (i/angleRange - prevStop->offset) / (stop->offset - prevStop->offset);

        int rr = r * t + prevStop->color.tryGetAsSRGBABytes()->red;
        int gg = g * t + prevStop->color.tryGetAsSRGBABytes()->green;
        int bb = b * t + prevStop->color.tryGetAsSRGBABytes()->blue;
        int aa = a * t + prevStop->color.tryGetAsSRGBABytes()->alpha;

        float beginArg = isClockwise ? i * M_PI / 180 : -i * M_PI / 180;
        beginArg = std::min((float)(angleRange * M_PI / 180), beginArg);

        float endArg = isClockwise ? beginArg + step * M_PI / 180 : beginArg - step * M_PI / 180;
        endArg = isClockwise ? std::min((float)(angleRange * M_PI / 180), (float)(endArg + 0.02f)) : std::max((float)(-angleRange * M_PI / 180), endArg);

        Color c(SRGBA<uint8_t> { static_cast<uint8_t>(rr), static_cast<uint8_t>(gg), static_cast<uint8_t>(bb), static_cast<uint8_t>(aa) });

        path.clear();
        path.moveTo(FloatPoint(x, y));
        if (isClockwise)
            path.addArc(FloatPoint(x, y), 0.87 * handSize, beginArg, endArg, false);
        else
            path.addArc(FloatPoint(x, y), 0.87 * handSize, endArg, beginArg, false);
        path.closeSubpath();
        context.setFillColor(c);
        context.fillPath(path);

//        printf("..................................................................i=%f|beginArg=%f|endArg=%f|angleRange*M_PI/180=%f\n", i, beginArg, endArg, (angleRange * M_PI / 180));
    }

    context.restore();
}
    
void RenderHVMLHiHand::paintHandStripeByGradient(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise, RefPtr<Gradient>& gradient)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    Path p;
    atm.makeIdentity();
    atm.translate(circleCenter);

    if (isClockwise)
    {
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.87 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.76 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
    }
    else
    {
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.87 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.76 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
    }
    p.transform(atm);
    p.closeSubpath();

    atm.makeIdentity();
    atm.translate(circleCenter);
    context.save();
    context.setShouldAntialias(true);
    context.clipPath(p);
    context.concatCTM(atm);

    Gradient& g = *gradient;
    context.setFillGradient(g);
    path.addArc(FloatPoint(x, y), handSize, 0, 360 * M_PI/180, false);
    context.fillPath(path);
    context.restore();
}

void RenderHVMLHiHand::paintHandStripeByImage(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    RefPtr<Image> image = imageResource().image();

    if (!imageResource().errorOccurred() && !image->isNull()) {

        float h = 2 * handSize;
        float w = 2 * handSize * image->width() / image->height();
        FloatRect destRect(-w/2, -h/2, w, h);

        Path p;
        atm.makeIdentity();
        atm.translate(circleCenter);

        if (isClockwise)
        {
            p.moveTo(FloatPoint(x, y));
            p.addArc(FloatPoint(x, y), 0.87 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
            p.moveTo(FloatPoint(x, y));
            p.addArc(FloatPoint(x, y), 0.76 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
        }
        else
        {
            p.moveTo(FloatPoint(x, y));
            p.addArc(FloatPoint(x, y), 0.87 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
            p.moveTo(FloatPoint(x, y));
            p.addArc(FloatPoint(x, y), 0.76 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
        }
        p.transform(atm);
        p.closeSubpath();


        atm.makeIdentity();
        atm.translate(circleCenter);

        context.save();
        context.setShouldAntialias(true);
        context.clipPath(p);
        context.concatCTM(atm);
        context.drawImage(*image, destRect);
        context.restore();
    }
}

void RenderHVMLHiHand::paintHandStripeBySolid(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float startInDegree, float angleInDegree, bool isClockwise, Color& solidColor)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    Path p;
    atm.makeIdentity();
    atm.translate(circleCenter);

    if (isClockwise)
    {
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.87 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.76 * handSize, startInDegree * M_PI / 180, angleInDegree * M_PI / 180, false);
    }
    else
    {
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.87 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
        p.moveTo(FloatPoint(x, y));
        p.addArc(FloatPoint(x, y), 0.76 * handSize, angleInDegree * M_PI / 180, startInDegree * M_PI / 180, false);
    }
    p.transform(atm);
    p.closeSubpath();

    atm.makeIdentity();
    atm.translate(circleCenter);
    context.save();
    context.setShouldAntialias(true);
    context.clipPath(p);
    context.concatCTM(atm);
    context.setFillColor(solidColor);
    path.addArc(FloatPoint(x, y), handSize, 0, 360 * M_PI/180, false);
    context.fillPath(path);
    context.restore();
}

void RenderHVMLHiHand::paintHandDefault(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float angleInDegree, float needleAnchorX, float needleAnchorY)
{
    Path path;
    AffineTransform atm;

    auto x = 0;
    auto y = 0;

    float h2Percent = 0.3f;
    float h1 = (1 - h2Percent) * handSize;

    float w = 0.2 * h1;
    float cr = 0.2 * w;

    float pointTopX = x;
    float pointTopY = y - handSize;

    float pointBottomX = x;
    float pointBottomY = y;


    path.moveTo(FloatPoint(pointTopX - 1, pointTopY));
    path.addLineTo(FloatPoint(pointBottomX - 1, pointBottomY));
    path.addLineTo(FloatPoint(pointBottomX + 1, pointBottomY));
    path.moveTo(FloatPoint(pointTopX + 1, pointTopY));
    path.moveTo(FloatPoint(pointTopX - 1, pointTopY));
    path.translate(FloatSize(needleAnchorX, needleAnchorY));
    atm.translate(circleCenter);
    atm.rotate(angleInDegree);
    path.transform(atm);
    path.closeSubpath();
    context.setFillColor(SRGBA<uint8_t> {0xFF, 0, 0, 0xFF});
    context.fillPath(path);

    path.clear();
    atm.makeIdentity();
    path.addArc(FloatPoint(x, y), cr, 0, 360 * M_PI/180, false);
    atm.translate(circleCenter);
    path.transform(atm);
    path.closeSubpath();
    context.setFillColor(Color::white);
    context.fillPath(path);
}

void RenderHVMLHiHand::paintHandByImage(GraphicsContext& context, FloatPoint& circleCenter, float handSize, float angleInDegree, float needleAnchorX, float needleAnchorY)
{
    AffineTransform atm;
    atm.translate(circleCenter);
    atm.rotate(angleInDegree);

    RefPtr<Image> image = imageResource().image();

    if (!imageResource().errorOccurred() && !image->isNull()) {

        float h = handSize;
        float w = handSize * image->width() / image->height();
        FloatRect destRect(-w/2, -h, w, h);
        destRect.move(needleAnchorX, needleAnchorY);

        context.save();
        context.concatCTM(atm);
        context.drawImage(*image, destRect);
        context.restore();
    }
}

bool RenderHVMLHiHand::startAnimation(double timeOffset, const Animation& animation, const KeyframeList& keyframes)
{
    m_isAnimation = true;
    return RenderLayerModelObject::startAnimation(timeOffset, animation, keyframes);
}

void RenderHVMLHiHand::animationPaused(double timeOffset, const String& name)
{
    RenderLayerModelObject::animationPaused(timeOffset, name);
}

void RenderHVMLHiHand::animationFinished(const String& name) 
{
    m_isAnimation = false;
    RenderLayerModelObject::animationFinished(name);
}

void RenderHVMLHiHand::suspendAnimations(MonotonicTime time)
{
    RenderLayerModelObject::suspendAnimations(time);
}

} // namespace WebCore

#endif // ENABLE(HIHAND_ELEMENT)
