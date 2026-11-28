#include "calc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 命令行模式：argv[1..argc-1] 用单个空格拼成一个表达式。
   加载日志到内存但不显示；计算后写日志、打印结果。 */
int shell_run_command_line(int argc, char **argv)
{
    size_t total = 1;
    char *expr;
    EvalResult r;
    char out[256];
    History *h;
    int i, rc;

    if (argc < 2) return 0;

    for (i = 1; i < argc; i++) total += strlen(argv[i]) + 1;
    expr = (char *)malloc(total);
    if (!expr) return 1;
    expr[0] = '\0';
    for (i = 1; i < argc; i++) {
        if (i > 1) strcat(expr, " ");
        strcat(expr, argv[i]);
    }

    eval_init();

    /* 内建命令：help 打印帮助正文，exit 静默退出；二者均不记日志 */
    if (strcmp(expr, "help") == 0) {
        printf("%s", calc_help_text());
        free(expr);
        return 0;
    }
    if (strcmp(expr, "exit") == 0) {
        free(expr);
        return 0;
    }

    h = history_create();
    history_load(h, calc_log_path());   /* 仅加载，不显示 */
    history_free(h);

    r = eval_expr(expr);
    format_result(&r, out, sizeof(out));

    /* 错误也作为结果写入日志 */
    history_save_line(calc_log_path(), expr, out);

    printf("%s\n", out);
    rc = (r.err == E_OK) ? 0 : 1;

    free(expr);
    return rc;
}
