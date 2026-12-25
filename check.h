/* 每個判斷印一行，不會在第一個錯誤停下來。測試跑完要回傳 0，其他回傳值都算沒有結果。 */
#ifndef CHECK_H
#define CHECK_H
#include <stdarg.h>
#include <stdio.h>
#define CHECK(c)        check_item(!!(c), "L%d %s", __LINE__, #c)
#define CHECK_AS(c, ...) check_item(!!(c), __VA_ARGS__)      /* 自己取名，例如帶上是哪一筆資料 */
#define SAME(name, value) (printf("SAME %s %s\n", (name), (value)), fflush(stdout))   /* 搬移前後必須相同的輸出 */
static inline int check_item(int ok, const char *name, ...)
{
    va_list a; va_start(a, name);
    printf("%s ", ok ? "PASS" : "FAIL"); vprintf(name, a); putchar('\n'); fflush(stdout);
    va_end(a);
    return ok;
}
#endif
