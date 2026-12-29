param(
 [Parameter(Mandatory)][string]$Package,
 [Parameter(Mandatory)][string]$Out,
 [ValidateSet('Keys','Benchmark','Support','Empty','StandBench','Journal','Water')][string]$Mode='Keys',
 [ValidateSet(720,1080)][int]$Height=720
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$exe=(Resolve-Path "$Package/Game/Binaries/Win64/Game.exe").Path
$mutex=[System.Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
$owned=$false
try {
 $owned=$mutex.WaitOne(0)
 if(!$owned){exit 10}
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl,Game -ErrorAction SilentlyContinue){throw 'busy'}
 if(Test-Path $Out){throw 'choose unused evidence directory'}
 New-Item -ItemType Directory -Path $Out | Out-Null
 $Out=(Resolve-Path $Out).Path.Replace('\','/')
 $width=if($Height -eq 720){1280}else{1920}
 $test=switch($Mode){Keys{'Game.Central.WorldKeys'} Support{'Game.Central.SupportInput'} Journal{'Game.Central.JournalInput'} Water{'Game.Central.WaterInput'} default{''}}
 $tag="Bench-$Height-$Mode-"+(Get-Date -Format yyyyMMddHHmmss)
 $log="$Out/$tag.log"
 $arg=if($Mode -eq 'Empty'){'/Engine/Maps/Entry '}else{''}
 $arg+='-d3d12 -windowed -ResX='+$width+' -ResY='+$Height+' -ForceRes -RenderOffScreen -nosound -unattended -nopause -NoSplash -UserDir="'+$Out+'/user" -abslog="'+$log+'"'
 if($Mode -in 'Support','StandBench'){$arg+=' -TerraSupportLab'}
 if($Mode -eq 'Journal'){$arg+=' -TerraTestJournal'}
 if($test){
    $arg+=' -ExecCmds="Automation RunTests '+$test+';quit" -ReportExportPath="'+$Out+'/report"'
 }else{
    if($Mode -eq 'StandBench'){$arg+=' -ExecCmds="TL.Support Show"'}
    $arg+=' -csvCaptureFrames=480 -ExitAfterCsvProfiling'
 }
 $start=Get-Date
 $arg | Set-Content "$Out/args.txt" -Encoding UTF8
 $p=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $exe)
 $samples=@()
 while(!$p.WaitForExit(500)){
    if(((Get-Date)-$start).TotalSeconds -gt 300){throw "timeout PID=$($p.Id)"}
    $p.Refresh()
    $samples+=@([pscustomobject]@{sec=((Get-Date)-$start).TotalSeconds;workingBytes=$p.WorkingSet64;gpuDeviceUsedMiB=(& nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits | Select-Object -First 1)})
 }
 $samples | Export-Csv "$Out/$tag-memory.csv"
 "exit=$($p.ExitCode) duration=$(((Get-Date)-$start).TotalSeconds) exe=$exe" | Tee-Object -FilePath "$Out/exit.txt"
 if($p.ExitCode -ne 0){throw "game failed $log"}
 $text=Get-Content $log -Raw
 if($text -match 'Ensure condition failed|=== Handled ensure|Fatal error:|Unhandled Exception|GPU Crashed|Device Removed'){throw "engine fault in $log"}
 if($text -match 'LogUIActionRouter: Error:'){throw "UI routing failure in $log"}
 if($text -notmatch 'RTX 3060 Laptop GPU' -or $text -notmatch 'Chosen D3D12 Adapter'){throw 'adapter'}
 if($Mode -ne 'Empty' -and $text -notmatch 'PLAYABLE TerraLab director ready'){throw 'director'}
 if($Mode -eq 'StandBench' -and ($text -notmatch 'SMS_ACTION Reset' -or $text -notmatch 'SMS_STEP .*R=98\.1 ')){throw 'no verified beam equilibrium'}
 if($Mode -eq 'Empty' -and ($text -notmatch 'Bringing World /Engine/Maps/Entry' -or $text -match 'PLAYABLE TerraLab director ready')){throw 'wrong empty scene'}
 if($test){
    $tests=(Get-Content "$Out/report/index.json" -Raw | ConvertFrom-Json).tests
    if(@($tests).Count -ne 1 -or $tests[0].fullTestPath -ne $test -or $tests[0].state -ne 'Success' -or $tests[0].errors){throw "test failed $test"}
 }else{
    $csv=@(Get-ChildItem "$Out/user" -Filter '*.csv' -Recurse | Where-Object FullName -Match 'Profiling[\\/]CSV')
    if($csv.Count -ne 1 -or !$text.Contains($csv[0].Name)){throw 'capture mismatch'}
    Copy-Item $csv[0].FullName "$Out/$tag.csv"
 }
 if($Mode -eq 'Water'){
    foreach($name in 'NYFrozen.png','NYThawed.png'){
        $shots=@(Get-ChildItem "$Out/user" -Filter $name -Recurse -File)
        if($shots.Count -ne 1 -or $shots[0].Length -lt 1000){throw "no unique screenshot: $name"}
    }
 }
 "verified $Mode $Out"
} finally {
 if($owned){$mutex.ReleaseMutex()}
 $mutex.Dispose()
}
