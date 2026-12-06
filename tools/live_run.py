"""Keep a native simulator paused between requests from the lab."""

from __future__ import annotations

from contextlib import suppress
import json
from queue import Empty, SimpleQueue
import secrets
import subprocess
from threading import Lock, Thread
import time


class LiveRun:
    def __init__(self, command: list[str], inputs: list[str], inspect: bool):
        self.inputs = inputs
        self.inspect = inspect
        self.events: list[tuple[object, list]] = []
        self.calls: list[dict] = []
        self.tx: list[dict] = []
        self.lock = Lock()
        self.touched = time.monotonic()
        self.lines: SimpleQueue[str | None] = SimpleQueue()
        self.closed = False
        self.process = subprocess.Popen(
            command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            bufsize=1, encoding="utf-8", errors="replace",
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        self.reader = Thread(target=self.read_output, daemon=True)
        self.reader.start()

    def read_output(self) -> None:
        try:
            with self.process.stdout as output:
                for line in output:
                    self.lines.put(line.rstrip("\r\n"))
        finally:
            self.lines.put(None)

    def read_checkpoint(self, index: int) -> dict | None:
        command = self.inputs[index] if not self.calls else ""
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()
        while True:
            line = self.lines.get(timeout=8)
            if line is None:
                raise RuntimeError("Tiến trình dừng trước khi gửi kết quả của bước.")
            if line.startswith("@CALL "):
                mark = json.loads(line[len("@CALL "):])
                self.calls.append(mark)
                return mark
            if line.startswith("@TX "):
                self.tx.append(json.loads(line[len("@TX "):]))
            elif not line.startswith("@TRACE "):
                break
        if self.inspect:
            event = json.loads(line)
            event.pop("calls", None)
            event["tx"] = self.tx
        elif line.startswith("Driver loop failed."):
            raise RuntimeError(line)
        else:
            event = line

        if index + 1 == len(self.inputs):
            self.process.stdin.close()
            if self.process.wait(timeout=3) != 0:
                raise RuntimeError("Tiến trình mô phỏng báo lỗi khi kết thúc.")
            self.closed = True
        self.events.append((event, self.calls))
        self.calls = []
        self.tx = []
        return None

    def advance(self, index: int, cursor: int | None = None) -> dict:
        with self.lock:
            self.touched = time.monotonic()
            if not 0 <= index < len(self.inputs) or index > len(self.events):
                raise ValueError("Bước mô phỏng không còn hợp lệ.")
            completed = index < len(self.events)
            calls = self.events[index][1] if completed else self.calls
            if cursor is not None:
                if not 0 <= cursor <= len(calls):
                    raise ValueError("Mốc source không đúng thứ tự.")
                if cursor < len(calls):
                    return {"index": index, "cursor": cursor, "call": calls[cursor]}
            if not completed:
                if self.closed:
                    raise RuntimeError("Tiến trình mô phỏng đã dừng. Hãy chạy lại kịch bản.")
                try:
                    while (mark := self.read_checkpoint(index)) is not None:
                        if cursor is not None:
                            return {"index": index, "cursor": cursor, "call": mark}
                except (OSError, Empty, subprocess.TimeoutExpired, json.JSONDecodeError, RuntimeError) as error:
                    self.shutdown()
                    raise RuntimeError(str(error) or "Quá thời gian chờ kết quả từ mô phỏng C.") from error
            event, calls = self.events[index]
            return {"index": index, "event": event, "calls": calls, "done": index + 1 == len(self.inputs)}

    def shutdown(self) -> None:
        self.closed = True
        if self.process.poll() is None:
            with suppress(ProcessLookupError):
                self.process.kill()
        with suppress(OSError):
            self.process.stdin.close()
        self.process.wait()

    def close(self) -> None:
        with self.lock:
            if not self.closed:
                self.shutdown()


class LiveRuns:
    def __init__(self):
        self.lock = Lock()
        self.runs: dict[str, LiveRun] = {}

    def open(self, command: list[str], inputs: list[str], inspect: bool) -> str:
        self.reap()
        with self.lock:
            if len(self.runs) >= 12:
                raise RuntimeError("Có quá nhiều phiên mô phỏng. Hãy đóng bớt tab rồi thử lại.")
            token = secrets.token_hex(16)
            self.runs[token] = LiveRun(command, inputs, inspect)
            return token

    def get(self, token: str) -> LiveRun | None:
        with self.lock:
            return self.runs.get(token)

    def close(self, token: str) -> None:
        with self.lock:
            run = self.runs.pop(token, None)
        if run is not None:
            run.close()

    def reap(self, all_runs: bool = False) -> None:
        cutoff = time.monotonic() - 1800
        with self.lock:
            expired = [token for token, run in self.runs.items() if all_runs or run.touched < cutoff]
            runs = [self.runs.pop(token) for token in expired]
        for run in runs:
            run.close()
