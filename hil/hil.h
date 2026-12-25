/* 實機執行環境。sim_boot() 在這裡是真的重置晶片，斷電則是在寫入或抹除途中重置。 */
#ifndef HIL_H
#define HIL_H
#include <stddef.h>
#include <stdint.h>
#define REG(a) (*(volatile uint32_t *)(a))
#define HIL_POWERCUT 99
#define HIL_CRASH 97
struct hil_keep { uint8_t nv[512]; long ops, cut; uint32_t erases, cut_erases, partial, misuse; uint8_t times[2][64]; };   /* 重置後仍保留 */
extern struct hil_keep hil_keep;
void hil_child_end(int rc) __attribute__((noreturn));
void hil_op(void);                                   /* RAM 裡的設定：每寫一個位元組呼叫一次 */
int  hil_rx1(void);
void hil_tx(const char *s, size_t n);
void hil_frame(const void *b, size_t n);
/* 真的 Flash，page 0 或 1。cut_us：開始後幾微秒重置，0 表示不重置 */
void hil_flash_erase(int page, uint32_t cut_us);
void hil_flash_word(uint32_t addr, uint32_t v, uint32_t mask, int cut);   /* mask：這次真的要寫的位元 */
#define HIL_PAGE(p) (0x7E000u + (uint32_t)(p) * 0x1000u)
void hil_flash_write(uint32_t addr, const void *b, size_t n);   /* 補成 4 位元組寫入；算進 ops，到 cut 就重置 */
void hil_flash_erase_ops(int page, int ops);                    /* 一次抹除算 ops 步，斷在第幾步就抹到那個比例 */
#endif
