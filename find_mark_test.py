#!/usr/bin/env python3
"""find 列出「可共用：」的測試：別的產品標了，就算關鍵字比不到也要看得到。"""
import os, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENV = {**os.environ, "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_SYSTEM": "/dev/null",
       **{f"GIT_{w}_{k}": "t@t" for w in ("AUTHOR", "COMMITTER") for k in ("NAME", "EMAIL")}}
bad = 0


def repo(path, files):
    for f, text in files.items():
        (path / f).parent.mkdir(parents=True, exist_ok=True)
        (path / f).write_text(text)
    for args in (("init", "-q", "-b", "main"), ("add", "-A"), ("commit", "-q", "-m", "x")):
        subprocess.run(["git", "-C", str(path), *args], check=True, env=ENV)


def expect(title, ok, out):
    global bad
    bad += not ok
    print("ok  " if ok else "BAD ", title)
    if not ok:
        print("      " + out.strip().replace("\n", "\n      "))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    repo(tmp / "lib", {"products.txt": "A  ../A\n", "modules/m/README.md": "# m\n\n- **做什麼**　x\n"})
    repo(tmp / "A", {
        "src/link.h": "#ifndef LINK_H\n#define LINK_H\n/*\n * 可共用：兩顆晶片之間分段傳輸；由呼叫端傳入收送函式\n */\n#endif\n",
        "src/led.c": "/* 可共用：閃燈；由呼叫端傳入腳位 */\nint led;\n",
        "cloud/roll.js": "// 可共用：分批推送\n",
        "src/late.c": "\n" * 20 + "/* 可共用：寫在太後面 */\n",
        "src/talk.c": 'const char *s = "可共用：不是註解";\n',
        "docs/a.md": "可共用：說明文件不算\n"})
    for query in ([], ["zzz"]):
        p = subprocess.run([str(HERE / "find"), *query], cwd=tmp / "lib", capture_output=True, text=True, env=ENV)
        out = p.stdout + p.stderr
        expect(f"列出標記，不管在哪個資料夾：{query}", p.returncode == 0 and all(x in out for x in (
            "    A src/link.h　兩顆晶片之間分段傳輸；由呼叫端傳入收送函式\n", "    A src/led.c　閃燈；由呼叫端傳入腳位\n", "    A cloud/roll.js　分批推送\n")), out)
        expect(f"不是開頭註解的不列：{query}", not any(x in out for x in ("寫在太後面", "不是註解", "說明文件不算")), out)
        expect(f"標題只印一次：{query}", out.count("標成可共用") == 1, out)

print("全部符合預期" if not bad else f"{bad} 題不符預期")
sys.exit(bool(bad))
