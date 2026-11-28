# Calculator

纯 C 编写的 Python 风格 Windows 计算器。

带图形界面，交互方式模仿 Python 的交互式解释器（`>>>` 提示符）；所有输入输出保存在屏幕上，并同步写入 `calc.log`。另提供命令行模式，便于脚本调用。

发布版本载：https://github.com/znsoooo/calc/releases

## 支持功能

### 运算符

| 类别 | 符号 |
|---|---|
| 算术 | `+`（加） `-`（减） `*`（乘） `/`（除） `//`（整除） `%`（取模） `**`（次方） `×`（乘） `÷`（除） |
| 位算 | `&`（且） `|`（或） `^`（异或） `~`（取反） `<<`（左移） `>>`（右移） |
| 阶乘 | `n!` |
| 开根 | `√n` |

### 数学函数

| 类别 | 函数 |
|---|---|
| 基础 | `abs(x)` `sqrt(x)` `pow(x, y)` `exp(x)` |
| 对数 | `log(x, base=e)` `log2(x)` `log10(x)` |
| 三角（弧度） | `sin(x)` `cos(x)` `tan(x)` `asin(x)` `acos(x)` `atan(x)` |
| 三角（弧度别名） | `sinr(x)` `cosr(x)` `tanr(x)` `asinr(x)` `acosr(x)` `atanr(x)` |
| 三角（角度） | `sind(x)` `cosd(x)` `tand(x)` `asind(x)` `acosd(x)` `atand(x)` |
| 取整 | `int(x)` `floor(x)` `ceil(x)` `round(x)` `trunc(x)` |
| 公约数/公倍数 | `gcd(x, ...)` `lcm(x, ...)` |
| 排列/组合 | `perm(n, k)` `comb(n, k)` `P(n, k)` `C(n, k)` |
| 进制 | `hex(x)` `oct(x)` `bin(x)` `dec(x)`（只改显示格式，不改变数值） |

### 数学常量

| 类别 | 名称 |
|---|---|
| 自然常数 | `e`  |
| 圆周率 | `pi`、`π`、`tau`（2π） |
| 无穷 | `inf`、`-inf` |
| 非数 | `nan` |


### 内建命令

在输入框中输入并回车：

| 命令 | 效果 |
|---|---|
| `help` | 显示帮助（`F1` 同效） |
| `exit` | 退出程序 |
| `cls` / `clear` | 清屏并清空 `calc.log` |

命令行模式下 `help` 打印帮助文本，`exit` 静默退出。

## 编译运行

### 编译

需要 MinGW-w64，并把编译器 `bin` 目录加入 `PATH`。在项目源码目录执行：

```bash
windres -O coff icon.rc -o calc.res
gcc *.c calc.res -o calc.exe -std=c11 -O2 -s -static -municode -mwindows
```

### 界面运行

双击打开 `calc.exe` 即可运行，按 Esc 最小化到系统托盘图标，双击托盘图标后恢复。

### 命令行运行

把算式作为参数传入即可输出计算结果：

```bash
calc EXPRESSION
```

传入多个参数会自动用空格拼成一个表达式，例如：

```bash
calc 2 + 3
calc "sin(pi/2)"
```

## 版权信息

- 作者：李世先
- 邮箱：lsx7@sina.com
- QQ：11313213
- 网址：https://github.com/znsoooo/calc
- 许可证：MIT License

