/* 閒置時才到的舊 ACK，不能讓下一筆被當成已送達。
 *
 * 症狀：連線不穩時偶爾有資料沒送到，沒有重送，丟失計數也沒有增加。
 * 原因：ACK 只在等待時才讀，閒置時到的舊 ACK 留到下一筆送出後才被讀走。
 *
 * 產品在 tests/adapter_confirmed_send.h 提供：
 *   cs_boot(fn)    全新的裝置開機後執行 fn，回傳 fn 的結果
 *   cs_setup()     對方不回 ACK，而且兩筆之間至少閒置 CS_IDLE_MS
 *   cs_run(ms)     讓產品執行一段時間
 *   cs_sent()      到目前為止送出幾次，包含重送
 *   cs_late_ack()  ACK 現在才到，真的停在產品的輸入端才回傳 1
 *   CS_SENDS、CS_GIVEUP_MS、CS_IDLE_MS   一筆最多送幾次、多久後放棄、閒置多久 */
#include <stdint.h>
#include "check.h"
#include "adapter_confirmed_send.h"
#define NEED(c, why) do { if (!(c)) { fprintf(stderr, "%s\n", why); return 3; } } while (0)   /* 沒有走到要測的地方，不算結果 */
#define LIMIT 200000u
static int body(void)
{
    uint32_t t; int first, base;
    cs_setup();
    base = cs_sent();
    for (t = 0; cs_sent() == base && t < LIMIT; t++) cs_run(1);
    NEED(cs_sent() != base, "產品沒有送出第一筆");
    cs_run(CS_GIVEUP_MS + 5);
    first = cs_sent() - base;
    NEED(first == CS_SENDS, "第一筆沒有照預期放棄，無法確定已經閒置");
    NEED(cs_late_ack(), "閒置時沒有 ACK 送到產品");
    cs_run(CS_IDLE_MS / 2);
    NEED(cs_sent() - base == first, "ACK 到達時產品不是閒置");
    for (t = 0; cs_sent() - base == first && t < LIMIT; t++) cs_run(1);
    NEED(cs_sent() - base != first, "產品沒有送出第二筆");
    cs_run(CS_GIVEUP_MS + 5);
    CHECK_AS(cs_sent() - base - first == CS_SENDS, "沒有人確認的第二筆，要重送到放棄為止");
    return 0;
}
int main(void) { return cs_boot(body); }
