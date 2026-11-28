@echo off
del calc.exe
gcc *.c -o calc.exe -std=c11 -O2 -s -static -municode -mwindows
upx calc.exe
calc.exe
