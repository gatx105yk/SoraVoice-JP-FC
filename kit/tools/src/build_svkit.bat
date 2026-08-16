@echo off
REM svkit.exe を VS Build Tools (x86) でビルドする。XP 対応は YY-Thunks 経由。
REM   YYTHUNKS: YY-Thunks の objs\x86\YY_Thunks_for_WinXP.obj（この bat と同じ場所に置くか環境変数で指定）
if not defined VCVARS set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat"
if not defined YYTHUNKS set "YYTHUNKS=%~dp0YY_Thunks_for_WinXP.obj"
call "%VCVARS%" >nul
cd /d "%~dp0"
cl /nologo /O2 /MT /W3 /D_CRT_SECURE_NO_WARNINGS svkit.c /Fe:..\svkit.exe /link /SUBSYSTEM:CONSOLE,5.01 "%YYTHUNKS%"
echo BUILD_EXIT=%errorlevel%
del /q svkit.obj 2>nul
