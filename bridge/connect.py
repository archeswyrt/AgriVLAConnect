#!/usr/bin/env python3
"""
AgriVLA bridge proxy.

Đứng giữa trình duyệt và demo web (cổng 8000):
  - Chuyển tiếp mọi request sang demo web nguyên vẹn.
  - Khi thấy phản hồi của POST /api/infer, lấy `quantized_action` (3 số nguyên 0-3)
    và gửi xuống Yolo UNO qua serial dưới dạng  "A,<z1>,<z2>,<z3>\n".

Cách dùng (chạy trên máy cắm Yolo UNO, ví dụ Windows):
  pip install pyserial
  python bridge_proxy.py --port COM5
  -> mở trình duyệt tại http://127.0.0.1:8001  (KHÔNG phải 8000)

Chạy thử không cần board:
  python bridge_proxy.py --dry-run
"""
import argparse
import json
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib import error as urlerr
from urllib import request as urlreq

try:
    import serial  # pyserial
except ImportError:
    serial = None

# Header không được chuyển tiếp nguyên văn (proxy tự đặt lại)
HOP_HEADERS = {
    "connection", "keep-alive", "proxy-authenticate", "proxy-authorization",
    "te", "trailers", "transfer-encoding", "upgrade",
    "content-length", "content-encoding", "host", "server", "date",
}


class Board:
    """Giao tiếp serial với Yolo UNO. Giao thức khớp firmware: 'A,a,b,c' và 'S'."""

    def __init__(self, port, baud, dry_run):
        self.dry_run = dry_run
        self.lock = threading.Lock()
        self.ser = None
        if dry_run:
            return
        if serial is None:
            sys.exit("Thiếu pyserial. Chạy: pip install pyserial")
        self.ser = serial.Serial(port, baud, timeout=1)
        time.sleep(2)  # chờ board khởi động lại khi mở cổng

    def _send_line(self, line):
        if self.dry_run:
            return "DRY-RUN " + line
        with self.lock:
            self.ser.reset_input_buffer()
            self.ser.write((line + "\n").encode())
            reply = self.ser.readline().decode(errors="replace").strip()
        return reply or "(không có phản hồi)"

    def send_levels(self, levels):
        return self._send_line("A,%d,%d,%d" % tuple(levels))

    def stop(self):
        try:
            return self._send_line("S")
        except Exception as exc:  # noqa: BLE001
            return "lỗi khi gửi STOP: %s" % exc


def extract_levels(data):
    """Trả về [z1, z2, z3] (mỗi số 0-3) hoặc None nếu phản hồi không hợp lệ."""
    if not isinstance(data, dict) or data.get("status") != "ok":
        return None
    q = data.get("quantized_action")
    if not isinstance(q, list) or len(q) != 3:
        return None
    try:
        return [max(0, min(3, int(v))) for v in q]
    except (TypeError, ValueError):
        return None


def make_handler(upstream, board):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            print("[proxy] " + fmt % args)

        def _error(self, code, message):
            body = message.encode()
            self.send_response(code)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def _forward(self):
            length = int(self.headers.get("Content-Length") or 0)
            body = self.rfile.read(length) if length else None
            headers = {k: v for k, v in self.headers.items() if k.lower() not in HOP_HEADERS}
            headers["Accept-Encoding"] = "identity"  # tránh nén để dễ đọc JSON

            req = urlreq.Request(upstream + self.path, data=body, headers=headers,
                                 method=self.command)
            try:
                resp = urlreq.urlopen(req, timeout=300)
            except urlerr.HTTPError as exc:   # 4xx/5xx vẫn chuyển tiếp nguyên trạng
                resp = exc
            except Exception as exc:          # noqa: BLE001
                self._error(502, "Không kết nối được model tại %s: %s" % (upstream, exc))
                return

            status = resp.getcode()
            payload = resp.read()
            resp_headers = list(resp.headers.items())

            # Chỉ can thiệp vào POST /api/infer thành công
            if self.command == "POST" and self.path.split("?")[0] == "/api/infer" and status == 200:
                self._handle_infer(payload)

            self.send_response(status)
            for k, v in resp_headers:
                if k.lower() not in HOP_HEADERS:
                    self.send_header(k, v)
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            try:
                self.wfile.write(payload)
            except (BrokenPipeError, ConnectionResetError):
                pass

        def _handle_infer(self, payload):
            try:
                data = json.loads(payload)
            except ValueError:
                print("[bridge] Phản hồi /api/infer không phải JSON, bỏ qua.")
                return
            levels = extract_levels(data)
            if levels is None:
                print("[bridge] Không có quantized_action hợp lệ (status=%r), không gửi board."
                      % (data.get("status") if isinstance(data, dict) else None))
                return
            if isinstance(data.get("out_of_range"), list) and any(data["out_of_range"]):
                print("[bridge] Cảnh báo: có vùng out_of_range=true, đã kẹp về 0-3.")
            reply = board.send_levels(levels)
            print("[bridge] instruction=%r -> %s | board: %s"
                  % (data.get("instruction"), levels, reply))

        do_GET = _forward
        do_POST = _forward
        do_OPTIONS = _forward

    return Handler


def main():
    ap = argparse.ArgumentParser(description="AgriVLA bridge proxy")
    ap.add_argument("--port", default="COM5", help="cổng serial của Yolo UNO (COMx hoặc /dev/ttyACMx)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--upstream", default="http://127.0.0.1:8000", help="địa chỉ demo web/model")
    ap.add_argument("--listen-port", type=int, default=8001, help="cổng proxy mở cho trình duyệt")
    ap.add_argument("--dry-run", action="store_true", help="không mở serial, chỉ in lệnh sẽ gửi")
    args = ap.parse_args()

    board = Board(args.port, args.baud, args.dry_run)
    server = ThreadingHTTPServer(("127.0.0.1", args.listen_port),
                                 make_handler(args.upstream.rstrip("/"), board))
    print("Proxy: http://127.0.0.1:%d  ->  %s" % (args.listen_port, args.upstream))
    print("Serial: %s" % ("DRY-RUN (không gửi board)" if args.dry_run else args.port))
    print("Mở trình duyệt tại http://127.0.0.1:%d  (Ctrl+C để dừng)" % args.listen_port)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        print("\n[bridge] Gửi STOP cho board:", board.stop())
        server.server_close()


if __name__ == "__main__":
    main()