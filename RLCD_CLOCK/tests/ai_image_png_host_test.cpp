// 验证纯 PNG 解析逻辑：IHDR、IDAT 收集、调色板、反滤波和灰度转换。
#include "ai_image_png.h"

#include <assert.h>
#include <string.h>

namespace {

using ai_image::png::Header;
using ai_image::png::Palette;

void put_be32(uint8_t *out, uint32_t value)
{
    out[0] = static_cast<uint8_t>(value >> 24);
    out[1] = static_cast<uint8_t>(value >> 16);
    out[2] = static_cast<uint8_t>(value >> 8);
    out[3] = static_cast<uint8_t>(value);
}

void write_signature(uint8_t *out)
{
    const uint8_t sig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    memcpy(out, sig, 8);
}

void write_ihdr(uint8_t *out,
                uint32_t width,
                uint32_t height,
                uint8_t depth,
                uint8_t color_type,
                uint8_t interlace = 0)
{
    put_be32(out, 13);
    memcpy(out + 4, "IHDR", 4);
    put_be32(out + 8, width);
    put_be32(out + 12, height);
    out[16] = depth;
    out[17] = color_type;
    out[18] = 0;
    out[19] = 0;
    out[20] = interlace;
}

Header make_header(uint32_t width, uint32_t height, uint8_t depth, uint8_t color_type)
{
    Header header = {};
    header.width = width;
    header.height = height;
    header.bit_depth = depth;
    header.color_type = color_type;
    header.interlace = 0;
    return header;
}

void test_parse_header()
{
    uint8_t png[8 + 12 + 13] = {};
    write_signature(png);
    write_ihdr(png + 8, 400, 300, 8, 0);
    Header header = {};
    assert(ai_image::png::parse_header(png, sizeof(png), &header));
    assert(header.width == 400 && header.height == 300);
    assert(header.bit_depth == 8 && header.color_type == 0 && header.interlace == 0);

    assert(!ai_image::png::parse_header(png, sizeof(png) - 1, &header));
    png[26] = 1; // compression method must be 0
    assert(!ai_image::png::parse_header(png, sizeof(png), &header));
    png[26] = 0;
    png[27] = 1; // filter method must be 0
    assert(!ai_image::png::parse_header(png, sizeof(png), &header));
    png[27] = 0;
    png[28] = 2; // interlace method out of range
    assert(!ai_image::png::parse_header(png, sizeof(png), &header));
    png[28] = 0;
    write_ihdr(png + 8, 400, 300, 16, 3); // palette cannot be 16-bit
    assert(!ai_image::png::parse_header(png, sizeof(png), &header));
    write_ihdr(png + 8, 0, 300, 8, 0);
    assert(!ai_image::png::parse_header(png, sizeof(png), &header));
}

void test_chunk_walk()
{
    // sig + IHDR + IDAT("abc") + IDAT("de") + IEND
    uint8_t png[8 + 25 + 15 + 14 + 12] = {};
    write_signature(png);
    write_ihdr(png + 8, 2, 2, 8, 0);
    size_t pos = 8 + 25;
    put_be32(png + pos, 3);
    memcpy(png + pos + 4, "IDAT", 4);
    memcpy(png + pos + 8, "abc", 3);
    pos += 12 + 3;
    put_be32(png + pos, 2);
    memcpy(png + pos + 4, "IDAT", 4);
    memcpy(png + pos + 8, "de", 2);
    pos += 12 + 2;
    put_be32(png + pos, 0);
    memcpy(png + pos + 4, "IEND", 4);

    size_t total = 0;
    assert(ai_image::png::collect_idat(png, sizeof(png), nullptr, 0, &total));
    assert(total == 5);
    uint8_t idat[5] = {};
    size_t copied = 0;
    assert(ai_image::png::collect_idat(png, sizeof(png), idat, sizeof(idat), &copied));
    assert(copied == 5 && memcmp(idat, "abcde", 5) == 0);
    uint8_t small[4] = {};
    assert(!ai_image::png::collect_idat(png, sizeof(png), small, sizeof(small), &copied));
    // 没有 IEND 时视为截断。
    assert(!ai_image::png::collect_idat(png, sizeof(png) - 12, nullptr, 0, &total));
}

void test_unfilter()
{
    // 4x5 灰度图，每行使用一种滤波器。
    const Header header = make_header(4, 5, 8, ai_image::png::kColorGrey);
    const uint8_t expected[5][4] = {
        {10, 20, 30, 40},
        {11, 21, 31, 41},
        {12, 22, 32, 42},
        {13, 23, 33, 43},
        {14, 24, 34, 44},
    };
    uint8_t scanlines[5][5] = {
        {0, 10, 20, 30, 40},          // None
        {1, 11, 10, 10, 10},          // Sub
        {2, 1, 1, 1, 1},              // Up
        {3, 7, 6, 6, 6},              // Average
        {4, 1, 1, 1, 1},              // Paeth
    };
    assert(ai_image::png::unfilter(&scanlines[0][0], header));
    for (int y = 0; y < 5; ++y) {
        assert(memcmp(scanlines[y] + 1, expected[y], 4) == 0);
    }
    uint8_t bad[5] = {9, 0, 0, 0, 0};
    const Header one_row = make_header(4, 1, 8, ai_image::png::kColorGrey);
    assert(!ai_image::png::unfilter(bad, one_row));
}

void test_to_grey8()
{
    // 灰度 8-bit：恒等映射。
    {
        const Header header = make_header(2, 1, 8, ai_image::png::kColorGrey);
        const uint8_t scanlines[] = {0, 0, 255};
        uint8_t out[2] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == 0 && out[1] == 255);
    }
    // 灰度 1-bit：MSB first 展开。
    {
        const Header header = make_header(3, 1, 1, ai_image::png::kColorGrey);
        const uint8_t scanlines[] = {0, 0xA0};
        uint8_t out[3] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == 255 && out[1] == 0 && out[2] == 255);
    }
    // 灰度 16-bit：取高字节。
    {
        const Header header = make_header(1, 1, 16, ai_image::png::kColorGrey);
        const uint8_t scanlines[] = {0, 0xAB, 0xCD};
        uint8_t out[1] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == 0xAB);
    }
    // RGB 8-bit：亮度系数。
    {
        const Header header = make_header(2, 1, 8, ai_image::png::kColorRgb);
        const uint8_t scanlines[] = {0, 255, 0, 0, 0, 255, 0};
        uint8_t out[2] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == (255U * 77U) / 256U);
        assert(out[1] == (255U * 150U) / 256U);
    }
    // 调色板 + tRNS：透明索引合成到白底。
    {
        const Header header = make_header(2, 1, 8, ai_image::png::kColorPalette);
        Palette palette = {};
        palette.rgb[0] = 0;
        palette.rgb[1] = 0;
        palette.rgb[2] = 0;
        palette.rgb[3] = 200;
        palette.rgb[4] = 200;
        palette.rgb[5] = 200;
        palette.count = 2;
        memset(palette.alpha, 0xFF, sizeof(palette.alpha));
        palette.alpha[0] = 0;
        palette.has_alpha = true;
        const uint8_t scanlines[] = {0, 0, 1};
        uint8_t out[2] = {};
        assert(ai_image::png::to_grey8(scanlines, header, &palette, out));
        assert(out[0] == 255);
        assert(out[1] == 200);
        // 索引越界必须失败。
        const uint8_t bad_scanlines[] = {0, 7, 1};
        assert(!ai_image::png::to_grey8(bad_scanlines, header, &palette, out));
    }
    // 灰度+alpha 与 RGBA 的白色合成。
    {
        const Header header = make_header(2, 1, 8, ai_image::png::kColorGreyAlpha);
        const uint8_t scanlines[] = {0, 100, 255, 0, 128};
        uint8_t out[2] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == 100);
        assert(out[1] == static_cast<uint8_t>((255U * 127U + 127U) / 255U));
    }
    {
        const Header header = make_header(1, 1, 8, ai_image::png::kColorRgba);
        const uint8_t scanlines[] = {0, 255, 255, 255, 0};
        uint8_t out[1] = {};
        assert(ai_image::png::to_grey8(scanlines, header, nullptr, out));
        assert(out[0] == 255);
    }
}

void test_sizes()
{
    const Header grey = make_header(400, 300, 8, ai_image::png::kColorGrey);
    assert(ai_image::png::scanline_stride(grey) == 400);
    assert(ai_image::png::inflated_size(grey) == 300 * 401);
    const Header rgba = make_header(100, 10, 8, ai_image::png::kColorRgba);
    assert(ai_image::png::scanline_stride(rgba) == 400);
    const Header packed = make_header(9, 1, 1, ai_image::png::kColorGrey);
    assert(ai_image::png::scanline_stride(packed) == 2);
}

} // namespace

int main()
{
    test_parse_header();
    test_chunk_walk();
    test_unfilter();
    test_to_grey8();
    test_sizes();
    return 0;
}
