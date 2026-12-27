/*
 * Copyright (C) 2026 okuikit contributors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CryptoDigest.h"

#include <cstring>

namespace PAL {

namespace {

inline uint32_t rotl32(uint32_t value, unsigned shift)
{
    return (value << shift) | (value >> (32 - shift));
}

inline uint32_t rotr32(uint32_t value, unsigned shift)
{
    return (value >> shift) | (value << (32 - shift));
}

inline uint64_t rotr64(uint64_t value, unsigned shift)
{
    return (value >> shift) | (value << (64 - shift));
}

inline uint32_t readBE32(const uint8_t* data)
{
    return (uint32_t(data[0]) << 24) | (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | uint32_t(data[3]);
}

inline uint64_t readBE64(const uint8_t* data)
{
    return (uint64_t(readBE32(data)) << 32) | uint64_t(readBE32(data + 4));
}

inline void writeBE32(uint8_t* data, uint32_t value)
{
    data[0] = value >> 24;
    data[1] = value >> 16;
    data[2] = value >> 8;
    data[3] = value;
}

inline void writeBE64(uint8_t* data, uint64_t value)
{
    writeBE32(data, value >> 32);
    writeBE32(data + 4, uint32_t(value));
}

const uint32_t sha256Constants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

const uint64_t sha512Constants[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};

void sha1Transform(uint32_t state[5], const uint8_t block[64])
{
    uint32_t w[80];
    for (unsigned i = 0; i < 16; ++i)
        w[i] = readBE32(block + i * 4);
    for (unsigned i = 16; i < 80; ++i)
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];

    for (unsigned i = 0; i < 80; ++i) {
        uint32_t f;
        uint32_t k;
        if (i < 20) {
            f = (b & c) | ((~b) & d);
            k = 0x5a827999;
        } else if (i < 40) {
            f = b ^ c ^ d;
            k = 0x6ed9eba1;
        } else if (i < 60) {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8f1bbcdc;
        } else {
            f = b ^ c ^ d;
            k = 0xca62c1d6;
        }
        uint32_t temp = rotl32(a, 5) + f + e + k + w[i];
        e = d;
        d = c;
        c = rotl32(b, 30);
        b = a;
        a = temp;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

void sha256Transform(uint32_t state[8], const uint8_t block[64])
{
    uint32_t w[64];
    for (unsigned i = 0; i < 16; ++i)
        w[i] = readBE32(block + i * 4);
    for (unsigned i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    uint32_t f = state[5];
    uint32_t g = state[6];
    uint32_t h = state[7];

    for (unsigned i = 0; i < 64; ++i) {
        uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + s1 + ch + sha256Constants[i] + w[i];
        uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void sha512Transform(uint64_t state[8], const uint8_t block[128])
{
    uint64_t w[80];
    for (unsigned i = 0; i < 16; ++i)
        w[i] = readBE64(block + i * 8);
    for (unsigned i = 16; i < 80; ++i) {
        uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint64_t a = state[0];
    uint64_t b = state[1];
    uint64_t c = state[2];
    uint64_t d = state[3];
    uint64_t e = state[4];
    uint64_t f = state[5];
    uint64_t g = state[6];
    uint64_t h = state[7];

    for (unsigned i = 0; i < 80; ++i) {
        uint64_t s1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
        uint64_t ch = (e & f) ^ ((~e) & g);
        uint64_t temp1 = h + s1 + ch + sha512Constants[i] + w[i];
        uint64_t s0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
        uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint64_t temp2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

} // namespace

struct CryptoDigestContext {
    CryptoDigest::Algorithm algorithm;
    uint8_t buffer[128];
    size_t bufferLength { 0 };
    uint64_t totalBytes { 0 };
    uint32_t state32[8] { };
    uint64_t state64[8] { };
};

CryptoDigest::CryptoDigest()
    : m_context(new CryptoDigestContext)
{
}

CryptoDigest::~CryptoDigest() = default;

std::unique_ptr<CryptoDigest> CryptoDigest::create(CryptoDigest::Algorithm algorithm)
{
    std::unique_ptr<CryptoDigest> digest(new CryptoDigest);
    digest->m_context->algorithm = algorithm;

    switch (algorithm) {
    case Algorithm::SHA_1: {
        static const uint32_t initial[] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
        std::memcpy(digest->m_context->state32, initial, sizeof(initial));
        break;
    }
    case Algorithm::SHA_224: {
        static const uint32_t initial[] = { 0xc1059ed8, 0x367cd507, 0x3070dd17, 0xf70e5939, 0xffc00b31, 0x68581511, 0x64f98fa7, 0xbefa4fa4 };
        std::memcpy(digest->m_context->state32, initial, sizeof(initial));
        break;
    }
    case Algorithm::SHA_256: {
        static const uint32_t initial[] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
        std::memcpy(digest->m_context->state32, initial, sizeof(initial));
        break;
    }
    case Algorithm::SHA_384: {
        static const uint64_t initial[] = {
            0xcbbb9d5dc1059ed8ULL, 0x629a292a367cd507ULL, 0x9159015a3070dd17ULL, 0x152fecd8f70e5939ULL,
            0x67332667ffc00b31ULL, 0x8eb44a8768581511ULL, 0xdb0c2e0d64f98fa7ULL, 0x47b5481dbefa4fa4ULL
        };
        std::memcpy(digest->m_context->state64, initial, sizeof(initial));
        break;
    }
    case Algorithm::SHA_512: {
        static const uint64_t initial[] = {
            0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
            0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
        };
        std::memcpy(digest->m_context->state64, initial, sizeof(initial));
        break;
    }
    }

    return digest;
}

void CryptoDigest::addBytes(const void* input, size_t length)
{
    if (!length)
        return;

    const uint8_t* data = static_cast<const uint8_t*>(input);
    CryptoDigestContext& context = *m_context;
    context.totalBytes += length;

    bool use64 = context.algorithm == Algorithm::SHA_384 || context.algorithm == Algorithm::SHA_512;
    size_t blockSize = use64 ? 128 : 64;

    if (context.bufferLength) {
        size_t space = blockSize - context.bufferLength;
        size_t take = length < space ? length : space;
        std::memcpy(context.buffer + context.bufferLength, data, take);
        context.bufferLength += take;
        data += take;
        length -= take;
        if (context.bufferLength == blockSize) {
            if (use64)
                sha512Transform(context.state64, context.buffer);
            else if (context.algorithm == Algorithm::SHA_1)
                sha1Transform(context.state32, context.buffer);
            else
                sha256Transform(context.state32, context.buffer);
            context.bufferLength = 0;
        }
    }

    while (length >= blockSize) {
        if (use64)
            sha512Transform(context.state64, data);
        else if (context.algorithm == Algorithm::SHA_1)
            sha1Transform(context.state32, data);
        else
            sha256Transform(context.state32, data);
        data += blockSize;
        length -= blockSize;
    }

    if (length) {
        std::memcpy(context.buffer, data, length);
        context.bufferLength = length;
    }
}

Vector<uint8_t> CryptoDigest::computeHash()
{
    CryptoDigestContext& context = *m_context;
    bool use64 = context.algorithm == Algorithm::SHA_384 || context.algorithm == Algorithm::SHA_512;
    size_t blockSize = use64 ? 128 : 64;
    uint64_t totalBytes = context.totalBytes;

    context.buffer[context.bufferLength++] = 0x80;
    if (context.bufferLength > blockSize - (use64 ? 16 : 8)) {
        std::memset(context.buffer + context.bufferLength, 0, blockSize - context.bufferLength);
        if (use64)
            sha512Transform(context.state64, context.buffer);
        else if (context.algorithm == Algorithm::SHA_1)
            sha1Transform(context.state32, context.buffer);
        else
            sha256Transform(context.state32, context.buffer);
        context.bufferLength = 0;
    }
    std::memset(context.buffer + context.bufferLength, 0, blockSize - context.bufferLength);

    if (use64) {
        uint64_t highBits = totalBytes >> 61;
        uint64_t lowBits = totalBytes << 3;
        writeBE64(context.buffer + blockSize - 16, highBits);
        writeBE64(context.buffer + blockSize - 8, lowBits);
        sha512Transform(context.state64, context.buffer);
    } else {
        writeBE64(context.buffer + blockSize - 8, totalBytes << 3);
        if (context.algorithm == Algorithm::SHA_1)
            sha1Transform(context.state32, context.buffer);
        else
            sha256Transform(context.state32, context.buffer);
    }

    Vector<uint8_t> result;
    switch (context.algorithm) {
    case Algorithm::SHA_1:
        result.resize(20);
        for (unsigned i = 0; i < 5; ++i)
            writeBE32(result.data() + i * 4, context.state32[i]);
        break;
    case Algorithm::SHA_224:
        result.resize(28);
        for (unsigned i = 0; i < 7; ++i)
            writeBE32(result.data() + i * 4, context.state32[i]);
        break;
    case Algorithm::SHA_256:
        result.resize(32);
        for (unsigned i = 0; i < 8; ++i)
            writeBE32(result.data() + i * 4, context.state32[i]);
        break;
    case Algorithm::SHA_384:
        result.resize(48);
        for (unsigned i = 0; i < 6; ++i)
            writeBE64(result.data() + i * 8, context.state64[i]);
        break;
    case Algorithm::SHA_512:
        result.resize(64);
        for (unsigned i = 0; i < 8; ++i)
            writeBE64(result.data() + i * 8, context.state64[i]);
        break;
    }
    return result;
}

} // namespace PAL
