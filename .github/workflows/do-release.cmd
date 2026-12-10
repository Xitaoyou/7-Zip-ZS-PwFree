@echo off
REM Build some release of 7-Zip ZS
REM
REM Every command that can fail is checked and the script aborts with a non-zero
REM exit code. The previous version tested the percent-expanded errorlevel -- and inside a FOR
REM block that variable is expanded once, when the block is parsed, so a failed
REM copy inside the loop was never noticed and the release was packaged from a
REM half-populated skeleton. "IF ERRORLEVEL 1" is a built-in test rather than an
REM expansion, so it reads the current value and works inside blocks. The :doit
REM subroutine also returns instead of calling EXIT, so a single failed target
REM no longer silently continues with the next one.

SETLOCAL EnableDelayedExpansion

SET "COPYCMD=/Y /B"
SET "COPTS=-m0=lzma -mx9 -ms=on -mf=bcj2"
@REM use GH mirror instead of https://www.7-zip.org/a/7z2605.exe (may be unresolvable) ...
SET "URL=https://github.com/ip7z/7zip/releases/download/26.06/7z2606.exe"

SET "SZIP=C:\Program Files\7-Zip\7z.exe"
SET "LURL=https://raw.githubusercontent.com/mcmilk/7-Zip-zstd/master/CPP/7zip/Bundles"

SET "WD=%cd%"
SET "SKEL=%WD%\skel"

IF NOT EXIST "%SZIP%" GOTO missing7zip


REM Download our skeleton files
mkdir "%WD%\totalcmd" 2>nul
mkdir "%SKEL%" 2>nul
cd /d "%SKEL%"
IF ERRORLEVEL 1 (
  echo ERROR: cannot enter "%SKEL%".
  EXIT /B 1
)
curl -L --fail -sS "%URL%" -o 7-Zip.exe
IF ERRORLEVEL 1 (
  echo ERROR: could not download %URL%.
  EXIT /B 1
)
"%SZIP%" x 7-Zip.exe
IF ERRORLEVEL 1 (
  echo ERROR: could not extract the 7-Zip skeleton.
  EXIT /B 1
)
del 7-Zip.exe

REM Currently we build 3 architectures as 6 targets with and without darkmode (ndm suffix)
call :doit x86       ""                            "%WD%\bin-x86"       "tc7z.dll"
IF ERRORLEVEL 1 EXIT /B 1
call :doit x86-ndm   ""                            "%WD%\bin-x86-ndm"   "tc7z.dll"
IF ERRORLEVEL 1 EXIT /B 1

call :doit x64       "%WD%\bin-x86\7-zip.dll"     "%WD%\bin-x64"       "tc7z64.dll"
IF ERRORLEVEL 1 EXIT /B 1
call :doit x64-ndm   "%WD%\bin-x86-ndm\7-zip.dll" "%WD%\bin-x64-ndm"   "tc7z64.dll"
IF ERRORLEVEL 1 EXIT /B 1

call :doit arm64     ""                            "%WD%\bin-arm64"     "tc7zArm64.dll"
IF ERRORLEVEL 1 EXIT /B 1
call :doit arm64-ndm ""                            "%WD%\bin-arm64-ndm" "tc7zArm64.dll"
IF ERRORLEVEL 1 EXIT /B 1

REM Total Commander DLL
cd /d "%WD%\totalcmd"
IF ERRORLEVEL 1 EXIT /B 1
curl -L --fail -sS "%LURL%/TotalCMD/LICENSE" --output LICENSE
IF ERRORLEVEL 1 EXIT /B 1
curl -L --fail -sS "%LURL%/TotalCMD/README.md" --output README.md
IF ERRORLEVEL 1 EXIT /B 1
"%SZIP%" a ..\TotalCmd.7z %COPTS%
IF ERRORLEVEL 1 EXIT /B 1

REM Cleanup
cd /d "%WD%"
rd /S /Q "%SKEL%" 2>nul
rd /S /Q "%WD%\totalcmd" 2>nul

echo Release packaging finished.
EXIT /B 0

:missing7zip
echo ERROR: 7-Zip was not found at "%SZIP%".
echo        Install 7-Zip or point the SZIP variable at 7z.exe.
EXIT /B 1

@rem Doit function
:doit
SET "ARCH=%~1"
SET "ZIP32=%~2"
SET "BIN=%~3"
SET "TCDLL=%~4"
echo Doing %ARCH% in SOURCE=%BIN%

IF NOT EXIST "%BIN%" (
  echo ERROR: build output directory "%BIN%" does not exist for %ARCH%.
  EXIT /B 1
)

REM 7-Zip Files
cd /d "%SKEL%"
IF ERRORLEVEL 1 EXIT /B 1
del *.exe *.dll *.sfx 2>nul
FOR %%f IN (7z.dll 7z.exe 7z.sfx 7za.dll 7za.exe 7zCon.sfx 7zFM.exe 7zG.exe 7-zip.dll 7zxa.dll Uninstall.exe) DO (
  copy "%BIN%\%%f" "%%f" >nul
  IF ERRORLEVEL 1 (
    echo ERROR: %ARCH%: could not copy %%f from "%BIN%".
    EXIT /B 1
  )
)
IF NOT "%ZIP32%" == "" (
  copy "%ZIP32%" 7-zip32.dll >nul
  IF ERRORLEVEL 1 (
    echo ERROR: %ARCH%: could not copy the 32-bit shell extension.
    EXIT /B 1
  )
)
"%SZIP%" a ..\%ARCH%.7z %COPTS%
IF ERRORLEVEL 1 (
  echo ERROR: %ARCH%: could not create %ARCH%.7z.
  EXIT /B 1
)
cd /d "%WD%"
IF ERRORLEVEL 1 EXIT /B 1
copy /b "%BIN%\Install.exe" + "%ARCH%.7z" "7z-zstd-%ARCH%.exe" >nul
IF ERRORLEVEL 1 (
  echo ERROR: %ARCH%: could not build the installer.
  EXIT /B 1
)
del "%ARCH%.7z"

REM Codec Files
mkdir "codecs-%ARCH%" 2>nul
FOR %%f IN (brotli flzma2 lizard lz4 lz5 zstd) DO (
  copy "%BIN%\%%f.dll" "codecs-%ARCH%\%%f.dll" >nul
  IF ERRORLEVEL 1 (
    echo ERROR: %ARCH%: could not copy codec %%f.dll.
    EXIT /B 1
  )
)
copy "%BIN%\7za.dll" "%WD%\totalcmd\%TCDLL%" >nul
IF ERRORLEVEL 1 (
  echo ERROR: %ARCH%: could not copy 7za.dll for Total Commander.
  EXIT /B 1
)
cd /d "codecs-%ARCH%"
IF ERRORLEVEL 1 EXIT /B 1
curl -L --fail -sS "%LURL%/Codecs/LICENSE" --output LICENSE
IF ERRORLEVEL 1 EXIT /B 1
curl -L --fail -sS "%LURL%/Codecs/README.md" --output README.md
IF ERRORLEVEL 1 EXIT /B 1
"%SZIP%" a ..\Codecs-%ARCH%.7z %COPTS%
IF ERRORLEVEL 1 (
  echo ERROR: %ARCH%: could not create Codecs-%ARCH%.7z.
  EXIT /B 1
)
cd /d "%WD%"
rd /S /Q "codecs-%ARCH%" 2>nul
EXIT /B 0
REM end of doit function.
