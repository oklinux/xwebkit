#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace WebKit {

inline uint32_t hbdUTF8GetChar(const char* p)
{
    if (!p || !*p)
        return 0;
    const auto* s = reinterpret_cast<const unsigned char*>(p);
    if (s[0] < 0x80)
        return s[0];
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80)
        return ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80)
        return ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80)
        return ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
    return 0xFFFD;
}

inline const char* hbdUTF8NextChar(const char* p)
{
    if (!p || !*p)
        return p;
    unsigned char c = static_cast<unsigned char>(*p);
    if (c < 0x80)
        return p + 1;
    if ((c & 0xE0) == 0xC0)
        return p + 2;
    if ((c & 0xF0) == 0xE0)
        return p + 3;
    if ((c & 0xF8) == 0xF0)
        return p + 4;
    return p + 1;
}

inline int hbdUnicharToUTF8(uint32_t c, char* out)
{
    if (c < 0x80) {
        out[0] = static_cast<char>(c);
        return 1;
    }
    if (c < 0x800) {
        out[0] = static_cast<char>(0xC0 | (c >> 6));
        out[1] = static_cast<char>(0x80 | (c & 0x3F));
        return 2;
    }
    if (c < 0x10000) {
        out[0] = static_cast<char>(0xE0 | (c >> 12));
        out[1] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out[2] = static_cast<char>(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = static_cast<char>(0xF0 | (c >> 18));
    out[1] = static_cast<char>(0x80 | ((c >> 12) & 0x3F));
    out[2] = static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    out[3] = static_cast<char>(0x80 | (c & 0x3F));
    return 4;
}

inline bool hbdIsLetterOrNumber(uint32_t c)
{
    if (c < 0x80)
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    // Treat common Unicode punctuation/space blocks as separators, everything else as letter-like
    if ((c >= 0x2000 && c <= 0x206F) || (c >= 0x3000 && c <= 0x303F) || (c >= 0xFF00 && c <= 0xFF0F))
        return false;
    return true;
}

inline bool hbdIsSpace(uint32_t c)
{
    switch (c) {
    case ' ':
    case '\t':
    case '\n':
    case '\r':
    case '\f':
    case '\v':
    case 0x00A0:
    case 0x1680:
    case 0x2028:
    case 0x2029:
    case 0x202F:
    case 0x205F:
    case 0x3000:
        return true;
    default:
        return c >= 0x2000 && c <= 0x200A;
    }
}

inline uint32_t* hbdUTF8ToUCS4Fast(const char* text, long length, long* outLength)
{
    size_t textLength = length < 0 ? strlen(text) : static_cast<size_t>(length);
    auto* result = static_cast<uint32_t*>(malloc((textLength + 1) * sizeof(uint32_t)));
    if (!result) {
        if (outLength)
            *outLength = 0;
        return nullptr;
    }
    long count = 0;
    const char* end = text + textLength;
    const char* p = text;
    while (p < end) {
        result[count++] = hbdUTF8GetChar(p);
        const char* next = hbdUTF8NextChar(p);
        if (next <= p)
            break;
        p = next;
    }
    if (outLength)
        *outLength = count;
    return result;
}

} // namespace WebKit
