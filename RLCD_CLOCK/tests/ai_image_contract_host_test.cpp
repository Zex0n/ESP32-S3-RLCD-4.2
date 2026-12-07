// 验证 AI 图片页 URL 校验、格式识别、PNG 尺寸解析、letterbox 和抖动渲染。
#include "ai_image_contract.h"

#include <assert.h>
#include <string.h>

namespace {
constexpr uint8_t kPngHeader[24] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
    0x00, 0x00, 0x00, 0x0D, 'I',  'H',  'D',  'R',
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00,
};
} // namespace

int main()
{
    using namespace ai_image;

    static_assert(kBitmapBytesPerRow == 50);
    static_assert(kBitmapBytes == 15000);

    // URL 校验
    assert(url_valid("http://example.com/a.jpg"));
    assert(url_valid("https://example.com/a.png"));
    assert(!url_valid(nullptr));
    assert(!url_valid(""));
    assert(!url_valid("ftp://example.com/a.jpg"));
    assert(!url_valid("http://"));
    assert(!url_valid("https:///path"));
    assert(!url_valid("http://example.com/a b.jpg"));
    {
        char long_url[kMaxUrlLen + 16] = {};
        memcpy(long_url, "https://example.com/", 20);
        memset(long_url + 20, 'a', kMaxUrlLen);
        assert(!url_valid(long_url));
    }

    // 魔数识别
    const uint8_t jpeg_magic[] = {0xFF, 0xD8, 0xFF, 0xE0};
    assert(sniff_format(jpeg_magic, sizeof(jpeg_magic)) == Format::kJpeg);
    assert(sniff_format(kPngHeader, sizeof(kPngHeader)) == Format::kPng);
    const uint8_t gif_magic[] = {'G', 'I', 'F', '8'};
    assert(sniff_format(gif_magic, sizeof(gif_magic)) == Format::kUnknown);
    assert(sniff_format(nullptr, 4) == Format::kUnknown);
    assert(sniff_format(jpeg_magic, 1) == Format::kUnknown);

    // PNG IHDR 尺寸
    uint32_t width = 0;
    uint32_t height = 0;
    assert(png_dimensions(kPngHeader, sizeof(kPngHeader), &width, &height));
    assert(width == 0x100 && height == 0x200);
    assert(!png_dimensions(kPngHeader, 23, &width, &height));
    assert(!png_dimensions(jpeg_magic, sizeof(jpeg_magic), &width, &height));
    {
        uint8_t bad_ihdr[24] = {};
        memcpy(bad_ihdr, kPngHeader, sizeof(bad_ihdr));
        bad_ihdr[12] = 'X';
        assert(!png_dimensions(bad_ihdr, sizeof(bad_ihdr), &width, &height));
    }

    // letterbox
    const LetterboxRect wide = letterbox_fit(800, 400, 400, 300);
    assert(wide.x == 0 && wide.y == 50 && wide.w == 400 && wide.h == 200);
    const LetterboxRect tall = letterbox_fit(300, 600, 400, 300);
    assert(tall.x == 125 && tall.y == 0 && tall.w == 150 && tall.h == 300);
    const LetterboxRect exact = letterbox_fit(400, 300, 400, 300);
    assert(exact.x == 0 && exact.y == 0 && exact.w == 400 && exact.h == 300);
    const LetterboxRect invalid = letterbox_fit(0, 10, 400, 300);
    assert(invalid.w == 0 && invalid.h == 0);

    // 渲染：全黑源铺满整屏
    {
        const int sw = 16;
        const int sh = 12;
        uint8_t gray[16 * 12];
        memset(gray, 0, sizeof(gray));
        uint8_t bits[kBitmapBytes];
        memset(bits, 0xAA, sizeof(bits));
        render_1bit(gray, sw, sh, bits, kBitmapWidth, kBitmapHeight);
        for (size_t i = 0; i < kBitmapBytes; ++i) {
            assert(bits[i] == 0xFF);
        }
    }
    // 渲染：全白源没有黑像素
    {
        const int sw = 8;
        const int sh = 8;
        uint8_t gray[8 * 8];
        memset(gray, 0xFF, sizeof(gray));
        uint8_t bits[kBitmapBytes];
        memset(bits, 0xFF, sizeof(bits));
        render_1bit(gray, sw, sh, bits, kBitmapWidth, kBitmapHeight);
        for (size_t i = 0; i < kBitmapBytes; ++i) {
            assert(bits[i] == 0);
        }
    }
    // 渲染：中间灰度产生约 50% 抖动覆盖率，且 letterbox 区域外留白
    {
        const int sw = 8;
        const int sh = 4;
        uint8_t gray[8 * 4];
        memset(gray, 128, sizeof(gray));
        uint8_t bits[kBitmapBytes];
        memset(bits, 0xFF, sizeof(bits));
        render_1bit(gray, sw, sh, bits, kBitmapWidth, kBitmapHeight);
        size_t set_bits = 0;
        for (size_t i = 0; i < kBitmapBytes; ++i) {
            uint8_t b = bits[i];
            while (b) {
                set_bits += b & 1U;
                b >>= 1U;
            }
        }
        // 8x4 源在 400x300 内 letterbox 为 400x200，灰度 128 约一半置位。
        const size_t drawn_area = 400U * 200U;
        assert(set_bits > drawn_area / 4);
        assert(set_bits < drawn_area / 2 + drawn_area / 16);
        // 顶部 letterbox 空白行（y=0 在绘制区外）必须保持全白。
        for (int x = 0; x < 50; ++x) {
            assert(bits[x] == 0);
        }
    }
    return 0;
}
