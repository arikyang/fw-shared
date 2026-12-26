#!/usr/bin/env python3
"""共用工具：在 BabbleSim 上同時跑多台 BLE 韌體，可以控制斷訊與無線干擾。開頭列出模擬器與 Zephyr 的已知陷阱

先用 setup.sh 準備環境，設好 NCS。這個檔案是給測試腳本引用的：

  import sys; sys.path.insert(0, "shared/bsim"); import bsim
  text = bsim.run("build/run1", 60, [("gateway.exe", {}), ("node.exe", {"ID": "1"})],     # 跑 60 秒，第幾個就是第幾台
                  {(0, 1): [(0, 60), (20, 60), (20.000001, bsim.GONE), (30, bsim.GONE), (30.000001, 60)]},   # 20～30 秒收不到
                  noise=[(75, bsim.wifi(6, 50, 10, 40))])                                 # 10～40 秒有一台 Wi-Fi，占 50% 時間
  裝置可以再加第三項，是只給那一台的模擬器參數，例如 ("node.exe", {}, ["-xo_drift=50e-6"])。
  text[1] 是第 1 台印出的內容。模擬沒有跑完、有一台提早結束或印出 ASSERT、FATAL、panic，就丟出 bsim.Failed。

韌體要自己印出結果，再由腳本判斷。一定要另外確認故障真的發生了（例如真的有斷線），否則測試會白白通過。

這支工具已經避開的陷阱（自己另寫啟動腳本時要注意）
- 預設的 modem 訊號再弱都收得到，斷訊和干擾都沒有作用。要加 -defmodem=BLE_simple。
- 沒寫到的鏈路用預設衰減，等於每一台都聽得到每一台。這裡沒列的一律聽不到。
- 模擬的 Flash 存在目前資料夾的 flash.bin。多台或多次模擬會用到同一份，所以每一台要有自己的資料夾。
- 同時跑好幾個模擬時，模擬編號要不同，否則會接到別人的模擬裡。
- 射頻模擬結束後，有的程式不會自己結束，要收掉。

要在韌體處理的陷阱（NCS v3.4.3、SoftDevice Controller。升版後要重新確認）
- 模擬卡死、時間不再前進：加上 bsim_time.c，原因寫在裡面。
- L2CAP：對方一開始給 0 個 credit 時不要先送。Zephyr 會當成可以送，之後拿到 credit 也不會再繼續。等 tx.credits 大於 0 才送。
- L2CAP：控制訊息的通道也不要只給 1 個 credit（預設值）。連線間隔長的時候，剛送完一則，下一則要等 credit 回來，
  多花兩個以上的間隔。給 4 個左右。
- L2CAP：通道還沒真的斷開就清掉它的結構再用一次，計時器串列會壞掉，過一陣子才在別的地方當掉。清掉之前先檢查，還在用就當場停下來。
- L2CAP：不要靠 sent 通知來算還有幾包沒送完，斷線前後可能不會來，之後就再也不送了。改在 net_buf 被釋放時算。
- L2CAP：自己的 connected 還沒來，對方的資料可能就先到了。先給 0 個 credit，connected 之後再給。
- L2CAP：開通道的那一刻剛好斷線，Zephyr 會留下「等回覆」的計時器（rtx_work）。重用同一個通道前要先取消，否則之後會在別的地方當掉。
- 控制器待送封包的額度是全部連線共用的。太少時，一條不通的連線就會占滿，其他連線跟著停。
  調大 CONFIG_BT_CTLR_SDC_TX_PACKET_COUNT，連線越多要越大（9 條時用 10）。
- 同一台往上和往下的連線間隔相同時，時脈誤差會讓兩邊連續重疊好幾分鐘，吞吐大減。讓相鄰兩層的間隔差一點，例如 50 和 52.5 毫秒。
  模擬裡每台的時脈預設完全一樣，看不到這個問題，要用 -xo_drift 給每台不同的誤差。
- BLE 的 callback 在別的執行緒，只把事情放進佇列，由主迴圈處理。

只在模擬中成立，不能代替實機的有：Coded PHY 的距離、真的吞吐與耗電、RAM 與堆疊用量、程式執行花掉的時間。
"""
import os, re, shutil, subprocess, sys, time
from pathlib import Path

GONE = 150              # 衰減這麼多 dB 就完全收不到。0 dBm 發射時，60 很好，95 左右開始掉封包


class Failed(Exception):
    pass


def when(start, end):
    return ["-timestart", f"{int(start * 1e6)}", "-timeend", f"{int(end * 1e6)}"]


def wifi(channel, load, start, end):
    """一台 Wi-Fi。load 是忙碌的比例：1、5、10、25、50、100。發射功率 20 dBm。"""
    return ["bs_device_2G4_WLAN_actmod", f"-channel={channel}", f"-ConfigSet={load}", *when(start, end)]


def burst(start, end):
    """蓋住整個 2.4 GHz 頻段的雜訊。發射功率 20 dBm。"""
    return ["bs_device_2G4_burst_interf", "-centerfreq=2441", "-type=WN80", *when(start, end)]


def run(out, seconds, devices, links, noise=(), seed=1, limit=3000):
    """跑一次，回傳每一台印出的內容。

    devices：[(執行檔, 環境變數[, 模擬器參數]), ...]，第幾個就是第幾台。
    links：{(a, b): 衰減 dB，或 [(秒, dB), ...] 中間照直線變化}，雙向相同。沒列的聽不到對方。
    noise：[(到每一台的衰減 dB, wifi() 或 burst()), ...]。
    limit：真實時間最多等幾秒。每一台的輸出和 Flash 留在 out/dev編號/，每次開始前會清掉 out。
    """
    bs, out, n = Path(os.environ["NCS"]) / "tools/bsim", Path(out).resolve(), len(devices)
    if (out / "paths.txt").exists():            # 只清自己建立的資料夾
        shutil.rmtree(out)
    out.mkdir(parents=True, exist_ok=True)
    paths = []
    for a in range(n):
        for b in range(a):
            loss = links.get((a, b), links.get((b, a), GONE))
            f = out / f"link{b}-{a}.txt"
            f.write_text("".join(f"{int(t * 1e6)} {db}\n" for t, db in (loss if isinstance(loss, list) else [(0, loss)])))
            paths += [f'{a} {b} : "{f}"', f'{b} {a} : "{f}"']
    # 干擾源之間用 -at 的 100 dB，這個參數最多就是 100。裝置之間一律寫在上面的檔案裡
    paths += [f"{i} {to} : {loss}" for i, (loss, _) in enumerate(noise, n) for to in range(n)]
    (out / "paths.txt").write_text("\n".join(paths) + "\n")

    env = {**os.environ, "BSIM_OUT_PATH": str(bs), "BSIM_COMPONENTS_PATH": str(bs / "components")}
    sim = f"-s={re.sub(r'[^A-Za-z0-9]', '_', out.name)}_{os.getpid()}_{time.time_ns()}"
    jobs = [("phy", bs / "bin", {}, ["./bs_2G4_phy_v1", sim, f"-D={n + len(noise)}", f"-sim_length={int(seconds * 1e6)}", "-nodump", "-defmodem=BLE_simple",
                                     "-channel=multiatt", "-argschannel", f"-file={out}/paths.txt", "-at=100"])]
    for i, (exe, more, *args) in enumerate(devices):
        (out / f"dev{i}").mkdir()
        jobs.append((f"dev{i}", out / f"dev{i}", more, [Path(exe).resolve(), sim, f"-d={i}", f"-rs={seed * 1000 + i}", *(args[0] if args else [])]))
    jobs += [(f"noise{i}", bs / "bin", {}, [f"./{c[0]}", sim, f"-d={i}", f"-rs={seed * 1000 + i}", *c[1:]]) for i, (_, c) in enumerate(noise, n)]
    ps, early, t0 = [], [], time.time()
    try:
        for who, cwd, more, cmd in jobs:
            with open(out / f"{who}.txt", "w") as log:
                ps.append(subprocess.Popen([str(x) for x in cmd], cwd=cwd, env={**env, **more}, stdout=log, stderr=subprocess.STDOUT))
        while ps[0].poll() is None and time.time() - t0 < limit and not early:
            time.sleep(0.1)
            early = [who for (who, *_), p in zip(jobs[1:], ps[1:]) if p.poll() is not None]
            if early:                           # 射頻模擬正常結束時，其他的也會跟著結束，不算提早
                time.sleep(1)
        done = ps[0].poll()
        time.sleep(0.5)
        codes = [p.poll() for p in ps[1:n + 1]]     # None：沒有自己結束，等一下收掉
    finally:
        for p in ps:
            if p.poll() is None:
                p.kill()
            p.wait()
    text = [(out / f"dev{i}.txt").read_text(errors="replace") for i in range(n)]
    phy = (out / "phy.txt").read_text(errors="replace").strip()[-300:]
    if done is None:
        raise Failed(f"{'、'.join(early)} 提早結束，看 {out}" if early else f"{limit} 秒還沒跑完，可能卡在同一個時刻（看 bsim_time.c）：{out}")
    if done:
        raise Failed(f"射頻模擬失敗：{phy}")
    for i, t in enumerate(text):
        if codes[i]:
            raise Failed(f"第 {i} 台結束碼 {codes[i]}：{t.strip()[-200:]}")
        bad = re.search(r"^.*(ASSERT|FATAL|panic).*$", t, re.M)
        if bad:
            raise Failed(f"第 {i} 台當掉：{bad[0].strip()[:200]}")
    return text


if __name__ == "__main__":
    print(__doc__)
