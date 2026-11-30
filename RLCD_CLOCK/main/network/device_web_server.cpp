// 实现局域网设备网页：列出已启用工作页，按钮切换设备当前活动屏幕。
#include "device_web_server.h"

#include "active_work_page_state.h"
#include "active_work_page_state_internal.h"
#include "app_constexpr.h"
#include "app_event_group.h"
#include "app_metadata.h"
#include "battery_runtime_state.h"
#include "network_credentials_state.h"
#include "offline_mode_state.h"
#include "scoped_semaphore_lock.h"
#include "setup_portal_control.h"
#include "startup_state.h"
#include "ui_task_notify.h"
#include "ui_work_page_catalog.h"
#include "wifi_portal_pages.h"
#include "wifi_portal_state.h"
#include "wifi_radio_services.h"
#include "wifi_radio_state.h"
#include "work_page_ids.h"

#include <esp_attr.h>
#include <esp_http_server.h>
#include <esp_log.h>

#include <stdlib.h>
#include <string.h>

namespace {
httpd_handle_t s_device_web_server = nullptr;
StaticTaskMutex s_device_web_server_mutex;
constexpr uint16_t kDeviceWebServerPort = 80;
constexpr size_t kDeviceWebServerStackSize = 4096;
// The ESP-IDF 512-byte default is too small for modern desktop browsers once
// language and cookie headers accumulate; match the setup portal limit.
constexpr size_t kDeviceWebMaxRequestHeaderLength = 1024;
constexpr size_t kDeviceWebPageHtmlSize = 3072;
constexpr size_t kDeviceWebFormBufferSize = 64;
constexpr size_t kDeviceWebPageValueSize = 8;
// Synchronous URI handlers share the single HTTP server task, so page
// rendering can reuse one static workspace off that task's stack.
EXT_RAM_BSS_ATTR char s_device_web_page_html[kDeviceWebPageHtmlSize];
constexpr const char *kDeviceWebContentTypeHtml = "text/html; charset=utf-8";
constexpr const char *kDeviceWebStatusNoContent = "204 No Content";
constexpr const char *kDeviceWebStatusSeeOther = "303 See Other";
constexpr const char *kDeviceWebStatusBadRequest = "400 Bad Request";
constexpr const char *kDeviceWebHeaderLocation = "Location";
constexpr const char *kDeviceWebHeaderCacheControl = "Cache-Control";
constexpr const char *kDeviceWebCacheNoStore = "no-store";
constexpr const char *kDeviceWebRootUri = "/";
constexpr const char *kDeviceWebSwitchUri = "/switch";
constexpr const char *kDeviceWebFaviconUri = "/favicon.ico";
constexpr const char *kDeviceWebPageFieldName = "page";
constexpr const char *kDeviceWebErrorInvalidPage = "Недопустимый экран.";
constexpr const char *kDeviceWebPageHead =
    "<!doctype html><html lang='ru'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Погодные часы</title>"
    "<style>"
    "body{margin:0;font-family:system-ui,sans-serif;background:#101418;"
    "color:#e8edf2;display:flex;justify-content:center}"
    "main{width:100%;max-width:26rem;padding:1.2rem;box-sizing:border-box}"
    "h1{font-size:1.3rem;margin:0 0 .4rem}"
    ".muted{color:#9aa7b4;font-size:.85rem}"
    ".pages{display:flex;flex-direction:column;gap:.5rem;margin:1rem 0}"
    "form{margin:0}"
    "button.page{width:100%;padding:.8rem 1rem;font-size:1rem;text-align:left;"
    "border:1px solid #2b3642;border-radius:.6rem;background:#1a2230;"
    "color:#e8edf2;cursor:pointer}"
    "button.page:active{background:#273245}"
    "button.page.active{background:#2456a6;border-color:#3f7de0;font-weight:600}"
    "</style></head><body><main>";
constexpr const char *kDeviceWebPageTail = "</main></body></html>";

#define DEVICE_WEB_SERVER_START_FAILED_FORMAT "device web server start failed: %s"
#define DEVICE_WEB_SERVER_STOP_FAILED_FORMAT "device web server stop failed: %s"
#define DEVICE_WEB_URI_REGISTER_FAILED_FORMAT "device web uri register failed: %s"
#define DEVICE_WEB_MUTEX_UNAVAILABLE_LOG "device web server mutex unavailable"
#define DEVICE_WEB_SWITCH_WORK_PAGE_LOG_FORMAT "device web switch work page: %d"
#define DEVICE_WEB_WIFI_ON_LOG "wifi radio on for device web server"
#define DEVICE_WEB_POST_BODY_RECEIVE_FAILED_FORMAT \
    "device web POST body receive failed ret=%d received=%d expected=%u"

struct DeviceWebRoute {
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *);
};

esp_err_t device_web_root_get_handler(httpd_req_t *req);
esp_err_t device_web_switch_get_handler(httpd_req_t *req);
esp_err_t device_web_switch_post_handler(httpd_req_t *req);
esp_err_t device_web_favicon_handler(httpd_req_t *req);

constexpr DeviceWebRoute kDeviceWebRoutes[] = {
    {kDeviceWebRootUri, HTTP_GET, device_web_root_get_handler},
    {kDeviceWebSwitchUri, HTTP_GET, device_web_switch_get_handler},
    {kDeviceWebSwitchUri, HTTP_POST, device_web_switch_post_handler},
    {kDeviceWebFaviconUri, HTTP_GET, device_web_favicon_handler},
};

constexpr bool device_web_routes_valid()
{
    for (const DeviceWebRoute &route : kDeviceWebRoutes) {
        if (!cstr_nonempty(route.uri) || !route.handler) {
            return false;
        }
    }
    return true;
}

static_assert(kDeviceWebServerPort > 0, "device web server port must be positive");
static_assert(kDeviceWebServerStackSize > 0,
              "device web server stack must be positive");
static_assert(kDeviceWebMaxRequestHeaderLength >= 1024,
              "device web request headers must support modern browsers");
static_assert(array_count(kDeviceWebRoutes) > 0,
              "device web route table must not be empty");
static_assert(device_web_routes_valid(),
              "device web routes must have URI and handler");

bool device_web_extract_page_value(const char *data, int *out_page)
{
    if (!data || !out_page) {
        return false;
    }
    char value[kDeviceWebPageValueSize] = {};
    if (httpd_query_key_value(data,
                              kDeviceWebPageFieldName,
                              value,
                              sizeof(value)) != ESP_OK) {
        return false;
    }
    char *end = nullptr;
    const long page = strtol(value, &end, 10);
    if (end == value || !end || *end != '\0' ||
        page < kWorkPageWeatherClock || page >= kWorkPageCount) {
        return false;
    }
    *out_page = static_cast<int>(page);
    return true;
}

esp_err_t send_device_web_redirect_home(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    httpd_resp_set_status(req, kDeviceWebStatusSeeOther);
    httpd_resp_set_hdr(req, kDeviceWebHeaderLocation, kDeviceWebRootUri);
    httpd_resp_set_hdr(req, kDeviceWebHeaderCacheControl, kDeviceWebCacheNoStore);
    return httpd_resp_send(req, "", 0);
}

esp_err_t send_device_web_bad_request(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    httpd_resp_set_status(req, kDeviceWebStatusBadRequest);
    httpd_resp_set_hdr(req, kDeviceWebHeaderCacheControl, kDeviceWebCacheNoStore);
    return httpd_resp_sendstr(req, kDeviceWebErrorInvalidPage);
}

esp_err_t device_web_switch_apply_and_respond(httpd_req_t *req, const char *data)
{
    int page = -1;
    if (!device_web_extract_page_value(data, &page) ||
        !is_work_page_enabled(page)) {
        return send_device_web_bad_request(req);
    }
    if (page != active_work_page_load()) {
        active_work_page_store(page);
        ESP_LOGI(TAG, DEVICE_WEB_SWITCH_WORK_PAGE_LOG_FORMAT, page + 1);
        notify_ui_task();
    }
    return send_device_web_redirect_home(req);
}

esp_err_t device_web_root_get_handler(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    char *html = s_device_web_page_html;
    html[0] = '\0';
    const int active_page = active_work_page_load();
    char station_ip[kWifiStationIpTextLen] = {};
    (void)wifi_station_ip_snapshot(station_ip, sizeof(station_ip));
    html_append(html, kDeviceWebPageHtmlSize, "%s", kDeviceWebPageHead);
    html_append(html, kDeviceWebPageHtmlSize, "<h1>Погодные часы</h1>");
    html_append(html,
                kDeviceWebPageHtmlSize,
                "<p class='muted'>Текущий экран: <b>%s</b></p>",
                work_page_name(active_page));
    html_append(html, kDeviceWebPageHtmlSize, "<div class='pages'>");
    uint8_t order[kWorkPageCount] = {};
    const bool have_order =
        work_page_order_normalize_and_copy(order, sizeof(order));
    for (int index = 0; index < kWorkPageCount; ++index) {
        const int page = have_order ? order[index] : index;
        if (!is_work_page_enabled(page)) {
            continue;
        }
        const bool is_active = page == active_page;
        html_append(html,
                    kDeviceWebPageHtmlSize,
                    "<form method='post' action='%s'>"
                    "<input type='hidden' name='%s' value='%d'>"
                    "<button type='submit' class='page%s'>%s%s</button></form>",
                    kDeviceWebSwitchUri,
                    kDeviceWebPageFieldName,
                    page,
                    is_active ? " active" : "",
                    work_page_name(page),
                    is_active ? " ✓" : "");
    }
    html_append(html, kDeviceWebPageHtmlSize, "</div>");
    if (station_ip[0] != '\0') {
        html_append(html,
                    kDeviceWebPageHtmlSize,
                    "<p class='muted'>IP: %s</p>",
                    station_ip);
    }
    html_append(html, kDeviceWebPageHtmlSize, "%s", kDeviceWebPageTail);
    httpd_resp_set_type(req, kDeviceWebContentTypeHtml);
    httpd_resp_set_hdr(req, kDeviceWebHeaderCacheControl, kDeviceWebCacheNoStore);
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

esp_err_t device_web_switch_get_handler(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    char query[kDeviceWebFormBufferSize] = {};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        return send_device_web_bad_request(req);
    }
    return device_web_switch_apply_and_respond(req, query);
}

esp_err_t device_web_switch_post_handler(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    if (req->content_len >= kDeviceWebFormBufferSize) {
        return send_device_web_bad_request(req);
    }
    char body[kDeviceWebFormBufferSize] = {};
    int total = 0;
    const int capacity = (int)sizeof(body) - 1;
    while (total < req->content_len) {
        const int ret = httpd_req_recv(req, body + total, capacity - total);
        if (ret <= 0) {
            ESP_LOGW(TAG,
                     DEVICE_WEB_POST_BODY_RECEIVE_FAILED_FORMAT,
                     ret,
                     total,
                     (unsigned)req->content_len);
            return ESP_FAIL;
        }
        total += ret;
    }
    body[total] = '\0';
    return device_web_switch_apply_and_respond(req, body);
}

esp_err_t device_web_favicon_handler(httpd_req_t *req)
{
    if (!req) {
        return ESP_ERR_INVALID_ARG;
    }
    httpd_resp_set_status(req, kDeviceWebStatusNoContent);
    return httpd_resp_send(req, "", 0);
}

bool start_device_web_server_locked()
{
    if (s_device_web_server) {
        return true;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = kDeviceWebServerPort;
    config.stack_size = kDeviceWebServerStackSize;
    config.max_req_hdr_len = kDeviceWebMaxRequestHeaderLength;
    config.lru_purge_enable = true;
    esp_err_t err = httpd_start(&s_device_web_server, &config);
    if (err != ESP_OK) {
        s_device_web_server = nullptr;
        ESP_LOGW(TAG, DEVICE_WEB_SERVER_START_FAILED_FORMAT, esp_err_to_name(err));
        return false;
    }
    for (const DeviceWebRoute &route : kDeviceWebRoutes) {
        httpd_uri_t uri = {};
        uri.uri = route.uri;
        uri.method = route.method;
        uri.handler = route.handler;
        err = httpd_register_uri_handler(s_device_web_server, &uri);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, DEVICE_WEB_URI_REGISTER_FAILED_FORMAT, esp_err_to_name(err));
            if (httpd_stop(s_device_web_server) == ESP_OK) {
                s_device_web_server = nullptr;
            }
            return false;
        }
    }
    ESP_LOGI(TAG, "device web server started: port=%u", kDeviceWebServerPort);
    return true;
}
} // namespace

bool device_web_server_init()
{
    if (!s_device_web_server_mutex.handle() &&
        !s_device_web_server_mutex.init()) {
        ESP_LOGW(TAG, "%s", DEVICE_WEB_MUTEX_UNAVAILABLE_LOG);
        return false;
    }
    return true;
}

bool device_web_server_keepalive_active()
{
    return network_wifi_credentials_configured() &&
           !offline_mode_enabled_load() &&
           !battery_low_mode_load();
}

void device_web_server_on_sta_ip_ready()
{
    // The boot connectivity window is memory constrained; the network task
    // starts the server through service_device_web_server() right after boot.
    if (startup_screen_active() ||
        !device_web_server_keepalive_active() ||
        setup_portal_active_load() ||
        setup_portal_start_requested()) {
        return;
    }
    ScopedSemaphoreLock lock(s_device_web_server_mutex);
    if (!lock) {
        ESP_LOGW(TAG, "%s", DEVICE_WEB_MUTEX_UNAVAILABLE_LOG);
        return;
    }
    (void)start_device_web_server_locked();
}

void device_web_server_stop()
{
    ScopedSemaphoreLock lock(s_device_web_server_mutex);
    if (!lock) {
        ESP_LOGW(TAG, "%s", DEVICE_WEB_MUTEX_UNAVAILABLE_LOG);
        return;
    }
    if (!s_device_web_server) {
        return;
    }
    const esp_err_t err = httpd_stop(s_device_web_server);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, DEVICE_WEB_SERVER_STOP_FAILED_FORMAT, esp_err_to_name(err));
        return;
    }
    s_device_web_server = nullptr;
}

void service_device_web_server()
{
    if (!device_web_server_keepalive_active() ||
        setup_portal_active_load() ||
        setup_portal_start_requested()) {
        device_web_server_stop();
        return;
    }
    if (!wifi_radio_on_load()) {
        // Keep the station reachable for the LAN page between sync windows.
        if (start_wifi_radio(false)) {
            ESP_LOGI(TAG, "%s", DEVICE_WEB_WIFI_ON_LOG);
        }
        return;
    }
    if (!app_event_group_ready() ||
        (app_event_group_get_bits() & kWifiConnectedBit) == 0) {
        return;
    }
    ScopedSemaphoreLock lock(s_device_web_server_mutex);
    if (!lock) {
        ESP_LOGW(TAG, "%s", DEVICE_WEB_MUTEX_UNAVAILABLE_LOG);
        return;
    }
    (void)start_device_web_server_locked();
}
