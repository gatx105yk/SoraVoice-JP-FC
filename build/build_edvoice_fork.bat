@echo off
chcp 932 >nul
REM ---- ©•ª‚ÌŠÂ‹«‚É‡‚í‚¹‚Äİ’è‚µ‚Ä‚­‚¾‚³‚¢ ----
REM   VCVARS : Visual Studio Build Tools ‚Ì vcvars32.bat
if not defined VCVARS set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat"
set "ROOT=%~dp0.."
set "SLN=%ROOT%\solution"
call "%VCVARS%"
cd /d "%SLN%\ed_voice"
msbuild ed_voice.vcxproj /p:Configuration=%1 /p:Platform=Win32 /p:SolutionDir="%SLN%\\" /p:WholeProgramOptimization=false /t:Rebuild /nologo /v:minimal /m
echo BUILD_EXIT=%errorlevel%
