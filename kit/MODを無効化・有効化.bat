@echo off
setlocal
chcp 932 >nul
title SoraVoice JP kit - MOD の無効化 / 有効化
set "KIT=%~dp0"
set "KIT=%KIT:~0,-1%"
set "GAME="
if exist "%KIT%\..\ED6_WIN.exe" set "GAME=%KIT%\.."
if exist "%KIT%\ED6_WIN.exe" set "GAME=%KIT%"
if not "%~1"=="" if exist "%~1\ED6_WIN.exe" set "GAME=%~1"
if defined GAME goto :HAVE
echo 空の軌跡FC のフォルダ ^(ED6_WIN.exe がある場所^) をドラッグ＆ドロップして Enter
echo ^(Drag the game folder here and press Enter^)
set /p "GAME=> "
if not defined GAME goto :NOEXE
set "GAME=%GAME:"=%"
:HAVE
if not exist "%GAME%\ED6_WIN.exe" goto :NOEXE
for %%I in ("%GAME%") do set "GAME=%%~fI"
if exist "%GAME%\DSOUND.dll" (
  ren "%GAME%\DSOUND.dll" DSOUND.dll.off
  echo MOD を無効にしました ^(DSOUND.dll -^> DSOUND.dll.off^)。もう一度実行すると戻ります。
  echo ^(Mod disabled. Run again to re-enable.^)
) else if exist "%GAME%\DSOUND.dll.off" (
  ren "%GAME%\DSOUND.dll.off" DSOUND.dll
  echo MOD を有効にしました ^(DSOUND.dll.off -^> DSOUND.dll^)。
  echo ^(Mod enabled.^)
) else (
  echo DSOUND.dll がありません。まだ導入していないようです。 ^(not installed^)
)
echo 完全に消したい場合: DSOUND.dll と voice フォルダを削除してください。exe は元のままです。
echo ^(To remove completely: delete DSOUND.dll and the voice folder. The exe was never modified.^)
pause
exit /b 0
:NOEXE
echo [エラー] ED6_WIN.exe が見つかりません。 ^(not found^)
pause
exit /b 1
