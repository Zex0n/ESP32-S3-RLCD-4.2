@echo off
setlocal
rem Сохраняет токен xiaozhi.me в %USERPROFILE%\.xiaozhi-mcp\token.txt —
rem вне репозитория, в git он не попадёт никогда.

set /p TOKEN="Vstavte token (ili polnyj wss:// URL) iz kabineta xiaozhi.me: "
if "%TOKEN%"=="" (
    echo Token ne vveden, otmena.
    exit /b 1
)

if not exist "%USERPROFILE%\.xiaozhi-mcp" mkdir "%USERPROFILE%\.xiaozhi-mcp"
> "%USERPROFILE%\.xiaozhi-mcp\token.txt" echo %TOKEN%

echo Token sohranen v %USERPROFILE%\.xiaozhi-mcp\token.txt
