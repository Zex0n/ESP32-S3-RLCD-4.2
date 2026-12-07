@echo off
setlocal
cd /d "%~dp0"

if not exist .venv (
    echo [setup] Creating virtual environment with Python 3.10...
    py -3.10 -m venv .venv
    if errorlevel 1 (
        echo [error] Python 3.10 not found. Install it from python.org
        exit /b 1
    )
    .venv\Scripts\python.exe -m pip install -r requirements.txt
    if errorlevel 1 exit /b 1
)

.venv\Scripts\python.exe mcp_pipe.py server.py
