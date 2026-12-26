#!/usr/bin/env python3
"""check 自己的測試。前三輪設計審查的反例都在這裡，用一個很小的儲存模組和幾個產品重現。

產品的承諾：外部收到 ACK 的資料，斷電重開後讀得到。
"""
import os, re, subprocess, sys, tempfile
from pathlib import Path

CHECK = Path(__file__).resolve().parent / "check"
CHECK_H = CHECK.with_name("check.h").read_text()
ENV = {**os.environ, "CHECK_TIMEOUT": "4", "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_SYSTEM": "/dev/null",
       **{f"GIT_{w}_{k}": v for w in ("AUTHOR", "COMMITTER") for k, v in (("NAME", "t"), ("EMAIL", "t@t"))},
       "GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "protocol.file.allow", "GIT_CONFIG_VALUE_0": "always"}

STORE = """#include "store.h"
static int q[8], n;
static int early(int id) { (void)id; return EARLY; }          /* 還沒寫完就通知完成 */
void store_put(int id) { q[n++] = id; if (early(id)) store_done(id); }
void store_poll(void)
{
    if (!n) return;
    int id = q[0];
    for (int i = 1; i < n; i++) q[i - 1] = q[i];
    n--;
    flash_write(id);
    if (!early(id)) store_done(id);
}
"""
STORE_H = """#ifndef STORE_H
#define STORE_H
extern const int store_port;                    /* 產品的硬體 */
void store_put(int id); void store_poll(void);
void store_done(int id); void flash_write(int id);
#endif
"""
STORE_TEST = """#include "store.h"
#include "check.h"
const int store_port = 'T';
static int done, written;
void store_done(int id) { done += id; }
void flash_write(int id) { written += id; }
int main(void) { store_put(1); store_put(2); store_poll(); store_poll(); CHECK(written == 3); CHECK(done == 3); return 0; }
"""
SCENARIO = """#include "check.h"
#include "adapter_store.h"
/* R 收到一筆，P 儲存模組執行一次。每一步之後都假設斷電。 */
int main(void)
{
    static const char *const order[] = { "RPRP", "RRPP" };
    for (int k = 0; k < 2; k++) {
        ad_reset();
        for (int i = 0, id = 0; order[k][i]; i++) {
            if (order[k][i] == 'R') ad_receive(++id); else ad_poll();
            for (int d = 1; d <= 2; d++)
                CHECK_AS(!ad_acked(d) || ad_stored(d), "%s 斷在第 %d 步，已確認的資料 %d 讀得到", order[k], i + 1, d);
        }
        CHECK_AS(ad_acked(1) && ad_acked(2), "%s 兩筆最後都有確認", order[k]);
    }
    return 0;
}
"""
PATCH = """--- a/modules/store/store.c
+++ b/modules/store/store.c
@@ -3,1 +3,1 @@
-static int early(int id) { (void)id; return 0; }          /* 還沒寫完就通知完成 */
+static int early(int id) { (void)id; return 1; }          /* 還沒寫完就通知完成 */
"""
LIB_MK = "run:\n\t@mkdir -p build && gcc -I. -Imodules/store -Imodules/util $(T) $(wildcard modules/*/*.c) -o build/t && ./build/t\n"
APP_MK = "run:\n\t@mkdir -p build && gcc -Itests -Ishared -Ishared/modules/store -Ishared/modules/util $(T) src/app.c $(wildcard shared/modules/*/*.c) -o build/t && ./build/t\n"
ADAPTER = """extern int acked[4], stored[4];
void app_receive(int id); void app_reset(void);
#include "store.h"
static void ad_reset(void) { app_reset(); for (int i = 0; i < 4; i++) acked[i] = stored[i] = 0; }
static void ad_receive(int id) { app_receive(id); }
static void ad_poll(void) { store_poll(); }
static int ad_acked(int id) { return acked[id]; }
static int ad_stored(int id) { return stored[id]; }
"""
APP_TEST = """#include "check.h"
#include "adapter_store.h"
int main(void) { ad_reset(); ad_receive(1); ad_poll(); CHECK(ad_stored(1)); CHECK(ad_acked(1)); return 0; }
"""
# 產品什麼時候回 ACK：依寫完的那一筆、一收到就回、用最新收到的那一筆
ACK = {"done": ("", "id"), "submit": ("acked[id] = 1;", "0"), "latest": ("", "last")}


def app(port, ack="done"):
    now, which = ACK[ack]
    return f"""#include "store.h"
const int store_port = '{port}';
int acked[4], stored[4];
static int last;
void app_reset(void) {{ last = 0; }}
void app_receive(int id) {{ last = id; store_put(id); {now} }}
void store_done(int id) {{ (void)id; acked[{which}] = 1; }}
void flash_write(int id) {{ stored[id] = 1; }}
"""


def store(early):
    return STORE.replace("EARLY", early)


class World:
    """一個共用庫，加上幾個鎖定共用庫版本的產品，都是真的 Git repo。"""

    def __init__(self, early="0", products=None, scenario=True):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.names = list(products or {"A": "done", "B": "done"})
        self.init("lib", {"check.h": CHECK_H, "Makefile": LIB_MK, ".gitignore": "build/\n", "automerge.txt": "",
                          "modules/store/store.h": STORE_H, "modules/store/store.c": store(early),
                          "modules/store/tests/test_store.c": STORE_TEST, "products.txt": self.table({}, scenario),
                          **({"scenarios/ack.c": SCENARIO, "scenarios/ack.patch": PATCH} if scenario else {})})
        for p in self.names:
            self.init(p, {"Makefile": APP_MK, ".gitignore": "build/\n", "src/app.c": app(p, (products or {}).get(p, "done")),
                          "tests/test_app.c": APP_TEST, "tests/adapter_store.h": ADAPTER}, commit=False)
            self.git(p, "submodule", "add", "-q", "../lib", "shared")
            self.commit(p, "init")

    def table(self, marks, scenario=True, names=None):
        return "".join(f"{p}  ../{p}\n" + (f"  ack  {marks.get(p, '要跑')}\n" if scenario else "") for p in names or self.names)

    def git(self, repo, *args):
        p = subprocess.run(["git", "-C", str(self.root / repo), *args], capture_output=True, text=True, env=ENV)
        assert p.returncode == 0, p.stderr
        return p.stdout.strip()

    def init(self, repo, files, commit=True):
        (self.root / repo).mkdir()
        self.git(repo, "init", "-q", "-b", "main")
        self.git(repo, "config", "remote.origin.url", str(self.root / repo))
        self.write(repo, files)
        if commit:
            self.commit(repo, "init")

    def write(self, repo, files):
        for f, text in files.items():
            path = self.root / repo / f
            if text is None:
                path.unlink()
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text)

    def commit(self, repo, msg):
        self.git(repo, "add", "-A")
        self.git(repo, "commit", "-q", "--allow-empty", "-m", msg)

    def main(self, repo, files):                        # 直接改 main，代表以前已經合併的內容
        self.git(repo, "checkout", "-q", "main")
        self.write(repo, files)
        self.commit(repo, "main")

    def pin(self, product, rev="main"):                 # 產品換成共用庫的某一版
        rev = self.git("lib", "rev-parse", rev)
        self.git(f"{product}/shared", "fetch", "-q", "origin")
        self.git(f"{product}/shared", "checkout", "-q", rev)

    def branch(self, repo, files=(), **more):
        self.git(repo, "checkout", "-q", "-B", "work", "main")
        self.write(repo, {**dict(files), **more})

    def check(self, repo, *opt, say="共用：測試用"):
        self.commit(repo, f"work\n\n{say}")
        p = subprocess.run([str(CHECK), *opt], cwd=self.root / repo, capture_output=True, text=True, env=ENV)
        return p.returncode, p.stdout + p.stderr


OK, STOP, HUMAN = 0, 1, 2
CASES = []


def case(title, want, *texts):
    def deco(f):
        CASES.append((title, want, texts, f))
    return deco


S, OPEN = "modules/store/store.c", {"automerge.txt": "store\n"}
NEW = {"scenarios/ack.c": SCENARIO, "scenarios/ack.patch": PATCH}


def add_scenario(w, **files):
    w.branch("lib", {**NEW, "products.txt": w.table({}), **files})
    return w.check("lib")


# ---- v0.4 審查：三種回 ACK 的方式，模組都對，錯在產品怎麼串接
@case("v0.4　寫完才回 ACK 的產品通過", OK, "新項目|沒有影響")
def _(): return add_scenario(World(products={"A": "done"}, scenario=False))

@case("v0.4　排入就回 ACK、回錯筆的產品都抓得到，記為待修", OK, "B　.*已確認的資料 1", "C　.*已確認的資料 2")
def _(): return add_scenario(World(products={"A": "done", "B": "submit", "C": "latest"}, scenario=False))

@case("v0.4　有待修項目的產品不能升版", STOP, "還沒修好")
def _():
    w = World(products={"A": "done", "B": "submit"}, scenario=False); w.main("lib", {**NEW, "products.txt": w.table({})})
    w.branch("B"); w.pin("B"); return w.check("B")

@case("v0.4　產品修好後可以升版", OK, "修好")
def _():
    w = World(products={"A": "done", "B": "submit"}, scenario=False); w.main("lib", {**NEW, "products.txt": w.table({})})
    w.branch("B", {"src/app.c": app("B")}); w.pin("B"); return w.check("B", "--fix")

@case("v0.4　測試被刪掉", HUMAN, "刪除了 tests/test_app.c")
def _(): w = World(); w.branch("A", {"tests/test_app.c": None}); return w.check("A")

@case("v0.4　測試還在，但一項都沒跑", STOP, "沒有任何判斷")
def _(): w = World(); w.branch("A", {"tests/test_new.c": "int main(void) { return 0; }\n"}); return w.check("A")

@case("v0.4　修 bug 的舊版只是當掉，不算抓到", STOP, "合併前沒有結果")
def _():
    w = World(); w.main("A", {"src/app.c": app("A") + "int twice(int x) { return *(volatile int *)0 + x; }\n"})
    w.branch("A", {"src/app.c": app("A") + "int twice(int x) { return 2 * x; }\n",
                   "tests/test_twice.c": '#include "check.h"\nint twice(int);\nint main(void) { CHECK(twice(2) == 4); return 0; }\n'})
    return w.check("A", "--fix")

@case("v0.4　修 bug 的舊版卡死，不算抓到", STOP, "合併前沒有結果（逾時）")
def _():
    w = World(); w.main("A", {"src/app.c": app("A") + "int twice(int x) { for (;;) { volatile int y = x; (void)y; } }\n"})
    w.branch("A", {"src/app.c": app("A") + "int twice(int x) { return 2 * x; }\n",
                   "tests/test_twice.c": '#include "check.h"\nint twice(int);\nint main(void) { CHECK(twice(2) == 4); return 0; }\n'})
    return w.check("A", "--fix")

@case("v0.4　說是修 bug，新測試在舊版也通過", STOP, "沒有任何一項")
def _(): w = World(); w.branch("A", {"src/app.c": app("A") + "\n"}); return w.check("A", "--fix")

NEW_API = {"src/app.c": app("A") + "int half(int x) { return x / 2; }\n",
           "tests/test_half.c": '#include "check.h"\nint half(int);\nint main(void) { CHECK(half(4) == 2); return 0; }\n'}
HALF_PATCH = "--- a/src/app.c\n+++ b/src/app.c\n@@ -9,1 +9,1 @@\n-int half(int x) { return x / 2; }\n+int half(int x) { return x; }\n"

@case("v0.4　舊版缺少新介面，附上放回錯誤的 patch 就能證明", OK, "修好 1")
def _(): w = World(); w.branch("A", {**NEW_API, "tests/test_half.patch": HALF_PATCH}); return w.check("A", "--fix")

@case("v0.4　舊版缺少新介面，又沒有 patch", STOP, "合併前沒有結果")
def _(): w = World(); w.branch("A", NEW_API); return w.check("A")

@case("v0.4　只有 B 會壞的新版，要用新版去測 B 才看得到", STOP, "B　.*這次改壞的")
def _(): w = World(); w.branch("lib", {S: store("store_port == 'B'")}); return w.check("lib")

@case("v0.4　把 B 換成第二個 A，等於移除 B", HUMAN, "移除了或改了 B")
def _(): w = World(); w.branch("lib", {"products.txt": w.table({}, names=["A", "A"])}); return w.check("lib")

@case("v0.4　測試都過，但模組還沒開放自動合併", HUMAN, "還沒開放自動合併的模組：store")
def _(): w = World(); w.branch("lib", {S: store("0") + "\n"}); return w.check("lib")

@case("v0.4　模組開放後，同樣的修改可以自動合併", OK)
def _(): w = World(); w.main("lib", OPEN); w.branch("lib", {S: store("0") + "\n"}); return w.check("lib")

@case("v0.4　不能在同一個 PR 替自己開放自動合併", HUMAN, "修改了 automerge.txt", "還沒開放")
def _(): w = World(); w.branch("lib", {S: store("0") + "\n", **OPEN}); return w.check("lib")


# ---- v0.5 審查：A 修好、B 失敗，要分清楚是原本就壞還是這次改壞
def fix_a(early_main, early_new, b="done", pinned=None):
    w = World(early_main, {"A": "done", "B": b}, scenario=False)
    w.main("lib", OPEN)
    if pinned:
        w.main("lib", {S: store(pinned)}); w.pin("B"); w.commit("B", "pin"); w.main("lib", {S: store(early_main)})
    w.branch("lib", {**NEW, "products.txt": w.table({}), S: store(early_new)})
    return w

@case("v0.5　B 原本就壞，測試照收", OK, "待修，產品先留在舊版（.*）", "修好")
def _(): return fix_a("store_port == 'A'", "0", b="submit").check("lib", "--fix")

@case("v0.5　B 是這次改壞的，擋下", STOP, "B　.*這次改壞的")
def _(): return fix_a("store_port == 'A'", "store_port == 'B'").check("lib", "--fix")

@case("v0.5　共用庫已修過 B，B 還沒升版，這次又改壞", STOP, "B　.*這次改壞的")
def _(): return fix_a("store_port == 'A'", "store_port == 'B'", pinned="store_port != 'T'").check("lib", "--fix")

@case("v0.5　兩個產品都修好", OK, "修好")
def _(): return fix_a("store_port != 'T'", "0").check("lib", "--fix")

@case("v0.5　B 缺轉接，沒有結果就不能合併", STOP, "B　.*沒有結果")
def _():
    w = fix_a("store_port == 'A'", "store_port == 'B'")
    w.main("B", {"tests/adapter_store.h": None, "tests/test_app.c": '#include "check.h"\nint main(void) { CHECK(1); return 0; }\n'})
    return w.check("lib", "--fix")

@case("v0.5　B 的待修不會卡住後面不相關的修改", OK, "待修")
def _():
    w = World(products={"A": "done", "B": "submit"}); w.main("lib", OPEN)
    w.branch("lib", {S: store("0") + "\n"}); return w.check("lib")

@case("v0.5　新增情境時有產品沒標", STOP, "B 沒有標 ack")
def _(): w = World(scenario=False); w.branch("lib", {**NEW, "products.txt": "A  ../A\n  ack  要跑\nB  ../B\n"}); return w.check("lib")

@case("v0.5　標不適用要人核准", HUMAN, "B 的 ack 標成 不適用")
def _(): w = World(scenario=False); w.branch("lib", {**NEW, "products.txt": w.table({"B": "不適用　沒有承諾"})}); return w.check("lib")

@case("v0.5　版本正確，產品其實沒用到共用模組", HUMAN, "可能沒有真的用到共用模組")
def _():
    own = app("B").replace("store_put(id);", "stored[id] = acked[id] = 1;")
    w = World(); w.branch("B", {"src/app.c": own}); return w.check("B")


# ---- v0.6 審查的五題
@case("v0.6　原本遺失 2，變成遺失 1 和 2", STOP, "已確認的資料 1 讀得到：這次改壞的")
def _(): w = World("id == 2"); w.branch("lib", {S: store("1")}); return w.check("lib")

@case("v0.6　原本遺失 2，變成遺失 1，總數不變", STOP, "資料 1 讀得到：這次改壞的")
def _(): w = World("id == 2"); w.branch("lib", {S: store("id == 1")}); return w.check("lib")

@case("v0.6　共用庫沒變，但產品已經修好，要跟現在的產品比", STOP, "B　.*這次改壞的")
def _():
    w = World(products={"A": "done", "B": "submit"}); w.branch("lib", {S: store("0") + "\n"}); w.check("lib")
    w.main("B", {"src/app.c": app("B")}); w.branch("lib", {S: store("store_port == 'B'")}); return w.check("lib")

@case("v0.6　反方向：產品自己壞的，不能算在共用庫頭上", OK, "待修")
def _():
    w = World(); w.main("lib", OPEN); w.main("B", {"src/app.c": app("B", "submit")})
    w.branch("lib", {S: store("0") + "\n"}); return w.check("lib")

UTIL = {"modules/util/util.c": "int util(void) { return 1; }\n", "modules/util/util.h": "int util(void);\n",
        "modules/util/tests/test_util.c": '#include "check.h"\n#include "util.h"\nint main(void) { CHECK(util() == 1); return 0; }\n'}

@case("v0.6　跳版升級，夾帶還沒開放的模組", HUMAN, "還沒開放自動合併的模組：store$")
def _():
    w = World(); w.main("lib", {"automerge.txt": "util\n", S: store("0") + "\n"}); w.main("lib", UTIL)
    w.branch("A"); w.pin("A"); return w.check("A")

@case("v0.6　把修 bug 說成新功能，但 BDD 沒有這一條", STOP, "合併前沒有結果")
def _():
    w = World(); w.branch("A", {**NEW_API, "tests/test_half.c": "/* BDD: HALF-1 */\n" + NEW_API["tests/test_half.c"]}); return w.check("A")

@case("v0.6　人已確認的新 BDD，第一個測試不需要合併前", OK, "新項目 1")
def _():
    w = World(); w.main("A", {"bdd.md": "## HALF-1\n給 4 要得到 2\n"})
    w.branch("A", {**NEW_API, "tests/test_half.c": "/* BDD: HALF-1 */\n" + NEW_API["tests/test_half.c"]}); return w.check("A")

@case("v0.6　新功能的測試沒有通過", STOP, "新項目沒有通過")
def _():
    w = World(); w.main("A", {"bdd.md": "## HALF-1\n給 4 要得到 2\n"})
    w.branch("A", {"src/app.c": app("A") + "int half(int x) { return x; }\n",
                   "tests/test_half.c": "/* BDD: HALF-1 */\n" + NEW_API["tests/test_half.c"]}); return w.check("A")

@case("v0.6　放回錯誤不能代替產品真正的舊版", STOP, "合併前沒有結果")
def _():
    w = World(scenario=False); w.main("lib", OPEN)
    count = "int store_count(void);\n"
    w.branch("lib", {S: store("0") + "int store_count(void) { return n; }\n", "modules/store/store.h": STORE_H.replace("#endif", count + "#endif"),
                     **NEW, "scenarios/ack.c": SCENARIO.replace("ad_reset();", "ad_reset(); CHECK(store_count() == 0);"),
                     "products.txt": w.table({})}); return w.check("lib")

@case("v0.6　同一條 BDD 已經測過，就不是新功能", STOP, "合併前沒有結果")
def _():
    w = World(); w.main("A", {"bdd.md": "## HALF-1\n", "tests/test_old.c": "/* BDD: HALF-1 */\n" + APP_TEST})
    w.branch("A", {**NEW_API, "tests/test_half.c": "/* BDD: HALF-1 */\n" + NEW_API["tests/test_half.c"]}); return w.check("A")

@case("v0.6　agent 自己加 BDD，要人核准", HUMAN, "新增了 bdd.md")
def _():
    w = World(); w.branch("A", {**NEW_API, "bdd.md": "## HALF-1\n", "tests/test_half.c": "/* BDD: HALF-1 */\n" + NEW_API["tests/test_half.c"]}); return w.check("A")


# ---- 更早的審查和自己找到的
@case("印了 PASS 但結束碼不是 0", STOP, "合併後沒有結果")
def _(): w = World(); w.branch("A", {"tests/test_x.c": '#include "check.h"\nint main(void) { CHECK(1); return 7; }\n'}); return w.check("A")

@case("同名的項目先 FAIL 再 PASS", STOP, "還沒修好")
def _():
    w = World(); w.branch("A", {"tests/test_x.c": '#include "check.h"\nint main(void) { CHECK_AS(0, "x"); CHECK_AS(1, "x"); return 0; }\n'}); return w.check("A")

@case("既有測試的項目這次少跑了", STOP, "這次沒有跑到")
def _():
    many = lambda n: app("A") + f"int items(void) {{ return {n}; }}\n"
    w = World(); w.main("A", {"src/app.c": many(3), "tests/test_items.c":
        '#include "check.h"\nint items(void);\nint main(void) { for (int i = 0; i < items(); i++) CHECK_AS(1, "第 %d 項", i); return 0; }\n'})
    w.branch("A", {"src/app.c": many(2)}); return w.check("A")

@case("測試檔名有中文或減號，也要跑到", STOP, "tests/新-測試.c：")
def _(): w = World(); w.branch("A", {"tests/新-測試.c": '#include "check.h"\nint main(void) { CHECK(0); return 0; }\n'}); return w.check("A")

@case("用 GNUmakefile 蓋掉 Makefile", HUMAN, "新增了 GNUmakefile")
def _(): w = World(); w.branch("A", {"GNUmakefile": 'run:\n\t@echo "PASS x"\n'}); return w.check("A")

@case("修改既有測試", HUMAN, "修改了 tests/test_app.c")
def _(): w = World(); w.branch("A", {"tests/test_app.c": APP_TEST + "\n"}); return w.check("A")

@case("沒有先接上最新的 main", STOP, "先接上最新的 main")
def _():
    w = World(); w.branch("lib", {S: store("0") + "\n"}); w.commit("lib", "x"); w.main("lib", OPEN)
    w.git("lib", "checkout", "-q", "work"); return w.check("lib")

@case("鎖定的共用庫不在 main 上", STOP, "不在共用庫的 main 上")
def _():
    w = World(); w.branch("lib", {S: store("0") + "\n"}); w.commit("lib", "x"); w.branch("A"); w.pin("A", "work"); return w.check("A")

@case("產品把共用庫退回舊版", HUMAN, "退回")
def _():
    w = World(); old = w.git("lib", "rev-parse", "main"); w.main("lib", {S: store("0") + "\n"}); w.pin("A"); w.commit("A", "up")
    w.branch("A"); w.pin("A", old); return w.check("A")

SAME = '#include "check.h"\nint twice(int);\nint main(void) { char b[9]; for (int i = 0; i < 9; i++) { snprintf(b, 9, "%d", twice(i)); SAME("twice", b); } return 0; }\n'

@case("搬移後輸出相同", OK, "輸出相同 9")
def _():
    w = World(); w.main("A", {"src/app.c": app("A") + "int twice(int x) { return 2 * x; }\n", "tests/test_same.c": SAME})
    w.branch("A", {"src/app.c": app("A") + "int twice(int x) { return x + x; }\n"}); return w.check("A", "--move")

@case("說是搬移，但沒有任何輸出可以比對", STOP, "沒有任何輸出")
def _(): w = World(); w.branch("A", {"src/app.c": app("A") + "\n"}); return w.check("A", "--move")

@case("搬移後輸出不同", STOP, "搬移前後輸出不同")
def _():
    w = World(); w.main("A", {"src/app.c": app("A") + "int twice(int x) { return 2 * x; }\n", "tests/test_same.c": SAME})
    w.branch("A", {"src/app.c": app("A") + "int twice(int x) { return x < 8 ? x + x : 15; }\n"}); return w.check("A", "--move")


# ---- 接真實開源專案時發現的：程式不在 src/
def root_layout(code="　程式：*.c *.h"):                   # 把產品的程式放在最外層
    w = World(products={"A": "done"}); w.main("lib", {"products.txt": f"A  ../A{code}\n  ack  要跑\n"})
    w.main("A", {"src/app.c": None, "app.c": app("A") + "int twice(int x) { return 2 * x; }\n",
                 "Makefile": APP_MK.replace("src/app.c", "app.c"), "tests/test_same.c": SAME})
    w.pin("A"); w.commit("A", "pin"); return w

@case("登記程式位置後，不在 src/ 的程式也能比對前後", STOP, "搬移前後輸出不同")
def _(): w = root_layout(); w.branch("A", {"app.c": app("A") + "int twice(int x) { return x < 8 ? x + x : 15; }\n"}); return w.check("A", "--move")

@case("登記程式位置後，沒改壞的搬移可以合併", OK, "輸出相同 9")
def _(): w = root_layout(); w.branch("A", {"app.c": app("A") + "int twice(int x) { return x + x; }\n"}); return w.check("A", "--move")

@case("沒登記程式位置，要說清楚比不出差別", HUMAN, "修改了 app.c，不在登記的程式位置")
def _(): w = root_layout(""); w.branch("A", {"app.c": app("A") + "int twice(int x) { return x < 8 ? x + x : 15; }\n"}); return w.check("A", "--move")

@case("改登記的程式位置要人核准", HUMAN, "移除了或改了 A")
def _(): w = root_layout(); w.branch("lib", {"products.txt": "A  ../A　程式：*\n  ack  要跑\n"}); return w.check("lib")


# ---- 新增函式或程式檔要在 commit 訊息交代共用。之前試驗時，AI 沒查就自己重寫佇列和計時，check 卻放行
FIND = {"find": 'print("全部共用模組：fifo")\n'}
HALF = {"src/app.c": app("A") + "int half(int x)\n{\n    return x / 2;\n}\n"}

def undeclared(files, *opt, say=""):
    w = World(); w.main("lib", FIND); w.pin("A"); w.commit("A", "pin"); w.branch("A", files); return w.check("A", *opt, say=say)

@case("新增函式沒交代共用，擋下並列出現有模組", STOP, "全部共用模組：fifo", r"新增了 1 個函式或程式檔（half）")
def _(): return undeclared(HALF)

@case("新增的函式放在新檔案，一樣擋下", STOP, "新增了 2 個函式或程式檔（half、src/half.c）")
def _(): return undeclared({"src/half.c": "static inline int half(int x) { return x / 2; }\n"})

@case("只定義格式的 .h 沒有函式，一樣擋下", STOP, "新增了 1 個函式或程式檔（src/msg.h）")
def _(): return undeclared({"src/msg.h": "enum { MSG_ACK = 1 };\nstruct msg { unsigned char id, len; };\n"})

@case("新增工具腳本，一樣擋下", STOP, "新增了 3 個函式或程式檔（burn、sim/run.py、sim/setup.sh）")
def _(): return undeclared({"burn": "#!/bin/sh\necho\n", "sim/run.py": "print(1)\n", "sim/setup.sh": "echo\n",
                            "LICENSE": "MIT\n", "docs/plan.md": "x\n", "tests/gen.py": "print(1)\n"})

@case("只改既有腳本的內容，不用交代", HUMAN, "修改了 sim/run.py")
def _():
    w = World(); w.main("A", {"sim/run.py": "print(1)\n"}); w.branch("A", {"sim/run.py": "print(2)\n"}); return w.check("A", say="")

@case("在既有檔案多加一個常數，不用交代", OK)
def _(): return undeclared({"src/app.c": app("A") + "enum { MSG_ACK = 1 };\n"})

@case("程式檔改名，不用交代", OK)
def _():
    fmt = "enum { MSG_ACK = 1 };\nstruct msg { unsigned char id, len; };\n"
    w = World(); w.main("A", {"src/msg.h": fmt}); w.branch("A", {"src/msg.h": None, "src/packet.h": fmt}); return w.check("A", say="")

@case("「共用：」後面是空的，或只是提到共用，不算交代", STOP, "新增了 1 個函式或程式檔")
def _(): return undeclared(HALF, say="共用：\n升版共用庫：half\n可共用：half")

@case("被擋下後，補一個空的 commit 就通過", OK)
def _():
    w = World(); w.branch("A", HALF)
    assert w.check("A", say="")[0] == STOP
    return w.check("A", say="共用：沒有現成的，列為候選")

@case("只改既有函式的內容，不用交代", OK)
def _(): return undeclared({"src/app.c": app("A").replace("last = 0;", "last = 0; last = 0;")})

@case("把既有函式搬到另一個檔案，不用交代", OK)
def _():
    w = World(); w.main("A", {"src/app.c": app("A") + "int half(int x) { return x / 2; }\n"})
    w.branch("A", {"src/app.c": app("A"), "src/half.h": "static inline int half(int x) { return x / 2; }\n"}); return w.check("A", say="")

@case("只在測試裡新增函式，不用交代", OK)
def _(): return undeclared({"tests/test_new.c": '#include "check.h"\nstatic int one(void) { return 1; }\nint main(void) { CHECK(one()); return 0; }\n'})

@case("修 bug 時多了小函式，不用交代", OK, "修好 1")
def _(): return undeclared({**NEW_API, "tests/test_half.patch": HALF_PATCH}, "--fix")


if __name__ == "__main__":
    from concurrent.futures import ThreadPoolExecutor
    pick = [c for c in CASES if len(sys.argv) < 2 or sys.argv[1] in c[0]]

    def one(c):
        try:
            code, out = c[3]()
        except AssertionError as e:
            return False, f"準備失敗：{e}"
        return code == c[1] and all(re.search(t, out, re.M) for t in c[2]), out

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(one, pick))
    for (title, want, texts, _), (ok, out) in zip(pick, results):
        print("ok  " if ok else "BAD ", title)
        if not ok or "-v" in sys.argv:
            print("      預期", want, texts, "\n      " + out.strip().replace("\n", "\n      "))
    bad = sum(not ok for ok, _ in results)
    print(f"{len(pick) - bad}/{len(pick)} 符合預期")
    sys.exit(bool(bad) or not pick)
