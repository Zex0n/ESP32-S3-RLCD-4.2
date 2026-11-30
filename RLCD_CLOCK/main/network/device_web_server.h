// 声明局域网设备网页（工作页切换按钮）的生命周期与射频保活接口。
#pragma once

bool device_web_server_init();
// 设备网页需要 STA 保持在线：凭据可用、非离线模式且非低电量模式。
bool device_web_server_keepalive_active();
// 常驻网络任务每轮调用：按需拉起射频、启动或关闭网页服务。
void service_device_web_server();
// Wi-Fi 事件回调在拿到 STA IP 后调用，尽快启动网页服务。
void device_web_server_on_sta_ip_ready();
// 射频关闭或配网门户接管 80 端口前调用，可重复调用。
void device_web_server_stop();
