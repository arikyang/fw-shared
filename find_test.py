#!/usr/bin/env python3
"""find 自己的測試。題目是三個產品需求文件的原句，加上查不到、版本太舊、連不上等情況。"""
import os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENV = {**os.environ, "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_SYSTEM": "/dev/null",
       **{f"GIT_{w}_{k}": "t@t" for w in ("AUTHOR", "COMMITTER") for k in ("NAME", "EMAIL")},
       "GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "protocol.file.allow", "GIT_CONFIG_VALUE_0": "always"}
SENTENCES = [
    ("cmdline", "0x08 或 0x7F 刪除前一個字元，沒有字元可刪時忽略"),
    ("cmdline", "一行最多 63 個字元（不含結尾），超過時整行作廢"),
    ("cmdline", "單字以一個以上的空白分隔，行首與行尾空白忽略"),
    ("cmdline", "數值只接受十進位整數，前面可有一個 + 或 -"),
    ("cmdline", "命令以 CR 或 LF 結尾，空命令忽略。0x08 或 0x7F 為倒退鍵"),
    ("nvmcfg", "寫入期間任何時刻斷電，重新上電後所有設定必須是全部舊值或全部新值"),
    ("nvmcfg", "從未保存過時使用預設值"),
    ("nvmcfg", "保存途中任何一個位元組都可能遇到斷電"),
    ("periodic", "每 interval ms 讀一次 adc_read()，第一次在上電後 interval ms"),
    ("periodic", "millis() 會溢位歸零，長時間運作不可受影響"),
    ("periodic", "每 telem ms 產生一筆，修改 telem 後，從修改當下重新計時"),
    ("crc16", "CRC 為 CRC-16/CCITT-FALSE（多項式 0x1021，初值 0xFFFF，不反轉，不做最後 XOR）"),
    ("crc16", "CRC 為 CRC-16/MODBUS（多項式 0x8005，反轉輸入與輸出，初值 0xFFFF）"),
    ("frame", "封包：A5、長度 03、seq、回報值低位元組、高位元組、CRC 高位元組、CRC 低位元組"),
    ("bytepack", "最小值、最大值、平均值（各 16 位元，低位元組在前）"),
    ("fifo", "待送佇列最多 8 筆。滿的時候丟棄最舊的一筆，保留最新資料"),
    ("arq", "送出後 200 ms 沒收到 ACK 就重送，再等 400 ms 重送，仍沒有 ACK 就放棄這筆"),
    ("arq", "retry until acknowledged"), ("fifo", "ring buffer"), ("nvmcfg", "save settings to flash"),
    ("periodic", "timer interval"), ("crc16", "checksum"), ("cmdline", "UART console"), ("frame", "packet header"),
]
AVERAGE = "/* Moving average of the last samples. */\nstatic int window_sum;\nint average_add(int v)\n{\n    return window_sum += v;\n}\n"
bad = 0


def git(repo, *args):
    p = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, env=ENV)
    assert p.returncode == 0, p.stderr


def repo(path, files):
    path.mkdir(exist_ok=True)
    git(path, "init", "-q", "-b", "main")
    write(path, files)


def write(path, files):
    for f, text in files.items():
        (path / f).parent.mkdir(parents=True, exist_ok=True)
        (path / f).write_text(text)
    git(path, "add", "-A")
    git(path, "commit", "-q", "-m", "x")


def find(at, *query):
    p = subprocess.run([str(HERE / "find"), *query], cwd=at, capture_output=True, text=True, env=ENV)
    return p.returncode, p.stdout + p.stderr


def expect(title, ok, out=""):
    global bad
    bad += not ok
    print("ok  " if ok else "BAD ", title)
    if not ok:
        print("      " + out.strip().replace("\n", "\n      "))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    lib, a, b = tmp / "lib", tmp / "A", tmp / "B"
    lib.mkdir()
    shutil.copytree(HERE / "modules", lib / "modules")
    repo(lib, {"products.txt": "A  ../A\n  x  要跑\nB  ../B\n"})
    repo(a, {"src/app.c": '#include "arq.h"\nint app_step(void)\n{\n    return 0;\n}\n'})
    repo(b, {"src/filter.c": AVERAGE, "src/crc16.h": "int crc(void);\n", "src/crc16.c": '#include "crc16.h"\nint crc(void)\n{\n    return 0;\n}\n'})
    for p in (a, b):
        git(p, "submodule", "add", "-q", "../lib", "shared")
        git(p, "commit", "-q", "-m", "shared")

    names = {d.name for d in (HERE / "modules").iterdir()}
    for want, sentence in SENTENCES:
        code, out = find(a, sentence)
        near = re.findall(r"^■ (\w+)　", out, re.M)
        expect(f"{want}　←　{sentence}", code == 0 and want in near, f"找到 {near}")
    code, out = find(a)
    expect("不給關鍵字，列出全部模組", code == 0 and all(f"    {m}　" in out for m in names), out)
    write(lib, {"hil/run.py": '#!/usr/bin/env python3\n"""共用工具：燒到開發板\n\n用法……"""\n', "hil/other.py": "x = '共用工具：不是在開頭的一行'\n",
                "flash.sh": "#!/bin/sh\n# 共用工具：更新韌體\n"})
    for query in ([], ["藍牙配對"]):
        code, out = find(a, *query)
        expect(f"每次都列出共用工具：{query}", "    hil/run.py　燒到開發板\n" in out and "    flash.sh　更新韌體\n" in out and "other.py" not in out, out)
    code, out = find(a, "藍牙配對")
    expect("查不到時，全部模組還是會列出來，並提醒換說法", "沒有比對到" in out and all(re.search(rf"[ ■]{m}　", out) for m in names), out)
    code, out = find(a, "moving average")
    expect("找到別的產品寫過、還沒共用的程式", "B src/filter.c　average_add" in out, out)
    code, out = find(a, "retry ack")
    expect("告訴你誰用過，可以參考", "用法可參考　A src/app.c" in out, out)
    code, out = find(a, "checksum")
    expect("產品自己有一份同名的，不能算在用共用模組", "B 自己有一份 crc16" in out and "用法可參考" not in out, out)
    write(lib, {"products.txt": "A  ../A\n  x  要跑\nB  ../B\nD  ../D　程式：*.c fw/\n"})
    repo(tmp / "D", {"top.c": "int blink_led(void)\n{\n    return 0;\n}\n", "fw/motor.c": "int spin_motor(void)\n{\n    return 0;\n}\n"})
    for word, at in (("blink", "D top.c"), ("motor", "D fw/motor.c")):
        code, out = find(a, word)
        expect(f"程式不在 src/ 的產品，登記位置後也查得到：{at}", f"{at}　" in out, out)
    write(lib, {"modules/newmod/README.md": "# newmod\n\n- **做什麼**　藍牙配對\n", "modules/newmod/newmod.h": "int pair(void);\n"})
    code, out = find(a, "藍牙配對")
    expect("產品鎖在舊版，也查得到最新的模組", "■ newmod　藍牙配對" in out, out)
    b.rename(tmp / "gone")
    code, out = find(a, "retry")
    expect("有產品取不到時要說出來", code == 0 and "B 取不到" in out, out)
    lib.rename(tmp / "gone2")
    code, out = find(a, "retry")
    expect("共用庫連不上時，用本機的版本並說出來", code == 0 and "共用庫連不上" in out and "■ arq" in out, out)
    repo(tmp / "C", {"a.txt": ""})
    code, out = find(tmp / "C", "retry")
    expect("沒有共用庫時，不能說成沒有找到", code != 0 and "找不到共用庫" in out, out)

print("全部符合預期" if not bad else f"{bad} 題不符預期")
sys.exit(bool(bad))
