@echo off
setlocal
set "MSYSTEM="
set "PATH=C:\Espressif\python_env\idf5.5_py3.11_env\Scripts;%PATH%"
call "C:\Espressif\frameworks\esp-idf-v5.5.6\export.bat"
if errorlevel 1 exit /b 1
cd /d "%~dp0RLCD_CLOCK"
idf.py -p COM10 flash
exit /b %errorlevel%
