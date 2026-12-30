"""Compare playback and timeline cost on an interactive Windows desktop using silent local media."""

import argparse
import ctypes as c
import ctypes.wintypes as wt
import json
import os
import subprocess
import time
from pathlib import Path

import psutil

u = c.windll.user32
k = c.windll.kernel32
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
rate = c.c_int64()
k.QueryPerformanceFrequency(c.byref(rate))


def now():
    a = c.c_int64()
    k.QueryPerformanceCounter(c.byref(a))
    return a.value


pdh = c.windll.pdh


class Counter(c.Structure):
    _fields_ = [("name", wt.LPWSTR), ("status", wt.DWORD), ("value", c.c_double)]


class GPU:
    # English counters work on localized Windows. Missing GPU counters give null.
    # Each instance represents one engine or adapter. Sum memory, keep the busiest engine.
    def __init__(self, pid):
        self.filter = "pid_" + str(pid) + "_"
        self.handles = []
        self.q = c.c_void_p()
        if pdh.PdhOpenQueryW(None, None, c.byref(self.q)):
            raise OSError("Cannot open PDH query")
        for path in (
            r"\GPU Engine(*)\Utilization Percentage",
            r"\GPU Process Memory(*)\Dedicated Usage",
            r"\GPU Process Memory(*)\Shared Usage",
        ):
            h = c.c_void_p()
            self.handles.append(None if pdh.PdhAddEnglishCounterW(self.q, path, 0, c.byref(h)) else h)
        pdh.PdhCollectQueryData(self.q)

    def stats(self):
        pdh.PdhCollectQueryData(self.q)
        result = []
        for h in self.handles:
            if h is None:
                result.append(None)
                continue
            size = wt.DWORD()
            n = wt.DWORD()
            pdh.PdhGetFormattedCounterArrayW(h, 512, c.byref(size), c.byref(n), None)
            buf = c.create_string_buffer(size.value)
            v = []
            if size.value and not pdh.PdhGetFormattedCounterArrayW(h, 512, c.byref(size), c.byref(n), buf):
                for item in (Counter * n.value).from_buffer(buf):
                    if item.name.startswith(self.filter) and item.status <= 1:
                        v.append(item.value)
            result.append((max(v) if len(result) == 0 else sum(v) / 1048576) if v else None)
        return result

    def __del__(self):
        if self.q:
            pdh.PdhCloseQuery(self.q)


def measure(exe, src, secs, drag):
    start = now()
    proc = subprocess.Popen([str(exe.resolve()), str(src.resolve())])
    ps = psutil.Process(proc.pid)
    h = 0
    try:
        while (now() - start) / rate.value < 6:
            if not h:
                a = 0
                while True:
                    a = u.FindWindowExW(0, a, "LightPreview.View", None)
                    if not a:
                        break
                    pid = wt.DWORD()
                    u.GetWindowThreadProcessId(a, c.byref(pid))
                    if pid.value == proc.pid:
                        h = a
                        break
            if h and u.IsWindowVisible(h) and u.IsWindowVisible(u.GetDlgItem(h, 118)):
                break
            time.sleep(0.002)
        else:
            raise ValueError("not ready")
        show = round(1000 * (now() - start) / rate.value, 1)
        time.sleep(0.5)
        r = wt.RECT()
        u.GetClientRect(h, c.byref(r))
        dpi = u.GetDpiForWindow(h) / 96
        x, y = round(200 * dpi), r.bottom - round(22 * dpi)
        right = r.right - round(140 * dpi)
        if drag and right <= x:
            raise ValueError("Timeline too narrow")
        if drag:
            u.PostMessageW(h, 513, 1, x + (y << 16))
        gpu = GPU(proc.pid)
        util = []
        t0 = time.monotonic()
        c0 = sum(ps.cpu_times()[:2])
        mem = []
        n = 0
        while time.monotonic() - t0 < secs:
            if drag:
                f = (time.monotonic() - t0) / secs
                u.PostMessageW(h, 512, 1, int(x + (right - x) * f) + (y << 16))
            if (time.monotonic() - t0) > 0.5 * (1 + len(util)):
                util.append(gpu.stats())
            if n % 5 == 0:
                mem.append(ps.memory_info().private / 1048576)
            time.sleep(0.01 if drag else 0.032)
            n += 1
        if drag:
            u.PostMessageW(h, 514, 0, right + (y << 16))
            time.sleep(0.35)
        cpu = (sum(ps.cpu_times()[:2]) - c0) / (time.monotonic() - t0) * 100 / os.cpu_count()
        gpu_percent, dedicated, shared = [
            round(sum(v) / len(v), 2) if all(x is not None for x in v) else None for v in zip(*util)
        ]
        print(
            json.dumps(
                dict(
                    executable=str(exe),
                    sample=src.name,
                    drag=drag,
                    controls_ms=show,
                    cpu_percent=round(cpu, 3),
                    private_mib=round(sum(mem) / len(mem), 1),
                    peak_private_mib=round(max(mem), 1),
                    gpu_percent=gpu_percent,
                    dedicated_mib=dedicated,
                    shared_mib=shared,
                )
            ),
            flush=True,
        )
    finally:
        if h and proc.poll() is None:
            u.PostMessageW(h, 16, 0, 0)
        try:
            proc.wait(timeout=8)
        except subprocess.TimeoutExpired:
            proc.terminate()
            proc.wait(timeout=5)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("media", type=Path, nargs="+", help="Silent local samples")
    parser.add_argument(
        "--exe", type=Path, default=Path(__file__).resolve().parents[1] / "build" / "LightPreview.exe"
    )
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--seconds", type=float, default=2.5)
    parser.add_argument("--drag", action="store_true", help="Drag over the timeline for each run")
    args = parser.parse_args()
    if not (1 <= args.runs <= 100 and 1 <= args.seconds <= 120):
        parser.error("Choose 1-100 runs of 1-120 seconds")
    versions = [args.baseline, args.exe] if args.baseline else [args.exe]
    if not all(path.is_file() for path in versions + args.media):
        parser.error("Missing executable or media file")
    for i in range(args.runs):
        for src in args.media:
            for exe in (versions[::-1] if i % 2 else versions):
                measure(exe, src, args.seconds, args.drag)


if __name__ == "__main__":
    main()
