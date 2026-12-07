// 注册小智 MCP show_image 工具并把图片下载交给后台任务，handler 不阻塞会话。
#include "ai_image_services_internal.h"

#include "ai_image_contract.h"
#include "ai_image_fetch.h"
#include "ai_image_state.h"
#include "app_metadata.h"
#include "xiaozhi_mcp.h"

#include <cstdio>

#include <esp_log.h>

#define AI_IMAGE_MCP_BUSY_LOG "ai image fetch already in progress"
#define AI_IMAGE_MCP_INVALID_URL_LOG "ai image mcp rejected invalid url"

namespace {
constexpr const char *kMcpLoadingResult =
    "{\"state\":\"loading\",\"note\":\"image is downloading and will appear on the screen\"}";
constexpr const char *kMcpBusyResult =
    "another image is still downloading; retry after it finishes";
constexpr const char *kMcpInvalidUrlResult =
    "url must be an http(s) image URL shorter than 256 characters";

bool mcp_show_image(const XiaozhiMcpShowImageRequest &request,
                    char *result,
                    size_t result_len)
{
    if (!ai_image::url_valid(request.url)) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_MCP_INVALID_URL_LOG);
        if (result && result_len > 0) {
            std::snprintf(result, result_len, "%s", kMcpInvalidUrlResult);
        }
        return false;
    }
    if (!ai_image_fetch_start(request.url)) {
        ESP_LOGW(TAG, "%s", AI_IMAGE_MCP_BUSY_LOG);
        if (result && result_len > 0) {
            std::snprintf(result, result_len, "%s", kMcpBusyResult);
        }
        return false;
    }
    if (result && result_len > 0) {
        std::snprintf(result, result_len, "%s", kMcpLoadingResult);
    }
    return true;
}
} // namespace

bool ai_image_services_init()
{
    if (!ai_image_state_init()) {
        return false;
    }
    xiaozhi_mcp_register_show_image_handler(mcp_show_image);
    return true;
}
