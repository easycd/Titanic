# 정해 둔 자리의 화면을 차례로 찍는다. 결과: Saved/Screenshots/Shots
param([string]$List = "$PSScriptRoot\shots.txt", [string]$Extra = "")
$List = (Resolve-Path $List -ErrorAction Stop).Path          # 앱은 다른 폴더에서 돌아 상대 경로를 못 읽는다
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$exe = "C:\Users\JAEWON\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$log = "$root\Saved\shots.log"
$p = Start-Process $exe -PassThru -ArgumentList "`"$root\Titanic.uproject`"", "-game", "-windowed", "-ResX=1920", "-ResY=1080", "-ForceRes", "-unattended", "-nosplash", "-stdout", "-abslog=`"$log`"", "-ExecCmds=`"$Extra Titanic.Shots $($List -replace '\\','/') quit`""
$p.WaitForExit(540000) | Out-Null
if (-not $p.HasExited) { Stop-Process -Id $p.Id; "시간 초과" }
Select-String -Path $log -Pattern "\[Shots\]|Error:|Ensure|LogTwinSky|LogTitanic: Warning|Fatal" | Select-Object -First 60 | ForEach-Object { $_.Line -replace '^\[[^\]]*\]\[[^\]]*\]', '' }
