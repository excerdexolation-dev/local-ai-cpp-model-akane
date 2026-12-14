@echo off
rem diagnose.bat - run her, reproduce the crash, and print what went wrong.
rem Leave this window open and send the last lines if she dies.
cd /d "%~dp0"
echo.
echo  Running Akane with crash reporting on.
echo  If she dies, this window stays open and shows the last thing she did.
echo.
if exist build\yandere.exe goto run
echo  build\yandere.exe is missing. Run build.bat first.
goto done
:run
build\yandere.exe %*
:done
echo.
echo ==== exit code: %ERRORLEVEL% ====
echo.
echo ==== data\trace.log ====
if exist data\trace.log type data\trace.log
if not exist data\trace.log echo   no trace file: she never got past startup
echo.
echo ==== data\crash.log ====
if exist data\crash.log type data\crash.log
if not exist data\crash.log echo   no native crash recorded
echo.
echo ==== crash.log ====
if exist crash.log type crash.log
if not exist crash.log echo   none
echo.
pause