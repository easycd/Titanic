# 빌드 -> 밤 에셋 -> 사진. 밤 재질을 고쳤을 때 -Assets 를 준다
param([switch]$Assets, [string]$List = "", [string]$Extra = "")
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$ue = "C:\Users\JAEWON\Epic Games\UE_5.8\Engine"
$r = & "$ue\Build\BatchFiles\Build.bat" TitanicEditor Win64 Development "-Project=$root\Titanic.uproject" -WaitMutex 2>$null | Select-String "error|Result"
$r
if ("$r" -notmatch "Succeeded") { exit 1 }
if ($Assets) {
    & "$ue\Binaries\Win64\UnrealEditor-Cmd.exe" "$root\Titanic.uproject" -run=TitanicBuild -night -unattended -nosplash -stdout > "$root\Saved\night_build.log"
    Select-String -Path "$root\Saved\night_build.log" -Pattern "LogTitanic|error:" | ForEach-Object { $_.Line }
}
if ($List) { & "$PSScriptRoot\shots.ps1" -List $List -Extra $Extra }
