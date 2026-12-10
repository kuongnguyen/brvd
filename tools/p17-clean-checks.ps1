param([ValidateSet('Native','Desktop','P4Target','P4Clean','P4Build','P4Size')][string]$Action)
$ErrorActionPreference='Continue'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')) -replace '\\','/'
if((Get-Location).Path -ne ($root -replace '/','\')){throw 'Run from repository root'}
$env:PATH='D:/msys64/ucrt64/bin;'+$env:PATH
$env:PYTHONUTF8='1';$env:PYTHONDONTWRITEBYTECODE='1'
$log="$root/build-desktop-p17-evidence/U5-clean-$Action.log"
function Run([string]$Executable,[string[]]$ToolArgs){
    ('COMMAND: '+$Executable+' '+($ToolArgs -join ' ')) | Add-Content -Encoding UTF8 -LiteralPath $log
    $output=& $Executable @ToolArgs 2>&1;$code=$LASTEXITCODE
    $output | ForEach-Object {$_.ToString()} | Add-Content -Encoding UTF8 -LiteralPath $log
    "EXIT=$code" | Add-Content -Encoding UTF8 -LiteralPath $log
    if($code -ne 0){Get-Content -LiteralPath $log -Tail 30;exit $code}
}
if(Test-Path -LiteralPath $log){throw 'Preserve existing check log; do not overwrite'}
"P1.7 U5 clean check $Action" | Set-Content -Encoding UTF8 -LiteralPath $log
if($Action -eq 'Native'){
    $build="$root/build-host-p17-final";if(Test-Path -LiteralPath $build){throw 'Fresh native directory exists'}
    Run 'cmake' @('-S','tests/host','-B',$build,'-G','Ninja','-DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe','-DCMAKE_EXPORT_COMPILE_COMMANDS=ON')
    Run 'cmake' @('--build',$build,'--parallel','4')
    Run 'ctest' @('--test-dir',$build,'--output-on-failure','--output-junit',"$build/regression.xml")
    $out=& "$build/brvd_scenarios.exe" --all 2>&1;$code=$LASTEXITCODE
    $out | ForEach-Object {$_.ToString()} | Set-Content -Encoding UTF8 -LiteralPath "$build/scenarios.log"
    "SCENARIOS_EXIT=$code" | Add-Content -LiteralPath $log
    if($code -ne 0){throw 'Scenario runner failed'}
}elseif($Action -eq 'Desktop'){
    $build="$root/build-desktop-p17-clean";if(Test-Path -LiteralPath $build){throw 'Fresh desktop directory exists'}
    Run 'cmake' @('-S','desktop','-B',$build,'-G','Ninja','-DCMAKE_C_COMPILER=D:/msys64/ucrt64/bin/gcc.exe','-DCMAKE_CXX_COMPILER=D:/msys64/ucrt64/bin/g++.exe','-DCMAKE_BUILD_TYPE=Release')
    Run 'cmake' @('--build',$build,'--parallel','4')
    Run 'ctest' @('--test-dir',$build,'--output-on-failure','--output-junit',"$root/build-desktop-p17-evidence/U5-clean-desktop.xml")
}else{
    $build="$root/build-p4-p17-final"
    if($Action -eq 'P4Target' -and (Test-Path -LiteralPath $build)){throw 'Fresh P4 directory exists'}
    if($Action -eq 'P4Clean'){
        $absolute=[IO.Path]::GetFullPath($build)
        if($absolute -ne 'D:\BRV-Dashboard\Repository\build-p4-p17-final'){throw 'Unexpected cleanup path'}
        $desc=Get-Content -LiteralPath "$build/project_description.json" -Raw | ConvertFrom-Json
        if($desc.project_path -ne $root -or $desc.build_dir -ne $build -or $desc.project_name -ne 'brvd'){throw 'Wrong source/build before fullclean'}
        $cache=Get-Content -LiteralPath "$build/CMakeCache.txt" -Raw
        if($cache -notmatch 'CMAKE_HOME_DIRECTORY:INTERNAL=D:/BRV-Dashboard/Repository'){throw 'Wrong CMake source before fullclean'}
    }
    $argsIdf=@('-B','D:/Espressif/.espressif/v6.1.1/esp-idf/tools/idf.py','-B',$build,"-DSDKCONFIG=$build/sdkconfig")
    if($Action -eq 'P4Target'){$argsIdf+=@('set-target','esp32p4')}
    elseif($Action -eq 'P4Clean'){$argsIdf+='fullclean'}
    else{$argsIdf+=@('-DIDF_TARGET=esp32p4',$(if($Action -eq 'P4Build'){'build'}else{'size'}))}
    Run 'C:/Espressif/tools/python/v6.1.1/venv/Scripts/python.exe' $argsIdf
}
Get-Content -LiteralPath $log -Tail 10
Write-Output "CLEAN_${Action}_PASS"
