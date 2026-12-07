// 下载远程图片、解码为灰度并渲染成 400x300 1-bit 位图，全程仅使用 RAM/PSRAM。
#include "ai_image_fetch.h"

#include "active_work_page_state_internal.h"
#include "ai_image_contract.h"
#include "ai_image_png.h"
#include "ai_image_state.h"
#include "app_metadata.h"
#include "ui_task_notify.h"
#include "work_page_ids.h"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "lvgl.h"
#include "extra/libs/sjpg/tjpgd.h"
#include "miniz.h"

#include <atomic>
#include <cstdio>
#include <string.h>

#define AI_IMAGE_TASK_CREATE_FAILED_LOG "ai image fetch task create failed"
#define AI_IMAGE_HTTP_OPEN_FAILED_FORMAT "ai image http open failed: %s"
#define AI_IMAGE_HTTP_STATUS_FORMAT "ai image http status=%d content_len=%d"
#define AI_IMAGE_READ_FAILED_FORMAT "ai image http read failed: %s"
#define AI_IMAGE_TOO_LARGE_LOG "ai image exceeds download limit"
#define AI_IMAGE_JPEG_PREPARE_FAILED_FORMAT "ai image jpeg prepare failed: %d"
#define AI_IMAGE_JPEG_DECOMP_FAILED_FORMAT "ai image jpeg decomp failed: %d"
#define AI_IMAGE_PNG_TOO_LARGE_FORMAT "ai image png too large: %ux%u"
#define AI_IMAGE_ALLOC_FAILED_LOG "ai image buffer allocation failed"
#define AI_IMAGE_FETCH_DONE_FORMAT "ai image ready source=%dx%d scale=%d"

namespace {
constexpr uint32_t kFetchTaskStackBytes = 16384;
constexpr UBaseType_t kFetchTaskPriority = 3;
constexpr BaseType_t kFetchTaskCore = 0;
constexpr const char *kFetchTaskName = "ai_image_fetch";
constexpr int kHttpTimeoutMs = 15000;
constexpr int kHttpBufferSize = 2048;
constexpr int kHttpTxBufferSize = 1024;
constexpr size_t kJpegWorkPoolBytes = 4096;
constexpr int kJpegMaxDecodedDimension = 1600;

constexpr const char *kErrorConnect = "connection failed";
constexpr const char *kErrorHttpStatus = "http error";
constexpr const char *kErrorTooLarge = "image too large";
constexpr const char *kErrorFormat = "unsupported image format";
constexpr const char *kErrorDecode = "image decode failed";
constexpr const char *kErrorNoMemory = "out of memory";

// zlib-совместимый CRC32 (полином 0xEDB88320), чтобы сверять скачанные
// байты с эталоном на ПК при диагностике.
uint32_t crc32_of(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return ~crc;
}

std::atomic<bool> s_fetch_running{false};

struct JpegMemorySource {
    const uint8_t *data;
    size_t len;
    size_t pos;
    uint8_t *gray;
    int gray_w;
    int gray_h;
};

size_t jpeg_input_func(JDEC *jd, uint8_t *buff, size_t ndata)
{
    JpegMemorySource *source = static_cast<JpegMemorySource *>(jd->device);
    if (!source || source->pos >= source->len) {
        return 0;
    }
    if (!buff) {
        const size_t remaining = source->len - source->pos;
        const size_t skipped = ndata < remaining ? ndata : remaining;
        source->pos += skipped;
        return skipped;
    }
    size_t chunk = source->len - source->pos;
    if (chunk > ndata) {
        chunk = ndata;
    }
    memcpy(buff, source->data + source->pos, chunk);
    source->pos += chunk;
    return chunk;
}

int jpeg_output_func(JDEC *jd, void *bitmap, JRECT *rect)
{
    JpegMemorySource *source = static_cast<JpegMemorySource *>(jd->device);
    const uint8_t *pixels = static_cast<const uint8_t *>(bitmap);
    if (!source || !source->gray || !pixels || !rect) {
        return 0;
    }
    const int block_w = rect->right - rect->left + 1;
    for (int y = rect->top; y <= rect->bottom; ++y) {
        if (y >= source->gray_h) {
            continue;
        }
        uint8_t *row = source->gray + static_cast<size_t>(y) * source->gray_w;
        for (int x = rect->left; x <= rect->right; ++x) {
            if (x >= source->gray_w) {
                continue;
            }
            const uint8_t *px =
                pixels + (static_cast<size_t>(y - rect->top) * block_w +
                          (x - rect->left)) * 3;
            row[x] = static_cast<uint8_t>(
                (static_cast<unsigned>(px[0]) * 77U +
                 static_cast<unsigned>(px[1]) * 150U +
                 static_cast<unsigned>(px[2]) * 29U) >> 8);
        }
    }
    return 1;
}

int jpeg_scale_for(int width, int height)
{
    for (int scale = 0; scale <= 3; ++scale) {
        if ((width >> scale) <= kJpegMaxDecodedDimension &&
            (height >> scale) <= kJpegMaxDecodedDimension) {
            return scale;
        }
    }
    return 3;
}

bool decode_jpeg_to_gray(const uint8_t *data,
                         size_t len,
                         uint8_t **out_gray,
                         int *out_w,
                         int *out_h,
                         int *out_scale,
                         char *error_text,
                         size_t error_text_len)
{
    uint8_t *pool = static_cast<uint8_t *>(
        heap_caps_malloc(kJpegWorkPoolBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!pool) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
        snprintf(error_text, error_text_len, "%s", kErrorNoMemory);
        return false;
    }
    JpegMemorySource source = {};
    source.data = data;
    source.len = len;
    JDEC jd = {};
    JRESULT rc = jd_prepare(&jd, jpeg_input_func, pool, kJpegWorkPoolBytes, &source);
    if (rc != JDR_OK) {
        ESP_LOGW(TAG, AI_IMAGE_JPEG_PREPARE_FAILED_FORMAT, static_cast<int>(rc));
        snprintf(error_text, error_text_len, "jpeg header error %d", static_cast<int>(rc));
        heap_caps_free(pool);
        return false;
    }
    if (jd.width > ai_image::kMaxSourceDimension ||
        jd.height > ai_image::kMaxSourceDimension) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_TOO_LARGE_LOG);
        snprintf(error_text, error_text_len, "%s", kErrorTooLarge);
        heap_caps_free(pool);
        return false;
    }
    const int scale = jpeg_scale_for(jd.width, jd.height);
    const int gray_w = jd.width >> scale;
    const int gray_h = jd.height >> scale;
    uint8_t *gray = static_cast<uint8_t *>(heap_caps_malloc(
        static_cast<size_t>(gray_w) * gray_h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!gray) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
        snprintf(error_text, error_text_len, "%s", kErrorNoMemory);
        heap_caps_free(pool);
        return false;
    }
    source.gray = gray;
    source.gray_w = gray_w;
    source.gray_h = gray_h;
    rc = jd_decomp(&jd, jpeg_output_func, static_cast<uint8_t>(scale));
    heap_caps_free(pool);
    if (rc != JDR_OK) {
        ESP_LOGW(TAG, AI_IMAGE_JPEG_DECOMP_FAILED_FORMAT, static_cast<int>(rc));
        snprintf(error_text, error_text_len, "jpeg decode error %d", static_cast<int>(rc));
        heap_caps_free(gray);
        return false;
    }
    *out_gray = gray;
    *out_w = gray_w;
    *out_h = gray_h;
    *out_scale = scale;
    return true;
}

bool decode_png_to_gray(const uint8_t *data,
                        size_t len,
                        uint8_t **out_gray,
                        int *out_w,
                        int *out_h,
                        char *error_text,
                        size_t error_text_len)
{
    ai_image::png::Header header = {};
    if (!ai_image::png::parse_header(data, len, &header)) {
        snprintf(error_text, error_text_len, "bad png header");
        return false;
    }
    if (header.interlace != 0) {
        snprintf(error_text, error_text_len, "interlaced png unsupported");
        return false;
    }
    if (header.width > ai_image::kMaxPngDimension ||
        header.height > ai_image::kMaxPngDimension) {
        ESP_LOGW(TAG,
                 AI_IMAGE_PNG_TOO_LARGE_FORMAT,
                 static_cast<unsigned>(header.width),
                 static_cast<unsigned>(header.height));
        snprintf(error_text, error_text_len, "%s", kErrorTooLarge);
        return false;
    }
    const size_t inflated_size = ai_image::png::inflated_size(header);
    if (inflated_size == 0 || inflated_size > ai_image::kMaxPngInflatedBytes) {
        ESP_LOGW(TAG, AI_IMAGE_PNG_TOO_LARGE_FORMAT,
                 static_cast<unsigned>(header.width),
                 static_cast<unsigned>(header.height));
        snprintf(error_text, error_text_len, "%s", kErrorTooLarge);
        return false;
    }
    ai_image::png::Palette palette = {};
    const ai_image::png::Palette *palette_ptr = nullptr;
    if (header.color_type == ai_image::png::kColorPalette) {
        if (!ai_image::png::collect_palette(data, len, &palette) ||
            palette.count == 0) {
            snprintf(error_text, error_text_len, "bad png palette");
            return false;
        }
        palette_ptr = &palette;
    }
    size_t idat_len = 0;
    if (!ai_image::png::collect_idat(data, len, nullptr, 0, &idat_len)) {
        snprintf(error_text, error_text_len, "bad png data");
        return false;
    }
    uint8_t *idat = static_cast<uint8_t *>(
        heap_caps_malloc(idat_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!idat) {
        snprintf(error_text, error_text_len, "%s", kErrorNoMemory);
        return false;
    }
    size_t copied = 0;
    if (!ai_image::png::collect_idat(data, len, idat, idat_len, &copied) ||
        copied != idat_len) {
        snprintf(error_text, error_text_len, "bad png data");
        heap_caps_free(idat);
        return false;
    }
    uint8_t *scanlines = static_cast<uint8_t *>(
        heap_caps_malloc(inflated_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!scanlines) {
        snprintf(error_text, error_text_len, "%s", kErrorNoMemory);
        heap_caps_free(idat);
        return false;
    }
    const size_t inflated = tinfl_decompress_mem_to_mem(
        scanlines,
        inflated_size,
        idat,
        idat_len,
        TINFL_FLAG_PARSE_ZLIB_HEADER);
    heap_caps_free(idat);
    if (inflated == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED || inflated != inflated_size) {
        ESP_LOGW(TAG, "ai image png inflate failed");
        snprintf(error_text, error_text_len, "png inflate error");
        heap_caps_free(scanlines);
        return false;
    }
    if (!ai_image::png::unfilter(scanlines, header)) {
        snprintf(error_text, error_text_len, "png filter error");
        heap_caps_free(scanlines);
        return false;
    }
    uint8_t *gray = static_cast<uint8_t *>(heap_caps_malloc(
        static_cast<size_t>(header.width) * header.height,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!gray) {
        snprintf(error_text, error_text_len, "%s", kErrorNoMemory);
        heap_caps_free(scanlines);
        return false;
    }
    if (!ai_image::png::to_grey8(scanlines, header, palette_ptr, gray)) {
        snprintf(error_text, error_text_len, "png convert error");
        heap_caps_free(gray);
        heap_caps_free(scanlines);
        return false;
    }
    heap_caps_free(scanlines);
    *out_gray = gray;
    *out_w = static_cast<int>(header.width);
    *out_h = static_cast<int>(header.height);
    return true;
}

enum class DownloadResult {
    kOk,
    kConnectFailed,
    kHttpStatus,
    kTooLarge,
    kNoMemory,
};

constexpr size_t kInitialDownloadCapacity = 64U * 1024U;

DownloadResult download_to_psram(const char *url, uint8_t **out_data, size_t *out_len)
{
    esp_http_client_config_t config = {};
    config.url = url;
    config.timeout_ms = kHttpTimeoutMs;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.buffer_size = kHttpBufferSize;
    config.buffer_size_tx = kHttpTxBufferSize;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return DownloadResult::kConnectFailed;
    }
    esp_err_t err = esp_http_client_set_header(
        client, "Accept", "image/jpeg,image/png,*/*");
    if (err == ESP_OK) {
        err = esp_http_client_open(client, 0);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, AI_IMAGE_HTTP_OPEN_FAILED_FORMAT, esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return DownloadResult::kConnectFailed;
    }
    const int content_length = esp_http_client_fetch_headers(client);
    const int status = esp_http_client_get_status_code(client);
    DownloadResult result = DownloadResult::kOk;
    if (status != 200) {
        ESP_LOGW(TAG, AI_IMAGE_HTTP_STATUS_FORMAT, status, content_length);
        result = DownloadResult::kHttpStatus;
    } else if (content_length > static_cast<int>(ai_image::kMaxDownloadBytes)) {
        ESP_LOGW(TAG, AI_IMAGE_HTTP_STATUS_FORMAT, status, content_length);
        result = DownloadResult::kTooLarge;
    }
    // Буфер растёт от фактического размера ответа, чтобы декодер не делил
    // PSRAM с постоянно висящими 2 МБ скачанных данных.
    size_t capacity = 0;
    uint8_t *buffer = nullptr;
    if (result == DownloadResult::kOk) {
        capacity = content_length > 0
                       ? static_cast<size_t>(content_length)
                       : kInitialDownloadCapacity;
        if (capacity > ai_image::kMaxDownloadBytes) {
            capacity = ai_image::kMaxDownloadBytes;
        }
        buffer = static_cast<uint8_t *>(heap_caps_malloc(
            capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!buffer) {
            ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
            result = DownloadResult::kNoMemory;
        }
    }
    size_t total = 0;
    while (result == DownloadResult::kOk) {
        if (total == capacity) {
            if (esp_http_client_is_complete_data_received(client)) {
                break;
            }
            if (capacity >= ai_image::kMaxDownloadBytes) {
                ESP_LOGW(TAG, "%s", AI_IMAGE_TOO_LARGE_LOG);
                result = DownloadResult::kTooLarge;
                break;
            }
            size_t next_capacity = capacity * 2;
            if (next_capacity > ai_image::kMaxDownloadBytes) {
                next_capacity = ai_image::kMaxDownloadBytes;
            }
            uint8_t *grown = static_cast<uint8_t *>(heap_caps_realloc(
                buffer, next_capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!grown) {
                ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
                result = DownloadResult::kNoMemory;
                break;
            }
            buffer = grown;
            capacity = next_capacity;
        }
        const int read = esp_http_client_read(
            client,
            reinterpret_cast<char *>(buffer + total),
            static_cast<int>(capacity - total));
        if (read < 0) {
            ESP_LOGW(TAG, AI_IMAGE_READ_FAILED_FORMAT, esp_err_to_name(read));
            result = DownloadResult::kConnectFailed;
            break;
        }
        if (read == 0) {
            break;
        }
        total += static_cast<size_t>(read);
    }
    if (result == DownloadResult::kOk && total == 0) {
        result = DownloadResult::kConnectFailed;
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    if (result != DownloadResult::kOk) {
        heap_caps_free(buffer);
        return result;
    }
    *out_data = buffer;
    *out_len = total;
    return DownloadResult::kOk;
}

const char *download_error_text(DownloadResult result)
{
    switch (result) {
    case DownloadResult::kHttpStatus:
        return kErrorHttpStatus;
    case DownloadResult::kTooLarge:
        return kErrorTooLarge;
    case DownloadResult::kNoMemory:
        return kErrorNoMemory;
    default:
        return kErrorConnect;
    }
}

void fetch_run(const char *url)
{
    uint8_t *data = nullptr;
    size_t data_len = 0;
    const DownloadResult download = download_to_psram(url, &data, &data_len);
    if (download != DownloadResult::kOk) {
        ai_image_publish_error(download_error_text(download));
        return;
    }
    const ai_image::Format format = ai_image::sniff_format(data, data_len);
    if (format == ai_image::Format::kUnknown) {
        heap_caps_free(data);
        ai_image_publish_error(kErrorFormat);
        return;
    }
    uint8_t *gray = nullptr;
    int gray_w = 0;
    int gray_h = 0;
    int scale = 0;
    char decode_error[kAiImageErrorTextLen] = {};
    ESP_LOGI(TAG,
             "ai image decode start: bytes=%u crc32=%08lx free_psram=%u",
             static_cast<unsigned>(data_len),
             static_cast<unsigned long>(crc32_of(data, data_len)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    const bool decoded = format == ai_image::Format::kJpeg
                             ? decode_jpeg_to_gray(data, data_len, &gray, &gray_w, &gray_h, &scale,
                                                   decode_error, sizeof(decode_error))
                             : decode_png_to_gray(data, data_len, &gray, &gray_w, &gray_h,
                                                  decode_error, sizeof(decode_error));
    heap_caps_free(data);
    if (!decoded) {
        ai_image_publish_error(decode_error[0] ? decode_error : kErrorDecode);
        return;
    }
    uint8_t *bits = static_cast<uint8_t *>(heap_caps_malloc(
        ai_image::kBitmapBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!bits) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
        heap_caps_free(gray);
        ai_image_publish_error(kErrorNoMemory);
        return;
    }
    ai_image::render_1bit(gray,
                          gray_w,
                          gray_h,
                          bits,
                          ai_image::kBitmapWidth,
                          ai_image::kBitmapHeight);
    heap_caps_free(gray);
    ESP_LOGI(TAG, AI_IMAGE_FETCH_DONE_FORMAT, gray_w, gray_h, scale);
    if (!ai_image_publish_ready(bits)) {
        return;
    }
    active_work_page_store(kWorkPageAiImage);
    notify_ui_task();
}

void fetch_task(void *arg)
{
    char *url = static_cast<char *>(arg);
    if (url) {
        fetch_run(url);
        heap_caps_free(url);
    }
    s_fetch_running.store(false, std::memory_order_release);
    vTaskDelete(nullptr);
}
} // namespace

bool ai_image_fetch_start(const char *url)
{
    if (!ai_image::url_valid(url)) {
        return false;
    }
    bool expected = false;
    if (!s_fetch_running.compare_exchange_strong(expected, true)) {
        return false;
    }
    char *task_url = static_cast<char *>(heap_caps_malloc(
        ai_image::kMaxUrlLen, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!task_url) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_ALLOC_FAILED_LOG);
        s_fetch_running.store(false, std::memory_order_release);
        return false;
    }
    strncpy(task_url, url, ai_image::kMaxUrlLen - 1);
    task_url[ai_image::kMaxUrlLen - 1] = '\0';
    ai_image_publish_loading();
    active_work_page_store(kWorkPageAiImage);
    notify_ui_task();
    if (xTaskCreatePinnedToCore(fetch_task,
                                kFetchTaskName,
                                kFetchTaskStackBytes,
                                task_url,
                                kFetchTaskPriority,
                                nullptr,
                                kFetchTaskCore) != pdPASS) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_TASK_CREATE_FAILED_LOG);
        heap_caps_free(task_url);
        s_fetch_running.store(false, std::memory_order_release);
        ai_image_publish_error(kErrorNoMemory);
        return false;
    }
    return true;
}
