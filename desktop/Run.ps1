param([string[]]$EmulatorArgs=@())
$ErrorActionPreference='Stop'
$env:PATH='D:/msys64/ucrt64/bin;'+$env:PATH
Remove-Item Env:SDL_VIDEODRIVER -ErrorAction SilentlyContinue
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$buildPath=Join-Path $root 'build-desktop-p17'
& (Join-Path $buildPath 'brvd_desktop.exe') @EmulatorArgs 2>&1 | Tee-Object -FilePath (Join-Path $buildPath 'window.log')
$code=$LASTEXITCODE
Write-Output "DESKTOP_EXIT=$code"
exit $code
