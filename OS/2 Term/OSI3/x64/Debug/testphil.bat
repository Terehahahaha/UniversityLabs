@echo off
setlocal enabledelayedexpansion

REM === Настройки ===
set TIMEOUT_SEC=15

REM Компиляция (раскомментируй при необходимости)
REM cl /EHsc phil.cpp /Fephil.exe

if not exist OSI3.exe (
    echo [Ошибка] Файл OSI3.exe не найден. Сначала собери программу.
    exit /b 1
)

REM Папка для результатов
if not exist results mkdir results

echo ==== Запуск тестов ====
set tests=^
"win_4phil_01_2100_200 2100 200" ^
"win_4phil_02_4100_200 4100 200" ^
"win_4phil_03_5100_1000 5100 1000" ^
"win_4phil_04_5650_100 5650 100" ^
"win_4phil_05_1100_1000 1100 1000" ^
"win_4phil_06_2100_1000 2100 1000" ^
"win_4phil_07_3100_1000 3100 1000"

for %%t in (%tests%) do (
    for /f "tokens=1,2,3" %%a in (%%t) do (
        set name=%%a
        set arg1=%%b
        set arg2=%%c

        echo --- Тест !name! (args: !arg1! !arg2!) ---

        powershell -Command ^
          "try { ^
             $p = Start-Process -FilePath './OSI3.exe' -ArgumentList '!arg1!','!arg2!' -RedirectStandardOutput 'results/!name!.txt' -NoNewWindow -PassThru; ^
             if (-not $p.WaitForExit(%TIMEOUT_SEC%000)) { ^
                Write-Output '⛔ Timeout'; ^
                Add-Content -Path 'results/!name!.txt' -Value 'TIMEOUT'; ^
                $p.Kill(); ^
             } else { ^
                Write-Output '[OK] Завершено'; ^
             } ^
           } catch { Write-Output 'Ошибка запуска' }"

    )
)

echo ==== Все тесты завершены ====
endlocal
pause
