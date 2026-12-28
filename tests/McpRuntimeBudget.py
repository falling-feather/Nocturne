"""Compare idle stdio transports using an explicitly supplied synthetic library."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import queue
import subprocess
import threading
import time


class Memory(c.Structure):
    _fields_ = [("cb", w.DWORD), ("faults", w.DWORD)] + [
        (name, c.c_size_t) for name in (
            "peak_working", "working", "peak_paged", "paged", "peak_nonpaged",
            "nonpaged", "pagefile", "peak_pagefile", "private")]


class Process(c.Structure):
    _fields_ = [("size", w.DWORD), ("usage", w.DWORD), ("pid", w.DWORD),
                ("heap", c.c_size_t), ("module", w.DWORD), ("threads", w.DWORD),
                ("parent", w.DWORD), ("priority", w.LONG), ("flags", w.DWORD),
                ("name", w.WCHAR * 260)]


kernel = c.WinDLL("kernel32", use_last_error=True)
psapi = c.WinDLL("psapi", use_last_error=True)
kernel.OpenProcess.restype = w.HANDLE
kernel.CreateToolhelp32Snapshot.restype = w.HANDLE
kernel.CloseHandle.argtypes = [w.HANDLE]
kernel.GetProcessTimes.argtypes = [w.HANDLE] + [c.POINTER(w.FILETIME)] * 4
kernel.Process32FirstW.argtypes = [w.HANDLE, c.POINTER(Process)]
kernel.Process32NextW.argtypes = [w.HANDLE, c.POINTER(Process)]
psapi.GetProcessMemoryInfo.argtypes = [w.HANDLE, c.POINTER(Memory), w.DWORD]


def family(roots):
    table = {}
    handle = kernel.CreateToolhelp32Snapshot(2, 0)
    try:
        item = Process()
        item.size = c.sizeof(item)
        found = kernel.Process32FirstW(handle, c.byref(item))
        while found:
            table[item.pid] = item.parent
            found = kernel.Process32NextW(handle, c.byref(item))
    finally:
        kernel.CloseHandle(handle)
    selected = set(roots)
    while True:
        more = {pid for pid, parent in table.items() if parent in selected}
        if more <= selected:
            return selected & table.keys()
        selected |= more


def sample(pids):
    private = cpu = 0
    for pid in pids:
        handle = kernel.OpenProcess(0x1010, False, pid)
        if not handle:
            continue
        try:
            memory = Memory()
            memory.cb = c.sizeof(memory)
            if psapi.GetProcessMemoryInfo(handle, c.byref(memory), memory.cb):
                private += memory.private
            times = [w.FILETIME() for _ in range(4)]
            if kernel.GetProcessTimes(handle, *[c.byref(t) for t in times]):
                cpu += sum((t.dwHighDateTime << 32) | t.dwLowDateTime for t in times[2:]) / 1e7
        finally:
            kernel.CloseHandle(handle)
    return {"privateMiB": round(private / 1048576, 2), "cpuSeconds": cpu, "processes": len(pids)}


class Client:
    def __init__(self, executable, args):
        self.output = queue.Queue()
        self.process = subprocess.Popen([str(executable), *args], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                        creationflags=subprocess.CREATE_NO_WINDOW)
        def read():
            for line in self.process.stdout:
                self.output.put(json.loads(line))
        threading.Thread(target=read, daemon=True).start()
        self.id = 0

    def call(self, method, params):
        self.id += 1
        payload = {"jsonrpc": "2.0", "id": self.id, "method": method, "params": params}
        self.process.stdin.write(json.dumps(payload, ensure_ascii=False).encode() + b"\n")
        self.process.stdin.flush()
        reply = self.output.get(timeout=15)
        if reply.get("id") != self.id or "error" in reply or reply.get("result", {}).get("isError"):
            raise RuntimeError("Unexpected MCP response")
        return reply["result"]

    def close(self):
        self.process.stdin.close()
        self.process.wait(timeout=15)


def measure(executable, args, count):
    clients = []
    try:
        for _ in range(count):
            client = Client(executable, args)
            clients.append(client)
            client.call("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                      "clientInfo": {"name": "NocturneBudgetTest", "version": "1"}})
            client.call("tools/list", {})
        roots = {client.process.pid for client in clients}
        time.sleep(6)  # Exceeds the production five-second worker idle timeout.
        before = sample(family(roots))
        time.sleep(10)
        after = sample(family(roots))
        start = time.monotonic()
        clients[0].call("tools/call", {"name": "read_guide", "arguments": {}})
        return {"connections": count, "before": before, "after": after,
                "idleCpuSeconds": round(after["cpuSeconds"] - before["cpuSeconds"], 4),
                "coldReadGuideMs": round((time.monotonic() - start) * 1000, 1)}
    finally:
        for client in clients:
            client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--connections", type=int, default=16, choices=range(1, 33))
    options = parser.parse_args()
    scope = json.loads((options.fixture / "scope.json").read_text(encoding="utf-8-sig"))
    os.environ["NOCTURNE_ALLOW_TEST_PROFILE"] = "1"
    os.environ.pop("NOCTURNE_MCP_IDLE_MS", None)
    args = ["--mcp", "--style-library", scope["libraryId"], "--data-directory", str(options.fixture)]
    baseline = measure(options.baseline, args, options.connections)
    candidate = measure(options.candidate, args, options.connections)
    ratio = candidate["after"]["privateMiB"] / baseline["after"]["privateMiB"]
    result = {"baseline": baseline, "candidate": candidate,
              "idlePrivateReductionPercent": round((1 - ratio) * 100, 1),
              "scope": "Isolated synthetic library; aggregate private memory; ten-second idle CPU sample"}
    options.output.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False))
    if ratio >= 0.5 or candidate["after"]["processes"] != options.connections:
        raise SystemExit("Idle transport budget regression")


if __name__ == "__main__":
    main()
