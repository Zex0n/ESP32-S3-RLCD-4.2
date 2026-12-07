// Чистая логика разбора PNG: заголовок, чанки, анфильтрация и перевод в grayscale.
// Inflate выполняется снаружи (ROM miniz на устройстве), здесь только детерминированная часть.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ai_image {
namespace png {

struct Header {
    uint32_t width = 0;
    uint32_t height = 0;
    uint8_t bit_depth = 0;
    uint8_t color_type = 0;
    uint8_t interlace = 0;
};

struct Palette {
    uint8_t rgb[256 * 3] = {};
    uint8_t alpha[256] = {};
    uint32_t count = 0;
    bool has_alpha = false;
};

constexpr uint8_t kColorGrey = 0;
constexpr uint8_t kColorRgb = 2;
constexpr uint8_t kColorPalette = 3;
constexpr uint8_t kColorGreyAlpha = 4;
constexpr uint8_t kColorRgba = 6;

constexpr uint32_t read_be32(const uint8_t *data)
{
    return (static_cast<uint32_t>(data[0]) << 24) |
           (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8) |
           static_cast<uint32_t>(data[3]);
}

constexpr bool chunk_type_is(const uint8_t *type, const char *expected)
{
    return type[0] == expected[0] && type[1] == expected[1] &&
           type[2] == expected[2] && type[3] == expected[3];
}

constexpr int channels(uint8_t color_type)
{
    switch (color_type) {
    case kColorGrey:
    case kColorPalette:
        return 1;
    case kColorRgb:
        return 3;
    case kColorGreyAlpha:
        return 2;
    case kColorRgba:
        return 4;
    default:
        return 0;
    }
}

constexpr bool bit_depth_valid(uint8_t color_type, uint8_t bit_depth)
{
    switch (color_type) {
    case kColorGrey:
        return bit_depth == 1 || bit_depth == 2 || bit_depth == 4 ||
               bit_depth == 8 || bit_depth == 16;
    case kColorPalette:
        return bit_depth == 1 || bit_depth == 2 || bit_depth == 4 || bit_depth == 8;
    case kColorRgb:
    case kColorGreyAlpha:
    case kColorRgba:
        return bit_depth == 8 || bit_depth == 16;
    default:
        return false;
    }
}

// Заголовок: 8 байт сигнатуры + первый чанк обязан быть IHDR.
constexpr bool parse_header(const uint8_t *data, size_t len, Header *out)
{
    if (!data || !out || len < 8 + 12 + 13) {
        return false;
    }
    if (!chunk_type_is(data + 12, "IHDR") || read_be32(data + 8) != 13) {
        return false;
    }
    Header header = {};
    header.width = read_be32(data + 16);
    header.height = read_be32(data + 20);
    header.bit_depth = data[24];
    header.color_type = data[25];
    const uint8_t compression = data[26];
    const uint8_t filter = data[27];
    header.interlace = data[28];
    if (header.width == 0 || header.height == 0 ||
        compression != 0 || filter != 0 || header.interlace > 1 ||
        !bit_depth_valid(header.color_type, header.bit_depth)) {
        return false;
    }
    *out = header;
    return true;
}

constexpr int bits_per_pixel(const Header &header)
{
    return channels(header.color_type) * header.bit_depth;
}

// Байт-ширина фильтра PNG: полный пиксель, минимум 1 байт.
constexpr size_t filter_unit(const Header &header)
{
    const int bits = bits_per_pixel(header);
    return bits < 8 ? 1 : static_cast<size_t>(bits / 8);
}

constexpr size_t stride_for(uint32_t width, int bpp_bits)
{
    return (static_cast<size_t>(width) * bpp_bits + 7) / 8;
}

constexpr size_t scanline_stride(const Header &header)
{
    return stride_for(header.width, bits_per_pixel(header));
}

constexpr size_t inflated_size(const Header &header)
{
    return static_cast<size_t>(header.height) * (scanline_stride(header) + 1);
}

// Собирает данные всех IDAT-чанков подряд; при out == nullptr только считает размер.
// Возвращает false при выходе за границы файла или переполнении out_cap.
inline bool collect_idat(const uint8_t *data,
                         size_t len,
                         uint8_t *out,
                         size_t out_cap,
                         size_t *out_len)
{
    if (!data || !out_len || len < 8) {
        return false;
    }
    size_t pos = 8;
    size_t total = 0;
    bool seen_iend = false;
    while (pos + 12 <= len) {
        const uint32_t chunk_len = read_be32(data + pos);
        if (chunk_len > len || pos + 12 + chunk_len > len) {
            return false;
        }
        const uint8_t *type = data + pos + 4;
        if (chunk_type_is(type, "IDAT")) {
            if (out) {
                if (total + chunk_len > out_cap) {
                    return false;
                }
                memcpy(out + total, data + pos + 8, chunk_len);
            }
            total += chunk_len;
        } else if (chunk_type_is(type, "IEND")) {
            seen_iend = true;
            break;
        }
        pos += 12 + chunk_len;
    }
    if (!seen_iend || total == 0) {
        return false;
    }
    *out_len = total;
    return true;
}

// PLTE/tRNS для палитровых изображений; отсутствие PLTE у color_type 3 — ошибка.
inline bool collect_palette(const uint8_t *data, size_t len, Palette *palette)
{
    if (!data || !palette || len < 8) {
        return false;
    }
    palette->count = 0;
    palette->has_alpha = false;
    memset(palette->alpha, 0xFF, sizeof(palette->alpha));
    size_t pos = 8;
    while (pos + 12 <= len) {
        const uint32_t chunk_len = read_be32(data + pos);
        if (chunk_len > len || pos + 12 + chunk_len > len) {
            return false;
        }
        const uint8_t *type = data + pos + 4;
        const uint8_t *body = data + pos + 8;
        if (chunk_type_is(type, "PLTE")) {
            if (chunk_len % 3 != 0 || chunk_len / 3 > 256) {
                return false;
            }
            memcpy(palette->rgb, body, chunk_len);
            palette->count = chunk_len / 3;
        } else if (chunk_type_is(type, "tRNS")) {
            if (chunk_len > 256) {
                return false;
            }
            memcpy(palette->alpha, body, chunk_len);
            palette->has_alpha = true;
        } else if (chunk_type_is(type, "IDAT")) {
            break;
        } else if (chunk_type_is(type, "IEND")) {
            break;
        }
        pos += 12 + chunk_len;
    }
    return true;
}

inline uint8_t paeth_predictor(uint8_t a, uint8_t b, uint8_t c)
{
    const int p = static_cast<int>(a) + b - c;
    const int pa = p - a < 0 ? a - p : p - a;
    const int pb = p - b < 0 ? b - p : p - b;
    const int pc = p - c < 0 ? c - p : p - c;
    if (pa <= pb && pa <= pc) {
        return a;
    }
    return pb <= pc ? b : c;
}

// Анфильтрация на месте; scanlines = height строк вида [filter][stride байт].
inline bool unfilter(uint8_t *scanlines, const Header &header)
{
    if (!scanlines) {
        return false;
    }
    const size_t stride = scanline_stride(header);
    const size_t unit = filter_unit(header);
    uint8_t *prev = nullptr;
    for (uint32_t y = 0; y < header.height; ++y) {
        uint8_t *row = scanlines + static_cast<size_t>(y) * (stride + 1);
        const uint8_t filter = row[0];
        uint8_t *cur = row + 1;
        if (filter > 4) {
            return false;
        }
        for (size_t x = 0; x < stride; ++x) {
            const uint8_t a = x >= unit ? cur[x - unit] : 0;
            const uint8_t b = prev ? prev[x] : 0;
            const uint8_t c = (prev && x >= unit) ? prev[x - unit] : 0;
            switch (filter) {
            case 1:
                cur[x] = static_cast<uint8_t>(cur[x] + a);
                break;
            case 2:
                cur[x] = static_cast<uint8_t>(cur[x] + b);
                break;
            case 3:
                cur[x] = static_cast<uint8_t>(cur[x] + ((a + b) >> 1));
                break;
            case 4:
                cur[x] = static_cast<uint8_t>(cur[x] + paeth_predictor(a, b, c));
                break;
            default:
                break;
            }
        }
        prev = cur;
    }
    return true;
}

constexpr uint8_t luma(uint8_t r, uint8_t g, uint8_t b)
{
    return static_cast<uint8_t>((static_cast<unsigned>(r) * 77U +
                                 static_cast<unsigned>(g) * 150U +
                                 static_cast<unsigned>(b) * 29U) >> 8);
}

// Композитинг поверх белого фона: экран 1-bit, прозрачность показываем белым.
constexpr uint8_t over_white(uint8_t value, uint8_t alpha)
{
    return static_cast<uint8_t>((static_cast<unsigned>(value) * alpha +
                                 255U * (255U - alpha) + 127U) / 255U);
}

constexpr uint8_t scale_sample(uint32_t value, uint8_t bit_depth)
{
    if (bit_depth == 8) {
        return static_cast<uint8_t>(value);
    }
    const uint32_t max_value = (1U << bit_depth) - 1U;
    return static_cast<uint8_t>((value * 255U + max_value / 2U) / max_value);
}

// Читает беззнаковый sample глубиной 1/2/4 бита из строки, MSB first.
inline uint32_t packed_sample(const uint8_t *row, size_t index, uint8_t bit_depth)
{
    const size_t bit_pos = index * bit_depth;
    const uint8_t byte = row[bit_pos / 8];
    const int shift = 8 - bit_depth - static_cast<int>(bit_pos % 8);
    return (byte >> shift) & ((1U << bit_depth) - 1U);
}

// Перевод распакованных scanlines в 8-битный grayscale (width*height байт).
inline bool to_grey8(const uint8_t *scanlines,
                     const Header &header,
                     const Palette *palette,
                     uint8_t *out)
{
    if (!scanlines || !out) {
        return false;
    }
    const size_t stride = scanline_stride(header);
    const uint8_t depth = header.bit_depth;
    const bool wide = depth == 16;
    for (uint32_t y = 0; y < header.height; ++y) {
        const uint8_t *row = scanlines + static_cast<size_t>(y) * (stride + 1) + 1;
        uint8_t *out_row = out + static_cast<size_t>(y) * header.width;
        for (uint32_t x = 0; x < header.width; ++x) {
            uint8_t value = 0;
            switch (header.color_type) {
            case kColorGrey: {
                if (depth < 8) {
                    value = scale_sample(packed_sample(row, x, depth), depth);
                } else {
                    value = row[static_cast<size_t>(x) * (wide ? 2 : 1)];
                }
                break;
            }
            case kColorRgb: {
                const size_t px = static_cast<size_t>(x) * 3 * (wide ? 2 : 1);
                value = luma(row[px], row[px + (wide ? 2 : 1)], row[px + (wide ? 4 : 2)]);
                break;
            }
            case kColorPalette: {
                const uint32_t index = depth < 8
                                           ? packed_sample(row, x, depth)
                                           : row[x];
                if (!palette || index >= palette->count) {
                    return false;
                }
                value = over_white(luma(palette->rgb[index * 3],
                                        palette->rgb[index * 3 + 1],
                                        palette->rgb[index * 3 + 2]),
                                   palette->alpha[index]);
                break;
            }
            case kColorGreyAlpha: {
                const size_t px = static_cast<size_t>(x) * 2 * (wide ? 2 : 1);
                value = over_white(row[px], row[px + (wide ? 2 : 1)]);
                break;
            }
            case kColorRgba: {
                const size_t px = static_cast<size_t>(x) * 4 * (wide ? 2 : 1);
                const uint8_t step = wide ? 2 : 1;
                value = over_white(luma(row[px], row[px + step], row[px + 2 * step]),
                                   row[px + 3 * step]);
                break;
            }
            default:
                return false;
            }
            out_row[x] = value;
        }
    }
    return true;
}

} // namespace png
} // namespace ai_image
