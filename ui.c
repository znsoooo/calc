#include "calc.h"

#ifdef _WIN32

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>   /* Shell_NotifyIcon：系统托盘 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define IDC_OUT      1001
#define IDC_IN       1002
#define IDC_HELP_OK  2001
#define ID_TRAY_SHOW 3001       /* 托盘右键菜单：显示 */
#define ID_TRAY_EXIT 3002       /* 托盘右键菜单：退出 */
#define ID_TRAY_ICON 1          /* 托盘图标 ID */
#define WM_APP_SUBMIT (WM_APP + 1)
#define WM_APP_HELP   (WM_APP + 2)
#define WM_APP_EXIT   (WM_APP + 3)
#define WM_TRAYICON   (WM_APP + 4)   /* 托盘图标回调消息 */

static HINSTANCE     g_hInst;
static HWND          g_hwnd;
static HWND          g_out;
static HWND          g_in;
static HWND          g_help;
static HWND          g_help_text;
static HFONT         g_font;
static HBRUSH        g_brush_white;
static int           g_input_h;      /* 输入框高度，按字体行高推算，使文字上下居中 */
static WNDPROC       g_in_old_proc;
static WNDPROC       g_out_old_proc;
static WNDPROC       g_help_edit_old_proc;
static History      *g_hist;
static HICON         g_icon_small;    /* 小图标 16x16：系统托盘 / 标题栏小图标 */
static HICON         g_icon_big;      /* 大图标 32x32：Alt-Tab / 任务栏按钮 */
static NOTIFYICONDATAW g_nid;        /* 系统托盘图标数据 */
static int           g_tray_added = 0;   /* 托盘图标是否已添加 */

/* ---------- 编码转换 ---------- */
static wchar_t *u8_to_w(const char *s)
{
    int need = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)malloc(((size_t)need + 1) * sizeof(wchar_t));
    if (!w) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, need);
    w[need] = 0;
    return w;
}

/* ---------- 输入字符白名单 ----------
   只允许表达式可能用到的字符；@ # $ ? : ; ' " \ [ ] { } 等一律拒绝。
   控制字符(<0x20)放行，如退格/回车/Tab；非 ASCII 仅放行表达式支持的全角符号。 */
static int is_allowed_char(unsigned int c)
{
    if (c < 0x20 || c == 0x7F) return 1;                 /* 控制字符 */
    if (c >= '0' && c <= '9') return 1;
    if (c >= 'a' && c <= 'z') return 1;
    if (c >= 'A' && c <= 'Z') return 1;
    switch (c) {
        case ' ': case '\t':
        case '+': case '-': case '*': case '/': case '%':
        case '^': case '&': case '|': case '~': case '<': case '>':
        case '!': case '(': case ')': case ',': case '.': case '_':
        case '=':                                          /* 兼容粘贴，解析会报错 */
            return 1;
        default:
            break;
    }
    /* 表达式支持的全角/特殊符号：π(03C0) ×(00D7) ÷(00F7) √(221A) 全角空格(3000) */
    if (c == 0x03C0 || c == 0x00D7 || c == 0x00F7 || c == 0x221A || c == 0x3000)
        return 1;
    return 0;
}

/* ---------- 输出区（只读 EDIT）追加一行 ----------
   采用"延迟换行"：新行到来时才给上一行补 \r\n，最后一行末尾不留换行，
   这样界面底部不会出现空行；日志写入独立进行，格式不受影响。 */
static void out_append(const char *text)
{
    wchar_t *w = u8_to_w(text);
    int len;
    if (!w) return;
    /* 先把插入点强制移到文本末尾，再插入，避免用户点击改变光标位置后插到中间 */
    len = GetWindowTextLengthW(g_out);
    SendMessageW(g_out, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    if (len > 0)
        SendMessageW(g_out, EM_REPLACESEL, (WPARAM)FALSE, (LPARAM)L"\r\n");
    SendMessageW(g_out, EM_REPLACESEL, (WPARAM)FALSE, (LPARAM)w);
    free(w);
}

static void out_line(const char *text) { out_append(text); }

static void out_scroll_bottom(void)
{
    /* 三重保险：设置插入点 + EM_SCROLLCARET + WM_VSCROLL/SB_BOTTOM，
       确保无焦点时也能滚到最新一行。 */
    int len = GetWindowTextLengthW(g_out);
    SendMessageW(g_out, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_out, EM_SCROLLCARET, 0, 0);
    SendMessageW(g_out, WM_VSCROLL, (WPARAM)SB_BOTTOM, (LPARAM)0);
}

/* ---------- 输入框文本，光标置于末尾 ---------- */
static void set_input(const char *s)
{
    wchar_t *w = u8_to_w(s);
    int len;
    if (!w) return;
    SetWindowTextW(g_in, w);
    len = GetWindowTextLengthW(g_in);
    SendMessageW(g_in, EM_SETSEL, (WPARAM)len, (LPARAM)len);  /* 光标到文本最后 */
    SetFocus(g_in);
    free(w);
}

static char *get_input(void)
{
    int len = GetWindowTextLengthW(g_in);
    wchar_t *w = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    char *out;
    int need;
    if (!w) return NULL;
    GetWindowTextW(g_in, w, len + 1);
    need = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    out = (char *)malloc((size_t)need + 1);
    if (out) WideCharToMultiByte(CP_UTF8, 0, w, -1, out, need, NULL, NULL);
    free(w);
    return out;
}

/* ---------- 帮助窗口 ---------- */
static LRESULT CALLBACK help_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static void show_help(void)
{
    RECT rc, prc;
    const int ww = 600, wh = 545;   /* 固定尺寸 */
    if (g_help) {
        SetForegroundWindow(g_help);
        if (g_help_text) {
            SetFocus(g_help_text);
            SendMessageW(g_help_text, EM_SETSEL, 0, 0);  /* 光标置于文本最开头 */
        }
        return;
    }
    /* 相对主窗口居中 */
    GetWindowRect(g_hwnd, &prc);
    rc.left   = prc.left + ((prc.right - prc.left) - ww) / 2;
    rc.top    = prc.top  + ((prc.bottom - prc.top) - wh) / 2;
    if (rc.left < 0) rc.left = 0;
    if (rc.top  < 0) rc.top  = 0;

    /* 注意：窗口本身不加 WS_VSCROLL，滚动条只属于内部文本框 */
    g_help = CreateWindowExW(WS_EX_DLGMODALFRAME, L"CalcHelpClass", L"Calculator - Help",
                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                rc.left, rc.top, ww, wh,
                g_hwnd, NULL, g_hInst, NULL);
    if (!g_help) return;
    /* 模态：禁用主窗口，帮助窗口关闭前不能操作主界面 */
    EnableWindow(g_hwnd, FALSE);
    ShowWindow(g_help, SW_SHOW);
    SetForegroundWindow(g_help);
    if (g_help_text) {
        SetFocus(g_help_text);
        SendMessageW(g_help_text, EM_SETSEL, 0, 0);  /* 光标置于文本最开头 */
    }
}

/* 帮助文本框子类：Ctrl+A 全选 */
static LRESULT CALLBACK help_edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_KEYDOWN:
            if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        default:
            break;
    }
    return CallWindowProcW(g_help_edit_old_proc, hwnd, msg, wp, lp);
}

static LRESULT CALLBACK help_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_CREATE: {
            RECT rc;
            wchar_t *w;
            HWND hbtn;
            GetClientRect(hwnd, &rc);
            g_help_text = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
                        ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL | WS_TABSTOP,
                        12, 12, rc.right - 24, rc.bottom - 60,
                        hwnd, NULL, g_hInst, NULL);
            /* 与主界面相同的字体（Consolas 18） */
            SendMessageW(g_help_text, WM_SETFONT, (WPARAM)g_font, TRUE);
            /* 子类化文本框：Ctrl+A 全选 */
            g_help_edit_old_proc = (WNDPROC)SetWindowLongPtrW(g_help_text, GWLP_WNDPROC,
                                                              (LONG_PTR)help_edit_proc);
            w = u8_to_w(calc_help_text());
            if (w) {
                /* 把 \n 转成 \r\n，EDIT 多行控件才正确换行 */
                size_t i, j = 0, n = wcslen(w);
                wchar_t *crlf = (wchar_t *)malloc((n * 2 + 2) * sizeof(wchar_t));
                if (crlf) {
                    for (i = 0; i < n; i++) {
                        if (w[i] == L'\n') crlf[j++] = L'\r';
                        crlf[j++] = w[i];
                    }
                    crlf[j] = 0;
                    SetWindowTextW(g_help_text, crlf);
                    free(crlf);
                }
                free(w);
            }
            /* OK 按钮水平居中，字体与主界面一致 */
            hbtn = CreateWindowExW(0, L"BUTTON", L"OK",
                        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                        (rc.right - 80) / 2, rc.bottom - 38, 80, 26,
                        hwnd, (HMENU)IDC_HELP_OK, g_hInst, NULL);
            if (hbtn) SendMessageW(hbtn, WM_SETFONT, (WPARAM)g_font, TRUE);
            return 0;
        }
        case WM_SIZE: {
            RECT rc;
            HWND hbtn;
            GetClientRect(hwnd, &rc);
            if (g_help_text) MoveWindow(g_help_text, 12, 12, rc.right - 24, rc.bottom - 60, TRUE);
            hbtn = GetDlgItem(hwnd, IDC_HELP_OK);
            if (hbtn) MoveWindow(hbtn, (rc.right - 80) / 2, rc.bottom - 38, 80, 26, TRUE);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_HELP_OK) { DestroyWindow(hwnd); return 0; }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            g_help = NULL;
            g_help_text = NULL;
            /* 关闭帮助后恢复主窗口可操作，并把焦点还给输入框 */
            EnableWindow(g_hwnd, TRUE);
            SetForegroundWindow(g_hwnd);
            SetFocus(g_in);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---------- 提交 ---------- */
static void do_submit(void)
{
    char *raw = get_input();
    char *expr;
    EvalResult r;
    char out[256];
    char line[4096];
    int is_cmd = 0;

    if (!raw) return;
    expr = str_trim(raw);
    free(raw);
    if (!expr) return;
    if (*expr == '\0') { free(expr); return; }

    /* cls / clear：清屏并清空 log */
    if (strcmp(expr, "cls") == 0 || strcmp(expr, "clear") == 0) {
        SetWindowTextW(g_out, L"");
        history_clear(g_hist, calc_log_path());
        is_cmd = 1;
    }
    /* help：弹出帮助窗口；exit：退出。均不记日志 */
    if (strcmp(expr, "help") == 0) {
        show_help();
        is_cmd = 1;
    }
    if (strcmp(expr, "exit") == 0) {
        PostMessageW(g_hwnd, WM_APP_EXIT, 0, 0);
        is_cmd = 1;
    }

    if (!is_cmd) {
        r = eval_expr(expr);
        format_result(&r, out, sizeof(out));

        snprintf(line, sizeof(line), ">>> %s", expr);
        out_line(line);
        out_line(out);                 /* 错误也作为一行结果输出 */
        out_scroll_bottom();

        history_add(g_hist, expr, out);
        history_save_line(calc_log_path(), expr, out);
    }

    set_input("");
    free(expr);
}

/* ---------- 输入框子类：回车提交 / 上下键 / Ctrl+A / 字符过滤 / Alt-P/N / F1 ---------- */
static LRESULT CALLBACK in_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_CHAR:
            /* 直接拦截非法字符，使其根本无法输入（组合法但不合法的组合留给解析报错） */
            if (wp != VK_BACK && wp != VK_RETURN && wp != VK_TAB && wp != VK_ESCAPE) {
                if (!is_allowed_char((unsigned int)wp)) return 0;
            }
            break;
        case WM_KEYDOWN:
            if (wp == VK_RETURN) {
                SendMessageW(g_hwnd, WM_APP_SUBMIT, 0, 0);
                return 0;
            }
            if (wp == VK_F1) {
                SendMessageW(g_hwnd, WM_APP_HELP, 0, 0);
                return 0;
            }
            /* ↑ / ↓ 回溯历史，set_input 已保证光标到末尾 */
            if (wp == VK_UP) {
                char buf[4096];
                history_prev(g_hist, buf, sizeof(buf));
                set_input(buf);
                return 0;
            }
            if (wp == VK_DOWN) {
                char buf[4096];
                history_next(g_hist, buf, sizeof(buf));
                set_input(buf);
                return 0;
            }
            /* Ctrl+A 全选 */
            if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        case WM_SYSKEYDOWN:
            if (wp == VK_F1) {
                SendMessageW(g_hwnd, WM_APP_HELP, 0, 0);
                return 0;
            }
            /* Alt+P 向前、Alt+N 向后；虚拟键码对字母恒为大写 */
            if (wp == 'P') {
                char buf[4096];
                history_prev(g_hist, buf, sizeof(buf));
                set_input(buf);
                return 0;
            }
            if (wp == 'N') {
                char buf[4096];
                history_next(g_hist, buf, sizeof(buf));
                set_input(buf);
                return 0;
            }
            break;
        default:
            break;
    }
    return CallWindowProcW(g_in_old_proc, hwnd, msg, wp, lp);
}

/* ---------- 输出区子类：Ctrl+A 全选 / 双击选行 ---------- */
static LRESULT CALLBACK out_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_KEYDOWN:
            /* Ctrl+A 全选 */
            if (wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            if (wp == VK_F1) {
                SendMessageW(g_hwnd, WM_APP_HELP, 0, 0);
                return 0;
            }
            break;
        case WM_LBUTTONDBLCLK: {
            /* 双击选中点击所在行的正文(不含换行符)。
               算式行以 ">>> " 开头，排除前导符，只选中后面的算式；
               结果行则整行选中。 */
            LRESULT pos;
            int line, start, len;
            wchar_t buf[4100];
            /* 标准 EDIT 的 EM_CHARFROMPOS：lParam 按值传 POINT(即鼠标坐标)。
               返回 LOWORD=字符索引, HIWORD=行号。 */
            pos = SendMessageW(hwnd, EM_CHARFROMPOS, 0, lp);
            line = HIWORD(pos);
            if (line < 0) break;
            start = (int)SendMessageW(hwnd, EM_LINEINDEX, (WPARAM)line, 0);
            if (start < 0) break;
            len = (int)SendMessageW(hwnd, EM_LINELENGTH, (WPARAM)start, 0);
            if (len < 0) len = 0;

            /* 读取该行文本，判断是否为 ">>> " 算式行 */
            if (len < (int)(sizeof(buf) / sizeof(buf[0]))) {
                buf[0] = (wchar_t)(sizeof(buf) / sizeof(buf[0]) - 1); /* EM_GETLINE 需在首字写容量 */
                SendMessageW(hwnd, EM_GETLINE, (WPARAM)line, (LPARAM)buf);
                buf[len] = 0;   /* EM_GETLINE 不自动补 NUL */
                if (len >= 4 && buf[0] == L'>' && buf[1] == L'>' &&
                    buf[2] == L'>' && buf[3] == L' ') {
                    start += 4;  /* 跳过前导 ">>> " */
                    len   -= 4;
                }
            }
            SendMessageW(hwnd, EM_SETSEL, (WPARAM)start, (LPARAM)(start + len));
            return 0;
        }
        default:
            break;
    }
    return CallWindowProcW(g_out_old_proc, hwnd, msg, wp, lp);
}

/* ---------- 系统托盘 ---------- */
static void tray_add(void)
{
    if (g_tray_added) return;
    memset(&g_nid, 0, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = ID_TRAY_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = g_icon_small;
    wcscpy(g_nid.szTip, L"Calculator");
    if (Shell_NotifyIconW(NIM_ADD, &g_nid))
        g_tray_added = 1;
}

static void tray_remove(void)
{
    if (!g_tray_added) return;
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_tray_added = 0;
}

/* 从托盘恢复：显示并置前，焦点回输入框 */
static void restore_from_tray(void)
{
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
    if (g_in) SetFocus(g_in);
}

/* 托盘右键菜单：先置前才能正确弹出并在外部点击后关闭 */
static void show_tray_menu(void)
{
    POINT pt;
    HMENU menu;
    if (!GetCursorPos(&pt)) return;
    menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, ID_TRAY_SHOW, L"显示 Calculator");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"退出");
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);   /* 促使菜单在失焦时关闭 */
    DestroyMenu(menu);
}

/* ---------- 主窗口过程 ---------- */
static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_CREATE: {
            /* 应用图标，同时用于标题栏、Alt-Tab 与系统托盘 */
            /* 按尺寸分别加载：ICON_BIG 用 32x32（Alt-Tab/任务栏），ICON_SMALL 用 16x16。
               旧代码以 (0,0) 加载只取 ICO 第一个 16x16，再赋给 ICON_BIG，放大后发糊。 */
            g_icon_small = (HICON)LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_CALC),
                                             IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
            g_icon_big = (HICON)LoadImageW(g_hInst, MAKEINTRESOURCEW(IDI_CALC),
                                           IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
            if (g_icon_big)   SendMessageW(hwnd, WM_SETICON, ICON_BIG,   (LPARAM)g_icon_big);
            if (g_icon_small) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_small);
            /* 输出区：标准 EDIT，多行、只读（可选中复制）、自动垂直滚动 */
            g_out = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
                        ES_READONLY | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                        0, 0, 0, 0, hwnd, (HMENU)IDC_OUT, g_hInst, NULL);
            /* 输入区：单行 EDIT */
            g_in = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                        0, 0, 0, 0, hwnd, (HMENU)IDC_IN, g_hInst, NULL);

            /* 恢复上一版字体：Consolas 18，两个控件共用 */
            g_font = CreateFontW(18, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
            SendMessageW(g_out, WM_SETFONT, (WPARAM)g_font, TRUE);
            SendMessageW(g_in,  WM_SETFONT, (WPARAM)g_font, TRUE);
            g_brush_white = CreateSolidBrush(RGB(255, 255, 255));

            /* 按字体行高推算输入框高度，并在左右留边距，使文字上下居中、不贴边 */
            {
                HDC hdc = GetDC(hwnd);
                TEXTMETRICW tm;
                SelectObject(hdc, g_font);
                GetTextMetricsW(hdc, &tm);
                ReleaseDC(hwnd, hdc);
                g_input_h = tm.tmHeight + 12;   /* 上下各留约 6px */
            }
            SendMessageW(g_in, EM_SETMARGINS, (WPARAM)(EC_LEFTMARGIN | EC_RIGHTMARGIN),
                         (LPARAM)MAKELPARAM(4, 4));

            /* 两个控件都子类化：输入框过滤字符，输出区支持全选/双击选行 */
            g_in_old_proc = (WNDPROC)SetWindowLongPtrW(g_in, GWLP_WNDPROC,
                                                       (LONG_PTR)in_proc);
            g_out_old_proc = (WNDPROC)SetWindowLongPtrW(g_out, GWLP_WNDPROC,
                                                        (LONG_PTR)out_proc);
            /* 启动重放历史 */
            {
                FILE *f = fopen(calc_log_path(), "r");
                if (f) {
                    char line[8192];
                    while (fgets(line, (int)sizeof(line), f)) {
                        size_t n = strlen(line);
                        while (n && (line[n-1] == '\n' || line[n-1] == '\r'))
                            line[--n] = '\0';
                        if (n) out_line(line);
                    }
                    fclose(f);
                    out_scroll_bottom();
                }
            }
            SetFocus(g_in);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
            /* 输出区(只读 EDIT 走 WM_CTLCOLORSTATIC)：白底黑字；输入框保持系统默认 */
            if ((HWND)lp == g_out) {
                SetTextColor((HDC)wp, RGB(0, 0, 0));
                SetBkColor((HDC)wp, RGB(255, 255, 255));
                return (LRESULT)g_brush_white;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_SIZE: {
            int w = LOWORD(lp), h = HIWORD(lp);
            MoveWindow(g_out, 0, 0, w, h - g_input_h, TRUE);
            MoveWindow(g_in, 0, h - g_input_h, w, g_input_h, TRUE);
            return 0;
        }
        case WM_APP_SUBMIT:
            do_submit();
            return 0;
        case WM_APP_HELP:
            show_help();
            return 0;
        case WM_APP_EXIT:
            /* exit 命令为真正退出：直接销毁窗口 */
            DestroyWindow(hwnd);
            return 0;
        case WM_TRAYICON:
            /* 双击左键恢复窗口；右键弹出菜单 */
            if (lp == WM_LBUTTONDBLCLK) {
                restore_from_tray();
            } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
                show_tray_menu();
            }
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == ID_TRAY_SHOW) { restore_from_tray(); return 0; }
            if (LOWORD(wp) == ID_TRAY_EXIT) { DestroyWindow(hwnd); return 0; }
            break;
        case WM_CLOSE:
            /* 点关闭按钮：隐藏到系统托盘，不真正退出 */
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_SETFOCUS:
            SetFocus(g_in);
            return 0;
        case WM_DESTROY:
            tray_remove();
            if (g_icon_small) DestroyIcon(g_icon_small);
            if (g_icon_big)   DestroyIcon(g_icon_big);
            if (g_font) DeleteObject(g_font);
            if (g_brush_white) DeleteObject(g_brush_white);
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

int calc_gui_run(void)
{
    WNDCLASSW wc;
    WNDCLASSW hwc;
    MSG msg;

    g_hInst = GetModuleHandleW(NULL);
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = L"CalcWndClass";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    if (!RegisterClassW(&wc)) return 1;

    memset(&hwc, 0, sizeof(hwc));
    hwc.lpfnWndProc = help_proc;
    hwc.hInstance = g_hInst;
    hwc.lpszClassName = L"CalcHelpClass";
    hwc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    hwc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    RegisterClassW(&hwc);

    g_hist = history_create();
    history_load(g_hist, calc_log_path());
    /* 启动时截断为最后 100 对（内存历史 + calc.log），界面随后从日志重放即为此结果。
       会话中继续追加不受限；命令行模式不调用此函数。 */
    history_truncate_last(g_hist, calc_log_path(), 100);

    {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        int ww = 760, wh = 580;
        int x = (sw - ww) / 2, y = (sh - wh) / 2;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        g_hwnd = CreateWindowExW(0, L"CalcWndClass", L"Calculator",
                    WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                    x, y, ww, wh,
                    NULL, NULL, g_hInst, NULL);
    }
    if (!g_hwnd) return 1;

    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    tray_add();   /* 创建系统托盘图标 */

    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYUP && msg.wParam == VK_F1) continue;
        /* 帮助窗口打开时，Esc 无论焦点在文本框还是 OK 按钮都关闭它 */
        if (g_help && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE &&
            (msg.hwnd == g_help || IsChild(g_help, msg.hwnd))) {
            DestroyWindow(g_help);
            continue;
        }
        /* 主窗口 Esc 隐藏到托盘：在消息循环统一拦截，无论焦点在输入框还是结果区都生效 */
        if (!g_help && msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE &&
            (msg.hwnd == g_hwnd || IsChild(g_hwnd, msg.hwnd))) {
            PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    history_free(g_hist);
    return 0;
}

#endif /* _WIN32 */
