/* 啟動、輸出、sim_boot（真的重置）與 Flash。 */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "hil.h"

extern uint32_t _sidata[], _sdata[], _edata[], _sbss[], _ebss[], _heap[], _eheap[], _ssim[], _esim[], _top[];
extern int main(void);
void __attribute__((weak)) app_init(void) { }
void __attribute__((weak)) app_step(void) { }

#define SNAP  24576u
#define STACK 4096u
enum { IDLE, CHILD, PARENT };
static struct {
    uint32_t id, state, sp, n, sum;
    int rc, (*fn)(void);
    jmp_buf jb;
    uint8_t ram[SNAP], stack[STACK];
} K __attribute__((section(".noinit"), aligned(8)));
struct hil_keep hil_keep __attribute__((section(".noinit"), aligned(8)));
static uint8_t boot_stack[1024] __attribute__((section(".noinit"), aligned(8)));

/* ---- 輸出：UART 1 Mbaud。長度與檢查碼跨重置累計，由電腦核對，掉一個位元組就不算結果 ---- */
#define UART 0x40002000u
static void uart_init(void)
{
    REG(0x50000508u) = 1u << 6; REG(0x50000518u) = 1u << 6;                      /* TX P0.06 */
    REG(UART + 0x50C) = 6; REG(UART + 0x514) = 0xFFFFFFFFu; REG(UART + 0x508) = 0xFFFFFFFFu; REG(UART + 0x510) = 0xFFFFFFFFu;
    REG(UART + 0x524) = 0x10000000u; REG(UART + 0x500) = 4; REG(UART + 0x008) = 1;
}
static void raw(char c) { REG(UART + 0x11C) = 0; REG(UART + 0x51C) = (uint8_t)c; while (!REG(UART + 0x11C)) { } }
static void raws(const char *s) { while (*s) raw(*s++); }
int _write(int fd, const char *b, int n)
{
    (void)fd;
    for (int i = 0; i < n; i++) { K.n++; K.sum = (K.sum ^ (uint8_t)b[i]) * 16777619u; raw(b[i]); }
    return n;
}
static void __attribute__((noreturn)) finish(int rc)
{
    char b[96];
    fflush(stdout);
    sprintf(b, "\nHIL-END %08lx %d %lu %08lx %lu %lu %lu\n", (unsigned long)K.id, rc, (unsigned long)K.n, (unsigned long)K.sum,
            (unsigned long)hil_keep.erases, (unsigned long)hil_keep.partial, (unsigned long)hil_keep.misuse);
    raws(b);
    K.state = IDLE; K.id = 0;
    for (;;) __asm volatile("wfe");
}
void _exit(int rc) { finish(rc); }
int _close(int f) { (void)f; return -1; }
int _fstat(int f, struct stat *s) { (void)f; s->st_mode = S_IFCHR; return 0; }
int _isatty(int f) { (void)f; return 1; }
int _lseek(int f, int o, int w) { (void)f; (void)o; (void)w; return 0; }
int _read(int f, char *b, int n) { (void)f; (void)b; (void)n; return 0; }
int _kill(int p, int s) { (void)p; (void)s; return -1; }
int _getpid(void) { return 1; }
void *_sbrk(int d) { static char *p; if (!p) p = (char *)_heap; char *o = p; if (p + d > (char *)_eheap) return (void *)-1; p += d; return o; }

/* ---- 重置 ---- */
static void __attribute__((noreturn)) reset(void) { __asm volatile("dsb"); REG(0xE000ED0Cu) = 0x05FA0004u; for (;;) { } }
void hil_child_end(int rc) { K.rc = rc; K.state = PARENT; reset(); }
static void restore(void)
{
    memcpy(_sdata, K.ram, (size_t)((char *)_eheap - (char *)_sdata));
    memset(_ssim, 0, (size_t)((char *)_esim - (char *)_ssim));
    memcpy((void *)K.sp, K.stack, (size_t)((uint32_t)_top - K.sp));
}
extern uint32_t sim_now, sim_start;
uint32_t __attribute__((weak)) sim_now, __attribute__((weak)) sim_start;
static void __attribute__((noreturn, used)) child(void)
{
    /* 卡死 20 秒就當作當掉，和模擬器的 alarm(20) 相同 */
    REG(0x40009510u) = 4; REG(0x40009508u) = 3; REG(0x40009540u) = 20000000u; REG(0x40009304u) = 1u << 16;
    REG(0xE000E100u) = 1u << 9; REG(0x40009000u) = 1;
    sim_now = sim_start;
    app_init();
    int rc = K.fn();
    fflush(stdout);
    hil_child_end(rc & 0x7f);
}
int sim_boot(int (*fn)(void))
{
    hil_keep.ops = 0; fflush(stdout);
    if (setjmp(K.jb) == 0) {
        uint32_t sp; __asm volatile("mov %0, sp" : "=r"(sp));
        size_t n = (size_t)((char *)_eheap - (char *)_sdata);
        if (n > SNAP || (uint32_t)_top - sp > STACK) { raws("HIL：快照放不下\n"); finish(96); }
        K.sp = sp; K.fn = fn; K.state = CHILD;
        memcpy(K.ram, _sdata, n); memcpy(K.stack, (void *)sp, (uint32_t)_top - sp);
        reset();
    }
    hil_keep.cut = 0;
    return K.rc;
}
static void __attribute__((used, noreturn)) start_c(void)
{
    REG(0x40000558u) = 0x5Au;                                                    /* 重置後讓除錯器仍連得上 */
    REG(0x40000100u) = 0; REG(0x40000000u) = 1; while (!REG(0x40000100u)) { }     /* 石英振盪器，UART 與計時才準 */
    REG(0x4001E540u) = 1;
    REG(0xE000EDFCu) |= 1u << 24; REG(0xE0001000u) |= 1;                         /* 週期計數器 */
    uart_init();
    if (K.id == HIL_ID && K.state == PARENT) { restore(); longjmp(K.jb, 1); }
    if (K.id == HIL_ID && K.state == CHILD) {
        restore();
        __asm volatile("msr msp, %0\n b child" : : "r"(K.sp & ~7u));
        __builtin_unreachable();
    }
    memcpy(_sdata, _sidata, (size_t)((char *)_edata - (char *)_sdata));
    memset(_sbss, 0, (size_t)((char *)_ebss - (char *)_sbss));
    memset(_ssim, 0, (size_t)((char *)_esim - (char *)_ssim));
    memset(&hil_keep, 0, sizeof hil_keep); memset(hil_keep.nv, 0xff, sizeof hil_keep.nv);
    K.id = HIL_ID; K.state = IDLE; K.n = 0; K.sum = 2166136261u;
    char b[32]; sprintf(b, "\nHIL-START %08lx\n", (unsigned long)HIL_ID); raws(b);
    __asm volatile("msr msp, %0\n b run_main" : : "r"(_top));
    __builtin_unreachable();
}
static void __attribute__((used, noreturn)) run_main(void) { finish(main()); }
void __attribute__((naked)) Reset_Handler(void) { __asm volatile("b start_c"); }
static void crash(void) { if (K.state == CHILD) hil_child_end(HIL_CRASH); K.state = IDLE; raws("\nHIL：當掉\n"); finish(HIL_CRASH); }
static void none(void) { crash(); }
void __attribute__((weak)) hil_tick(void) { crash(); }
void __attribute__((weak)) hil_uart(void) { crash(); }
__attribute__((section(".vectors"), used)) void *const vectors[16 + 48] = {
    boot_stack + sizeof boot_stack, Reset_Handler, [2 ... 6] = crash, [11 ... 14] = none, [15] = hil_tick, [16 ... 17] = none, [18] = hil_uart, [19 ... 63] = none };

/* ---- Flash ---- */
#define NVMC 0x4001E000u
#define RAMFUNC __attribute__((section(".ramfunc"), noinline, long_call))
static RAMFUNC void nvmc(uint32_t mode, volatile uint32_t *at, uint32_t v, uint32_t cut_cycles)
{
    REG(NVMC + 0x504) = mode;
    uint32_t t = REG(0xE0001004u);
    *at = v;
    if (cut_cycles) { while (REG(0xE0001004u) - t < cut_cycles) { } REG(0xE000ED0Cu) = 0x05FA0004u; for (;;) { } }
    while (!REG(NVMC + 0x400)) { }
    REG(NVMC + 0x504) = 0;
}
static int blank(int page) { for (uint32_t i = 0; i < 0x1000u; i += 4) if (REG(HIL_PAGE(page) + i) != 0xFFFFFFFFu) return 0; return 1; }
void hil_flash_erase(int page, uint32_t cut_us)
{
    hil_keep.erases++;
    if (cut_us) { hil_keep.cut_erases++; K.rc = HIL_POWERCUT; K.state = PARENT; }
    nvmc(2, &REG(NVMC + 0x508), HIL_PAGE(page), cut_us * 64u);
    memset(hil_keep.times[page], 0, sizeof hil_keep.times[page]);
    if (!blank(page)) hil_keep.misuse++;
}
void hil_flash_word(uint32_t addr, uint32_t v, uint32_t mask, int cut)
{
    uint32_t w = (addr & 0xFFFu) / 4u;
    if ((REG(addr) & v & mask) != (v & mask)) hil_keep.misuse++;                  /* 只能把 1 變成 0 */
    if (w < 64u && ++hil_keep.times[(addr >> 12) & 1u][w] > 2u) hil_keep.misuse++;  /* 抹除之間同一個字最多寫 2 次 */
    if (cut) { K.rc = HIL_POWERCUT; K.state = PARENT; }
    nvmc(1, &REG(addr), v, cut ? 20u * 64u : 0);
    if ((REG(addr) & mask) != (v & mask)) hil_keep.misuse++;
}
void hil_flash_write(uint32_t addr, const void *b, size_t n)
{
    const uint8_t *p = b;
    while (n) {
        uint32_t w = 0xFFFFFFFFu, m = 0, at = addr & ~3u; int cut = 0;
        do {
            if (++hil_keep.ops == hil_keep.cut) cut = 1;
            w &= ~(0xFFu << (8u * (addr & 3u))) | ((uint32_t)*p << (8u * (addr & 3u)));
            m |= 0xFFu << (8u * (addr & 3u));
            addr++; p++; n--;
        } while (n && (addr & 3u));
        hil_flash_word(at, w, m, cut);
    }
}
void hil_flash_erase_ops(int page, int ops)
{
    long k = hil_keep.cut - hil_keep.ops;
    hil_keep.ops += ops;
    hil_flash_erase(page, k > 0 && k <= ops ? (uint32_t)(k * 85000 / ops) : 0);
}
