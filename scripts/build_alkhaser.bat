@echo off
rem Build the al-khaser submodule the same way as its CI (.github/workflows/build.yml).
rem Run from a "Developer Command Prompt for VS" after: git submodule update --init
cd /d "%~dp0..\al-khaser" || exit /b 1
msbuild /m /p:Platform=x86 /p:Configuration=Release al-khaser.sln || exit /b 1
msbuild /m /p:Platform=x64 /p:Configuration=Release al-khaser.sln || exit /b 1
echo Run al-khaser with: --check KVM
