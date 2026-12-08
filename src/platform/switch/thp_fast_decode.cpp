#include <algorithm>
#include <arm_neon.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

extern "C" int32_t __real_THPVideoDecode(const void* file, void* tileY, void* tileU, void* tileV, void* work);
extern "C" int32_t __real_AuroraTHPVideoDecodeBounded(const void* file, size_t fileSize, void* tileY, size_t sizeY,
                                                      void* tileU, size_t sizeU, void* tileV, size_t sizeV,
                                                      uint32_t width, uint32_t height);

namespace mscharged {
extern std::atomic<bool> g_switchFrameLogging;
}

namespace {

constexpr int32_t kBadSyntax = 3;
constexpr int32_t kBadPrecision = 10;
constexpr int32_t kUnsupportedMarker = 11;
constexpr int32_t kBadComponentCount = 12;
constexpr int32_t kMissingHuffmanTable = 15;
constexpr int32_t kBadSampling = 19;
constexpr int32_t kNoInput = 25;
constexpr int32_t kNoOutput = 27;

constexpr std::array<uint8_t, 64> kNaturalOrder{
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

constexpr std::array<double, 8> kAanScale{
    1.0, 1.387039845, 1.306562965, 1.175875602, 1.0, 0.785694958, 0.541196100, 0.275899379,
};

constexpr float kSqrt2 = 1.414213562f;
constexpr float kC2 = 1.847759065f;
constexpr float kC2MinusC6 = 1.082392200f;
constexpr float kC2PlusC6 = 2.613125930f;
constexpr float kC6 = kC2 - kC2MinusC6;
constexpr float kOutputBias = 128.0f * 8.0f;

struct QuantizationTable {
    float values[64]{};
    bool valid = false;
};

struct HuffmanTable {
    uint8_t counts[17]{};
    uint16_t firstCodes[17]{};
    uint16_t symbolOffsets[17]{};
    uint8_t symbols[256]{};
    uint16_t lut10[1024]{};
    bool valid = false;
};

struct Component {
    uint8_t quantizationTable = 0;
    uint8_t dcTable = 0;
    uint8_t acTable = 0;
    int32_t predictedDc = 0;
};

struct DecodeContext {
    QuantizationTable quantizationTables[3]{};
    HuffmanTable huffmanTables[4]{};
    Component components[3]{};
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t restartInterval = 0;
    size_t scanOffset = 0;
};

inline uint16_t ReadU16BE(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

bool ReadSegment(const uint8_t* data, size_t fileSize, size_t& pos, const uint8_t*& seg, size_t& segSize) noexcept {
    if (fileSize - pos < 2) return false;
    const uint16_t encodedSize = ReadU16BE(data + pos);
    pos += 2;
    if (encodedSize < 2 || fileSize - pos < static_cast<size_t>(encodedSize - 2)) return false;
    seg = data + pos;
    segSize = static_cast<size_t>(encodedSize - 2);
    pos += segSize;
    return true;
}

int32_t ParseQuantizationTables(const uint8_t* data, size_t size, DecodeContext& ctx) noexcept {
    size_t pos = 0;
    while (pos < size) {
        if (size - pos < 65) return kBadSyntax;
        const uint8_t descriptor = data[pos++];
        const uint8_t precision = descriptor >> 4;
        const uint8_t id = descriptor & 15;
        if (precision != 0 || id >= 3) return kBadSyntax;

        float natural[64]{};
        for (size_t i = 0; i < 64; ++i) {
            natural[kNaturalOrder[i]] = static_cast<float>(data[pos++]);
        }
        QuantizationTable& qt = ctx.quantizationTables[id];
        for (size_t r = 0; r < 8; ++r) {
            for (size_t c = 0; c < 8; ++c) {
                const size_t idx = r * 8 + c;
                qt.values[idx] = static_cast<float>(static_cast<double>(natural[idx]) * kAanScale[r] * kAanScale[c]);
            }
        }
        qt.valid = true;
    }
    return 0;
}

int32_t ParseFrameHeader(const uint8_t* data, size_t size, DecodeContext& ctx) noexcept {
    if (size < 6) return kBadSyntax;
    if (data[0] != 8) return kBadPrecision;
    ctx.height = ReadU16BE(data + 1);
    ctx.width = ReadU16BE(data + 3);
    if (data[5] != 3) return kBadComponentCount;
    if (size < 15 || ctx.width == 0 || ctx.height == 0) return kBadSyntax;

    for (size_t i = 0; i < 3; ++i) {
        const uint8_t sampling = data[7 + i * 3];
        if ((i == 0 && sampling != 0x22) || (i != 0 && sampling != 0x11)) return kBadSampling;
        const uint8_t table = data[8 + i * 3];
        if (table >= 3) return kBadSyntax;
        ctx.components[i].quantizationTable = table;
    }
    return 0;
}

int32_t ParseHuffmanTables(const uint8_t* data, size_t size, DecodeContext& ctx) noexcept {
    size_t pos = 0;
    while (pos < size) {
        if (size - pos < 17) return kBadSyntax;
        const uint8_t descriptor = data[pos++];
        const uint8_t tableClass = descriptor >> 4;
        const uint8_t id = descriptor & 15;
        if (tableClass > 1 || id > 1) return kBadSyntax;

        HuffmanTable table{};
        size_t symbolCount = 0;
        for (size_t len = 1; len <= 16; ++len) {
            table.counts[len] = data[pos++];
            symbolCount += table.counts[len];
        }
        if (symbolCount > 256 || symbolCount > size - pos) return kBadSyntax;
        std::memcpy(table.symbols, data + pos, symbolCount);
        pos += symbolCount;

        uint32_t code = 0;
        uint16_t symOff = 0;
        for (size_t len = 1; len <= 16; ++len) {
            const uint32_t cnt = table.counts[len];
            if (code + cnt > (uint32_t{1} << len)) return kBadSyntax;
            table.firstCodes[len] = static_cast<uint16_t>(code);
            table.symbolOffsets[len] = symOff;
            if (len <= 10) {
                const uint32_t shift = 10u - len;
                const uint32_t span = 1u << shift;
                for (uint32_t i = 0; i < cnt; ++i) {
                    const uint16_t entry = static_cast<uint16_t>((len << 8) | table.symbols[symOff + i]);
                    const uint32_t base = (code + i) << shift;
                    for (uint32_t k = 0; k < span; ++k) {
                        table.lut10[base + k] = entry;
                    }
                }
            }
            code = (code + cnt) << 1;
            symOff = static_cast<uint16_t>(symOff + cnt);
        }
        table.valid = true;
        ctx.huffmanTables[id * 2 + tableClass] = table;
    }
    return 0;
}

int32_t ParseScanHeader(const uint8_t* data, size_t size, DecodeContext& ctx) noexcept {
    if (size < 1) return kBadSyntax;
    if (data[0] != 3) return kBadComponentCount;
    if (size < 10) return kBadSyntax;

    for (size_t i = 0; i < 3; ++i) {
        const uint8_t selectors = data[2 + i * 2];
        const uint8_t dcTable = selectors >> 4;
        const uint8_t acTable = selectors & 15;
        if (dcTable > 1 || acTable > 1 || !ctx.huffmanTables[dcTable * 2].valid ||
            !ctx.huffmanTables[acTable * 2 + 1].valid) {
            return kMissingHuffmanTable;
        }
        ctx.components[i].dcTable = dcTable;
        ctx.components[i].acTable = acTable;
        ctx.components[i].predictedDc = 0;
    }
    if (data[7] != 0 || data[8] != 63 || data[9] != 0) return kBadSyntax;
    return 0;
}

int32_t ParseHeaders(const uint8_t* data, size_t fileSize, DecodeContext& ctx) noexcept {
    size_t pos = 0;
    while (true) {
        if (pos >= fileSize || data[pos++] != 0xFF) return kBadSyntax;
        uint8_t marker = 0;
        do {
            if (pos >= fileSize) return kBadSyntax;
            marker = data[pos++];
        } while (marker == 0xFF);

        if (marker == 0xD8) continue;
        if ((marker >= 0xE0 && marker <= 0xEF) || marker == 0xFE) {
            const uint8_t* ignored = nullptr;
            size_t ignoredSz = 0;
            if (!ReadSegment(data, fileSize, pos, ignored, ignoredSz)) return kBadSyntax;
            continue;
        }

        const uint8_t* seg = nullptr;
        size_t segSz = 0;
        switch (marker) {
        case 0xC0:
            if (!ReadSegment(data, fileSize, pos, seg, segSz)) return kBadSyntax;
            if (const int32_t r = ParseFrameHeader(seg, segSz, ctx); r != 0) return r;
            break;
        case 0xC4:
            if (!ReadSegment(data, fileSize, pos, seg, segSz)) return kBadSyntax;
            if (const int32_t r = ParseHuffmanTables(seg, segSz, ctx); r != 0) return r;
            break;
        case 0xDA:
            if (!ReadSegment(data, fileSize, pos, seg, segSz)) return kBadSyntax;
            if (const int32_t r = ParseScanHeader(seg, segSz, ctx); r != 0) return r;
            ctx.scanOffset = pos;
            return 0;
        case 0xDB:
            if (!ReadSegment(data, fileSize, pos, seg, segSz)) return kBadSyntax;
            if (const int32_t r = ParseQuantizationTables(seg, segSz, ctx); r != 0) return r;
            break;
        case 0xDD:
            if (!ReadSegment(data, fileSize, pos, seg, segSz) || segSz != 2) return kBadSyntax;
            ctx.restartInterval = ReadU16BE(seg);
            break;
        default:
            return kUnsupportedMarker;
        }
    }
}

class FastBitReader {
  public:
    FastBitReader(const uint8_t* data, size_t fileSize, size_t byteOffset) noexcept
        : mPtr{data + byteOffset}, mEnd{fileSize == std::numeric_limits<size_t>::max() ? nullptr : (data + fileSize)} {}

    inline bool Ensure(uint32_t needed) noexcept {
        while (mBitsLeft < needed) {
            if (mEnd && mPtr >= mEnd) return false;
            mBitBuf = (mBitBuf << 8) | *mPtr++;
            mBitsLeft += 8;
        }
        return true;
    }

    inline uint32_t Peek(uint32_t count) const noexcept {
        return static_cast<uint32_t>((mBitBuf >> (mBitsLeft - count)) & ((uint64_t{1} << count) - 1u));
    }

    inline void Drop(uint32_t count) noexcept { mBitsLeft -= count; }

    inline bool Read(uint32_t count, uint32_t& out) noexcept {
        if (count == 0) {
            out = 0;
            return true;
        }
        if (!Ensure(count)) return false;
        out = Peek(count);
        Drop(count);
        return true;
    }

    inline void ByteAlign() noexcept { mBitsLeft &= ~7u; }

  private:
    const uint8_t* mPtr;
    const uint8_t* mEnd;
    uint64_t mBitBuf = 0;
    uint32_t mBitsLeft = 0;
};

inline bool DecodeHuffman(FastBitReader& br, const HuffmanTable& tbl, uint8_t& sym) noexcept {
    if (br.Ensure(10)) {
        const uint16_t entry = tbl.lut10[br.Peek(10)];
        if (entry != 0) {
            br.Drop(entry >> 8);
            sym = static_cast<uint8_t>(entry & 0xFFu);
            return true;
        }
    }
    uint32_t code = 0;
    for (size_t len = 1; len <= 16; ++len) {
        uint32_t bit = 0;
        if (!br.Read(1, bit)) return false;
        code = (code << 1) | bit;
        const uint32_t fc = tbl.firstCodes[len];
        const uint32_t cnt = tbl.counts[len];
        if (code >= fc && code - fc < cnt) {
            sym = tbl.symbols[tbl.symbolOffsets[len] + code - fc];
            return true;
        }
    }
    return false;
}

inline int32_t ExtendValue(uint32_t value, uint32_t bitCount) noexcept {
    if (bitCount != 0 && value < (uint32_t{1} << (bitCount - 1u))) {
        return static_cast<int32_t>(value) - static_cast<int32_t>(uint32_t{1} << bitCount) + 1;
    }
    return static_cast<int32_t>(value);
}

inline bool DecodeBlock(FastBitReader& br, DecodeContext& ctx, size_t compIdx, int16_t* block) noexcept {
    std::memset(block, 0, 64 * sizeof(int16_t));
    Component& comp = ctx.components[compIdx];
    const HuffmanTable& dcTbl = ctx.huffmanTables[comp.dcTable * 2];
    const HuffmanTable& acTbl = ctx.huffmanTables[comp.acTable * 2 + 1];

    uint8_t bitCount = 0;
    if (!DecodeHuffman(br, dcTbl, bitCount) || bitCount > 16) return false;
    uint32_t encDiff = 0;
    if (!br.Read(bitCount, encDiff)) return false;
    comp.predictedDc += ExtendValue(encDiff, bitCount);
    block[0] = static_cast<int16_t>(comp.predictedDc);

    size_t coeff = 1;
    while (coeff < 64) {
        uint8_t runAndSize = 0;
        if (!DecodeHuffman(br, acTbl, runAndSize)) return false;
        const uint8_t run = runAndSize >> 4;
        bitCount = runAndSize & 15;
        if (bitCount == 0) {
            if (run == 15) {
                coeff += 16;
                continue;
            }
            break;
        }
        coeff += run;
        if (coeff >= 64) return false;
        uint32_t encVal = 0;
        if (!br.Read(bitCount, encVal)) return false;
        block[kNaturalOrder[coeff]] = static_cast<int16_t>(ExtendValue(encVal, bitCount));
        ++coeff;
    }
    return true;
}

inline void Transpose4x4(float32x4_t& r0, float32x4_t& r1, float32x4_t& r2, float32x4_t& r3) noexcept {
    const float32x4x2_t t0 = vtrnq_f32(r0, r1);
    const float32x4x2_t t1 = vtrnq_f32(r2, r3);
    r0 = vcombine_f32(vget_low_f32(t0.val[0]), vget_low_f32(t1.val[0]));
    r1 = vcombine_f32(vget_low_f32(t0.val[1]), vget_low_f32(t1.val[1]));
    r2 = vcombine_f32(vget_high_f32(t0.val[0]), vget_high_f32(t1.val[0]));
    r3 = vcombine_f32(vget_high_f32(t0.val[1]), vget_high_f32(t1.val[1]));
}

inline void Aan1D4(float32x4_t x0, float32x4_t x1, float32x4_t x2, float32x4_t x3,
                   float32x4_t x4, float32x4_t x5, float32x4_t x6, float32x4_t x7,
                   float32x4_t& y0, float32x4_t& y1, float32x4_t& y2, float32x4_t& y3,
                   float32x4_t& y4, float32x4_t& y5, float32x4_t& y6, float32x4_t& y7) noexcept {
    const float32x4_t vSqrt2 = vdupq_n_f32(kSqrt2);
    const float32x4_t vC2 = vdupq_n_f32(kC2);
    const float32x4_t vC2P6 = vdupq_n_f32(kC2PlusC6);
    const float32x4_t vC2M6 = vdupq_n_f32(kC2MinusC6);

    const float32x4_t sum04 = vaddq_f32(x0, x4);
    const float32x4_t dif04 = vsubq_f32(x0, x4);
    const float32x4_t sum26 = vaddq_f32(x2, x6);
    const float32x4_t dif26 = vsubq_f32(x2, x6);
    const float32x4_t rot = vfmaq_f32(vnegq_f32(sum26), dif26, vSqrt2);

    const float32x4_t e0 = vaddq_f32(sum04, sum26);
    const float32x4_t e1 = vaddq_f32(dif04, rot);
    const float32x4_t e2 = vsubq_f32(dif04, rot);
    const float32x4_t e3 = vsubq_f32(sum04, sum26);

    const float32x4_t z10 = vsubq_f32(x5, x3);
    const float32x4_t z11 = vaddq_f32(x1, x7);
    const float32x4_t z12 = vsubq_f32(x1, x7);
    const float32x4_t z13 = vaddq_f32(x5, x3);
    const float32x4_t o7 = vaddq_f32(z11, z13);
    const float32x4_t z5 = vmulq_f32(vaddq_f32(z10, z12), vC2);
    const float32x4_t o6 = vsubq_f32(vfmsq_f32(z5, z10, vC2P6), o7);
    const float32x4_t o5 = vsubq_f32(vmulq_f32(vsubq_f32(z11, z13), vSqrt2), o6);
    const float32x4_t o4 = vsubq_f32(vfmsq_f32(z5, z12, vC2M6), o5);

    y0 = vaddq_f32(e0, o7);
    y1 = vaddq_f32(e1, o6);
    y2 = vaddq_f32(e2, o5);
    y3 = vaddq_f32(e3, o4);
    y4 = vsubq_f32(e3, o4);
    y5 = vsubq_f32(e2, o5);
    y6 = vsubq_f32(e1, o6);
    y7 = vsubq_f32(e0, o7);
}

inline void StoreNeonRow8(uint8_t* dst, float32x4_t lo, float32x4_t hi) noexcept {
    const float32x4_t scale = vdupq_n_f32(0.125f);
    const int32x4_t sLo = vcvtq_s32_f32(vmulq_f32(lo, scale));
    const int32x4_t sHi = vcvtq_s32_f32(vmulq_f32(hi, scale));
    const int16x8_t s16 = vcombine_s16(vqmovn_s32(sLo), vqmovn_s32(sHi));
    const uint8x8_t u8 = vqmovun_s16(s16);
    vst1_u8(dst, u8);
}

inline void InverseDctAndWriteTiled8x8(const int16_t* coeffs, const QuantizationTable& qt, uint8_t* output,
                                       size_t tilesPerRow, uint16_t blockX, uint16_t blockY) noexcept {
    // Load 8x8 int16 coefficients -> 2 halves of 8 float32x4_t (columns 0..3 and 4..7), dequantize
    float32x4_t l0, l1, l2, l3, l4, l5, l6, l7;
    float32x4_t r0, r1, r2, r3, r4, r5, r6, r7;
    auto loadRow = [&](int r, float32x4_t& lo, float32x4_t& hi) {
        const int16x8_t c16 = vld1q_s16(coeffs + r * 8);
        lo = vmulq_f32(vcvtq_f32_s32(vmovl_s16(vget_low_s16(c16))), vld1q_f32(qt.values + r * 8));
        hi = vmulq_f32(vcvtq_f32_s32(vmovl_s16(vget_high_s16(c16))), vld1q_f32(qt.values + r * 8 + 4));
    };
    loadRow(0, l0, r0);
    loadRow(1, l1, r1);
    loadRow(2, l2, r2);
    loadRow(3, l3, r3);
    loadRow(4, l4, r4);
    loadRow(5, l5, r5);
    loadRow(6, l6, r6);
    loadRow(7, l7, r7);

    // Transpose top-left/bottom-left & top-right/bottom-right so l0..l7 hold columns 0..7 for rows 0..3
    // and r0..r7 hold columns 0..7 for rows 4..7
    Transpose4x4(l0, l1, l2, l3);
    Transpose4x4(l4, l5, l6, l7);
    Transpose4x4(r0, r1, r2, r3);
    Transpose4x4(r4, r5, r6, r7);
    // Now l0..l3 = cols 0..3 of rows 0..3; l4..l7 = cols 0..3 of rows 4..7
    //     r0..r3 = cols 4..7 of rows 0..3; r4..r7 = cols 4..7 of rows 4..7
    // 1D row IDCT on rows 0..3 (inputs: l0..l3, r0..r3) and rows 4..7 (inputs: l4..l7, r4..r7)
    float32x4_t tl0, tl1, tl2, tl3, tr0, tr1, tr2, tr3;
    float32x4_t bl0, bl1, bl2, bl3, br0, br1, br2, br3;
    Aan1D4(l0, l1, l2, l3, r0, r1, r2, r3, tl0, tl1, tl2, tl3, tr0, tr1, tr2, tr3);
    Aan1D4(l4, l5, l6, l7, r4, r5, r6, r7, bl0, bl1, bl2, bl3, br0, br1, br2, br3);

    // Transpose back so tl0..tl3, bl0..bl3 are rows 0..7 of cols 0..3; tr0..tr3, br0..br3 are rows 0..7 of cols 4..7
    Transpose4x4(tl0, tl1, tl2, tl3);
    Transpose4x4(tr0, tr1, tr2, tr3);
    Transpose4x4(bl0, bl1, bl2, bl3);
    Transpose4x4(br0, br1, br2, br3);

    // Column IDCT on cols 0..3 (tl0..tl3, bl0..bl3) and cols 4..7 (tr0..tr3, br0..br3), adding kOutputBias to row 0
    const float32x4_t bias = vdupq_n_f32(kOutputBias);
    float32x4_t outL0, outL1, outL2, outL3, outL4, outL5, outL6, outL7;
    float32x4_t outR0, outR1, outR2, outR3, outR4, outR5, outR6, outR7;
    Aan1D4(vaddq_f32(tl0, bias), tl1, tl2, tl3, bl0, bl1, bl2, bl3,
           outL0, outL1, outL2, outL3, outL4, outL5, outL6, outL7);
    Aan1D4(vaddq_f32(tr0, bias), tr1, tr2, tr3, br0, br1, br2, br3,
           outR0, outR1, outR2, outR3, outR4, outR5, outR6, outR7);

    const size_t tileTop = static_cast<size_t>(blockY >> 2) * tilesPerRow + (blockX >> 3);
    const size_t tileBot = tileTop + tilesPerRow;
    uint8_t* dstTop = output + tileTop * 32u;
    uint8_t* dstBot = output + tileBot * 32u;

    StoreNeonRow8(dstTop + 0 * 8, outL0, outR0);
    StoreNeonRow8(dstTop + 1 * 8, outL1, outR1);
    StoreNeonRow8(dstTop + 2 * 8, outL2, outR2);
    StoreNeonRow8(dstTop + 3 * 8, outL3, outR3);
    StoreNeonRow8(dstBot + 0 * 8, outL4, outR4);
    StoreNeonRow8(dstBot + 1 * 8, outL5, outR5);
    StoreNeonRow8(dstBot + 2 * 8, outL6, outR6);
    StoreNeonRow8(dstBot + 3 * 8, outL7, outR7);
}

int32_t FastDecodeVideo(const void* file, size_t fileSize, void* tileY, size_t sizeY, void* tileU, size_t sizeU,
                        void* tileV, size_t sizeV, uint32_t expectedWidth, uint32_t expectedHeight,
                        bool& outUsedFallback) noexcept {
    outUsedFallback = false;
    if (!file) return kNoInput;
    if (!tileY || !tileU || !tileV) return kNoOutput;

    const auto* bytes = static_cast<const uint8_t*>(file);
    DecodeContext ctx{};
    if (const int32_t hdr = ParseHeaders(bytes, fileSize, ctx); hdr != 0) {
        return hdr;
    }

    if (ctx.width == 0 || ctx.height == 0 ||
        (expectedWidth != 0 && (ctx.width != expectedWidth || ctx.height != expectedHeight))) {
        return kBadSyntax;
    }

    // Fast path requires 16x16 MCU alignment so every 8x8 chroma/luma block
    // maps cleanly to two 8x4 GameCube I8 tiles without partial edge clipping.
    if ((ctx.width & 15u) != 0 || (ctx.height & 15u) != 0) {
        outUsedFallback = true;
        return 0;
    }

    const size_t tilesY = (ctx.width / 8u) * (ctx.height / 4u) * 32u;
    const uint16_t chromaW = ctx.width / 2u;
    const uint16_t chromaH = ctx.height / 2u;
    const size_t tilesUV = (chromaW / 8u) * (chromaH / 4u) * 32u;
    if (sizeY < tilesY || sizeU < tilesUV || sizeV < tilesUV) return kNoOutput;

    const QuantizationTable& qtY = ctx.quantizationTables[ctx.components[0].quantizationTable];
    const QuantizationTable& qtU = ctx.quantizationTables[ctx.components[1].quantizationTable];
    const QuantizationTable& qtV = ctx.quantizationTables[ctx.components[2].quantizationTable];
    if (!qtY.valid || !qtU.valid || !qtV.valid) return kBadSyntax;

    FastBitReader br(bytes, fileSize, ctx.scanOffset);
    const uint16_t mcuCols = ctx.width / 16u;
    const uint16_t mcuRows = ctx.height / 16u;
    const size_t lumaTilesPerRow = ctx.width / 8u;
    const size_t chromaTilesPerRow = chromaW / 8u;
    uint32_t restartCount = 0;

    int16_t coeffs[64];
    auto* outY = static_cast<uint8_t*>(tileY);
    auto* outU = static_cast<uint8_t*>(tileU);
    auto* outV = static_cast<uint8_t*>(tileV);

    for (uint16_t my = 0; my < mcuRows; ++my) {
        const uint16_t ly = static_cast<uint16_t>(my * 16u);
        const uint16_t cy = static_cast<uint16_t>(my * 8u);
        for (uint16_t mx = 0; mx < mcuCols; ++mx) {
            const uint16_t lx = static_cast<uint16_t>(mx * 16u);
            const uint16_t cx = static_cast<uint16_t>(mx * 8u);

            if (!DecodeBlock(br, ctx, 0, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtY, outY, lumaTilesPerRow, lx, ly);

            if (!DecodeBlock(br, ctx, 0, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtY, outY, lumaTilesPerRow, static_cast<uint16_t>(lx + 8u), ly);

            if (!DecodeBlock(br, ctx, 0, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtY, outY, lumaTilesPerRow, lx, static_cast<uint16_t>(ly + 8u));

            if (!DecodeBlock(br, ctx, 0, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtY, outY, lumaTilesPerRow, static_cast<uint16_t>(lx + 8u),
                                        static_cast<uint16_t>(ly + 8u));

            if (!DecodeBlock(br, ctx, 1, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtU, outU, chromaTilesPerRow, cx, cy);

            if (!DecodeBlock(br, ctx, 2, coeffs)) return kBadSyntax;
            InverseDctAndWriteTiled8x8(coeffs, qtV, outV, chromaTilesPerRow, cx, cy);

            if (ctx.restartInterval != 0 && ++restartCount == ctx.restartInterval) {
                br.ByteAlign();
                restartCount = 0;
                ctx.components[0].predictedDc = 0;
                ctx.components[1].predictedDc = 0;
                ctx.components[2].predictedDc = 0;
            }
        }
    }
    return 0;
}

void RecordThpPerf(uint64_t us) {
    static uint64_t s_sum = 0, s_max = 0, s_cnt = 0;
    s_sum += us;
    if (us > s_max) s_max = us;
    if (++s_cnt % 60 == 0) {
        std::fprintf(stderr, "[thp-fast-perf] calls=%llu avg=%.2fms max=%.2fms\n",
                     static_cast<unsigned long long>(s_cnt),
                     double(s_sum) / 1000.0 / 60.0, double(s_max) / 1000.0);
        s_sum = 0;
        s_max = 0;
    }
}

}  // namespace

extern "C" int32_t __wrap_THPVideoDecode(const void* file, void* tileY, void* tileU, void* tileV, void* work) {
    const bool frameLogging = mscharged::g_switchFrameLogging.load(std::memory_order_relaxed);
    const auto t0 = frameLogging ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    bool fallback = false;
    constexpr size_t kUnlimited = std::numeric_limits<size_t>::max();
    int32_t rc = FastDecodeVideo(file, kUnlimited, tileY, kUnlimited, tileU, kUnlimited, tileV, kUnlimited, 0, 0, fallback);
    if (fallback) {
        rc = __real_THPVideoDecode(file, tileY, tileU, tileV, work);
    }
    if (frameLogging) {
        RecordThpPerf(static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count()));
    }
    return rc;
}

extern "C" int32_t __wrap_AuroraTHPVideoDecodeBounded(const void* file, size_t fileSize, void* tileY, size_t sizeY,
                                                      void* tileU, size_t sizeU, void* tileV, size_t sizeV,
                                                      uint32_t width, uint32_t height) {
    if (fileSize > std::numeric_limits<size_t>::max() / 8 || width == 0 || height == 0) return kBadSyntax;
    const auto t0 = std::chrono::steady_clock::now();
    bool fallback = false;
    int32_t rc = FastDecodeVideo(file, fileSize, tileY, sizeY, tileU, sizeU, tileV, sizeV, width, height, fallback);
    if (fallback) {
        rc = __real_AuroraTHPVideoDecodeBounded(file, fileSize, tileY, sizeY, tileU, sizeU, tileV, sizeV, width, height);
    }
    RecordThpPerf(static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count()));
    return rc;
}
