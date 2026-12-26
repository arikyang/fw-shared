#!/usr/bin/env python3
"""共用工具：請另一家的強模型挑規格與測試清單的漏洞（第二意見，用 Codex 的 GPT-6.3 Astra）

用法：

  run.py 規格.md                         找「照規格做，產品還是會出錯」的地方
  run.py 規格.md 測試清單.md [...]       對照規格，找測試清單漏掉或寫錯的地方
  run.py --only "改了哪裡" 規格.md [...]   規格大改後，只看改到的部分和受影響的段落

什麼時候用：規格談定時、測試清單寫好還沒寫程式時、規格大改時。平常寫程式和修 bug 不用。
不適合：決定能不能合併。它會漏，每次答案也可能不同。

注意：檔案內容會送到 OpenAI，並用掉登入帳號的額度。公司或客戶的文件要先問負責人。
只給它看指定的檔案。不要放已知的漏洞、模型或修改紀錄，否則它只是照抄答案。
審完要逐條對照原文。成立的先問人再改規格，並補成測試；測試才會每次重跑。

需要 Codex CLI 0.177.1 以上，已登入，而且 PATH 找得到 node（用 nvm 裝的，由腳本呼叫時要自己加）。選填的環境變數：
  CODEX           codex 的路徑，預設 codex
  REVIEW_MODEL    預設 gpt-6.3-astra。指揮的 agent 就是 OpenAI 的模型時，改找別家的，不用這支
  REVIEW_EFFORT   推理強度，預設 high
  REVIEW_TIMEOUT  最多等幾秒，預設 3600

回答印在畫面上。結束碼：0 有審完，不代表沒有問題；90 沒有結果，原因會印出來。
"""
import argparse, json, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

SPEC = """請審查目前資料夾裡的「{spec}」，這是一份規格。你是獨立審查者，工程師和其他 AI 之後會直接照著它實作。
任務：找出「完全照規格實作，產品仍然會出錯」的地方，包括自相矛盾、沒寫清楚以致合理的實作會出錯、以及沒考慮到的故障或事件順序。整份都要看。"""
TESTS = """請審查目前資料夾裡的測試清單：{tests}。它們是照規格「{spec}」寫的。你是獨立審查者，之後的程式只要通過這些測試就會被接受。
任務：對照規格，找出「程式做錯了，這些測試卻全部通過」的地方，包括規格有要求但沒有測到、測試把規格理解錯、以及沒測到的故障或事件順序。全部檔案都要看完。"""
RULES = """
規則：
- 只讀這個資料夾裡的檔案，不上網，不修改檔案。
- 文件已經自己列為待確認、待補、不在保證範圍的項目不算問題，除非你能指出它沒說到的具體後果。
- 不提文字潤飾、格式或一般性建議。不確定的可以列，但要標明把握程度。不要為了湊數而列。

每個問題請寫：編號與一句話標題；嚴重程度與把握程度（高／中／低）；依據的檔名、行號和引用原文；從正常狀態開始，一步一步寫到出錯的過程；應該補上或修改什麼，一到兩句。
依嚴重程度由高到低排列。用繁體中文（台灣）回答。"""


def die(why):
    print("沒有結果：" + why, file=sys.stderr)
    sys.exit(90)


def clean_dir():
    """Codex 會讀上層 git repo 的 AGENTS.md，所以暫存資料夾的上層不能有 .git。"""
    for base in (tempfile.gettempdir(), "/var/tmp"):
        base = Path(base).resolve()
        if base.is_dir() and not any((p / ".git").exists() for p in (base, *base.parents)):
            return tempfile.TemporaryDirectory(prefix="review-", dir=base)
    die("找不到上層沒有 .git 的暫存資料夾，用 TMPDIR 指定一個")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--only", default="", help="只看這次改到的部分")
    ap.add_argument("files", nargs="+", type=Path, help="第一個是規格，後面是測試清單")
    a = ap.parse_args()
    names = [f.name for f in a.files]
    for f in a.files:
        if not f.is_file():
            die(f"找不到 {f}")
    if len(set(names)) < len(names):
        die("檔名重複，先改成不同的名字")
    if {n.lower() for n in names} & {"agents.md", "agents.override.md"}:
        die("AGENTS.md 會被當成指示，不能拿來審")

    codex = os.environ.get("CODEX", "codex")
    try:
        v = subprocess.run([codex, "--version"], capture_output=True, text=True)
    except OSError:
        die(f"找不到 {codex}，安裝 Codex CLI 或設定 CODEX")
    if v.returncode:
        die(f"{codex} 執行失敗：{v.stderr.strip()[-300:]}")
    ver = v.stdout
    m = re.search(r"(\d+)\.(\d+)\.(\d+)", ver)
    if not m or tuple(map(int, m.groups())) < (0, 177, 1):
        die(f"Codex 版本是「{ver.strip()}」，需要 0.177.1 以上")

    prompt = (TESTS if a.files[1:] else SPEC).format(spec=names[0], tests="、".join(f"「{n}」" for n in names[1:]))
    if a.only:
        prompt += f"\n這次只審改到的部分，以及受它影響的段落：{a.only}"
    model, effort = os.environ.get("REVIEW_MODEL", "gpt-6.3-astra"), os.environ.get("REVIEW_EFFORT", "high")
    with clean_dir() as tmp, tempfile.TemporaryDirectory(prefix="review-out-") as out:
        for f in a.files:
            shutil.copyfile(f, Path(tmp) / f.name)
        answer = Path(out) / "answer.md"
        cmd = [codex, "exec", "-m", model, "--effort", effort, "-s", "read-only", "--skip-git-repo-check", "--ignore-user-config",
               "--ephemeral", "--no-subagents", "--web-search", "disabled", "--disable", "hooks", "--disable", "apps",
               "--disable", "plugins", "--json", "-C", tmp, "-o", str(answer), "-"]
        print(f"{model}（{effort}）審查中，可能要幾分鐘到十幾分鐘：{'、'.join(names)}", file=sys.stderr)
        try:
            p = subprocess.run(cmd, input=prompt + "\n" + RULES, capture_output=True, text=True, cwd=tmp,
                               timeout=float(os.environ.get("REVIEW_TIMEOUT", "3600")))
        except subprocess.TimeoutExpired:
            die("逾時")
        events = []
        for line in p.stdout.splitlines():
            try:
                events.append(json.loads(line))
            except ValueError:
                pass
        text = answer.read_text().strip() if answer.exists() else ""
        if p.returncode or not text or not any(e.get("type") == "turn.completed" for e in events):
            why = [str(e.get("message") or e.get("error")) for e in events if e.get("type") in ("error", "turn.failed")]
            die("\n".join(why) or p.stderr.strip()[-500:] or "沒有回答")
    print(text)
    # 唯讀沙箱擋不住讀別的檔案，所以列出它執行過的指令，由人或 agent 看有沒有偷看答案
    print("\n它執行過的指令，確認沒有讀到別的檔案：", file=sys.stderr)
    for e in events:
        item = e.get("item", {})
        if e.get("type") == "item.completed" and item.get("type") == "command_execution":
            print("  " + str(item.get("command")), file=sys.stderr)


main()
