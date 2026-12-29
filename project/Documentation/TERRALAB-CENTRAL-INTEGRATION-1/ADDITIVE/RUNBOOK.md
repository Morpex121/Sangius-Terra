# PowerShell 7
Из корня Game-CentralIntegration. Нужны чистые соседние SPF-StateFix (9245bcf8), Game-WGS (4da50c0d) и SAR worktree в TEMP/opencode/sar-integration-ready-1 (2da7c216). Новый пустой $r на каждый прогон. Не запускать одновременно с другими тяжёлыми работами. Убедиться, что Game/Saved/UnrealBuildTool/BuildConfiguration.xml содержит bUseAdaptiveUnityBuild=false. Сохранения тестового дерева должны отсутствовать. При неуспехе остановиться, проверить код и журнал.
```powershell
$r="C:/Temp/TLPeers-$(Get-Date -Format yyyyMMddHHmmss)"
python tools/central/replay.py $r offline
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
python tools/central/replay.py $r native
$g="$r/am/Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1"
if(Test-Path "$r/parity"){throw 'existing work path'}
git archive --format=tar -o "$r/pre.tar" 37700454 Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1
tar -xf "$r/pre.tar" -C "$r/am"
$spf=(Resolve-Path ../SPF-StateFix).Path
& "$r/ambin/candidate_tests.exe" --emit-fixtures "$r/candidate.json" && & "$r/ambin/research_runner.exe" --out "$r/rest.json" && python -B "$g/tools/oracle.py" --fixtures "$r/candidate.json" --out "$r/oracle.json" && python -B "$g/tools/spf_parity.py" --fixtures "$r/candidate.json" --native-results "$r/am-tests.json" --out "$r/spf.json" --work "$r/parity" --spf-repo "$spf" && python -B "$g/tools/rest_research_compare.py" --rest-research "$r/rest.json" --out "$r/rest-comparison.json"
python -B tools/central/observe.py $r > "$r/observe.json"
./tools/central/stage.ps1 -Build "$r/spf"
./tools/central/check.ps1 -DllSha256 $env:TL_CATALOG_DLL_SHA256
./tools/central/live.ps1 -DllSha256 $env:TL_CATALOG_DLL_SHA256
```
Для обычной игры на собранном дереве достаточно tools/central/Play-TerraLab.cmd. Тестовые DLL, WMS и отчёты лежат в Game/Saved. Источники и внешние журналы перечислены в INTEGRATION-MANIFEST.json. Не переносить тестовые записи WMS в сохранения игрока. Не применять скрипты старых веток с жёсткими путями.
