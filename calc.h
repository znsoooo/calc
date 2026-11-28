#ifndef CALC_H
#define CALC_H

#include <stddef.h>

/* ============ 错误码 ============ */
typedef enum {
    E_OK = 0,
    E_SYNTAX,       /* SyntaxError */
    E_NAME,         /* NameError */
    E_ZERO_DIV,     /* ZeroDivisionError */
    E_DOMAIN,       /* ValueError */
    E_OVERFLOW,     /* OverflowError */
    E_TYPE          /* TypeError */
} ErrCode;

/* ============ 显示格式（hex/oct/bin/dec 只改显示，不改数值） ============ */
typedef enum {
    FMT_DEC = 0,
    FMT_HEX,
    FMT_OCT,
    FMT_BIN
} Fmt;

/* ============ 求值结果 ============ */
typedef struct {
    double  value;
    Fmt     fmt;
    ErrCode err;
    char    errmsg[160];   /* 完整这一行，如 "ZeroDivisionError: division by zero" */
} EvalResult;

/* ============ 历史条目 ============ */
typedef struct {
    char *expr;   /* >>> 之后的表达式 */
    char *out;    /* 结果行 */
} Entry;

typedef struct {
    Entry  *items;
    size_t  count;
    size_t  cap;
    size_t  cursor;   /* [0, count]；==count 表示空输入行（IDLE 风格） */
} History;

/* ============ util.c ============ */
char *xstrdup(const char *s);
char *str_trim(const char *s);
int   utf8_decode(const unsigned char *p, size_t len, unsigned int *cp, int *clen);
const char *err_code_name(ErrCode e);
const char *calc_help_text(void);   /* 帮助窗口与命令行 help 共用的帮助正文（\n 换行） */

/* ============ eval.c ============ */
void       eval_init(void);
EvalResult eval_expr(const char *expr);
void       format_result(const EvalResult *r, char *buf, size_t n);

/* ============ history.c ============ */
History *history_create(void);
void history_free(History *h);
void history_add(History *h, const char *expr, const char *out);
void history_load(History *h, const char *path);
void history_truncate_last(History *h, const char *path, size_t max_pairs);
void history_save_line(const char *path, const char *expr, const char *out);
void history_clear(History *h, const char *path);
void history_prev(History *h, char *buf, size_t n);
void history_next(History *h, char *buf, size_t n);

/* ============ shell.c ============ */
int shell_run_command_line(int argc, char **argv);

/* ============ 资源 ID ============ */
#define IDI_CALC 100

/* ============ 平台相关 ============ */
const char *calc_log_path(void);
int  calc_gui_run(void);

#endif /* CALC_H */
