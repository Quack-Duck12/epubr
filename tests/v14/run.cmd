@echo off
rem "make test" on Windows: finds Git Bash and runs tests\v14\run.sh with it. Set BASH_EXE to use another bash.
rem (A bare "bash" is not used: in PATH it is often the WSL launcher.)
setlocal
if defined BASH_EXE goto run
for /f "delims=" %%G in ('where git 2^>nul') do if not defined BASH_EXE if exist "%%~dpG..\bin\bash.exe" set "BASH_EXE=%%~dpG..\bin\bash.exe"
if not defined BASH_EXE if exist "%ProgramFiles%\Git\bin\bash.exe" set "BASH_EXE=%ProgramFiles%\Git\bin\bash.exe"
if defined BASH_EXE goto run
echo make test needs Git Bash: install Git for Windows, or set BASH_EXE to a bash.exe 1>&2
exit /b 1
:run
"%BASH_EXE%" tests/v14/run.sh
exit /b %ERRORLEVEL%
