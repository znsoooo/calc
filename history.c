#include "calc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

History *history_create(void)
{
    History *h = (History *)calloc(1, sizeof(History));
    if (!h) return NULL;
    h->cap = 32;
    h->items = (Entry *)calloc(h->cap, sizeof(Entry));
    return h;
}

void history_free(History *h)
{
    size_t i;
    if (!h) return;
    for (i = 0; i < h->count; i++) {
        free(h->items[i].expr);
        free(h->items[i].out);
    }
    free(h->items);
    free(h);
}

void history_add(History *h, const char *expr, const char *out)
{
    if (!h || !expr || !out) return;
    if (h->count >= h->cap) {
        size_t nc = h->cap * 2;
        Entry *p = (Entry *)realloc(h->items, nc * sizeof(Entry));
        if (!p) return;
        h->items = p;
        h->cap = nc;
    }
    h->items[h->count].expr = xstrdup(expr);
    h->items[h->count].out  = xstrdup(out);
    h->count++;
    h->cursor = h->count;  /* 新提交后游标回到空行 */
}

/* 日志即屏幕镜像：每两条一组，第一条以 ">>> " 开头，第二条为结果。
   解析时容错：落单的提示符或坏行直接跳过。 */
void history_load(History *h, const char *path)
{
    FILE *f;
    char line[8192];
    char pending[8192];
    int have_pending = 0;

    if (!h || !path) return;
    f = fopen(path, "r");
    if (!f) return;

    while (fgets(line, (int)sizeof(line), f)) {
        size_t n = strlen(line);
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = '\0';
        if (n == 0) continue;

        if (strncmp(line, ">>> ", 4) == 0) {
            snprintf(pending, sizeof(pending), "%s", line + 4);
            have_pending = 1;
        } else if (have_pending) {
            history_add(h, pending, line);
            have_pending = 0;
        }
    }
    fclose(f);
    h->cursor = h->count;
}

/* GUI 启动时调用：把历史(及日志文件)截断为最后 max_pairs 对。
   会话进行中不再调用，因此运行中可超过上限；命令行模式也不调用，只追加。
   无论是否真的截断，都把日志重写为内存中的干净历史，保证日志=界面镜像。 */
void history_truncate_last(History *h, const char *path, size_t max_pairs)
{
    size_t drop, i;
    FILE *f;

    if (!h) return;
    if (h->count > max_pairs) {
        drop = h->count - max_pairs;
        for (i = 0; i < drop; i++) {
            free(h->items[i].expr);
            free(h->items[i].out);
        }
        memmove(h->items, h->items + drop, (h->count - drop) * sizeof(Entry));
        h->count -= drop;
    }
    h->cursor = h->count;   /* 游标回到末尾空行 */

    if (!path) return;
    f = fopen(path, "w");
    if (!f) return;
    for (i = 0; i < h->count; i++)
        fprintf(f, ">>> %s\n%s\n", h->items[i].expr, h->items[i].out);
    fclose(f);
}

void history_save_line(const char *path, const char *expr, const char *out)
{
    FILE *f;
    if (!path || !expr || !out) return;
    f = fopen(path, "a");
    if (!f) return;
    fprintf(f, ">>> %s\n%s\n", expr, out);
    fclose(f);
}

void history_clear(History *h, const char *path)
{
    size_t i;
    FILE *f;
    if (h) {
        for (i = 0; i < h->count; i++) {
            free(h->items[i].expr);
            free(h->items[i].out);
        }
        h->count = 0;
        h->cursor = 0;
    }
    if (path) {
        f = fopen(path, "w");   /* 截断：同时清除 log */
        if (f) fclose(f);
    }
}

/* IDLE 风格：历史末尾有一个空位。cursor==count 时输入框为空。 */
void history_prev(History *h, char *buf, size_t n)
{
    const char *s;
    if (!h || !buf || n == 0) return;
    if (h->cursor > 0) h->cursor--;
    s = (h->cursor < h->count) ? h->items[h->cursor].expr : "";
    snprintf(buf, n, "%s", s);
}

void history_next(History *h, char *buf, size_t n)
{
    const char *s;
    if (!h || !buf || n == 0) return;
    if (h->cursor < h->count) h->cursor++;
    s = (h->cursor < h->count) ? h->items[h->cursor].expr : "";
    snprintf(buf, n, "%s", s);
}
