# PowerShell 7 из Game-CentralIntegration
При повторе использовать новый пустой каталог $r. Перед сборками убедиться в чистоте ветки.
```powershell
$r='C:/Temp/TLstage0-333445ca'; $cm='C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
New-Item -ItemType Directory -Force $r | Out-Null
git -C ../SangiusPhysicsFramework archive --format=tar -o "$r/source.tar" f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8
if((Get-FileHash "$r/source.tar").Hash -ne '11c89cc0e37c487578683fe25facb68e97518bdb33c46c4a2f2ed2a028aab021'){throw 'archive'}
python -m tarfile -e "$r/source.tar" "$r/src"
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
& $cm -S "$r/src/Core" -B "$r/core" -G 'Visual Studio 18 2026' -A x64
& $cm --build "$r/core" --config Release --target spf_core --parallel 3
& $cm --install "$r/core" --config Release --prefix "$r/pkg"
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
& $cm -S tools/central -B "$r/tests" -G 'Visual Studio 18 2026' -A x64 "-DSPF_SRC=$r/src" "-DCMAKE_PREFIX_PATH=$r/pkg" *> "$r/testconfig.log" && & $cm --build "$r/tests" --config Release --parallel 2 *> "$r/tests.log"
& "$r/tests/Release/baseline.exe" "$r/pkg/share/spf/materials.csv"
& "$r/tests/Release/audit.exe" "$r/pkg/share/spf/materials.csv"
```
Ожидаемые коды на исходном SHA 0 и 1. Для исправленного кандидата требуется 0 и 0. Сырые логи в C:/Temp/TLstage0-333445ca. Хеши локальных файлов до преобразования Git CRLF.
