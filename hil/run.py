"""編譯成 build/t.elf、燒錄、收回輸出、核對後照實回傳結束碼。核對不過一律不算結果。在 Windows 的 Python 執行。"""
import os, re, struct, subprocess, sys, time
import serial, serial.tools.list_ports
elf, ident = "build/t.elf", sys.argv[1]
SN = os.environ["HIL_SN"]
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

port = next((p.device for p in serial.tools.list_ports.comports() if p.serial_number and p.serial_number.lstrip("0") == SN and
             ("MI_00" in p.hwid or p.location and p.location.endswith(".0"))), None) or os.environ.get("HIL_PORT")
if not port: die("找不到板子的序列埠")
p = subprocess.run([os.environ["HIL_CC"], *sys.argv[2:], "-o", elf], capture_output=True, text=True, errors="replace")
if p.returncode: die(p.stdout + p.stderr)
if p.stderr.strip(): print(p.stderr, file=sys.stderr)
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
