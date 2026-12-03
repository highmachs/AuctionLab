@echo off
setlocal
uv run python scripts\video_demo.py %*
exit /b %ERRORLEVEL%
