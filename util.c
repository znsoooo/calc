#include "calc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

char *str_trim(const char *s)
{
    const char *a = s;
    const char *b;
    while (*a && isspace((unsigned char)*a)) a++;
    b = a + strlen(a);
    while (b > a && isspace((unsigned char)b[-1])) b--;
    char *out = (char *)malloc((size_t)(b - a) + 1);
    if (!out) return NULL;
    memcpy(out, a, (size_t)(b - a));
    out[b - a] = '\0';
    return out;
}

/* 把 p 指向的 UTF-8 序列解码出一个码点。返回码点值；clen 为消耗字节数。
   非法序列返回 0xFFFD 且 clen=1。 */
int utf8_decode(const unsigned char *p, size_t len, unsigned int *cp, int *clen)
{
    unsigned char c;
    if (!p || len == 0) { *cp = 0xFFFD; *clen = 1; return 0xFFFD; }
    c = p[0];
    if (c < 0x80) { *cp = c; *clen = 1; return (int)c; }
    if ((c & 0xE0) == 0xC0 && len >= 2) {
        *cp = ((unsigned int)(c & 0x1F) << 6) | (unsigned int)(p[1] & 0x3F);
        *clen = 2; return (int)*cp;
    }
    if ((c & 0xF0) == 0xE0 && len >= 3) {
        *cp = ((unsigned int)(c & 0x0F) << 12) |
              ((unsigned int)(p[1] & 0x3F) << 6) |
              (unsigned int)(p[2] & 0x3F);
        *clen = 3; return (int)*cp;
    }
    if ((c & 0xF8) == 0xF0 && len >= 4) {
        *cp = ((unsigned int)(c & 0x07) << 18) |
              ((unsigned int)(p[1] & 0x3F) << 12) |
              ((unsigned int)(p[2] & 0x3F) << 6) |
              (unsigned int)(p[3] & 0x3F);
        *clen = 4; return (int)*cp;
    }
    *cp = 0xFFFD; *clen = 1; return 0xFFFD;
}

const char *err_code_name(ErrCode e)
{
    switch (e) {
        case E_SYNTAX:   return "SyntaxError";
        case E_NAME:     return "NameError";
        case E_ZERO_DIV: return "ZeroDivisionError";
        case E_DOMAIN:   return "ValueError";
        case E_OVERFLOW: return "OverflowError";
        case E_TYPE:     return "TypeError";
        default:         return "Error";
    }
}

/* 帮助正文：GUI 帮助窗口与命令行 help 共用。末尾保留一个空行。 */
const char *calc_help_text(void)
{
    return
        "Calculator — 帮助\n"
        "\n"
        "纯 C 编写的 Python 风格 Windows 计算器\n"
        "\n"
        "[运算符]\n"
        "   算术: +(加)  -(减)  *(乘)  /(除)  //(整除)  %(取模)  **(次方)\n"
        "         ×(乘)  ÷(除)\n"
        "   位算: &(且)  |(或)  ^(异或)  ~(取反)  <<(左移)  >>(右移)\n"
        "   阶乘: n!\n"
        "   开根: √n\n"
        "\n"
        "[数学函数]\n"
        "   基础: abs(x)  sqrt(x)  pow(x, y)  exp(x)\n"
        "   对数: log(x, base=e)  log2(x)  log10(x)\n"
        "   三角: sin  cos  tan  asin  acos  atan\n"
        "         sinr cosr tanr asinr acosr atanr\n"
        "         sind cosd tand asind acosd atand\n"
        "   取整: int(x)  floor(x)  ceil(x)  round(x)  trunc(x)\n"
        "   整数: gcd(x, ...)  lcm(x, ...)\n"
        "   排列组合: perm(n, k)  comb(n, k)  P(n, k)  C(n, k)\n"
        "   进制: hex(x)  oct(x)  bin(x)  dec(x)\n"
        "\n"
        "[数学常量]\n"
        "   e  pi  tau  inf  nan  π\n"
        "\n"
        "[内建命令]\n"
        "   help  显示本帮助 (F1同效)\n"
        "   exit  退出程序\n"
        "   cls / clear  清屏并清空日志\n"
        "\n"
        "[命令行模式]\n"
        "   calc 表达式\n"
        "   calc 2 + 3\n"
        "   calc \"sin(pi/2)\"\n"
        "\n"
        "[关于]\n"
        "   作者: 李世先\n"
        "   邮箱: lsx7@sina.com\n"
        "   网址: https://github.com/znsoooo/calc\n"
        "   许可证: MIT License\n"
        ;
}
