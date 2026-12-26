#!/usr/bin/env python3
"""bsim.py 自己的測試：用假的模擬器與韌體，不需要 NCS。真的模擬器要另外跑。"""
import concurrent.futures as cf, os, re, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bsim

# 假的射頻模擬：正常時跑 0.4 秒就結束
PHY = '''#!/bin/sh
echo "$@"
[ "$PHY" = bad ] && { echo "bad option"; exit 1; }
[ "$PHY" = stuck ] && exec sleep 60
sleep 0.4
'''
DEV = '''#!/bin/sh
echo "$@"; pwd; echo "ID=$ID"
case "$MODE" in
  early) exit 0;;
  crash) echo "ASSERTION FAIL [0]"; sleep 0.6;;
  code) sleep 0.5; exit 3;;
  stay) echo $$ > pid; exec sleep 60;;
  *) sleep 0.6;;
esac
'''
bad = 0


def expect(title, ok, out=""):
    global bad
    bad += not ok
    print("ok  " if ok else "BAD ", title)
    if not ok:
        print("      " + str(out).strip().replace("\n", "\n      "))


def fails(why, **kw):
    try:
        return False, bsim.run(**kw)
    except bsim.Failed as e:
        return why in str(e), e


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp).resolve()
    bin = tmp / "ncs/tools/bsim/bin"
    bin.mkdir(parents=True)
    os.environ["NCS"] = str(tmp / "ncs")
    for name, text in (("bs_2G4_phy_v1", PHY), ("bs_device_2G4_WLAN_actmod", DEV), ("node", DEV)):
        (bin / name).write_text(text)
        (bin / name).chmod(0o755)
    node = bin / "node"
    base = dict(seconds=60, devices=[(node, {"ID": "7"}), (node, {}, ["-xo_drift=50e-6"]), (node, {})], links={(1, 0): 60, (1, 2): [(0, 60), (5, bsim.GONE)]})

    text = bsim.run(tmp / "a", noise=[(75, bsim.wifi(6, 50, 10, 40))], **base)
    phy, paths = (tmp / "a/phy.txt").read_text(), (tmp / "a/paths.txt").read_text()
    loss = lambda a, b: (Path(re.search(rf'^{a} {b} : "(.+)"$', paths, re.M)[1])).read_text()
    expect("用會受訊號強度影響的 modem", "-defmodem=BLE_simple" in phy, phy)
    expect("裝置數包含干擾源", "-D=4" in phy, phy)
    expect("有列的鏈路雙向相同，會隨時間變化", loss(0, 1) == loss(1, 0) == "0 60\n" and loss(1, 2) == loss(2, 1) == "0 60\n5000000 150\n", paths)
    expect("沒列的鏈路聽不到", loss(0, 2) == loss(2, 0) == "0 150\n", paths)
    expect("干擾到每一台", all(f"3 {i} : 75\n" in paths for i in range(3)), paths)
    expect("每一台用自己的資料夾，Flash 檔才不會共用", [str(tmp / f"a/dev{i}") in t for i, t in enumerate(text)] == [True] * 3, text)
    expect("環境變數只給那一台", "ID=7" in text[0] and "ID=7" not in text[1], text)

    expect("模擬器參數只給那一台", ["-xo_drift=50e-6" in t for t in text] == [False, True, False], text)

    with cf.ThreadPoolExecutor(2) as pool:
        list(pool.map(lambda d: bsim.run(tmp / d / "same", **base), "bc"))
    ids = {re.search(r"-s=(\S+)", (tmp / d / "same/phy.txt").read_text())[1] for d in "bc"}
    expect("同時跑的模擬編號不同，即使資料夾同名", len(ids) == 2, ids)

    for title, why, mode in (("有一台提早結束", "提早結束", "early"), ("有一台印出 ASSERT", "當掉", "crash"), ("有一台結束碼不是 0", "結束碼 3", "code")):
        os.environ["PHY"] = "stuck" if mode == "early" else ""      # 真的射頻模擬會一直等那一台
        ok, e = fails(why, out=tmp / mode, **{**base, "devices": [(node, {}), (node, {"MODE": mode}), (node, {})]})
        expect(f"{title}，不能當成跑完", ok, e)
    os.environ["PHY"] = "bad"
    expect("射頻模擬失敗，要說明原因", *fails("bad option", out=tmp / "d", **base))
    os.environ["PHY"] = "stuck"
    ok, e = fails("還沒跑完", out=tmp / "e", limit=1, **{**base, "devices": [(node, {"MODE": "stay"})] * 3})
    pids = [int((tmp / f"e/dev{i}/pid").read_text()) for i in range(3)]
    left = [p for p in pids if subprocess.run(["kill", "-0", str(p)], capture_output=True).returncode == 0]
    expect("卡住時會停下來，而且全部收掉", ok and not left, f"{e} {left}")
    del os.environ["PHY"]

    (tmp / "mine").mkdir()
    (tmp / "mine/keep.txt").write_text("x")
    bsim.run(tmp / "mine", **base)
    expect("不是自己建立的資料夾，裡面的檔案不刪", (tmp / "mine/keep.txt").exists())

out = subprocess.run([sys.executable, bsim.__file__, "--help"], capture_output=True, text=True, env={k: v for k, v in os.environ.items() if k != "NCS"})
expect("--help 不需要 NCS，也印得出陷阱", out.returncode == 0 and "BLE_simple" in out.stdout, out)

print("全部符合預期" if not bad else f"{bad} 題不符預期")
sys.exit(bool(bad))
