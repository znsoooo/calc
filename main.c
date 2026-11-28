#include "calc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
/* 日志放在 exe 同目录 */
static char g_log_path[MAX_PATH] = "calc.log";

const char *calc_log_path(void) { return g_log_path; }

static void init_log_path(void)
{
    wchar_t wide[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, wide, MAX_PATH);
    if (n > 0) {
        wchar_t *slash = wcsrchr(wide, L'\\');
        if (slash) {
            wcscpy(slash + 1, L"calc.log");
            WideCharToMultiByte(CP_UTF8, 0, wide, -1, g_log_path, MAX_PATH, NULL, NULL);
        }
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                    PWSTR lpCmdLine, int nCmdShow)
{
    wchar_t **argv;
    char **uargv;
    int i, argc, rc;
    (void)hInstance; (void)hPrevInstance; (void)lpCmdLine; (void)nCmdShow;

    /* 本程序编译为 GUI 子系统（-mwindows），启动时不会创建控制台黑框。
       命令行模式下再按需附加到父进程已存在的控制台，用于输出结果。 */
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;

    init_log_path();
    eval_init();

    uargv = (char **)malloc((size_t)argc * sizeof(char *));
    if (!uargv) return 1;
    for (i = 0; i < argc; i++) {
        int need = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, NULL, 0, NULL, NULL);
        uargv[i] = (char *)malloc((size_t)need + 1);
        WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, uargv[i], need, NULL, NULL);
    }

    if (argc > 1) {
        /* 命令行模式：附加父控制台并重定向 stdout/stderr 后才能打印。
           从资源管理器直接双击带参数启动时没有父控制台，AttachConsole 会失败，
           此时无输出窗口，但计算与日志逻辑照常执行。 */
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
        rc = shell_run_command_line(argc, uargv);
    } else {
        /* GUI 模式：GUI 子系统无控制台，直接开窗口，不闪黑框 */
        rc = calc_gui_run();
    }

    for (i = 0; i < argc; i++) free(uargv[i]);
    free(uargv);
    LocalFree(argv);
    return rc;
}
#else
static char g_log_path[] = "calc.log";
const char *calc_log_path(void) { return g_log_path; }

int main(int argc, char **argv)
{
    eval_init();
    if (argc > 1) return shell_run_command_line(argc, argv);
    fprintf(stderr, "GUI mode requires Windows. Use command-line args to evaluate.\n");
    return 0;
}
#endif
