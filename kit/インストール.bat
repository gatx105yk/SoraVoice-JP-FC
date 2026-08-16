@echo off
setlocal
chcp 932 >nul
title SoraVoice JP kit - 空の軌跡FC
set "KIT=%~dp0"
set "KIT=%KIT:~0,-1%"
echo ==================================================
echo   SoraVoice - 空の軌跡FC ボイスMOD 導入キット
echo   (SoraVoice JP kit for Trails in the Sky FC)
echo ==================================================
echo   このキットは exe に触りません。ファイルを足すだけです。
echo   (This kit never modifies the game executable.)
echo.

REM ---- ゲームフォルダを決める（キットをゲームフォルダの中か横に置いていれば自動）
set "GAME="
if exist "%KIT%\..\ED6_WIN.exe" set "GAME=%KIT%\.."
if exist "%KIT%\ED6_WIN.exe" set "GAME=%KIT%"
if not "%~1"=="" if exist "%~1\ED6_WIN.exe" set "GAME=%~1"
if defined GAME goto :HAVE
echo 空の軌跡FC のフォルダ ^(ED6_WIN.exe がある場所^) を、この窓に
echo ドラッグ＆ドロップして Enter を押してください。
echo ^(Drag the game folder that contains ED6_WIN.exe here and press Enter^)
set /p "GAME=> "
if not defined GAME goto :NOEXE
set "GAME=%GAME:"=%"
:HAVE
if not exist "%GAME%\ED6_WIN.exe" goto :NOEXE
for %%I in ("%GAME%") do set "GAME=%%~fI"
echo ゲームフォルダ / game folder: %GAME%
echo.

REM ---- [1/4] 音声: キット内 voice\ogg に入れてあればゲームへ移す（同じドライブなら一瞬）
if exist "%KIT%\voice\ogg\ch*.ogg" (
  echo [1/4] キット内の音声をゲームの voice\ogg へ移動 ...
  if not exist "%GAME%\voice\ogg" mkdir "%GAME%\voice\ogg"
  move /y "%KIT%\voice\ogg\ch*.ogg" "%GAME%\voice\ogg\" >nul
) else (
  echo [1/4] 音声はゲームの voice\ogg にあるものを使います。
)

REM ---- [2/4] MOD 本体
echo [2/4] MOD ファイルを配置 ...
if not exist "%GAME%\voice" mkdir "%GAME%\voice"
copy /y "%KIT%\bin\DSOUND.dll" "%GAME%\DSOUND.dll" >nul
if errorlevel 1 goto :FAIL
copy /y "%KIT%\bin\ed_voice.dll" "%GAME%\voice\ed_voice.dll" >nul
if errorlevel 1 goto :FAIL
if not exist "%GAME%\voice\ed_voice.ini" copy /y "%KIT%\bin\ed_voice.ini" "%GAME%\voice\ed_voice.ini" >nul
copy /y "%KIT%\bin\voice_exclude.txt" "%GAME%\voice\voice_exclude.txt" >nul
copy /y "%KIT%\bin\voice_follow.txt" "%GAME%\voice\voice_follow.txt" >nul
if exist "%KIT%\bin\voice_table.bin" copy /y "%KIT%\bin\voice_table.bin" "%GAME%\voice\voice_table.bin" >nul

REM ---- [3/4] シナリオ: 原本を .dat から読み、差分を当てて voice\scena に書く
echo [3/4] シナリオに声の目印を付ける ^(原本は .dat から読みます^) ...
"%KIT%\tools\svkit.exe" apply "%GAME%" "%KIT%"
if errorlevel 1 (
  echo.
  echo [注意] 一部が SKIP か FAIL でした。多くは「公式アップデート 1.0.4.7 が未適用」か
  echo        「別の版」が原因です。公式アップデートを当ててから、もう一度この bat を
  echo        実行してください。
  echo        ^(Some files were skipped/failed. Apply the official 1.0.4.7 update, then run again.^)
)

REM ---- [4/4] 確認
echo [4/4] 確認 / verify ...
"%KIT%\tools\svkit.exe" verify "%GAME%" "%KIT%"
"%KIT%\tools\svkit.exe" ogg "%GAME%" "%KIT%"
echo.
echo ---------------- 配置の確認 / checklist ----------------
call :CHK "%GAME%\DSOUND.dll"
call :CHK "%GAME%\voice\ed_voice.dll"
call :CHK "%GAME%\voice\ed_voice.ini"
call :CHK "%GAME%\voice\voice_exclude.txt"
call :CHK "%GAME%\voice\voice_follow.txt"
if exist "%KIT%\bin\voice_table.bin" call :CHK "%GAME%\voice\voice_table.bin"
echo --------------------------------------------------------
echo 終わりました。音声が足りない ^(MISSING^) と出た場合は voice\ogg に入れてから
echo もう一度この bat を実行してください。何度でもやり直せます。
echo ^(Done. If voices are reported missing, put them in voice\ogg and run this again.^)
echo.
pause
exit /b 0

:CHK
if exist "%~1" (
  echo   [OK]   %~nx1
) else (
  echo   [無い]  %~nx1
)
exit /b 0

:NOEXE
echo [エラー] ED6_WIN.exe が見つかりません。ゲームフォルダを確かめてください。
echo ^(ED6_WIN.exe not found.^)
pause
exit /b 1

:FAIL
echo [エラー] ファイルをコピーできませんでした。書き込み権限を確認してください。
echo ^(Could not copy files. Check write permission.^)
pause
exit /b 1
