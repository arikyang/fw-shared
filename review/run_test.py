#!/usr/bin/env python3
"""review/run.py 自己的測試：用假的 codex，不連網路、不用額度。"""
import os, subprocess, sys, tempfile
from pathlib import Path

RUN = Path(__file__).resolve().parent / "run.py"
FAKE = r'''#!/usr/bin/env python3
import json, os, sys
a = sys.argv[1:]
if a == ["--version"] and os.environ["VER"] == "bad": sys.exit("env: node: No such file or directory")
if a == ["--version"]: sys.exit(print("codex-cli " + os.environ["VER"]))
log = os.environ["LOG"]
json.dump({"args": a, "prompt": sys.stdin.read(), "files": sorted(os.listdir(".")), "cwd": os.getcwd()}, open(log, "w"))
mode = os.environ["MODE"]
if mode == "nomodel": print(json.dumps({"type": "error", "message": "model not supported"})); sys.exit(1)
if mode != "empty": open(a[a.index("-o") + 1], "w").write("問題一")
print(json.dumps({"type": "item.completed", "item": {"type": "command_execution", "command": "cat spec.md"}}))
if mode != "cut": print(json.dumps({"type": "turn.completed"}))
'''
bad = 0


def expect(title, ok, out=""):
    global bad
    bad += not ok
    print("ok  " if ok else "BAD ", title)
    if not ok:
        print("      " + str(out).strip().replace("\n", "\n      "))


def run(*args, mode="ok", ver="0.180.0", git=False, **env):
    import json
    with tempfile.TemporaryDirectory(dir="/var/tmp") as tmp:
        tmp = Path(tmp)
        for name in ("spec.md", "bdd.md", "AGENTS.md", "secret.md", "sub/spec.md"):
            (tmp / name).parent.mkdir(exist_ok=True)
            (tmp / name).write_text(name)
        (tmp / "codex").write_text(FAKE)
        (tmp / "codex").chmod(0o755)
        (tmp / "t").mkdir()
        if git:
            (tmp / "t/.git").mkdir()
        env = {**os.environ, "CODEX": str(tmp / "codex"), "LOG": str(tmp / "log"), "MODE": mode, "VER": ver, "TMPDIR": str(tmp / "t"), **env}
        p = subprocess.run([sys.executable, str(RUN), *args], cwd=tmp, env=env, capture_output=True, text=True)
        log = json.loads((tmp / "log").read_text()) if (tmp / "log").exists() else None
        return p.returncode, p.stdout, p.stderr, log, str(tmp / "t")


code, out, err, log, tmp = run("spec.md")
expect("審規格：印出回答，結束碼 0", code == 0 and out == "問題一\n", out + err)
expect("只看得到指定的檔案", log["files"] == ["spec.md"], log)
expect("唯讀、不上網、不讀使用者設定", "read-only" in log["args"] and "disabled" in log["args"] and "--ignore-user-config" in log["args"], log)
expect("預設用 Astra、推理強度 high", log["args"][log["args"].index("-m") + 1] == "gpt-6.3-astra" and log["args"][log["args"].index("--effort") + 1] == "high", log)
expect("列出它執行過的指令", "cat spec.md" in err, err)
_, _, _, two, _ = run("spec.md", "bdd.md", "--only", "重送")
expect("審測試清單：兩份都給，題目不同", two["files"] == ["bdd.md", "spec.md"] and "測試清單：「bdd.md」" in two["prompt"] and "測試清單" not in log["prompt"], two)
expect("--only 寫進題目", "受它影響的段落：重送" in two["prompt"], two)
code, _, err, log, tmp = run("spec.md", git=True)
expect("暫存資料夾在 git repo 裡就換地方", code == 0 and not log["cwd"].startswith(tmp), str(log) + err)
for title, args, kw, why in [
    ("模型不能用", ["spec.md"], {"mode": "nomodel"}, "model not supported"),
    ("沒有回答", ["spec.md"], {"mode": "empty"}, "沒有回答"),
    ("做到一半中斷，不能當成審完", ["spec.md"], {"mode": "cut"}, "沒有結果"),
    ("Codex 太舊", ["spec.md"], {"ver": "0.170.0"}, "0.177.1"),
    ("Codex 跑不起來，例如找不到 node", ["spec.md"], {"ver": "bad"}, "node: No such file"),
    ("沒有 Codex", ["spec.md"], {"CODEX": "/no/codex"}, "找不到"),
    ("找不到檔案", ["no.md"], {}, "找不到 no.md"),
    ("檔名重複", ["spec.md", "sub/spec.md"], {}, "檔名重複"),
    ("AGENTS.md 不能審", ["AGENTS.md"], {}, "當成指示"),
]:
    code, out, err, _, _ = run(*args, **kw)
    expect(title + "：結束碼 90 並說明原因", code == 90 and why in err and not out, f"{code} {out} {err}")
sys.exit(bad > 0)
