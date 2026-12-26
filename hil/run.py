#!/usr/bin/env python3
"""共用工具：把測試燒到實機（PCA10100 開發板，nRF52833）執行，再收回結果

用法，在產品或共用庫的 repo 裡，從 WSL 執行：

  HIL=1 make run T=測試檔                    跑一個測試
  HIL=1 CHECK_TIMEOUT=100 shared/check      整套檢查改在實機上跑（共用庫裡是 ./check）

支援的硬體：只有 nRF52833，J-Link 燒錄，序列埠 TX 在 P0.06。晶片不對會停下來，不會燒。
不適合：其他晶片、DFU、真的斷電、無線、即時的時序與中斷。
注意：會覆寫板子上的程式，並用到最後兩頁 Flash。產品的 repo 要有 vendor/hil.c，沒有的話 HIL=1 還是跑模擬。

環境變數（用 WSLENV=HIL_PY:HIL_CC:HIL_SN 傳給 Windows）：
  HIL_PY       Windows 的 python，要有 pyserial
  HIL_CC       arm-none-eabi-gcc 的 Windows 路徑
  HIL_SN       J-Link 序號，燒哪一塊板子由它決定
  HIL_PORT     選填，找不到序列埠時自己指定
  HIL_TIMEOUT  選填，等幾秒，預設 55
Windows 要裝 nrfjprog。暫存目錄要放在 Linux 端。

結束碼：測試自己的結束碼；90 表示沒有結果（原因會印出來），不能當成通過或失敗。
"""
import os, re, struct, subprocess, sys, time
if {"-h", "--help"} & set(sys.argv[1:]) or len(sys.argv) < 3:       # 不需要 pyserial 也看得到
    sys.exit(print(__doc__))
import serial, serial.tools.list_ports
PART = "00052833"                                   # FICR INFO.PART，這份啟動程式只能用在這顆
elf, ident = "build/t.elf", sys.argv[1]
SN = os.environ.get("HIL_SN", "")
LIMIT = float(os.environ.get("HIL_TIMEOUT", "55"))

def die(why):
    print(why); sys.exit(90)

def to_hex(path):                                   # ELF 的 LOAD 區段轉成 Intel HEX
    e = open(path, "rb").read(); out = []
    phoff, = struct.unpack_from("<I", e, 28); size, num = struct.unpack_from("<HH", e, 42)
    def rec(kind, addr, d):
        r = bytes([len(d), addr >> 8 & 255, addr & 255, kind]) + d
        out.append(":" + (r + bytes([-sum(r) & 255])).hex().upper())
    for i in range(num):
        t, off, _, pa, n = struct.unpack_from("<IIIII", e, phoff + i * size)
        if t != 1 or not n: continue
        n += -n % 4; d = e[off:off + n]; hi = None
        for k in range(0, len(d), 16):
            a = pa + k
            if a >> 16 != hi: hi = a >> 16; rec(4, 0, struct.pack(">H", hi))
            rec(0, a & 0xFFFF, d[k:k + 16])
    out.append(":00000001FF")
    h = path[:-4] + ".hex"; open(h, "w").write("\n".join(out) + "\n"); return h

def nrfjprog(*a):
    p = subprocess.run(["nrfjprog", "-s", SN, "-f", "NRF52", *a], capture_output=True, text=True, timeout=40, errors="replace")
    if p.returncode: die("nrfjprog 失敗：" + (p.stdout + p.stderr).strip().replace("\n", " ")[:140])
    return p.stdout

if not SN or not os.environ.get("HIL_CC"): die(f"沒有設定 HIL_SN 或 HIL_CC，用法執行 python3 {sys.argv[0]} --help")

port = next((p.device for p in serial.tools.list_ports.comports() if p.serial_number and p.serial_number.lstrip("0") == SN and
             ("MI_00" in p.hwid or p.location and p.location.endswith(".0"))), None) or os.environ.get("HIL_PORT")
if not port: die("找不到板子的序列埠")
p = subprocess.run([os.environ["HIL_CC"], *sys.argv[2:], "-o", elf], capture_output=True, text=True, errors="replace")
if p.returncode: die(p.stdout + p.stderr)
if p.stderr.strip(): print(p.stderr, file=sys.stderr)
part = re.search(r"0x10000100: *([0-9A-Fa-f]{8})", nrfjprog("--memrd", "0x10000100", "--n", "4"))
if not part or part[1] != PART: die(f"晶片不對：這支工具只支援 nRF52833，讀到 {part[1].lstrip('0') if part else '不明'}。沒有燒錄")
nrfjprog("--program", to_hex(elf), "--sectorerase", "--verify")
with serial.Serial(port, 1000000, timeout=0.05) as s:
    try: s.set_buffer_size(rx_size=1 << 20)
    except Exception: pass
    s.reset_input_buffer(); nrfjprog("--reset")
    buf, end, stop = b"", None, time.time() + LIMIT
    while time.time() < stop and not end:
        buf += s.read(65536)
        end = re.search(rb"\nHIL-END ([0-9a-f]{8}) (-?\d+) (\d+) ([0-9a-f]{8}) (\d+) (\d+) (\d+)\n", buf[-400:])
start = re.search(rb"\nHIL-START " + ident.encode() + rb"\n", buf)
if not start: die(f"板子沒有回報開始（收到 {len(buf)} 位元組）")
body = buf[start.end():]
if not end: sys.stdout.buffer.write(body); sys.stdout.flush(); die("\n板子逾時")
body = body[:body.rindex(b"\nHIL-END ")]
fnv = 2166136261
for c in body: fnv = (fnv ^ c) * 16777619 & 0xFFFFFFFF
if end[1].decode() != ident or len(body) != int(end[3]) or fnv != int(end[4], 16):
    if os.environ.get("HIL_DEBUG"): open("build/bad.bin", "wb").write(buf)
    die(f"輸出不完整：收到 {len(body)}，應為 {int(end[3])} 位元組")
sys.stdout.buffer.write(body)
print(f"HIL 抹除 {end[5].decode()} 次　Flash 用法錯誤 {end[7].decode()}")
if int(end[7]): die("Flash 用法錯誤")
sys.exit(int(end[2]) & 255)
