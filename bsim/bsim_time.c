/* 只在模擬用。BabbleSim 裡執行程式不花時間，Nordic 的控制器（SoftDevice Controller）要「過一下再試」時，
 * 會在同一個時刻一直重來，模擬就卡死。同一個時刻做超過 100 次就讓時間往前走 10 微秒，實機上程式本來就會花掉這些時間。
 *
 * 在程式的 CMakeLists.txt 加上：
 *   if(CONFIG_BOARD_NRF54L15BSIM)
 *     target_sources(app PRIVATE 共用庫/bsim/bsim_time.c)
 *     zephyr_ld_options(-Wl,--wrap=mpsl_low_priority_process)
 *   endif()
 */
#include <zephyr/kernel.h>

void __real_mpsl_low_priority_process(void);
void __wrap_mpsl_low_priority_process(void)
{
    static uint32_t at, same;
    uint32_t now = k_cycle_get_32();
    same = now == at ? same + 1 : 0;
    at = now;
    if (same > 100) { same = 0; k_busy_wait(10); }
    __real_mpsl_low_priority_process();
}
