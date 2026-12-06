@echo off
rem Windows: run build_all.sh inside the official vitasdk/vitasdk Docker image. Needs Docker Desktop. Run from the folder that holds this file.
docker run --rm -v "%cd%":/src -w /src vitasdk/vitasdk:latest sh build_all.sh %*
if errorlevel 1 echo Build reported problems: read the SUMMARY block above.
pause
