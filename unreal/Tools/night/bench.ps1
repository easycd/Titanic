# 이전 판과 새 판의 낮, 밤 프레임을 같은 장면으로 잰다. 한 번에 하나씩 돌린다: base | day | night
param([string]$Which = "night", [string]$Scenes = "factory_x1+door_x1+yard_x1+yard_busy_x1+pier_busy_x1+ext_road", [string]$Extra = "", [string]$Base = "C:\Project\Unreal_Titanic\unreal")
$root = if ($Which -like "base*") { $Base } else { (Resolve-Path "$PSScriptRoot\..\..").Path }
$sky = if ($Which -like "day*") { "Titanic.Sky 13, " } elseif ($Which -like "night*") { "Titanic.Sky 23, " } elseif ($Which -like "dusk*") { "Titanic.Sky 18.2, " } elseif ($Which -like "dawn*") { "Titanic.Sky 6.75, " } else { "" }
$p = Start-Process "C:\Users\JAEWON\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" -PassThru -ArgumentList "`"$root\Titanic.uproject`"", "-game", "-windowed", "-ResX=1920", "-ResY=1080", "-ForceRes", "-unattended", "-nosplash", "-ExecCmds=`"$($sky)$($Extra)Titanic.Bench night_$Which $Scenes quit`""
$p.WaitForExit(420000) | Out-Null
if (-not $p.HasExited) { Stop-Process -Id $p.Id; "시간 초과" }
Get-ChildItem "$root\Saved\Bench\night_$Which" -Filter *.csv | Where-Object { $_.Length -lt 20000 } | ForEach-Object { $_.Name; Get-Content $_.FullName }
