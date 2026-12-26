#!/usr/bin/env python3
"""hil/run.py 自己的測試：不接板子，用假的 nrfjprog、編譯器與序列埠，確認硬體不對時不會燒。"""
import os, subprocess, sys, tempfile
from pathlib import Path

RUN = Path(__file__).resolve().parent / "run.py"
FAKE = '''#!/bin/sh
echo "$*" >> calls
case "$*" in *--memrd*) [ -n "$PART" ] || exit 1; echo "0x10000100: $PART   |..|";; esac
'''
SERIAL = '''import sys, types
def comports(): return [types.SimpleNamespace(serial_number="000123", hwid="MI_00", location="", device="COM9")]
class Serial:
    def __init__(self, *a, **k): self.sent = False
    def __enter__(self): return self
    def __exit__(self, *a): pass
    def reset_input_buffer(self): pass
    def read(self, n):
        if self.sent: return b""
        self.sent = True
        body, fnv = b"PASS x\\n", 2166136261
        for c in body: fnv = (fnv ^ c) * 16777619 & 0xFFFFFFFF
        return b"\\nHIL-START abcd1234\\n" + body + b"\\nHIL-END abcd1234 0 %d %08x 2 0 0\\n" % (len(body), fnv)
'''
bad = 0


def expect(title, ok, out):
    global bad
    bad += not ok
    print("ok  " if ok else "BAD ", title)
    if not ok:
        print("      " + out.strip().replace("\n", "\n      "))


def run(part, *args, **env):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        for name, text in {"bin/nrfjprog": FAKE, "py/serial/__init__.py": SERIAL, "py/serial/tools/__init__.py": "",
                           "py/serial/tools/list_ports.py": "from serial import comports\n"}.items():
            (tmp / name).parent.mkdir(parents=True, exist_ok=True)
            (tmp / name).write_text(text)
            (tmp / name).chmod(0o755)
        (tmp / "build").mkdir()
        (tmp / "build/t.elf").write_bytes(b"\x7fELF" + bytes(48))          # 沒有區段的空檔就夠了
        env = {**os.environ, "PATH": f"{tmp}/bin:{os.environ['PATH']}", "PYTHONPATH": f"{tmp}/py", "PART": part, "HIL_TIMEOUT": "3",
               "HIL_SN": "123", "HIL_CC": "true", **env}
        p = subprocess.run([sys.executable, str(RUN), *args], cwd=tmp, env=env, capture_output=True, text=True)
        calls = (tmp / "calls").read_text() if (tmp / "calls").exists() else ""
        return p.returncode, p.stdout + p.stderr, calls


code, out, calls = run("00052833", "abcd1234", "-O1")
expect("晶片正確：燒錄並收回結果", code == 0 and "PASS x" in out and "--program" in calls, out + calls)
for part, name in (("00052840", "nRF52840"), ("00052832", "nRF52832"), ("", "讀不到晶片")):
    code, out, calls = run(part, "abcd1234", "-O1")
    expect(f"{name}：說明原因、不燒錄、不算結果", code == 90 and out.strip() != "" and "Traceback" not in out and "--program" not in calls, out + calls)
for miss in ("HIL_SN", "HIL_CC"):
    code, out, calls = run("00052833", "abcd1234", "-O1", **{miss: ""})
    expect(f"沒有設定 {miss}：說明原因、不燒錄", code == 90 and miss in out and not calls, out + calls)
code, out, calls = run("00052833", "--help", PYTHONPATH="")
expect("--help 不需要板子也不需要 pyserial", code == 0 and "支援的硬體" in out and "HIL_SN" in out and not calls, out)

print("全部符合預期" if not bad else f"{bad} 題不符預期")
sys.exit(bool(bad))
