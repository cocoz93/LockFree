@echo off
rem Windows(MSVC) 빌드. Visual Studio 2022 기준.
rem
rem 사용법:  build_msvc.bat [소스파일]      기본값 compile_check.cpp
rem
rem [주의] 외부 라이브러리를 먼저 include 하고 우리 큐를 나중에 넣어야 한다.
rem        우리 큐가 windows.h 를 끌어오는데 min/max 매크로가 외부 라이브러리를 깨뜨린다.
rem        그래서 /DNOMINMAX 도 함께 준다.
setlocal
cd /d "%~dp0"

set "SRC=%~1"
if "%SRC%"=="" set "SRC=compile_check.cpp"
set "OUT=%SRC:.cpp=%_msvc.exe"

set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo [오류] vcvars64.bat 를 찾을 수 없습니다: "%VCVARS%"
    exit /b 1
)
call "%VCVARS%" >nul 2>&1

rem boost 와 TBB 는 vcpkg 가 받아둔 것을 쓴다. 없으면 setup 안내를 보려면 VENDOR.md 참고.
set "VCPKG=C:\vcpkg\installed\x64-windows"
if not exist "%VCPKG%\include\boost\lockfree" (
    echo [오류] boost-lockfree 가 없습니다. vcpkg install boost-lockfree:x64-windows
    exit /b 1
)

echo [빌드] %SRC% -^> %OUT%
cl /nologo /std:c++17 /O2 /EHsc /W3 /DNOMINMAX /DQBENCH_WITH_TBB ^
   /I third_party ^
   /I third_party\moodycamel ^
   /I third_party\rigtorp\include ^
   /I third_party\atomic_queue\include ^
   /I ..\LockFree_Test ^
   /I "%VCPKG%\include" ^
   "%SRC%" /Fe:"%OUT%" ^
   user32.lib ^
   /link /LIBPATH:"%VCPKG%\lib" tbb12.lib
if errorlevel 1 (
    echo [실패] 빌드 오류
    exit /b 1
)

rem TBB DLL 이 실행 경로에 있어야 한다. 옆에 복사해 둔다.
if exist "%VCPKG%\bin\tbb12.dll" copy /y "%VCPKG%\bin\tbb12.dll" . >nul

echo [완료] %OUT%
endlocal
