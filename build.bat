@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build
clang-cl --target=i686-pc-windows-msvc /nologo /c /O2 /GS- /GR- /EHs-c- /W4 /Iage/include /Fobuild/agecontroller.obj age/src/agecontroller.cpp || exit /b 1
clang-cl --target=i686-pc-windows-msvc /nologo /c /O2 /GS- /GR- /EHs-c- /W4 /Iappearance/include /Iage/include /Fobuild/appearance.obj appearance/src/appearance.cpp || exit /b 1
lld-link /DLL /NOENTRY /NODEFAULTLIB /MACHINE:X86 /OUT:build/agecontroller_cc.dll build/agecontroller.obj build/appearance.obj kernel32.lib
exit /b %errorlevel%
