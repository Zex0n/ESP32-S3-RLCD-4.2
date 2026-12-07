// 声明 AI 图片异步下载任务的启动入口。
#pragma once

// 校验 URL 并启动一次性后台下载任务；已在下载中时返回 false。
bool ai_image_fetch_start(const char *url);
