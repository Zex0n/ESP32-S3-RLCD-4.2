// 定义 AI 图片页下载、解码和 1-bit 渲染的纯计算规则，宿主测试可直接复用。
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ai_image {

inline constexpr size_t kMaxUrlLen = 256;
inline constexpr size_t kMaxDownloadBytes = 2U * 1024U * 1024U;
inline constexpr int kMaxSourceDimension = 4096;
inline constexpr int kMaxPngDimension = 2048;
// Верхняя граница распакованных scanlines PNG (stride+1 на строку), чтобы
// суммарный транзиент декодера гарантированно помещался в PSRAM.
inline constexpr size_t kMaxPngInflatedBytes = 2560U * 1024U;
inline constexpr int kBitmapWidth = 400;
inline constexpr int kBitmapHeight = 300;
inline constexpr int kBitmapBytesPerRow = (kBitmapWidth + 7) / 8;
inline constexpr size_t kBitmapBytes =
    static_cast<size_t>(kBitmapBytesPerRow) * kBitmapHeight;

enum class Format {
    kUnknown,
    kJpeg,
    kPng,
};

inline constexpr uint8_t kJpegMagic0 = 0xFF;
inline constexpr uint8_t kJpegMagic1 = 0xD8;
inline constexpr uint8_t kPngMagic[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

constexpr Format sniff_format(const uint8_t *data, size_t len)
{
    if (!data || len < 2) {
        return Format::kUnknown;
    }
    if (data[0] == kJpegMagic0 && data[1] == kJpegMagic1) {
        return Format::kJpeg;
    }
    if (len >= sizeof(kPngMagic) && memcmp(data, kPngMagic, sizeof(kPngMagic)) == 0) {
        return Format::kPng;
    }
    return Format::kUnknown;
}

constexpr bool url_valid(const char *url)
{
    if (!url) {
        return false;
    }
    const char *host = nullptr;
    if (strncmp(url, "http://", 7) == 0) {
        host = url + 7;
    } else if (strncmp(url, "https://", 8) == 0) {
        host = url + 8;
    } else {
        return false;
    }
    if (*host == '\0' || *host == '/') {
        return false;
    }
    size_t len = 0;
    for (const char *p = url; *p; ++p) {
        const unsigned char ch = static_cast<unsigned char>(*p);
        if (ch <= 0x20 || ch == 0x7F) {
            return false;
        }
        ++len;
    }
    return len < kMaxUrlLen;
}

constexpr uint32_t read_be32(const uint8_t *data)
{
    return (static_cast<uint32_t>(data[0]) << 24) |
           (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8) |
           static_cast<uint32_t>(data[3]);
}

// PNG IHDR: 8 字节签名 + 4 字节块长度 + "IHDR" + 宽高各 4 字节大端。
constexpr bool png_dimensions(const uint8_t *data,
                              size_t len,
                              uint32_t *width,
                              uint32_t *height)
{
    if (!data || !width || !height || len < 24 ||
        sniff_format(data, len) != Format::kPng) {
        return false;
    }
    if (data[12] != 'I' || data[13] != 'H' || data[14] != 'D' || data[15] != 'R') {
        return false;
    }
    const uint32_t w = read_be32(data + 16);
    const uint32_t h = read_be32(data + 20);
    if (w == 0 || h == 0) {
        return false;
    }
    *width = w;
    *height = h;
    return true;
}

struct LetterboxRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

// 等比缩放源图到目标区域并保持居中，空白部分留白。
constexpr LetterboxRect letterbox_fit(int src_w,
                                      int src_h,
                                      int dst_w,
                                      int dst_h)
{
    LetterboxRect rect = {};
    if (src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        return rect;
    }
    int64_t w = static_cast<int64_t>(dst_w) * src_h;
    int64_t h = static_cast<int64_t>(dst_h) * src_w;
    if (w <= h) {
        rect.w = dst_w;
        rect.h = static_cast<int>((static_cast<int64_t>(dst_w) * src_h) / src_w);
    } else {
        rect.h = dst_h;
        rect.w = static_cast<int>((static_cast<int64_t>(dst_h) * src_w) / src_h);
    }
    if (rect.w <= 0) {
        rect.w = 1;
    }
    if (rect.h <= 0) {
        rect.h = 1;
    }
    rect.x = (dst_w - rect.w) / 2;
    rect.y = (dst_h - rect.h) / 2;
    return rect;
}

inline constexpr uint8_t kBayer4x4[4][4] = {
    {0, 8, 2, 10},
    {12, 4, 14, 6},
    {3, 11, 1, 9},
    {15, 7, 13, 5},
};

inline bool packed_bit_is_set(const uint8_t *bits, uint32_t bit_index)
{
    return bits && (bits[bit_index / 8] & (0x80U >> (bit_index & 7U))) != 0;
}

// 灰度图最近邻缩放到 letterbox 区域，再做 Bayer 4x4 有序抖动；
// 输出为 MSB 优先的 packed 1-bit，置位表示黑像素。
inline void render_1bit(const uint8_t *gray,
                        int src_w,
                        int src_h,
                        uint8_t *out,
                        int dst_w,
                        int dst_h)
{
    if (!gray || !out || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
        return;
    }
    const int out_bytes_per_row = (dst_w + 7) / 8;
    memset(out, 0, static_cast<size_t>(out_bytes_per_row) * dst_h);
    const LetterboxRect rect = letterbox_fit(src_w, src_h, dst_w, dst_h);
    for (int y = 0; y < rect.h; ++y) {
        const int src_y = static_cast<int>((static_cast<int64_t>(y) * src_h) / rect.h);
        const uint8_t *src_row = gray + static_cast<size_t>(src_y) * src_w;
        uint8_t *dst_row = out + static_cast<size_t>(rect.y + y) * out_bytes_per_row;
        for (int x = 0; x < rect.w; ++x) {
            const int src_x = static_cast<int>((static_cast<int64_t>(x) * src_w) / rect.w);
            const uint8_t gray_value = src_row[src_x];
            const uint8_t threshold = static_cast<uint8_t>(
                kBayer4x4[(rect.y + y) & 3][(rect.x + x) & 3] * 16 + 8);
            if (gray_value < threshold) {
                const int dst_x = rect.x + x;
                dst_row[dst_x / 8] =
                    static_cast<uint8_t>(dst_row[dst_x / 8] | (0x80U >> (dst_x & 7)));
            }
        }
    }
}

} // namespace ai_image
