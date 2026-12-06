"""Serve the project simulator and test runner on a local HTTP port."""

from __future__ import annotations

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import subprocess
import threading
from urllib.parse import parse_qs, urlsplit

from live_run import LiveRuns


ROOT = Path(__file__).resolve().parents[1]
ASSETS = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/lab.css": ("lab.css", "text/css; charset=utf-8"),
    "/lab.js": ("lab.js", "text/javascript; charset=utf-8"),
    "/detail.js": ("detail.js", "text/javascript; charset=utf-8"),
    "/boot.js": ("boot.js", "text/javascript; charset=utf-8"),
}
BOOT_MODES = {"trial", "fallback", "rollback", "maintenance", "recovery"}
BOOT_STAGES = [
    "power", "boot_crt", "select", "handoff", "app_crt", "start_os",
    "rx20", "cycle100", "diag110", "cycle200", "cycle300", "diag320", "cycle400",
]
BOOT_ROLLBACK_STAGES = [*BOOT_STAGES[:2], "attempt1", "watchdog1", "attempt2", "watchdog2", *BOOT_STAGES[2:]]


def read_driver_input(query: str) -> tuple[int, int]:
    fields = parse_qs(query, keep_blank_values=True, strict_parsing=True, max_num_fields=2)
    if fields.keys() - {"temperature", "enabled"} or any(len(values) != 1 for values in fields.values()):
        raise ValueError("Chỉ nhận nhiệt độ và cờ bật quạt.")
    temperature = int(fields.get("temperature", ["30"])[0])
    enabled = int(fields.get("enabled", ["1"])[0])
    if not -40 <= temperature <= 125 or enabled not in (0, 1):
        raise ValueError("Nhiệt độ phải từ −40 đến 125 °C và cờ bật là 0 hoặc 1.")
    return temperature, enabled


def serve(port: int, simulator: Path, driver: Path | None, boot: Path | None,
          test_command: list[str]) -> None:
    test_lock = threading.Lock()
    runs = LiveRuns()
    trace_path = ROOT / "scenarios" / "demo.trace"
    sources = {
        path.name: {"path": path.relative_to(ROOT).as_posix(),
                    "lines": path.read_text(encoding="utf-8").splitlines()}
        for directory in ("src", "src/host", "sim")
        for path in (ROOT / directory).glob("*.c")
    }

    class LabServer(ThreadingHTTPServer):
        def service_actions(self) -> None:
            runs.reap()

    class Handler(BaseHTTPRequestHandler):
        def reply(self, status: int, mime: str, body: bytes) -> None:
            self.send_response(status)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy",
                             "default-src 'self'; object-src 'none'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(body)

        def send_json(self, status: int, value: object) -> None:
            self.reply(status, "application/json; charset=utf-8",
                       json.dumps(value, ensure_ascii=False).encode("utf-8"))

        def check_local_request(self) -> bool:
            bind_port = self.server.server_address[1]
            hosts = {f"127.0.0.1:{bind_port}", f"localhost:{bind_port}"}
            origin = self.headers.get("Origin")
            if self.headers.get("Host") not in hosts or (
                origin is not None and origin not in {f"http://{host}" for host in hosts}
            ):
                self.send_json(403, {"error": "Truy cập từ địa chỉ HTTP local của AUTOSAR Lab."})
                return False
            return True

        def do_GET(self) -> None:
            if not self.check_local_request():
                return
            url = urlsplit(self.path)
            try:
                if url.path in ASSETS:
                    name, mime = ASSETS[url.path]
                    self.reply(200, mime, (ROOT / "visual" / name).read_bytes())
                elif url.path == "/api/info":
                    self.send_json(200, {"drivers": driver is not None, "boot": boot is not None})
                elif url.path == "/api/boot/layout":
                    if boot is None:
                        self.send_json(501, {"error": "Demo boot cần Windows CNG."})
                        return
                    layout = subprocess.run(
                        [str(boot), "--layout"], capture_output=True, timeout=10,
                        encoding="utf-8", errors="replace", check=True,
                    )
                    self.send_json(200, json.loads(layout.stdout))
                elif url.path == "/api/source":
                    name = parse_qs(url.query, max_num_fields=1).get("file", [""])[0]
                    source = sources.get(name)
                    if source is None:
                        self.send_json(404, {"error": "Không có tệp source này trong bản mô phỏng."})
                    else:
                        self.send_json(200, source)
                elif url.path == "/api/replay/can":
                    with trace_path.open("rb") as trace:
                        result = subprocess.run(
                            [str(simulator), "--inspect"], stdin=trace, capture_output=True, timeout=10,
                            encoding="utf-8", errors="replace", check=True,
                        )
                    try:
                        steps = [json.loads(line) for line in result.stdout.splitlines()]
                    except json.JSONDecodeError as error:
                        raise RuntimeError("Không đọc được output của bộ mô phỏng CAN.") from error
                    self.send_json(200, {"steps": steps})
                elif url.path == "/api/replay/drivers":
                    if driver is None:
                        self.send_json(501, {"error": "Demo Crypto driver cần Windows CNG."})
                        return
                    try:
                        temperature, enabled = read_driver_input(url.query)
                    except ValueError:
                        self.send_json(400, {"error": "Nhập nhiệt độ −40…125 °C và cờ bật 0 hoặc 1."})
                        return
                    result = subprocess.run(
                        [str(driver), str(temperature), str(enabled)],
                        capture_output=True, timeout=10, encoding="utf-8", errors="replace", check=True,
                    )
                    self.send_json(200, {"lines": result.stdout.splitlines()})
                else:
                    self.send_json(404, {"error": "Không tìm thấy đường dẫn."})
            except subprocess.CalledProcessError as error:
                self.send_json(500, {"error": error.stderr.strip() or f"Exit code {error.returncode}."})
            except ValueError:
                self.send_json(400, {"error": "Tham số HTTP không hợp lệ."})
            except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
                self.send_json(500, {"error": str(error)})

        def do_POST(self) -> None:
            if not self.check_local_request():
                return
            url = urlsplit(self.path)
            if url.path.startswith("/api/live/"):
                try:
                    self.handle_live(url.path, url.query)
                except ValueError as error:
                    self.send_json(400, {"error": str(error)})
                except (OSError, RuntimeError) as error:
                    self.send_json(500, {"error": str(error)})
                return
            if url.path == "/api/tests":
                self.run_tests()
            else:
                self.send_json(404, {"error": "Không tìm thấy đường dẫn."})

        def handle_live(self, path: str, query: str) -> None:
            if path == "/api/live/can":
                commands = [
                    line.partition("#")[0].strip()
                    for line in trace_path.read_text(encoding="ascii").splitlines()
                ]
                commands = [command for command in commands if command]
                token = runs.open([str(simulator), "--walk"], commands, True)
                self.send_json(200, {"id": token, "schedule": commands})
            elif path == "/api/live/drivers":
                if driver is None:
                    self.send_json(501, {"error": "Demo Crypto driver cần Windows CNG."})
                    return
                temperature, enabled = read_driver_input(query)
                fixture = ROOT / "scenarios" / "drivers.expected"
                stages = [""] * len(fixture.read_text(encoding="ascii").splitlines())
                token = runs.open([str(driver), "--walk", str(temperature), str(enabled)], stages, False)
                self.send_json(200, {"id": token, "schedule": stages})
            elif path == "/api/live/boot":
                if boot is None:
                    self.send_json(501, {"error": "Demo boot cần Windows CNG."})
                    return
                scenario = parse_qs(query, max_num_fields=1).get("scenario", ["trial"])[0]
                if scenario not in BOOT_MODES:
                    raise ValueError("Kịch bản boot không hợp lệ.")
                if scenario in ("maintenance", "recovery"):
                    schedule = [*BOOT_STAGES[:3], "recovery"]
                else:
                    schedule = BOOT_ROLLBACK_STAGES if scenario == "rollback" else BOOT_STAGES
                token = runs.open([str(boot), "--walk", scenario], [""] * len(schedule), True)
                self.send_json(200, {"id": token, "schedule": schedule})
            elif path in ("/api/live/step", "/api/live/mark", "/api/live/close"):
                fields = parse_qs(query, max_num_fields=3)
                token = fields.get("id", [""])[0]
                if path.endswith("/close"):
                    runs.close(token)
                    self.send_json(200, {"closed": True})
                    return
                run = runs.get(token)
                if run is None:
                    self.send_json(404, {"error": "Phiên mô phỏng đã hết hạn. Hãy chạy lại."})
                    return
                index = int(fields.get("index", ["-1"])[0])
                cursor = int(fields.get("cursor", ["-1"])[0]) if path.endswith("/mark") else None
                self.send_json(200, run.advance(index, cursor))
            else:
                self.send_json(404, {"error": "Không tìm thấy đường dẫn."})

        def run_tests(self) -> None:
            if not test_lock.acquire(blocking=False):
                self.send_json(409, {"error": "Bộ test đang chạy."})
                return
            try:
                result = subprocess.run(
                    test_command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    encoding="utf-8", errors="replace", timeout=120, check=False,
                )
                self.send_json(200, {"exitCode": result.returncode, "log": result.stdout})
            except (OSError, subprocess.TimeoutExpired) as error:
                self.send_json(500, {"error": str(error)})
            finally:
                test_lock.release()

    with LabServer(("127.0.0.1", port), Handler) as server:
        print(f"AUTOSAR Lab http://127.0.0.1:{server.server_address[1]}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            runs.reap(all_runs=True)
