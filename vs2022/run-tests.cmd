@echo off
setlocal
set "cfg=Release"
if /i "%~1"=="Debug" set "cfg=Debug"
if not "%~1"=="" if /i not "%~1"=="Debug" if /i not "%~1"=="Release" (
    echo Usage: run-tests.cmd [Debug^|Release]
    exit /b 2
)
pushd "%~dp0..\out\x64\%cfg%\tests" || (
    echo Build SS256.sln for %cfg% x64 first.
    exit /b 1
)
for %%T in (core_tests checkpoint_tests sample_tests input_tests) do (
    echo Running %%T
    ".\%%T.exe"
    if errorlevel 1 (
        popd
        exit /b 1
    )
)
popd
echo All tests passed.
exit /b 0
