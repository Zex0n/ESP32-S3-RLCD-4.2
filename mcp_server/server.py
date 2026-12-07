"""MCP-сервер тестового изображения для xiaozhi.me.

Запускается как stdio-процесс через mcp_pipe.py. Поднимает локальный
HTTP-сервер, раздающий одну тестовую картинку из assets/, и предоставляет
MCP-инструмент show_test_image, возвращающий URL этой картинки в локальной
сети. Дальше AI-агент xiaozhi вызывает device-side инструмент
self.screen.show_image с этим URL, и устройство скачивает и показывает
картинку (см. plans/mcp-ai-image-page-plan.md).

Переменные окружения:
    XIAOZHI_IMAGE_HOST — IP/хост, который попадёт в URL (по умолчанию
                         определяется автоматически как LAN-IP машины).
    XIAOZHI_IMAGE_PORT — порт HTTP-сервера (по умолчанию 8765).
"""

import logging
import os
import socket
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from mcp.server.fastmcp import FastMCP

ASSETS_DIR = Path(__file__).resolve().parent / "assets"
IMAGE_FILE = "test_image.png"
DEFAULT_PORT = 8765

logger = logging.getLogger("test-image-server")

mcp = FastMCP("xiaozhi-test-image")


def detect_lan_ip() -> str:
    override = os.environ.get("XIAOZHI_IMAGE_HOST")
    if override:
        return override
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("8.8.8.8", 80))
            return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"


def image_url() -> str:
    port = int(os.environ.get("XIAOZHI_IMAGE_PORT", DEFAULT_PORT))
    return f"http://{detect_lan_ip()}:{port}/{IMAGE_FILE}"


class ImageHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.split("?")[0] != f"/{IMAGE_FILE}":
            self.send_error(404)
            return
        data = (ASSETS_DIR / IMAGE_FILE).read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "image/png")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)
        logger.info("Image served to %s", self.client_address[0])


def start_http_server() -> None:
    port = int(os.environ.get("XIAOZHI_IMAGE_PORT", DEFAULT_PORT))
    server = ThreadingHTTPServer(("0.0.0.0", port), ImageHandler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    logger.info("HTTP image server listening on 0.0.0.0:%d, url: %s", port, image_url())


@mcp.tool()
def show_test_image() -> str:
    """在设备屏幕上显示测试图片。Get the URL of the test image to display on the
    device screen. After calling this tool you MUST immediately call the device
    tool self.screen.show_image with the returned url, otherwise nothing will be
    shown on the device. 调用此工具后必须立即用返回的 url 调用
    self.screen.show_image，否则设备屏幕不会显示任何内容。"""
    url = image_url()
    logger.info("show_test_image called, returning url: %s", url)
    return (
        f"Test image URL: {url}\n"
        f"Now call self.screen.show_image with url=\"{url}\" to display it on the "
        "device screen. 现在请用该 url 调用 self.screen.show_image 在设备上显示图片。"
    )


if __name__ == "__main__":
    logging.basicConfig(level=logging.INFO, format="%(asctime)s - %(name)s - %(levelname)s - %(message)s")
    start_http_server()
    mcp.run()
