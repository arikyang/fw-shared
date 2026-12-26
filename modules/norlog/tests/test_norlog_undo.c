/* 只在電腦上跑。寫入回報失敗，其實已經整筆寫進去，而且讀不回來確認：之後同一個 seq 改存別的內容，重開後只能是後來那一筆。 */
#include "norlog_model.h"

int main(void)
{
    for (int zero_fails = 0; zero_fails <= 3; zero_fails++) {   /* 寫 0 作廢那一格時，又失敗幾次 */
        static model_t m;
        nor_sim_t f;
        uint8_t a[NORLOG_REC_MAX];
        int ok = 1;
        for (uint64_t seed = 1; seed <= 60; seed++) {
            nor_sim_init(&f, 5 * NORLOG_SECTOR, seed);
            memset(&m, 0, sizeof m); m.sectors = 5; m.next = 1;
            ok &= model_boot(&m, &f) == 0;
            for (int i = 0; i < 3; i++) ok &= model_append(&m) == NORLOG_OK;
            model_rec(m.next, a);
            a[20] ^= 0x55;                                      /* 內容和 model 的不同 */
            f.torn = (int)(seed % 4); f.fail = f.ops + 1; f.more = zero_fails; f.fail_read = f.reads + 1;
            int rc = norlog_append(&m.ns, a, 999);
            f.fail_read = 0;
            if (rc == NORLOG_OK) { nor_sim_free(&f); continue; }    /* 有辦法確認寫成功也可以 */
            if (!zero_fails && seed % 2) ok &= model_boot(&m, &f) == 0 && model_diff(&m) == 0;     /* 還沒重寫就重開 */
            for (int k = 0; k < 10 && (rc = model_append(&m)) != NORLOG_OK; k++) {}
            ok &= rc == NORLOG_OK;
            f.fail = 0;
            ok &= model_diff(&m) == 0 && model_boot(&m, &f) == 0 && model_diff(&m) == 0 && f.misuse == 0;
            nor_sim_free(&f);
        }
        CHECK_AS(ok, "失敗的那一筆沒有出現，後來的那一筆都在（作廢又失敗 %d 次）", zero_fails);
    }
    return 0;
}
