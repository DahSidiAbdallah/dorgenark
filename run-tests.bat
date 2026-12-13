@echo off
rem Runs Dorgenark's feature tests (the tests folder): small checks of the
rem game's own features on made-up data. They need no game files and open no
rem window; the game itself is not built. Uses the build tools Install.bat put
rem in toolchain\, or those on PATH.
rem
rem   run-tests.bat              every test
rem   run-tests.bat minimap      only the tests with "minimap" in their name
setlocal
cd /d "%~dp0"
if exist "toolchain\cmake\bin\cmake.exe" set "PATH=%~dp0toolchain\cmake\bin;%PATH%"
if exist "toolchain\ninja\ninja.exe" set "PATH=%~dp0toolchain\ninja;%PATH%"
if exist "toolchain\llvm-mingw\bin\clang++.exe" set "PATH=%~dp0toolchain\llvm-mingw\bin;%PATH%"

where cmake >nul 2>nul || (echo CMake was not found. Run Install.bat once first. & goto failed)
where ninja >nul 2>nul || (echo Ninja was not found. Run Install.bat once first. & goto failed)
where clang++ >nul 2>nul || (echo clang++ was not found. Run Install.bat once first. & goto failed)

echo Building the tests...
if not exist build mkdir build
cmake -S tests -B build\tests -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Debug >build\tests-configure.log 2>&1
if errorlevel 1 (type build\tests-configure.log & echo. & echo The tests could not be set up; see above. & goto failed)
cmake --build build\tests
if errorlevel 1 (echo. & echo The tests did not build; see above. & goto failed)

echo.
build\tests\rg_tests.exe %*
if errorlevel 1 (echo. & echo SOME TESTS FAILED. & goto failed)
echo.
echo All tests passed.
pause
exit /b 0

:failed
pause
exit /b 1
