@echo off
del calc.exe
windres -O coff icon.rc -o calc.res
gcc *.c calc.res -o calc.exe -std=c11 -O2 -s -static -municode -mwindows
upx calc.exe
calc.exe
