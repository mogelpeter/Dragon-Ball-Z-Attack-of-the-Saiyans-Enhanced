@echo off
rem Lifts arm9.bin and arm7.bin of %EXTRACTED% to C and builds %BUILD%\dbz.exe (and dev\bin\boot.exe, the headless test harness, when dev\boot.c exists; %BUILD%\ holds only the game: dbz.exe + SDL3.dll). Needs cargo + clang.
cd /d "%~dp0.."
rem EXTRACTED / BUILD: folders of the ROM files and of the result (defaults: extracted, build); the USA test build uses dev\usa and dev\build-usa
if "%EXTRACTED%"=="" set EXTRACTED=extracted
if "%BUILD%"=="" set BUILD=build
if "%BOOT%"=="" set BOOT=dev\bin\boot.exe
set "R=%CD%"
rem the target is said: another clang in the path (MSYS2, ARM) would build for something else
set CC=clang --target=x86_64-pc-windows-msvc
cargo build --release -p armlift -p dbzpack || exit /b 1
if not exist %EXTRACTED%\arm9.bin ( echo run ndsx first & exit /b 1 )
target\release\armlift.exe arm9 %EXTRACTED%\arm9.bin %BUILD%\gen || exit /b 1
target\release\armlift.exe arm7 %EXTRACTED%\arm7.bin %BUILD%\gen7 || exit /b 1
rem the picture tool for mods (docs\MODS.md) goes next to the game
copy /y target\release\dbzpack.exe %BUILD%\ >nul
if not exist %BUILD%\obj9 mkdir %BUILD%\obj9
if not exist %BUILD%\obj7 mkdir %BUILD%\obj7
if not exist %BUILD%\objc mkdir %BUILD%\objc
pushd %BUILD%\obj9 && %CC% -O1 -w -c -I "%R%\src\core" -I ..\gen "%R%\src\core\arm9.c" ..\gen\*.c || exit /b 1
popd
pushd %BUILD%\obj7 && %CC% -O1 -w -c -DCPU7 -I "%R%\src\core" -I ..\gen7 "%R%\src\core\arm7.c" ..\gen7\*.c || exit /b 1
popd
pushd %BUILD%\objc && %CC% -O2 -w -c -I "%R%\src\core" "%R%\src\core\cpu.c" "%R%\src\core\machine.c" "%R%\src\core\render.c" "%R%\src\core\gx.c" "%R%\src\core\audio.c" "%R%\src\core\text.c" "%R%\src\core\mods.c" "%R%\src\core\modtables.c" "%R%\src\core\modscript.c" "%R%\src\core\modsprite.c" "%R%\src\core\moddiff.c" "%R%\src\core\forms.c" "%R%\src\core\fixes.c" "%R%\src\core\snapshot.c" || exit /b 1
popd
rem headless test harness (development only, not part of the repository)
if exist dev\boot.c (
  if not exist dev\bin mkdir dev\bin
  %CC% -O1 -w -c -I src\core -I src\app dev\boot.c -o dev\bin\boot.o || exit /b 1
  %CC% -O1 -w -c -I src\core -I src\app src\app\cheats.c -o dev\bin\cheats.o || exit /b 1
  %CC% -O1 -w -c -I src\core -I src\app src\app\cheats_db.c -o dev\bin\cheats_db.o || exit /b 1
  %CC% %BUILD%\obj9\*.o %BUILD%\obj7\*.o %BUILD%\objc\*.o dev\bin\boot.o dev\bin\cheats.o dev\bin\cheats_db.o -o %BOOT% || exit /b 1
  echo built %BOOT%
)
rem SDL3 front end; SDL3_DIR is the SDL3 VC dev package (contains include\ and lib\x64\)
if "%SDL3_DIR%"=="" set "SDL3_DIR=%CD%\deps\sdl3\SDL3-3.4.22"
if not exist "%SDL3_DIR%\include\SDL3\SDL.h" set "SDL3_DIR=%USERPROFILE%\source\SDL3\SDL3-3.4.22"
if not exist "%SDL3_DIR%\include\SDL3\SDL.h" ( echo SDL3_DIR not found, skipping dbz.exe & exit /b 0 )
if not exist %BUILD%\objf mkdir %BUILD%\objf
pushd %BUILD%\objf && %CC% -O1 -w -c -I "%R%\src\core" -I "%R%\src\app" -I "%SDL3_DIR%\include" "%R%\src\app\front.c" "%R%\src\app\settings.c" "%R%\src\app\menu_items.c" "%R%\src\app\menu_win32.c" "%R%\src\app\cheats.c" "%R%\src\app\cheats_db.c" "%R%\src\app\ui.c" "%R%\src\app\report.c" || exit /b 1
popd
rem the manifest: file names are UTF-8 for the program (a user name with an umlaut is part of every path)
set RES=
copy /y src\app\app.manifest %BUILD%\app.manifest >nul || exit /b 1
> %BUILD%\app.rc echo 1 24 "app.manifest"
if exist %EXTRACTED%\icon.ico (
  copy /y %EXTRACTED%\icon.ico %BUILD%\app.ico >nul
  >> %BUILD%\app.rc echo 1 ICON "app.ico"
)
pushd %BUILD%
llvm-rc /FO app.res app.rc && set RES=%BUILD%\app.res
popd
%CC% -Xlinker /SUBSYSTEM:WINDOWS -Xlinker /ENTRY:mainCRTStartup %BUILD%\obj9\*.o %BUILD%\obj7\*.o %BUILD%\objc\cpu.o %BUILD%\objc\machine.o %BUILD%\objc\render.o %BUILD%\objc\gx.o %BUILD%\objc\audio.o %BUILD%\objc\text.o %BUILD%\objc\mods.o %BUILD%\objc\modtables.o %BUILD%\objc\modscript.o %BUILD%\objc\modsprite.o %BUILD%\objc\moddiff.o %BUILD%\objc\forms.o %BUILD%\objc\fixes.o %BUILD%\objc\snapshot.o %BUILD%\objf\*.o %RES% -L "%SDL3_DIR%\lib\x64" -lSDL3 -luser32 -lgdi32 -ldwmapi -lshell32 -lcomdlg32 -lwinhttp -o %BUILD%\dbz.exe || exit /b 1
copy /y "%SDL3_DIR%\lib\x64\SDL3.dll" %BUILD%\ >nul
echo built %BUILD%\dbz.exe
