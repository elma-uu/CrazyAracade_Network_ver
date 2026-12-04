@echo off
rem 서버 C++ 단위 테스트 빌드·실행 (김형민)
rem 사용법: run_cpp_test.bat test_1128_recorddb
rem Visual Studio 2022 위치는 vswhere로 찾는다. 결과물은 tests\logs\ 에 만든다
setlocal
if "%~1"=="" ( echo usage: run_cpp_test.bat ^<test name without .cpp^> & exit /b 2 )
set TEST=%~1
set HERE=%~dp0
set SRC=%HERE%..\CrazyArcadeServer
set OUT=%HERE%logs\%TEST%
if not exist "%OUT%" mkdir "%OUT%"

for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set VS=%%i
if not defined VS ( echo Visual Studio not found & exit /b 2 )
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul

cl /nologo /EHsc /std:c++17 /utf-8 /W3 /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   /I "%SRC%" /I "%HERE%..\..\Common" ^
   "%HERE%%TEST%.cpp" "%SRC%\RecordDB.cpp" ^
   /Fo"%OUT%\\" /Fe"%OUT%\%TEST%.exe" >"%OUT%\build.txt"
if errorlevel 1 ( type "%OUT%\build.txt" & exit /b 1 )
"%OUT%\%TEST%.exe"
