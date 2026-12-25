/* 實機版的測試控制，介面和各產品的 vendor/simcore.h 相同。時間由測試推進，不是真的時間。 */
#include <stdio.h>
#include <string.h>
#include "hil.h"
struct sim_frame { uint32_t t; int len; uint8_t d[64]; };
#define BIG __attribute__((section(".simbss")))
struct sim_frame sim_frames[512] BIG;
static char rx[8192] BIG, txb[6144] BIG, ret[6144] BIG;
static int rxh BIG, rxt BIG, txn BIG;
int sim_nframes, sim_link_up = 1, sim_adc = 1000, sim_fault, sim_pwm = -1;
uint32_t sim_now, sim_start;
void app_step(void);
static void full(const char *what) { printf("HIL：%s 滿了\n", what); fflush(stdout); hil_child_end(HIL_CRASH); }   /* 不能默默丟掉 */
void hil_tx(const char *s, size_t n) { if (txn + n >= sizeof txb) full("輸出"); memcpy(txb + txn, s, n); txn += (int)n; }
int hil_rx1(void) { return rxh == rxt ? -1 : (uint8_t)rx[rxh++]; }
void hil_op(void) { if (++hil_keep.ops == hil_keep.cut) hil_child_end(HIL_POWERCUT); }
void hil_frame(const void *b, size_t n)
{ if (sim_nframes < 512 && n <= 64) { struct sim_frame *f = &sim_frames[sim_nframes++]; f->t = sim_now; f->len = (int)n; memcpy(f->d, b, n); } }
void __attribute__((weak)) hil_factory(void) { }
void sim_factory(void) { memset(hil_keep.nv, 0xff, sizeof hil_keep.nv); hil_keep.ops = hil_keep.cut = 0; hil_factory(); }
void sim_powercut_at(long n) { hil_keep.cut = n; }
long sim_ops(void) { return hil_keep.ops; }
void sim_run(uint32_t ms) { while (ms--) { sim_now++; app_step(); } }
void sim_type(const char *s) { if (rxh == rxt) rxh = rxt = 0; while (*s) { if (rxt >= (int)sizeof rx) return; rx[rxt++] = *s++; } }
const char *sim_out(void) { memcpy(ret, txb, (size_t)txn); ret[txn] = 0; txn = 0; return ret; }
const char *sim_cmd(const char *l) { sim_out(); sim_type(l); sim_type("\n"); sim_run(2); return sim_out(); }
