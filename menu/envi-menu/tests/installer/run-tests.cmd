@echo off
rem Kerosene - tests for release\install.bat (the installer in the release zips).
rem
rem   Double-click, or run from a console: tests\installer\run-tests.cmd
rem
rem Everything happens in %TEMP%\kerosene-installer-test: fake zips (small text files that carry the same
rem marker strings as the real Kerosene.asi and ViceHook.dll), fake emulator folders and fake larp folders.
rem LOCALAPPDATA and USERPROFILE point there while the installer runs, and larp is only searched for there,
rem so your real game folders are never touched. Close VIctory, darner and larp first (the installer stops
rem when they run).
setlocal EnableExtensions DisableDelayedExpansion
set "HERE=%~dp0"
set "INSTALLER=%HERE%..\..\release\install.bat"
if not "%~1"=="" set "INSTALLER=%~f1"
if not exist "%INSTALLER%" (echo install.bat not found: "%INSTALLER%" & exit /b 1)
set "ROOT=%TEMP%\kerosene-installer-test"
set /a PASS=0, FAIL=0
set "REAL_LOCAL=%LOCALAPPDATA%"
set "REAL_HOME=%USERPROFILE%"
rem Results go to last-run.log and the installer's own output to last-run-installer.log, beside this file.
set "LOG=%HERE%last-run-installer.log"
set "RESULTS=%HERE%last-run.log"
> "%LOG%" echo Kerosene installer test, installer output
> "%RESULTS%" echo Testing "%INSTALLER%"

echo Testing "%INSTALLER%"
echo (installer output goes to "%LOG%")
echo.

rem =============================== VIctory / darner zip ===============================

call :reset
call :zip_vd "%ROOT%\zip-vd"
mkdir "%LOCAL%\victory"
call :run "%ROOT%\zip-vd" /y
call :rc 0 "V1 fresh VIctory: succeeds"
call :same "%ROOT%\zip-vd\mods\Kerosene.asi" "%LOCAL%\victory\mods\Kerosene.asi" "V1 Kerosene.asi installed"
call :same "%ROOT%\zip-vd\mods\ViceHook.dll" "%LOCAL%\victory\mods\ViceHook.dll" "V1 ViceHook.dll installed"
call :same "%ROOT%\zip-vd\mods\Kerosene\banner.png" "%LOCAL%\victory\mods\Kerosene\banner.png" "V1 data folder installed"
call :missing "%LOCAL%\darner" "V1 darner folder not made"
call :missing "%LOCAL%\victory\Kerosene-backup" "V1 no backup when there was nothing to replace"

call :reset
call :zip_vd "%ROOT%\zip-vd"
set "M=%LOCAL%\victory\mods"
mkdir "%M%\Kerosene" "%M%\mods\Kerosene"
call :old_kerosene "%M%\Kerosene.asi"
call :old_kerosene "%M%\Kerosene - Copy.asi"
call :old_kerosene "%M%\mods\Kerosene.asi"
> "%M%\ViceVI.asi" echo [ViceVI] old Vice VI Despawn Previous
> "%M%\OtherMod.asi" echo some other mod, also has a Despawn Previous row
> "%M%\ViceHook.dll" echo no .asi plugins in the ViceHook folder OLD
> "%M%\ViceHook (1).dll" echo no .asi plugins in the ViceHook folder OLD COPY
> "%M%\Other.dll" echo an unrelated dll
> "%M%\Kerosene\settings.ini" echo user=1
> "%M%\Kerosene\banner.png" echo old banner
call :run "%ROOT%\zip-vd" victory /y
call :rc 0 "V2 update with second copies: succeeds"
call :same "%ROOT%\zip-vd\mods\Kerosene.asi" "%M%\Kerosene.asi" "V2 Kerosene.asi replaced"
call :same "%ROOT%\zip-vd\mods\ViceHook.dll" "%M%\ViceHook.dll" "V2 ViceHook.dll replaced"
call :same "%ROOT%\zip-vd\mods\Kerosene\banner.png" "%M%\Kerosene\banner.png" "V2 data file replaced"
call :missing "%M%\Kerosene - Copy.asi" "V2 renamed Kerosene copy moved out"
call :missing "%M%\ViceVI.asi" "V2 Vice VI copy moved out"
call :missing "%M%\ViceHook (1).dll" "V2 ViceHook copy moved out"
call :missing "%M%\mods" "V2 mods\mods moved out"
call :exists "%M%\OtherMod.asi" "V2 another mod's .asi kept"
call :exists "%M%\Other.dll" "V2 an unrelated .dll kept"
call :has "%M%\Kerosene\settings.ini" "user=1" "V2 settings kept"
call :backup_has "%LOCAL%\victory" "Kerosene.asi" "V2 old Kerosene.asi saved"
call :backup_has "%LOCAL%\victory" "Kerosene - Copy.asi" "V2 the copy saved"
call :backup_has "%LOCAL%\victory" "ViceVI.asi" "V2 ViceVI.asi saved"
call :backup_has "%LOCAL%\victory" "ViceHook (1).dll" "V2 the ViceHook copy saved"
call :backup_has "%LOCAL%\victory" "Kerosene\settings.ini" "V2 old data folder saved"
call :only_one_kerosene "%M%" "V2 exactly one Kerosene .asi left"

call :reset
call :zip_vd "%ROOT%\zip-vd"
mkdir "%LOCAL%\victory" "%LOCAL%\darner"
call :run "%ROOT%\zip-vd" /y
call :rc 0 "V3 both found, /y: succeeds"
call :same "%ROOT%\zip-vd\mods\Kerosene.asi" "%LOCAL%\victory\mods\Kerosene.asi" "V3 VIctory installed"
call :same "%ROOT%\zip-vd\mods\Kerosene.asi" "%LOCAL%\darner\mods\Kerosene.asi" "V3 darner installed"

call :reset
call :zip_vd "%ROOT%\zip-vd"
call :run "%ROOT%\zip-vd" /y
call :rc 1 "V4 nothing found, /y: stops"
call :missing "%LOCAL%\victory" "V4 no VIctory folder made"
call :missing "%LOCAL%\darner" "V4 no darner folder made"

call :reset
call :zip_vd "%ROOT%\zip-vd"
mkdir "%LOCAL%\victory" "%LOCAL%\darner"
call :run "%ROOT%\zip-vd" darner /y
call :rc 0 "V5 darner only: succeeds"
call :exists "%LOCAL%\darner\mods\Kerosene.asi" "V5 darner installed"
call :missing "%LOCAL%\victory\mods" "V5 VIctory left alone"

call :reset
call :zip_vd "%ROOT%\zip-vd"
call :run "%ROOT%\zip-vd" larp /y
call :rc 1 "V6 unknown option: stops"

call :reset
mkdir "%ROOT%\zip-empty"
copy /y "%INSTALLER%" "%ROOT%\zip-empty\install.bat" >nul
call :run "%ROOT%\zip-empty" /y
call :rc 1 "V7 run without the zip's files: stops"

call :reset
call :zip_vd "%ROOT%\zip-vd"
mkdir "%LOCAL%\victory\Kerosene-backup\2020-01-01_000001" "%LOCAL%\victory\Kerosene-backup\2020-01-02_000001" "%LOCAL%\victory\Kerosene-backup\2020-01-03_000001" "%LOCAL%\victory\Kerosene-backup\2020-01-04_000001" "%LOCAL%\victory\Kerosene-backup\2020-01-05_000001" "%LOCAL%\victory\Kerosene-backup\keep-me"
mkdir "%LOCAL%\victory\mods\Kerosene"
> "%LOCAL%\victory\mods\Kerosene\settings.ini" echo user=1
call :run "%ROOT%\zip-vd" victory /y
call :rc 0 "V8 with old backups: succeeds"
call :count_dirs "%LOCAL%\victory\Kerosene-backup\20??-??-??_*" 3 "V8 only the newest 3 dated backups kept"
call :exists "%LOCAL%\victory\Kerosene-backup\keep-me" "V8 folders it didn't make are left alone"
call :missing "%LOCAL%\victory\Kerosene-backup\2020-01-01_000001" "V8 the oldest backup removed"

call :reset
mkdir "%LOCAL%\victory\mods"
call :zip_vd "%LOCAL%\victory\mods\Kerosene-test-victory-darner"
call :run "%LOCAL%\victory\mods\Kerosene-test-victory-darner" /y
call :rc 0 "V9 zip extracted inside the mods folder: succeeds"
call :exists "%LOCAL%\victory\mods\Kerosene.asi" "V9 installed into mods"
call :exists "%LOCAL%\victory\mods\Kerosene-test-victory-darner\install.bat" "V9 the extracted zip it ran from is left alone"

call :reset
call :zip_vd "%ROOT%\zip-vd"
call :run "%ROOT%\zip-vd" victory /y
call :rc 0 "V10 VIctory named but no folder yet: makes it and succeeds"
call :exists "%LOCAL%\victory\mods\Kerosene.asi" "V10 installed"
call :run "%ROOT%\zip-vd" victory /y
call :rc 0 "V10 run again: succeeds"
call :only_one_kerosene "%LOCAL%\victory\mods" "V10 still one Kerosene .asi"

rem ===================================== larp zip =====================================

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\Games\larp"
call :run "%ROOT%\zip-larp" "%HOME%\Games\larp" /y
call :rc 0 "L1 larp folder named: succeeds"
call :same "%ROOT%\zip-larp\bin\xinput1_4.dll" "%HOME%\Games\larp\bin\xinput1_4.dll" "L1 loader installed in bin"
call :same "%ROOT%\zip-larp\mods\Kerosene.asi" "%HOME%\Games\larp\mods\Kerosene.asi" "L1 Kerosene.asi in larp\mods"
call :same "%ROOT%\zip-larp\mods\ViceHook.dll" "%HOME%\Games\larp\mods\ViceHook.dll" "L1 ViceHook.dll in larp\mods"
call :exists "%HOME%\Games\larp\bin\larp.exe" "L1 larp.exe untouched"
call :has "%LOCAL%\Kerosene\installer-larp-folder.txt" "Games" "L1 larp folder remembered"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\Desktop\GTA stuff\larp-2026.12.05"
set "KEROSENE_LARP_SEARCH=%HOME%\Desktop;%HOME%\Downloads"
call :run "%ROOT%\zip-larp" /y
call :rc 0 "L2 larp found by searching: succeeds"
call :exists "%HOME%\Desktop\GTA stuff\larp-2026.12.05\mods\Kerosene.asi" "L2 installed where it was found"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\Desktop\larp"
call :fake_larp "%HOME%\Downloads\larp-amd"
set "KEROSENE_LARP_SEARCH=%HOME%\Desktop;%HOME%\Downloads"
call :run "%ROOT%\zip-larp" /y
call :rc 1 "L3 two larp folders found, /y: stops and asks for one"
call :missing "%HOME%\Desktop\larp\mods" "L3 nothing installed in the first"
call :missing "%HOME%\Downloads\larp-amd\mods" "L3 nothing installed in the second"

call :reset
call :fake_larp "%HOME%\larp"
call :zip_larp "%HOME%\larp"
set "KEROSENE_LARP_SEARCH=%ROOT%\nowhere"
call :run "%HOME%\larp" /y
call :rc 0 "L4 zip extracted straight into larp's folder: succeeds"
call :exists "%HOME%\larp\mods\Kerosene.asi" "L4 files in place"
call :exists "%HOME%\larp\bin\larp.exe" "L4 larp.exe untouched"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\larp"
> "%HOME%\larp\bin\xinput1_4.dll" echo another mod's xinput
call :run "%ROOT%\zip-larp" "%HOME%\larp" /y
call :rc 0 "L5 another mod's xinput1_4.dll, /y: succeeds"
call :same "%ROOT%\zip-larp\bin\xinput1_4.dll" "%HOME%\larp\bin\xinput1_4.dll" "L5 loader in place"
call :backup_has "%HOME%\larp" "xinput1_4.dll" "L5 the other xinput1_4.dll saved"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\larp"
call :old_kerosene "%HOME%\larp\bin\Kerosene.asi"
> "%HOME%\larp\ViceHook.dll" echo no .asi plugins in the ViceHook folder OLD
mkdir "%HOME%\larp\mods"
call :old_kerosene "%HOME%\larp\mods\Kerosene (2).asi"
call :run "%ROOT%\zip-larp" "%HOME%\larp\bin" /y
call :rc 0 "L6 bin folder named, files in wrong places: succeeds"
call :missing "%HOME%\larp\bin\Kerosene.asi" "L6 Kerosene.asi moved out of bin"
call :missing "%HOME%\larp\ViceHook.dll" "L6 ViceHook.dll moved out of larp's folder"
call :missing "%HOME%\larp\mods\Kerosene (2).asi" "L6 second copy moved out of mods"
call :exists "%HOME%\larp\mods\Kerosene.asi" "L6 installed in larp\mods"
call :only_one_kerosene "%HOME%\larp\mods" "L6 exactly one Kerosene .asi left"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\Games (x86)\larp & co!"
call :run "%ROOT%\zip-larp" "%HOME%\Games (x86)\larp & co!" /y
call :rc 0 "L7 path with spaces, brackets, an ampersand and a bang: succeeds"
call :exists "%HOME%\Games (x86)\larp & co!\mods\Kerosene.asi" "L7 installed"

call :reset
call :zip_larp "%ROOT%\zip-larp"
call :fake_larp "%HOME%\somewhere\deep\down\larp"
call :run "%ROOT%\zip-larp" "%HOME%\somewhere\deep\down\larp" /y
set "KEROSENE_LARP_SEARCH=%ROOT%\nowhere"
call :old_kerosene "%HOME%\somewhere\deep\down\larp\mods\Kerosene.asi"
call :run "%ROOT%\zip-larp" /y
call :rc 0 "L8 second run with no folder named: uses the remembered folder"
call :same "%ROOT%\zip-larp\mods\Kerosene.asi" "%HOME%\somewhere\deep\down\larp\mods\Kerosene.asi" "L8 updated there"

call :reset
call :zip_larp "%ROOT%\zip-larp"
mkdir "%HOME%\notlarp"
call :run "%ROOT%\zip-larp" "%HOME%\notlarp" /y
call :rc 1 "L9 a folder that isn't larp: stops"
call :missing "%HOME%\notlarp\mods" "L9 nothing installed there"

call :reset
call :zip_larp "%ROOT%\zip-larp"
set "KEROSENE_LARP_SEARCH=%ROOT%\nowhere"
call :run "%ROOT%\zip-larp" /y
call :rc 1 "L10 no larp anywhere, /y: stops"

rem ====================================== done =======================================
set "KEROSENE_LARP_SEARCH="
echo.
echo %PASS% passed, %FAIL% failed.
>> "%RESULTS%" echo %PASS% passed, %FAIL% failed.
if %FAIL%==0 (rd /s /q "%ROOT%" 2>nul) else (echo The test folders are left in "%ROOT%". The installer's output is in "%LOG%".)
if "%~1"=="" pause
if %FAIL%==0 exit /b 0
exit /b 1


rem ===================================== helpers =====================================
:reset
set "KEROSENE_LARP_SEARCH=%ROOT%\nowhere"
if exist "%ROOT%" rd /s /q "%ROOT%"
mkdir "%ROOT%\local" "%ROOT%\home\Desktop" "%ROOT%\home\Downloads" "%ROOT%\home\Documents"
set "LOCAL=%ROOT%\local"
set "HOME=%ROOT%\home"
exit /b 0

:zip_vd
mkdir "%~1\mods\Kerosene\themes" "%~1\licenses" 2>nul
copy /y "%INSTALLER%" "%~1\install.bat" >nul
> "%~1\mods\Kerosene.asi" echo [Kerosene] NEW Despawn Previous Kerosene-SingleInstance/1
> "%~1\mods\ViceHook.dll" echo no .asi plugins in the ViceHook folder NEW
> "%~1\mods\Kerosene\banner.png" echo new banner
> "%~1\mods\Kerosene\vehicles.txt" echo new vehicles
> "%~1\mods\Kerosene\themes\README.txt" echo themes
> "%~1\INSTALL.txt" echo install guide
exit /b 0

:zip_larp
call :zip_vd "%~1"
mkdir "%~1\bin" 2>nul
> "%~1\bin\xinput1_4.dll" echo ViceHook loader NEW
exit /b 0

:fake_larp
mkdir "%~1\bin" 2>nul
> "%~1\bin\larp.exe" echo fake larp
> "%~1\series-x.cmd" echo fake
exit /b 0

:old_kerosene
> "%~1" echo [Kerosene] OLD Despawn Previous
exit /b 0

:run
set "RUNDIR=%~1"
shift
>> "%LOG%" echo ==== "%RUNDIR%" %1 %2 %3
setlocal
set "LOCALAPPDATA=%LOCAL%"
set "USERPROFILE=%HOME%"
set "OneDrive="
rem In its own cmd, so a mistake in install.bat fails that test instead of stopping the whole run.
cmd /d /c call "%RUNDIR%\install.bat" %1 %2 %3 /nopause >> "%LOG%" 2>&1
set "GOT=%ERRORLEVEL%"
endlocal & set "GOT=%GOT%"
exit /b 0

:rc
if "%GOT%"=="%~1" (call :pass "%~2") else (call :fail "%~2 [exit code %GOT%, wanted %~1]")
exit /b 0

:same
fc /b "%~1" "%~2" >nul 2>&1 && (call :pass "%~3") || (call :fail "%~3")
exit /b 0

:exists
if exist "%~1" (call :pass "%~2") else (call :fail "%~2")
exit /b 0

:missing
if not exist "%~1" (call :pass "%~2") else (call :fail "%~2")
exit /b 0

:has
findstr /l /c:"%~2" "%~1" >nul 2>&1 && (call :pass "%~3") || (call :fail "%~3")
exit /b 0

:backup_has
set "FOUND="
for /d %%B in ("%~1\Kerosene-backup\*") do if exist "%%~B\%~2" set "FOUND=1"
if defined FOUND (call :pass "%~3") else (call :fail "%~3")
exit /b 0

:count_dirs
set /a N=0
for /d %%B in ("%~1") do set /a N+=1
if %N% LEQ %~2 (call :pass "%~3") else (call :fail "%~3 [%N%]")
exit /b 0

:only_one_kerosene
set /a N=0
for %%F in ("%~1\*.asi") do findstr /m /l /c:"[Kerosene] " "%%~F" >nul 2>&1 && set /a N+=1
if %N%==1 (call :pass "%~2") else (call :fail "%~2 [%N%]")
exit /b 0

:pass
set /a PASS+=1
echo   ok    %~1
>> "%RESULTS%" echo   ok    %~1
exit /b 0

:fail
set /a FAIL+=1
echo   FAIL  %~1
>> "%RESULTS%" echo   FAIL  %~1
exit /b 0
