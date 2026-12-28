/*
 * hbd-x11-x11: a dependency-light HBD X11 subset on top of Xlib.
 *
 * This header is a source-compatible subset for the HBD (WebKit) port.
 * It intentionally avoids HBD X11, GLib, Cairo and okuikit types so that
 * HBD's UI process can be compiled against X11 only.
 */
#ifndef _HBD_X11_H
#define _HBD_X11_H

#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned char UBYTE;
typedef signed char SBYTE;
typedef unsigned short WORD;
typedef unsigned short UWORD;
typedef int INT;
typedef unsigned int UINT;
typedef unsigned short WORD;
typedef uintptr_t DWORD;
typedef unsigned long ULONG;
typedef intptr_t LINT;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef uintptr_t LRESULT;

typedef uint8_t gal_uint8;
typedef uint16_t gal_uint16;
typedef uint32_t gal_uint32;
typedef int32_t gal_sint32;
typedef uint32_t gal_pixel;

typedef struct _GAL_Color {
    uint8_t r, g, b, a;
} GAL_Color;

typedef gal_pixel GAL_Pixel;
typedef struct _RGB {
    uint8_t r, g, b;
} RGB;

#define GAL_RGBA(r, g, b, a) \
    ((gal_pixel)((((uint32_t)(uint8_t)(a)) << 24) | (((uint32_t)(uint8_t)(r)) << 16) | \
                 (((uint32_t)(uint8_t)(g)) << 8) | ((uint32_t)(uint8_t)(b))))
#define GAL_RGB(r, g, b) GAL_RGBA(r, g, b, 0xff)

#define COLOR_black       GAL_RGB(0, 0, 0)
#define COLOR_white       GAL_RGB(255, 255, 255)
#define COLOR_lightwhite  GAL_RGB(255, 255, 255)
#define COLOR_red         GAL_RGB(255, 0, 0)
#define COLOR_green       GAL_RGB(0, 255, 0)
#define COLOR_blue        GAL_RGB(0, 0, 255)
#define COLOR_lightgray   GAL_RGB(211, 211, 211)
#define COLOR_darkgray    GAL_RGB(169, 169, 169)
#define PIXEL_black       COLOR_black
#define PIXEL_white       COLOR_white
#define PIXEL_lightwhite  COLOR_lightwhite
#define PIXEL_red         COLOR_red
#define PIXEL_green       COLOR_green
#define PIXEL_blue        COLOR_blue

/* ---- basic geometry ---------------------------------------------------- */
typedef struct _POINT {
    int x;
    int y;
} POINT;

typedef struct _SIZE {
    int cx;
    int cy;
} SIZE;

typedef struct _RECT {
    int left;
    int top;
    int right;
    int bottom;
} RECT;

#define RECTW(r)   ((r).right - (r).left)
#define RECTH(r)   ((r).bottom - (r).top)
#define RECTWP(p)  RECTW(*(p))
#define RECTHP(p)  RECTH(*(p))

#define MAKELONG(lo, hi) ((LPARAM)(((uint32_t)(uint16_t)(lo)) | ((uint32_t)(uint16_t)(hi) << 16)))
#define LOWORD(v)        ((uint16_t)((uintptr_t)(v) & 0xffffu))
#define HIWORD(v)        ((uint16_t)(((uintptr_t)(v) >> 16) & 0xffffu))
#define LOSWORD(v)       ((int)(int16_t)((uintptr_t)(v) & 0xffffu))
#define HISWORD(v)       ((int)(int16_t)(((uintptr_t)(v) >> 16) & 0xffffu))
#define FIRSTBYTE(v)     ((char)((uintptr_t)(v) & 0xffu))
#define SECONDBYTE(v)    ((char)(((uintptr_t)(v) >> 8) & 0xffu))
#define THIRDBYTE(v)     ((char)(((uintptr_t)(v) >> 16) & 0xffu))
#define FOURTHBYTE(v)    ((char)(((uintptr_t)(v) >> 24) & 0xffu))

/* ---- opaque handles ---------------------------------------------------- */
typedef uintptr_t HWND;
typedef struct MgDC *HDC;
typedef struct MgCursor *HCURSOR;
typedef struct MgMenu *HMENU;
typedef void *HICON;
typedef void *HFONT;
typedef void *HBITMAP;
typedef void *HSURF;
typedef void *HPEN;
typedef void *HBRUSH;

#define HWND_NULL    ((HWND)0)
#define HWND_DESKTOP ((HWND)1)
#define HWND_INVALID ((HWND)~(uintptr_t)0)
#define HDC_SCREEN   ((HDC)0)
#define HDC_INVALID  ((HDC)0)

/* ---- HBD X11 configuration / screen constants -------------------------- */
#define MAX_PATH         1024
#define ETCFILENAME      "HBD X11.cfg"
#define ETC_OK           0
#define ETC_ERR          (-1)
#define GDCAP_DPI_DEFAULT 96
#define GDCAP_DPI_MINIMAL 72
#define GDCAP_HPIXEL       0
#define GDCAP_VPIXEL       1
#define MSG_SELECTION_ID_START 1050
#define MSG_USER           0x0400
#define EN_ENTER           0x0100
#define MB_OK              0
#define CTRL_EDIT          "EDIT"
#define CTRL_BUTTON        "BUTTON"
#define CTRL_STATIC        "STATIC"

extern char ETCFILEPATH[MAX_PATH + 1];

/* ---- messages ---------------------------------------------------------- */
enum {
    MSG_NULL = 0,
    MSG_CREATE,
    MSG_DESTROY,
    MSG_PAINT,
    MSG_CLOSE,
    MSG_ERASEBKGND,
    MSG_KEYDOWN,
    MSG_KEYUP,
    MSG_CHAR,
    MSG_SYSKEYDOWN,
    MSG_SYSKEYUP,
    MSG_SYSCHAR,
    MSG_MOUSEMOVE,
    MSG_LBUTTONDOWN,
    MSG_LBUTTONUP,
    MSG_LBUTTONDBLCLK,
    MSG_MBUTTONDOWN,
    MSG_MBUTTONUP,
    MSG_MBUTTONDBLCLK,
    MSG_RBUTTONDOWN,
    MSG_RBUTTONUP,
    MSG_RBUTTONDBLCLK,
    MSG_HSCROLL,
    MSG_VSCROLL,
    MSG_TIMER,
    MSG_SETFOCUS,
    MSG_KILLFOCUS,
    MSG_SETCURSOR,
    MSG_SHOWWINDOW,
    MSG_SIZECHANGING,
    MSG_COMMAND,
    MSG_QUIT = 0xff00
};

typedef struct _MSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
    WPARAM systemInfo;
} MSG, *PMSG;

/* HBD X11 key status bits (include/hbd-x11/common.h). */
#define KS_RIGHTSHIFT     0x00000001
#define KS_LEFTSHIFT      0x00000002
#define KS_SHIFT          (KS_LEFTSHIFT | KS_RIGHTSHIFT)
#define KS_RIGHTALT       0x00000004
#define KS_LEFTALT        0x00000008
#define KS_ALT            (KS_LEFTALT | KS_RIGHTALT)
#define KS_RIGHTCTRL      0x00000010
#define KS_LEFTCTRL       0x00000020
#define KS_CTRL           (KS_LEFTCTRL | KS_RIGHTCTRL)
#define KS_SCROLLLOCK     0x00000040
#define KS_NUMLOCK        0x00000080
#define KS_CAPSLOCK       0x00000100
#define KS_IMEPOST        0x00000200
#define KS_CAPTURED       0x00000400
#define KS_REPEATED       0x00000800
#define KS_RIGHTMETA      0x00001000
#define KS_LEFTMETA       0x00002000
#define KS_META           (KS_LEFTMETA | KS_RIGHTMETA)
#define KS_LEFTBUTTON     0x00010000
#define KS_RIGHTBUTTON    0x00020000
#define KS_MIDDLEBUTTON   0x00040000
#define MASK_KS_BUTTONS   0x000F0000
#define MASK_KS_SHIFTKEYS 0x0000FFFF

/* ---- scan codes --------------------------------------------------------
 * Values are private to this compatibility layer; HBD only compares them
 * against the constants below.  Starting at 0x100 keeps them clear of KS_*
 * modifier bits because HBD tests (wParam & KS_SHIFT).
 */
enum {
    SCANCODE_VOIDSYMBOL = 0x0100,
    SCANCODE_ESCAPE, SCANCODE_1, SCANCODE_2, SCANCODE_3, SCANCODE_4,
    SCANCODE_5, SCANCODE_6, SCANCODE_7, SCANCODE_8, SCANCODE_9,
    SCANCODE_0, SCANCODE_MINUS, SCANCODE_EQUAL, SCANCODE_BACKSPACE,
    SCANCODE_TAB, SCANCODE_Q, SCANCODE_W, SCANCODE_E, SCANCODE_R,
    SCANCODE_T, SCANCODE_Y, SCANCODE_U, SCANCODE_I, SCANCODE_O,
    SCANCODE_P, SCANCODE_BRACKET_LEFT, SCANCODE_BRACKET_RIGHT,
    SCANCODE_ENTER, SCANCODE_CONTROL, SCANCODE_A, SCANCODE_S,
    SCANCODE_D, SCANCODE_F, SCANCODE_G, SCANCODE_H, SCANCODE_J,
    SCANCODE_K, SCANCODE_L, SCANCODE_SEMICOLON, SCANCODE_APOSTROPHE,
    SCANCODE_QUOTELEFT, SCANCODE_LEFTSHIFT, SCANCODE_BACKSLASH,
    SCANCODE_Z, SCANCODE_X, SCANCODE_C, SCANCODE_V, SCANCODE_B,
    SCANCODE_N, SCANCODE_M, SCANCODE_COMMA, SCANCODE_PERIOD,
    SCANCODE_SLASH, SCANCODE_RIGHTSHIFT, SCANCODE_KEYPADMULTIPLY,
    SCANCODE_LEFTALT, SCANCODE_SPACE, SCANCODE_CAPSLOCK,
    SCANCODE_F1, SCANCODE_F2, SCANCODE_F3, SCANCODE_F4, SCANCODE_F5,
    SCANCODE_F6, SCANCODE_F7, SCANCODE_F8, SCANCODE_F9, SCANCODE_F10,
    SCANCODE_NUMLOCK, SCANCODE_SCROLLLOCK,
    SCANCODE_KEYPAD7, SCANCODE_KEYPAD8, SCANCODE_KEYPAD9,
    SCANCODE_KEYPADMINUS, SCANCODE_KEYPAD4, SCANCODE_KEYPAD5,
    SCANCODE_KEYPAD6, SCANCODE_KEYPADPLUS, SCANCODE_KEYPAD1,
    SCANCODE_KEYPAD2, SCANCODE_KEYPAD3, SCANCODE_KEYPAD0,
    SCANCODE_KEYPADPERIOD, SCANCODE_F11, SCANCODE_F12,
    SCANCODE_KEYPADENTER, SCANCODE_RIGHTCONTROL, SCANCODE_KEYPADDIVIDE,
    SCANCODE_PRINTSCREEN, SCANCODE_RIGHTALT, SCANCODE_HOME,
    SCANCODE_UP, SCANCODE_PAGEUP, SCANCODE_LEFT, SCANCODE_RIGHT,
    SCANCODE_END, SCANCODE_DOWN, SCANCODE_PAGEDOWN, SCANCODE_INSERT,
    SCANCODE_DELETE, SCANCODE_LEFTWIN, SCANCODE_RIGHTWIN,
    SCANCODE_MENU, SCANCODE_PAUSE, SCANCODE_F13, SCANCODE_F14,
    SCANCODE_F15, SCANCODE_F16, SCANCODE_F17, SCANCODE_F18,
    SCANCODE_F19, SCANCODE_F20, SCANCODE_F21, SCANCODE_F22,
    SCANCODE_F23, SCANCODE_F24, SCANCODE_HELP, SCANCODE_CLEAR,
    SCANCODE_EXECUTE, SCANCODE_SELECT, SCANCODE_PRINT,
    SCANCODE_REFRESH, SCANCODE_FAVORITES, SCANCODE_FORWARD,
    SCANCODE_HOMEPAGE, SCANCODE_SEARCH, SCANCODE_STOP, SCANCODE_REWIND,
    SCANCODE_PLAY, SCANCODE_PAUSE2, SCANCODE_MEDIA,
    SCANCODE_PREVIOUSSONG, SCANCODE_NEXTSONG, SCANCODE_MUTE,
    SCANCODE_VOLUMEDOWN, SCANCODE_VOLUMEUP, SCANCODE_POWER,
    SCANCODE_SLEEP, SCANCODE_CANCEL, SCANCODE_DISPLAY_OFF,
    SCANCODE_RECORD, SCANCODE_STOPCD, SCANCODE_SUBTITLE,
    SCANCODE_VIDEO, SCANCODE_RED, SCANCODE_GREEN, SCANCODE_YELLOW,
    SCANCODE_BLUE, SCANCODE_ASCIITILDE, SCANCODE_EXCLAM,
    SCANCODE_AT, SCANCODE_NUMBERSIGN, SCANCODE_DOLLAR,
    SCANCODE_PERCENT, SCANCODE_asciicircum, SCANCODE_ampersand,
    SCANCODE_asterisk, SCANCODE_LEFTPAREN, SCANCODE_PARENRIGHT,
    SCANCODE_UNDERSCORE, SCANCODE_PLUS, SCANCODE_BRACE_LEFT,
    SCANCODE_BRACE_RIGHT, SCANCODE_BAR, SCANCODE_QUOTEDBL,
    SCANCODE_QUOTERIGHT, SCANCODE_LESS, SCANCODE_GREATER,
    SCANCODE_QUESTION, SCANCODE_KPLEFTPAREN, SCANCODE_REMOVE,
    SCANCODE_Hangul, SCANCODE_HANGUL_HANJA, SCANCODE_Kana_Lock,
    SCANCODE_Kana_Shift, SCANCODE_KANJI
};
#define SCANCODE_LEFTCONTROL SCANCODE_CONTROL

/* ---- control style / scroll / menu constants -------------------------- */
#define WS_NONE            0x00000000u
#define WS_VISIBLE         0x80000000u
#define WS_CHILD           0x40000000u
#define WS_CAPTION         0x00c00000u
#define WS_BORDER          0x00800000u
#define WS_HSCROLL         0x00100000u
#define WS_VSCROLL         0x00200000u

#define WS_EX_NONE           0x00000000u
#define WS_EX_CLIPCHILDREN   0x02000000u
#define WS_EX_USEPRIVATECDC  0x00000040u

#define SW_HIDE 0
#define SW_SHOW 5
#define SW_SHOWNORMAL 1

#define SB_LINEUP    0
#define SB_LINEDOWN  1
#define SB_PAGEUP    2
#define SB_PAGEDOWN  3
#define SB_LINELEFT  4
#define SB_LINERIGHT 5
#define SB_PAGELEFT  6
#define SB_PAGERIGHT 7

#define TPM_LEFTALIGN  0x0000
#define TPM_CENTERALIGN 0x0004
#define TPM_RIGHTALIGN 0x0008
#define TPM_LEFTBUTTON 0x0000
#define TPM_RIGHTBUTTON 0x0002

/* Windows-compatible virtual key codes used by HBD keyboard mapping. */
#define VK_LBUTTON                0x01
#define VK_RBUTTON                0x02
#define VK_CANCEL                 0x03
#define VK_MBUTTON                0x04
#define VK_BACK                   0x08
#define VK_TAB                    0x09
#define VK_CLEAR                  0x0C
#define VK_RETURN                 0x0D
#define VK_SHIFT                  0x10
#define VK_CONTROL                0x11
#define VK_MENU                   0x12
#define VK_PAUSE                  0x13
#define VK_CAPITAL                0x14
#define VK_KANA                   0x15
#define VK_HANGUL                 0x15
#define VK_JUNJA                  0x17
#define VK_FINAL                  0x18
#define VK_HANJA                  0x19
#define VK_KANJI                  0x19
#define VK_ESCAPE                 0x1B
#define VK_CONVERT                0x1C
#define VK_NONCONVERT             0x1D
#define VK_ACCEPT                 0x1E
#define VK_MODECHANGE             0x1F
#define VK_SPACE                  0x20
#define VK_PRIOR                  0x21
#define VK_NEXT                   0x22
#define VK_END                    0x23
#define VK_HOME                   0x24
#define VK_LEFT                   0x25
#define VK_UP                     0x26
#define VK_RIGHT                  0x27
#define VK_DOWN                   0x28
#define VK_SELECT                 0x29
#define VK_PRINT                  0x2A
#define VK_EXECUTE                0x2B
#define VK_SNAPSHOT               0x2C
#define VK_INSERT                 0x2D
#define VK_DELETE                 0x2E
#define VK_HELP                   0x2F
#define VK_0                      0x30
#define VK_1                      0x31
#define VK_2                      0x32
#define VK_3                      0x33
#define VK_4                      0x34
#define VK_5                      0x35
#define VK_6                      0x36
#define VK_7                      0x37
#define VK_8                      0x38
#define VK_9                      0x39
#define VK_A                      0x41
#define VK_B                      0x42
#define VK_C                      0x43
#define VK_D                      0x44
#define VK_E                      0x45
#define VK_F                      0x46
#define VK_G                      0x47
#define VK_H                      0x48
#define VK_I                      0x49
#define VK_J                      0x4A
#define VK_K                      0x4B
#define VK_L                      0x4C
#define VK_M                      0x4D
#define VK_N                      0x4E
#define VK_O                      0x4F
#define VK_P                      0x50
#define VK_Q                      0x51
#define VK_R                      0x52
#define VK_S                      0x53
#define VK_T                      0x54
#define VK_U                      0x55
#define VK_V                      0x56
#define VK_W                      0x57
#define VK_X                      0x58
#define VK_Y                      0x59
#define VK_Z                      0x5A
#define VK_LWIN                   0x5B
#define VK_RWIN                   0x5C
#define VK_APPS                   0x5D
#define VK_SLEEP                  0x5F
#define VK_NUMPAD0                0x60
#define VK_NUMPAD1                0x61
#define VK_NUMPAD2                0x62
#define VK_NUMPAD3                0x63
#define VK_NUMPAD4                0x64
#define VK_NUMPAD5                0x65
#define VK_NUMPAD6                0x66
#define VK_NUMPAD7                0x67
#define VK_NUMPAD8                0x68
#define VK_NUMPAD9                0x69
#define VK_MULTIPLY               0x6A
#define VK_ADD                    0x6B
#define VK_SEPARATOR              0x6C
#define VK_SUBTRACT               0x6D
#define VK_DECIMAL                0x6E
#define VK_DIVIDE                 0x6F
#define VK_F1                     0x70
#define VK_F2                     0x71
#define VK_F3                     0x72
#define VK_F4                     0x73
#define VK_F5                     0x74
#define VK_F6                     0x75
#define VK_F7                     0x76
#define VK_F8                     0x77
#define VK_F9                     0x78
#define VK_F10                    0x79
#define VK_F11                    0x7A
#define VK_F12                    0x7B
#define VK_F13                    0x7C
#define VK_F14                    0x7D
#define VK_F15                    0x7E
#define VK_F16                    0x7F
#define VK_F17                    0x80
#define VK_F18                    0x81
#define VK_F19                    0x82
#define VK_F20                    0x83
#define VK_F21                    0x84
#define VK_F22                    0x85
#define VK_F23                    0x86
#define VK_F24                    0x87
#define VK_NUMLOCK                0x90
#define VK_SCROLL                 0x91
#define VK_LSHIFT                 0xA0
#define VK_RSHIFT                 0xA1
#define VK_LCONTROL               0xA2
#define VK_RCONTROL               0xA3
#define VK_LMENU                  0xA4
#define VK_RMENU                  0xA5
#define VK_BROWSER_BACK           0xA6
#define VK_BROWSER_FORWARD        0xA7
#define VK_BROWSER_REFRESH        0xA8
#define VK_BROWSER_STOP           0xA9
#define VK_BROWSER_SEARCH         0xAA
#define VK_BROWSER_FAVORITES      0xAB
#define VK_BROWSER_HOME           0xAC
#define VK_VOLUME_MUTE            0xAD
#define VK_VOLUME_DOWN            0xAE
#define VK_VOLUME_UP              0xAF
#define VK_MEDIA_NEXT_TRACK       0xB0
#define VK_MEDIA_PREV_TRACK       0xB1
#define VK_MEDIA_STOP             0xB2
#define VK_MEDIA_PLAY_PAUSE       0xB3
#define VK_LAUNCH_MAIL            0xB4
#define VK_LAUNCH_MEDIA_SELECT    0xB5
#define VK_MEDIA_LAUNCH_MEDIA_SELECT VK_LAUNCH_MEDIA_SELECT
#define VK_LAUNCH_APP1            0xB6
#define VK_LAUNCH_APP2            0xB7
#define VK_OEM_1                  0xBA
#define VK_OEM_PLUS               0xBB
#define VK_OEM_COMMA              0xBC
#define VK_OEM_MINUS              0xBD
#define VK_OEM_PERIOD             0xBE
#define VK_OEM_2                  0xBF
#define VK_OEM_3                  0xC0
#define VK_OEM_4                  0xDB
#define VK_OEM_5                  0xDC
#define VK_OEM_6                  0xDD
#define VK_OEM_7                  0xDE
#define VK_OEM_8                  0xDF
#define VK_OEM_102                0xE2
#define VK_ICO_HELP               0xE3
#define VK_ICO_00                 0xE4
#define VK_PROCESSKEY             0xE5
#define VK_ICO_CLEAR              0xE6
#define VK_PACKET                 0xE7
#define VK_ATTN                   0xF6
#define VK_CRSEL                  0xF7
#define VK_EXSEL                  0xF8
#define VK_EREOF                  0xF9
#define VK_PLAY                   0xFA
#define VK_ZOOM                   0xFB
#define VK_NONAME                 0xFC
#define VK_PA1                    0xFD
#define VK_OEM_CLEAR              0xFE

#define MFT_STRING     0x0000
#define MFT_SEPARATOR  0x0800
#define MIIM_STATE     0x00000001
#define MIIM_ID        0x00000002
#define MIIM_TYPE      0x00000010
#define MIIM_DATA      0x00000020
#define MFS_GRAYED     0x00000003
#define MFS_CHECKED    0x00000008
#define MFS_UNCHECKED  0x00000000

typedef enum {
    IDC_ARROW = 0, IDC_IBEAM, IDC_WAIT, IDC_CROSS, IDC_HAND_POINT,
    IDC_HAND_SELECT, IDC_HELP, IDC_MOVE, IDC_NODROP, IDC_PENCIL,
    IDC_ROW, IDC_COLOMN, IDC_SIZENESW, IDC_SIZENS, IDC_SIZENWSE,
    IDC_SIZEWE, IDC_BUSY, IDC_NONE
} MGCURSOR;

/* ---- window classes / creation ---------------------------------------- */
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);

typedef struct _WNDCLASS {
    const char *spClassName;
    DWORD dwStyle;
    DWORD dwExStyle;
    union {
        gal_pixel iBkColor;
        DWORD dwBkColor;
    };
    HCURSOR hCursor;
    WNDPROC WinProc;
    int iIcon;
} WNDCLASS, *PWNDCLASS;

typedef struct _MAINWINCREATE {
    DWORD dwStyle;
    DWORD dwExStyle;
    const char *spCaption;
    HMENU hMenu;
    HCURSOR hCursor;
    HICON hIcon;
    WNDPROC MainWindowProc;
    int lx, ty, rx, by;
    gal_pixel iBkColor;
    DWORD dwAddData;
    HWND hHosting;
    int iBkColorEx;
} MAINWINCREATE, *PMAINWINCREATE;

typedef struct _MENUITEMINFO {
    UINT mask;
    UINT type;
    UINT state;
    UINT id;
    DWORD typedata;
    DWORD cch;
    DWORD hSubMenu;
    DWORD dwItemData;
    DWORD dwTypeData;
    UINT fType;
    UINT fState;
    UINT wID;
} MENUITEMINFO, *PMENUITEMINFO;

/* ---- MYBITMAP (32bpp ARGB) -------------------------------------------- */
#define MYBMP_TYPE_RGB     0x00000001u
#define MYBMP_TYPE_BGR     0x00000002u
#define MYBMP_TYPE_RGBA    0x00000004u
#define MYBMP_TYPE_MASK    0x0000000fu
#define MYBMP_FLOW_UP      0x00000000u
#define MYBMP_FLOW_DOWN    0x00000010u

typedef struct _MYBITMAP {
    DWORD flags;
    int frames;
    int depth;
    int transparent;
    RGB *palette;
    int w;
    int h;
    int pitch;
    unsigned char *bits;
    size_t size;
} MYBITMAP, *PMYBITMAP;

/* ---- API: window / message loop --------------------------------------- */
BOOL RegisterWindowClass(PWNDCLASS pWndClass);
BOOL UnregisterWindowClass(const char *spClassName);

HWND CreateMainWindow(PMAINWINCREATE pCreateInfo);
HWND CreateWindowEx(const char *spClassName, const char *spCaption,
                    DWORD dwStyle, DWORD dwExStyle, LINT id,
                    int x, int y, int w, int h, HWND hParent, DWORD dwAddData);
HWND CreateWindow(const char *spClassName, const char *spCaption,
                  DWORD dwStyle, LINT id,
                  int x, int y, int w, int h, HWND hParent, DWORD dwAddData);
BOOL DestroyWindow(HWND hWnd);
BOOL DestroyMainWindow(HWND hWnd);
void MainWindowThreadCleanup(HWND hWnd);

LRESULT DefaultMainWinProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
LRESULT DefaultControlProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
LRESULT DefaultWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
LRESULT SendMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
BOOL PostMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
BOOL GetMessage(PMSG pMsg, HWND hWnd);
BOOL PeekMessage(PMSG pMsg, HWND hWnd, BOOL bRemove);
BOOL TranslateMessage(const MSG *pMsg);
LRESULT DispatchMessage(const MSG *pMsg);
BOOL WaitMessage(void);
void PostQuitMessage(int quitCode);

BOOL ShowWindow(HWND hWnd, int iCmdShow);
BOOL UpdateWindow(HWND hWnd, BOOL bUpdate);
BOOL InvalidateRect(HWND hWnd, const RECT *rc, BOOL bEraseBkgnd);
BOOL GetUpdateRect(HWND hWnd, RECT *rc);
BOOL MoveWindow(HWND hWnd, int x, int y, int w, int h, BOOL bRepaint);
BOOL IsWindowVisible(HWND hWnd);
BOOL IsRectEmpty(const RECT *rc);

BOOL GetClientRect(HWND hWnd, RECT *rc);
BOOL GetWindowRect(HWND hWnd, RECT *rc);
RECT GetScreenRect(void);
void ClientToScreen(HWND hWnd, int *x, int *y);
void ScreenToClient(HWND hWnd, int *x, int *y);

DWORD SetWindowAdditionalData(HWND hWnd, DWORD data);
DWORD GetWindowAdditionalData(HWND hWnd);
DWORD SetWindowAdditionalData2(HWND hWnd, DWORD data);
DWORD GetWindowAdditionalData2(HWND hWnd);
DWORD GetWindowStyle(HWND hWnd);
DWORD GetWindowExStyle(HWND hWnd);
void IncludeWindowStyle(HWND hWnd, DWORD style);
void ExcludeWindowStyle(HWND hWnd, DWORD style);
void IncludeWindowExStyle(HWND hWnd, DWORD style);
void ExcludeWindowExStyle(HWND hWnd, DWORD style);

HWND GetActiveWindow(void);
HWND SetActiveWindow(HWND hWnd);
HWND GetFocus(void);
HWND SetFocus(HWND hWnd);
HWND GetFocusChild(HWND hParent);
HWND GetCapture(void);
HWND SetCapture(HWND hWnd);
void ReleaseCapture(void);

BOOL SetTimer(HWND hWnd, LINT id, unsigned int ms);
BOOL KillTimer(HWND hWnd, LINT id);
DWORD GetTickCount(void);
DWORD GetShiftKeyStatus(void);
BOOL IsKeyInDownState(int key);

/* ---- API: cursors ------------------------------------------------------ */
HCURSOR GetSystemCursor(int csrid);
HCURSOR LoadCursorFromPNGMem(void *png, size_t size, int hot_x, int hot_y);
HCURSOR SetCursor(HCURSOR hCursor);
BOOL DestroyCursor(HCURSOR hCursor);

/* ---- API: GDI ---------------------------------------------------------- */
HDC BeginPaint(HWND hWnd);
void EndPaint(HWND hWnd, HDC hdc);
/* Return the window's ARGB32 back buffer (BGRA in memory) so callers can render into it directly. */
uint32_t *HBDX11GetWindowBackBuffer(HWND hWnd, int *width, int *height, int *stride);
/* Tell HBDX11 that a rectangle in the back buffer contains only opaque pixels.
   The hint is consumed by the next blit and is cleared by any other drawing. */
void HBDX11SetWindowBackBufferOpaqueRect(HWND hWnd, int x, int y, int w, int h);
HDC GetDC(HWND hWnd);
void ReleaseDC(HWND hWnd, HDC hdc);
HDC CreateMemDCFromMyBitmap(const MYBITMAP *bmp, const void *palette);
HDC CreateMemDC(int width, int height);
void DeleteMemDC(HDC hdc);
gal_pixel RGBA2Pixel(HDC hdc, UINT r, UINT g, UINT b, UINT a);
gal_pixel SetBrushColor(HDC hdc, gal_pixel color);
gal_pixel GetBrushColor(HDC hdc);
void FillBox(HDC hdc, int x, int y, int w, int h);
void BitBlt(HDC src_dc, int src_x, int src_y, int w, int h,
            HDC dst_dc, int dst_x, int dst_y, int rop);
BOOL GetWindowText(HWND hWnd, char *buf, int len);
BOOL SetWindowText(HWND hWnd, const char *text);
HWND GetParent(HWND hWnd);
void SetNotificationCallback(HWND hWnd, void (*callback)(HWND, LINT, int, DWORD));
int GetGDCapability(HDC hdc, int cap);
BOOL MessageBox(HWND hWnd, const char *text, const char *caption, UINT type);
BOOL MessageBeep(UINT type);
void SetTextColor(HDC hdc, gal_pixel color);
void SetBkColor(HDC hdc, gal_pixel color);
void SetBkMode(HDC hdc, int mode);

/* ---- API: popup menus -------------------------------------------------- */
HMENU CreatePopupMenu(const MENUITEMINFO *mii);
BOOL InsertMenuItem(HMENU hMenu, int pos, BOOL add, const MENUITEMINFO *mii);
UINT TrackPopupMenu(HMENU hMenu, UINT flags, int x, int y, HWND hWnd);
BOOL DestroyMenu(HMENU hMenu);
BOOL DestroyPopupMenu(HMENU hMenu);

/* ---- API: HBD X11.cfg parser ------------------------------------------ */
int GetValueFromEtcFile(const char *etcfile, const char *section,
                        const char *key, char *value, int len);
int GetMgEtcValue(const char *section, const char *key, char *value, int len);
int GetMgEtcIntValue(const char *section, const char *key, int *value);

#ifdef __cplusplus
}
#endif

#endif /* _HBD_X11_H */