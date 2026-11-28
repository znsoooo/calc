#include "calc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>
#include <errno.h>
#include <stdint.h>
#include <limits.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define I64_MIN_AS_DBL (-9223372036854775808.0)
#define I64_MAX_EXCL   ( 9223372036854775808.0)

/* ==================== Token ==================== */
typedef enum {
    TOK_EOF = 0,
    TOK_NUM,
    TOK_IDENT,
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_DSLASH, TOK_PCT,
    TOK_POW, TOK_TILDE, TOK_AMP, TOK_PIPE, TOK_CARET,
    TOK_SHL, TOK_SHR,
    TOK_LPAREN, TOK_RPAREN, TOK_BANG, TOK_COMMA,
    TOK_SQRT
} TokType;

typedef struct {
    TokType type;
    double  num;
    char    ident[64];
} Token;

typedef struct {
    const unsigned char *src;
    size_t len;
    size_t pos;
    Token  cur;
    ErrCode err;
    char    errmsg[160];
} Lexer;

typedef struct {
    Lexer   lex;
    ErrCode err;
    char    errmsg[160];
    Fmt     fmt;
} Parser;

/* ==================== 基础工具 ==================== */
static void perr(Parser *p, ErrCode code, const char *fmt, ...)
{
    va_list ap;
    if (p->err != E_OK) return;      /* 只保留第一个错误 */
    p->err = code;
    va_start(ap, fmt);
    vsnprintf(p->errmsg, sizeof(p->errmsg), fmt, ap);
    va_end(ap);
}

static void lerr(Lexer *l, ErrCode code, const char *msg)
{
    if (l->err != E_OK) return;
    l->err = code;
    snprintf(l->errmsg, sizeof(l->errmsg), "%s", msg);
}

static int digit_val(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* 去掉下划线并做基本合法性检查；返回新串（需 free），失败返回 NULL */
static char *strip_us(const char *s, size_t n)
{
    char *out;
    size_t i, j = 0;
    if (n == 0) return NULL;
    if (s[0] == '_' || s[n-1] == '_') return NULL;
    out = (char *)malloc(n + 1);
    if (!out) return NULL;
    for (i = 0; i < n; i++) {
        if (s[i] == '_') {
            if (i + 1 < n && s[i+1] == '_') { free(out); return NULL; }
            continue;
        }
        out[j++] = s[i];
    }
    out[j] = '\0';
    if (j == 0) { free(out); return NULL; }
    return out;
}

/* 运算结果有限性检查 */
static double fin(Parser *p, double v)
{
    if (isnan(v)) {
        perr(p, E_DOMAIN, "ValueError: math domain error");
        return 0;
    }
    if (isinf(v)) {
        perr(p, E_OVERFLOW, "OverflowError: numerical result out of range");
        return 0;
    }
    return v;
}

/* ==================== 词法分析 ==================== */
static void lex_number(Lexer *l, Token *t)
{
    size_t start, n;
    int base = 10;
    char *buf, *endp;
    unsigned long long uv;
    double v;

    if (l->src[l->pos] == '0' && l->pos + 1 < l->len) {
        unsigned char nx = l->src[l->pos + 1];
        if (nx == 'x' || nx == 'X') { base = 16; l->pos += 2; }
        else if (nx == 'b' || nx == 'B') { base = 2; l->pos += 2; }
        else if (nx == 'o' || nx == 'O') { base = 8; l->pos += 2; }
    }

    start = l->pos;
    if (base != 10) {
        while (l->pos < l->len) {
            unsigned char c = l->src[l->pos];
            if (c == '_') { l->pos++; continue; }
            if (digit_val(c) >= 0 && digit_val(c) < base) { l->pos++; continue; }
            break;
        }
    } else {
        while (l->pos < l->len) {
            unsigned char c = l->src[l->pos];
            if (isdigit(c) || c == '.') { l->pos++; continue; }
            if (c == '_') { l->pos++; continue; }
            if (c == 'e' || c == 'E') {
                l->pos++;
                if (l->pos < l->len && (l->src[l->pos] == '+' || l->src[l->pos] == '-'))
                    l->pos++;
                continue;
            }
            break;
        }
    }
    n = l->pos - start;
    buf = strip_us((const char *)(l->src + start), n);
    if (!buf) {
        lerr(l, E_SYNTAX, "SyntaxError: invalid number");
        t->type = TOK_EOF;
        return;
    }

    errno = 0;
    if (base == 10) {
        v = strtod(buf, &endp);
        if (errno == ERANGE || isinf(v)) {
            lerr(l, E_OVERFLOW, "OverflowError: numerical result out of range");
            free(buf); t->type = TOK_EOF; return;
        }
        if (*endp != '\0') {
            lerr(l, E_SYNTAX, "SyntaxError: invalid number");
            free(buf); t->type = TOK_EOF; return;
        }
        t->num = v;
    } else {
        uv = strtoull(buf, &endp, base);
        if (errno == ERANGE || *endp != '\0' || uv > (unsigned long long)INT64_MAX) {
            lerr(l, E_OVERFLOW, "OverflowError: integer literal out of range");
            free(buf); t->type = TOK_EOF; return;
        }
        t->num = (double)uv;
    }
    free(buf);
    t->type = TOK_NUM;
}

static void lex_next(Lexer *l)
{
    Token *t = &l->cur;
    memset(t, 0, sizeof(*t));

    /* 跳过空白（含全角空格） */
    while (l->pos < l->len) {
        unsigned int cp; int cl;
        utf8_decode(l->src + l->pos, l->len - l->pos, &cp, &cl);
        if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0x3000) {
            l->pos += (size_t)cl;
        } else break;
    }
    if (l->pos >= l->len) { t->type = TOK_EOF; return; }

    {
        unsigned int cp; int cl;
        utf8_decode(l->src + l->pos, l->len - l->pos, &cp, &cl);
        if (cp >= 0x80) {
            switch (cp) {
                case 0x03C0:                       /* π */
                    t->type = TOK_IDENT; strcpy(t->ident, "pi"); l->pos += (size_t)cl; return;
                case 0x00D7:                       /* × */
                    t->type = TOK_STAR;  l->pos += (size_t)cl; return;
                case 0x00F7:                       /* ÷ */
                    t->type = TOK_SLASH; l->pos += (size_t)cl; return;
                case 0x221A:                       /* √ */
                    t->type = TOK_SQRT;  l->pos += (size_t)cl; return;
                default:
                    lerr(l, E_SYNTAX, "SyntaxError: invalid character");
                    t->type = TOK_EOF; l->pos += (size_t)cl; return;
            }
        }
    }

    {
        unsigned char c = l->src[l->pos];
        size_t start = l->pos;
        switch (c) {
            case '+': t->type = TOK_PLUS;  l->pos++; return;
            case '-': t->type = TOK_MINUS; l->pos++; return;
            case '^': t->type = TOK_CARET; l->pos++; return;
            case '~': t->type = TOK_TILDE; l->pos++; return;
            case '&': t->type = TOK_AMP;   l->pos++; return;
            case '|': t->type = TOK_PIPE;  l->pos++; return;
            case '(': t->type = TOK_LPAREN; l->pos++; return;
            case ')': t->type = TOK_RPAREN; l->pos++; return;
            case '!': t->type = TOK_BANG;  l->pos++; return;
            case ',': t->type = TOK_COMMA; l->pos++; return;
            case '*':
                if (l->pos + 1 < l->len && l->src[l->pos+1] == '*') { t->type = TOK_POW; l->pos += 2; }
                else { t->type = TOK_STAR; l->pos++; }
                return;
            case '/':
                if (l->pos + 1 < l->len && l->src[l->pos+1] == '/') { t->type = TOK_DSLASH; l->pos += 2; }
                else { t->type = TOK_SLASH; l->pos++; }
                return;
            case '%':
                t->type = TOK_PCT; l->pos++; return;
            case '<':
                if (l->pos + 1 < l->len && l->src[l->pos+1] == '<') { t->type = TOK_SHL; l->pos += 2; return; }
                break;
            case '>':
                if (l->pos + 1 < l->len && l->src[l->pos+1] == '>') { t->type = TOK_SHR; l->pos += 2; return; }
                break;
            default: break;
        }
        (void)start;

        if (isdigit(c) || c == '.') { lex_number(l, t); return; }

        if (isalpha(c) || c == '_') {
            size_t k = 0;
            while (l->pos < l->len && k < sizeof(t->ident) - 1) {
                unsigned char ch = l->src[l->pos];
                if (!(isalnum(ch) || ch == '_')) break;
                t->ident[k++] = (char)ch;
                l->pos++;
            }
            t->ident[k] = '\0';
            t->type = TOK_IDENT;
            return;
        }
    }

    lerr(l, E_SYNTAX, "SyntaxError: invalid character");
    t->type = TOK_EOF;
    l->pos++;
}

static void advance(Parser *p)
{
    lex_next(&p->lex);
    if (p->lex.err != E_OK && p->err == E_OK) {
        p->err = p->lex.err;
        snprintf(p->errmsg, sizeof(p->errmsg), "%s", p->lex.errmsg);
    }
}

/* ==================== 函数表 ==================== */
static double f_sind(double x){ return sin(x * M_PI / 180.0); }
static double f_cosd(double x){ return cos(x * M_PI / 180.0); }
static double f_tand(double x){ return tan(x * M_PI / 180.0); }
static double f_asind(double x){ return asin(x) * 180.0 / M_PI; }
static double f_acosd(double x){ return acos(x) * 180.0 / M_PI; }
static double f_atand(double x){ return atan(x) * 180.0 / M_PI; }
static double f_atan2d(double y, double x){ return atan2(y, x) * 180.0 / M_PI; }

typedef double (*Fn1)(double);
typedef double (*Fn2)(double, double);
typedef struct {
    const char *name;
    int  nargs;
    Fn1  f1;
    Fn2  f2;
    int  fmt;      /* -1=普通函数，否则为显示格式 */
} Func;

static const Func g_funcs[] = {
    { "abs",   1, fabs,  NULL,       -1 },
    { "sqrt",  1, sqrt,  NULL,       -1 },
    { "pow",   2, NULL,  pow,        -1 },
    { "exp",   1, exp,   NULL,       -1 },
    { "log",   1, log,   NULL,       -1 },
    { "log10", 1, log10, NULL,       -1 },
    { "log2",  1, log2,  NULL,       -1 },
    { "sin",   1, sin,   NULL,       -1 },
    { "cos",   1, cos,   NULL,       -1 },
    { "tan",   1, tan,   NULL,       -1 },
    { "asin",  1, asin,  NULL,       -1 },
    { "acos",  1, acos,  NULL,       -1 },
    { "atan",  1, atan,  NULL,       -1 },
    { "atan2", 2, NULL,  atan2,      -1 },
    /* 弧度别名 sinr/cosr/... */
    { "sinr",  1, sin,   NULL,       -1 },
    { "cosr",  1, cos,   NULL,       -1 },
    { "tanr",  1, tan,   NULL,       -1 },
    { "asinr", 1, asin,  NULL,       -1 },
    { "acosr", 1, acos,  NULL,       -1 },
    { "atanr", 1, atan,  NULL,       -1 },
    { "atan2r",2, NULL,  atan2,      -1 },
    /* 角度制 */
    { "sind",  1, f_sind,  NULL,     -1 },
    { "cosd",  1, f_cosd,  NULL,     -1 },
    { "tand",  1, f_tand,  NULL,     -1 },
    { "asind", 1, f_asind, NULL,     -1 },
    { "acosd", 1, f_acosd, NULL,     -1 },
    { "atand", 1, f_atand, NULL,     -1 },
    { "atan2d",2, NULL,  f_atan2d,   -1 },
    /* 取整 */
    { "ceil",  1, ceil,  NULL,       -1 },
    { "floor", 1, floor, NULL,       -1 },
    { "round", 1, round, NULL,       -1 },
    { "trunc", 1, trunc, NULL,       -1 },
    { "int",   1, trunc, NULL,       -1 },
    /* 显示格式（不改变数值） */
    { "hex",   1, NULL,  NULL,       FMT_HEX },
    { "oct",   1, NULL,  NULL,       FMT_OCT },
    { "bin",   1, NULL,  NULL,       FMT_BIN },
    { "dec",   1, NULL,  NULL,       FMT_DEC }
};

typedef struct { const char *name; double val; } Const;
static const Const g_consts[] = {
    { "pi",  M_PI },
    { "e",   2.71828182845904523536 },
    { "tau", 2.0 * M_PI },
    { "inf", INFINITY },
    { "nan", NAN }
};

static const Func *find_func(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(g_funcs)/sizeof(g_funcs[0]); i++)
        if (strcmp(g_funcs[i].name, name) == 0) return &g_funcs[i];
    return NULL;
}

static const Const *find_const(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(g_consts)/sizeof(g_consts[0]); i++)
        if (strcmp(g_consts[i].name, name) == 0) return &g_consts[i];
    return NULL;
}

/* ==================== 递归下降 ==================== */
static double parse_expr(Parser *p);
static double parse_bor(Parser *p);
static double parse_bxor(Parser *p);
static double parse_band(Parser *p);
static double parse_shift(Parser *p);
static double parse_add(Parser *p);
static double parse_mul(Parser *p);
static double parse_unary(Parser *p);
static double parse_power(Parser *p);
static double parse_postfix(Parser *p);
static double parse_primary(Parser *p);

static int to_i64(double v, int64_t *out)
{
    if (!isfinite(v)) return 0;
    if (v < I64_MIN_AS_DBL || v >= I64_MAX_EXCL) return 0;
    if (floor(v) != v) return 0;
    *out = (int64_t)v;
    return 1;
}

static double do_factorial(Parser *p, double x)
{
    long double r = 1.0L;
    int i, n;
    if (p->err != E_OK) return 0;
    if (x < 0 || floor(x) != x) {
        perr(p, E_DOMAIN, "ValueError: factorial requires non-negative integer");
        return 0;
    }
    if (x > 170.0) {
        perr(p, E_OVERFLOW, "OverflowError: factorial result out of range");
        return 0;
    }
    n = (int)x;
    for (i = 2; i <= n; i++) r *= (long double)i;
    return fin(p, (double)r);
}

static double parse_primary(Parser *p)
{
    Token *t = &p->lex.cur;
    double v;

    if (t->type == TOK_NUM) {
        v = t->num; advance(p); return v;
    }
    if (t->type == TOK_LPAREN) {
        advance(p);
        v = parse_expr(p);
        if (p->err != E_OK) return 0;
        if (p->lex.cur.type != TOK_RPAREN) {
            perr(p, E_SYNTAX, "SyntaxError: expected ')'");
            return 0;
        }
        advance(p);
        return v;
    }
    if (t->type == TOK_IDENT) {
        char name[64];
        const Const *c;
        const Func *f;
        double args[2] = {0.0, 0.0};
        int nargs = 0;

        snprintf(name, sizeof(name), "%s", t->ident);
        advance(p);

        c = find_const(name);
        if (c) return c->val;

        f = find_func(name);
        if (!f) {
            perr(p, E_NAME, "NameError: name '%s' is not defined", name);
            return 0;
        }
        if (p->lex.cur.type != TOK_LPAREN) {
            perr(p, E_SYNTAX, "SyntaxError: expected '(' after '%s'", name);
            return 0;
        }
        advance(p);  /* '(' */

        if (p->lex.cur.type != TOK_RPAREN) {
            args[nargs++] = parse_expr(p);
            if (p->err != E_OK) return 0;
            while (p->lex.cur.type == TOK_COMMA) {
                advance(p);
                if (nargs < 2) args[nargs++] = parse_expr(p);
                else { parse_expr(p); nargs++; }
                if (p->err != E_OK) return 0;
            }
        }
        if (p->lex.cur.type != TOK_RPAREN) {
            perr(p, E_SYNTAX, "SyntaxError: expected ')'");
            return 0;
        }
        advance(p);  /* ')' */

        if (nargs != f->nargs) {
            perr(p, E_TYPE, "TypeError: %s() takes %d argument(s), got %d",
                 name, f->nargs, nargs);
            return 0;
        }
        if (f->fmt >= 0) {
            p->fmt = (Fmt)f->fmt;
            return args[0];
        }
        v = (f->nargs == 2) ? f->f2(args[0], args[1]) : f->f1(args[0]);
        return fin(p, v);
    }

    perr(p, E_SYNTAX, "SyntaxError: invalid syntax");
    return 0;
}

static double parse_postfix(Parser *p)
{
    double v = parse_primary(p);
    while (p->err == E_OK && p->lex.cur.type == TOK_BANG) {
        advance(p);
        v = do_factorial(p, v);     /* 连续 !! -> 阶乘多次 */
    }
    return v;
}

static double parse_power(Parser *p)
{
    double base = parse_postfix(p);
    if (p->err == E_OK && p->lex.cur.type == TOK_POW) {
        double e;
        advance(p);
        e = parse_unary(p);         /* 右结合 */
        if (p->err != E_OK) return 0;
        return fin(p, pow(base, e));
    }
    return base;
}

static double parse_unary(Parser *p)
{
    TokType ty = p->lex.cur.type;
    double v;
    if (ty == TOK_PLUS) {
        advance(p); return parse_unary(p);
    }
    if (ty == TOK_MINUS) {
        advance(p);
        v = parse_unary(p);
        return fin(p, -v);
    }
    if (ty == TOK_TILDE) {
        int64_t i;
        advance(p);
        v = parse_unary(p);
        if (p->err != E_OK) return 0;
        if (!to_i64(v, &i)) {
            perr(p, E_TYPE, "TypeError: bitwise operation requires integer");
            return 0;
        }
        return (double)(~i);
    }
    if (ty == TOK_SQRT) {
        advance(p);
        v = parse_unary(p);         /* √2 / √(2+1) */
        if (p->err != E_OK) return 0;
        if (v < 0) {
            perr(p, E_DOMAIN, "ValueError: math domain error");
            return 0;
        }
        return sqrt(v);
    }
    return parse_power(p);
}

static double parse_mul(Parser *p)
{
    double v = parse_unary(p);
    while (p->err == E_OK) {
        TokType ty = p->lex.cur.type;
        double r;
        if (ty != TOK_STAR && ty != TOK_SLASH && ty != TOK_DSLASH && ty != TOK_PCT)
            break;
        advance(p);
        r = parse_unary(p);
        if (p->err != E_OK) return 0;
        if ((ty == TOK_SLASH || ty == TOK_DSLASH || ty == TOK_PCT) && r == 0.0) {
            perr(p, E_ZERO_DIV, "ZeroDivisionError: division by zero");
            return 0;
        }
        switch (ty) {
            case TOK_STAR:   v = v * r; break;
            case TOK_SLASH:  v = v / r; break;
            case TOK_DSLASH: v = floor(v / r); break;
            default:         v = fmod(v, r); break;
        }
        v = fin(p, v);
    }
    return v;
}

static double parse_add(Parser *p)
{
    double v = parse_mul(p);
    while (p->err == E_OK &&
           (p->lex.cur.type == TOK_PLUS || p->lex.cur.type == TOK_MINUS)) {
        TokType ty = p->lex.cur.type;
        double r;
        advance(p);
        r = parse_mul(p);
        if (p->err != E_OK) return 0;
        v = fin(p, (ty == TOK_PLUS) ? v + r : v - r);
    }
    return v;
}

static double parse_shift(Parser *p)
{
    double v = parse_add(p);
    while (p->err == E_OK &&
           (p->lex.cur.type == TOK_SHL || p->lex.cur.type == TOK_SHR)) {
        TokType ty = p->lex.cur.type;
        double rv;
        int64_t a, b;
        advance(p);
        rv = parse_add(p);
        if (p->err != E_OK) return 0;
        if (!to_i64(v, &a) || !to_i64(rv, &b)) {
            perr(p, E_TYPE, "TypeError: bitwise operation requires integer");
            return 0;
        }
        if (b < 0 || b >= 64) {
            perr(p, E_OVERFLOW, "OverflowError: shift count out of range");
            return 0;
        }
        if (ty == TOK_SHL) {
            if (a > (INT64_MAX >> b) || a < (INT64_MIN >> b)) {
                perr(p, E_OVERFLOW, "OverflowError: shift result out of range");
                return 0;
            }
            v = (double)(a << b);
        } else {
            v = (double)(a >> b);
        }
    }
    return v;
}

static double parse_band(Parser *p)
{
    double v = parse_shift(p);
    while (p->err == E_OK && p->lex.cur.type == TOK_AMP) {
        double r; int64_t a, b;
        advance(p);
        r = parse_shift(p);
        if (p->err != E_OK) return 0;
        if (!to_i64(v, &a) || !to_i64(r, &b)) {
            perr(p, E_TYPE, "TypeError: bitwise operation requires integer");
            return 0;
        }
        v = (double)(a & b);
    }
    return v;
}

static double parse_bxor(Parser *p)
{
    double v = parse_band(p);
    while (p->err == E_OK && p->lex.cur.type == TOK_CARET) {
        double r; int64_t a, b;
        advance(p);
        r = parse_band(p);
        if (p->err != E_OK) return 0;
        if (!to_i64(v, &a) || !to_i64(r, &b)) {
            perr(p, E_TYPE, "TypeError: bitwise operation requires integer");
            return 0;
        }
        v = (double)(a ^ b);
    }
    return v;
}

static double parse_bor(Parser *p)
{
    double v = parse_bxor(p);
    while (p->err == E_OK && p->lex.cur.type == TOK_PIPE) {
        double r; int64_t a, b;
        advance(p);
        r = parse_bxor(p);
        if (p->err != E_OK) return 0;
        if (!to_i64(v, &a) || !to_i64(r, &b)) {
            perr(p, E_TYPE, "TypeError: bitwise operation requires integer");
            return 0;
        }
        v = (double)(a | b);
    }
    return v;
}

static double parse_expr(Parser *p)
{
    return parse_bor(p);
}

/* ==================== 对外接口 ==================== */
void eval_init(void)
{
    /* 函数表/常量表为静态数据，无需运行时初始化。保留接口以便扩展。 */
}

EvalResult eval_expr(const char *expr)
{
    Parser p;
    EvalResult r;
    double v;

    memset(&p, 0, sizeof(p));
    memset(&r, 0, sizeof(r));
    p.fmt = FMT_DEC;
    p.lex.src = (const unsigned char *)(expr ? expr : "");
    p.lex.len = strlen((const char *)p.lex.src);

    advance(&p);
    if (p.err == E_OK) {
        v = parse_expr(&p);
        if (p.err == E_OK && p.lex.cur.type != TOK_EOF)
            perr(&p, E_SYNTAX, "SyntaxError: invalid syntax");
    } else {
        v = 0;
    }

    if (p.err != E_OK) {
        r.err = p.err;
        snprintf(r.errmsg, sizeof(r.errmsg), "%s", p.errmsg);
    } else {
        r.value = v;
        r.fmt = p.fmt;
        r.err = E_OK;
    }
    return r;
}

void format_result(const EvalResult *r, char *buf, size_t n)
{
    int64_t iv;
    if (!buf || n == 0) return;
    if (r->err != E_OK) {
        snprintf(buf, n, "%s", r->errmsg);
        return;
    }
    switch (r->fmt) {
        case FMT_HEX:
            if (!to_i64(r->value, &iv)) { snprintf(buf, n, "ValueError: cannot format as hex"); return; }
            if (iv < 0) snprintf(buf, n, "-0x%llx", (unsigned long long)(-iv));
            else        snprintf(buf, n, "0x%llx",   (unsigned long long)iv);
            break;
        case FMT_OCT:
            if (!to_i64(r->value, &iv)) { snprintf(buf, n, "ValueError: cannot format as octal"); return; }
            if (iv < 0) snprintf(buf, n, "-0o%llo", (unsigned long long)(-iv));
            else        snprintf(buf, n, "0o%llo",   (unsigned long long)iv);
            break;
        case FMT_BIN: {
            unsigned long long u;
            char tmp[80];
            size_t k = 0, o = 0;
            int neg;
            if (!to_i64(r->value, &iv)) { snprintf(buf, n, "ValueError: cannot format as binary"); return; }
            neg = iv < 0;
            u = neg ? (unsigned long long)(-iv) : (unsigned long long)iv;
            if (u == 0) tmp[k++] = '0';
            while (u) { tmp[k++] = (u & 1) ? '1' : '0'; u >>= 1; }
            if (neg && o < n-1) buf[o++] = '-';
            if (o < n-1) buf[o++] = '0';
            if (o < n-1) buf[o++] = 'b';
            while (k > 0 && o < n-1) buf[o++] = tmp[--k];
            buf[o] = '\0';
            break;
        }
        default:
            snprintf(buf, n, "%.15g", r->value);
            break;
    }
}
