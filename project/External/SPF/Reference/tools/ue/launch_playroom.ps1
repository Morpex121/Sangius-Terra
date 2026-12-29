# Launch L_TestRoom in -game mode for owner playtest, detached from the calling
# shell (Start-Process creates an independent process that survives shell exit).
$UE = "C:\Program Files\Epic Games\UE_5.8"
$Editor = "$UE\Engine\Binaries\Win64\UnrealEditor.exe"
$Project = "C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject"
$argList = @(
    "`"$Project`"",
    "/Game/SangiusTerra/Maps/L_TestRoom",
    "-game",
    "-windowed",
    "-ResX=1600",
    "-ResY=900",
    "-ExecCmds=`"r.PathTracing 0`"",
    "-log"
)
$proc = Start-Process -FilePath $Editor -ArgumentList $argList -PassThru
Write-Host "Launched UnrealEditor PID=$($proc.Id) (L_TestRoom -game). Window stays open for owner playtest."