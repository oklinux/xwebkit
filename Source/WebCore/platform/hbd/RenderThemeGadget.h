/* 
 * Copyright (C) 2020 Beijing FMSoft Technologies Co., Ltd.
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

#include "Color.h"
#include "IntSize.h"
#include <wtf/OptionSet.h>
#include <wtf/Vector.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/text/CString.h>
#include <cairo.h>
#include <HBDX11.h>
#include "NotImplemented.h"

namespace WebCore {
class FloatRect;

typedef enum
{
  HBD_ICON_SIZE_INVALID,
  HBD_ICON_SIZE_MENU,
  HBD_ICON_SIZE_SMALL_TOOLBAR,
  HBD_ICON_SIZE_LARGE_TOOLBAR,
  HBD_ICON_SIZE_BUTTON,
  HBD_ICON_SIZE_DND,
  HBD_ICON_SIZE_DIALOG
} HbdIconSize;

typedef enum
{
  HBD_ORIENTATION_HORIZONTAL,
  HBD_ORIENTATION_VERTICAL
} HbdOrientation;

typedef enum
{
  HBD_STATE_FLAG_NORMAL       = 0,
  HBD_STATE_FLAG_ACTIVE       = 1 << 0,
  HBD_STATE_FLAG_PRELIGHT     = 1 << 1,
  HBD_STATE_FLAG_SELECTED     = 1 << 2,
  HBD_STATE_FLAG_INSENSITIVE  = 1 << 3,
  HBD_STATE_FLAG_INCONSISTENT = 1 << 4,
  HBD_STATE_FLAG_FOCUSED      = 1 << 5,
  HBD_STATE_FLAG_BACKDROP     = 1 << 6,
  HBD_STATE_FLAG_DIR_LTR      = 1 << 7,
  HBD_STATE_FLAG_DIR_RTL      = 1 << 8,
  HBD_STATE_FLAG_LINK         = 1 << 9,
  HBD_STATE_FLAG_VISITED      = 1 << 10,
  HBD_STATE_FLAG_CHECKED      = 1 << 11,
  HBD_STATE_FLAG_DROP_ACTIVE  = 1 << 12
} HbdStateFlags;

class RenderThemeGadget {
    WTF_MAKE_FAST_ALLOCATED;
    WTF_MAKE_NONCOPYABLE(RenderThemeGadget);
public:
    enum class Type {
        Generic,
        TextField,
        Check,
        Radio,
        Arrow,
        Icon,
        Scrollbar,
        Button
    };

    struct Info {
        Type type;
        const char* name;
        Vector<const char*> classList;
    };

    static std::unique_ptr<RenderThemeGadget> create(const Info&, RenderThemeGadget* parent = nullptr, const Vector<RenderThemeGadget::Info> siblings = Vector<RenderThemeGadget::Info>(), unsigned position = 0);
    RenderThemeGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);
    virtual ~RenderThemeGadget();

    virtual IntSize preferredSize() const;
    virtual bool render(cairo_t*, const FloatRect&, FloatRect* = nullptr);
    virtual IntSize minimumSize() const;
    virtual void setMinmumSize(int, int);

    void renderFocus(cairo_t*, const FloatRect&);

    //GtkBorder contentsBox() const;
    RECT contentsBox() const;
    Color color() const;
    void setColor(Color);
    Color backgroundColor() const;
    void setBackgroundColor(Color);
    double opacity() const;
    void setOpacity(double);

    HbdStateFlags state() const;
    void setState(HbdStateFlags);

    void setMarginBox(int, int, int, int);
    void setBorderBox(int, int, int, int);
    void setPaddingBox(int, int, int, int);
protected:
    RECT marginBox() const;
    RECT borderBox() const;
    RECT paddingBox() const;

    RECT m_marginBox;
    RECT m_borderBox;
    RECT m_paddingBox;
    HbdStateFlags m_state {HBD_STATE_FLAG_NORMAL};
    IntSize m_minimumSize;
    double m_opacity {1.0};
    Color m_backgroundColor;
    Color m_color;
};

class RenderThemeBoxGadget final : public RenderThemeGadget {
public:
    RenderThemeBoxGadget(const RenderThemeGadget::Info&, HbdOrientation, const Vector<RenderThemeGadget::Info> children, RenderThemeGadget* parent = nullptr);

    IntSize preferredSize() const override;

    RenderThemeGadget* child(unsigned index) const { return m_children[index].get(); }

private:
    Vector<std::unique_ptr<RenderThemeGadget>> m_children;
    HbdOrientation m_orientation { HBD_ORIENTATION_HORIZONTAL };
};

#if 0
class RenderThemeScrollbarGadget final : public RenderThemeGadget {
public:
    RenderThemeScrollbarGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);
    void setOrientation(HbdOrientation orientation) { m_orientation = orientation; }
    HbdOrientation getOrientation(void) { return m_orientation; }
    void setState(HbdStateFlags);
private:
    HbdOrientation m_orientation {HBD_ORIENTATION_HORIZONTAL};    

};
#endif
class RenderThemeScrollbarGadget final : public RenderThemeGadget {
public:
    RenderThemeScrollbarGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    enum class Steppers {
        Backward = 1 << 0,
        Forward = 1 << 1,
        SecondaryBackward = 1 << 2,
        SecondaryForward = 1 << 3
    };
    OptionSet<Steppers> steppers() const { return m_steppers; };

    void renderStepper(cairo_t*, const FloatRect&, RenderThemeGadget*, HbdOrientation, Steppers);

private:
    OptionSet<Steppers> m_steppers;
};

class RenderThemeTextFieldGadget final : public RenderThemeGadget {
public:
    RenderThemeTextFieldGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    IntSize minimumSize() const override;
};

class RenderThemeToggleGadget final : public RenderThemeGadget {
public:
    RenderThemeToggleGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    bool render(cairo_t*, const FloatRect&, FloatRect* = nullptr) override;

private:
    RenderThemeGadget::Type m_type;
};

class RenderThemeArrowGadget final : public RenderThemeGadget {
public:
    RenderThemeArrowGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    bool render(cairo_t*, const FloatRect&, FloatRect* = nullptr) override;
};

class RenderThemeIconGadget final : public RenderThemeGadget {
public:
    RenderThemeIconGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    bool render(cairo_t*, const FloatRect&, FloatRect* = nullptr) override;
    IntSize minimumSize() const override;

    void setIconName(const char* iconName) { m_iconName = iconName; }
    void setIconSize(unsigned iconSize) { m_iconSize = iconSize; }

    // Defined in GTK+ (gtk/gtkiconfactory.c).
    enum IconSizeHbd {
        Menu = 16,
        SmallToolbar = 18,
        Button = 20,
        LargeToolbar = 24,
        DragAndDrop = 32,
        Dialog = 48
    };

private:
    HbdIconSize gtkIconSizeForPixelSize(unsigned) const;

    CString m_iconName;
    unsigned m_iconSize { 0 };
};

class RenderThemeButtonGadget final : public RenderThemeGadget {
public:
    RenderThemeButtonGadget(const Info&, RenderThemeGadget* parent, const Vector<RenderThemeGadget::Info> siblings, unsigned position);

    IntSize minimumSize() const override;
};

} // namespace WebCore
