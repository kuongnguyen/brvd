param([string]$BuildDirectory='build-desktop-p17',[ValidatePattern('^[A-Za-z0-9_-]+$')][string]$RunLabel='verified')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$build=[IO.Path]::GetFullPath((Join-Path $root $BuildDirectory))
if(-not $build.StartsWith($root+'\')){throw 'Build must remain in BRVD workspace'}
$exe=Join-Path $build 'brvd_desktop.exe'
if(-not(Test-Path -LiteralPath $exe)){throw 'Missing built emulator'}
$evidence=Join-Path $root 'build-desktop-p17-evidence'
$env:PATH='D:/msys64/ucrt64/bin;'+$env:PATH
Remove-Item Env:SDL_VIDEODRIVER -ErrorAction SilentlyContinue
$prefix=Join-Path $evidence ('U5-runtime-'+$RunLabel)
if((Test-Path -LiteralPath ($prefix+'-stdout.log')) -or (Test-Path -LiteralPath ($prefix+'-memory.csv'))){throw 'Preserve previous runtime evidence; use a new RunLabel'}
$arguments='--smoke-seconds 600 --scenario S03 --step 18 --capture "'+(Join-Path $evidence ('runtime-initial-'+$RunLabel))+'" --require-driver windows'
Write-Output ('COMMAND: '+$exe+' '+$arguments)
$process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root -WindowStyle Normal -PassThru -RedirectStandardOutput ($prefix+'-stdout.log') -RedirectStandardError ($prefix+'-stderr.log')
# Cache the process handle before polling; Start-Process otherwise can lose ExitCode.
$heldHandle=$process.Handle
$started=[DateTime]::UtcNow
$samples=@();$nextSample=0
while(-not $process.HasExited){
    $elapsed=([DateTime]::UtcNow-$started).TotalSeconds
    if($elapsed -ge $nextSample){
        $process.Refresh()
        $samples+=[pscustomobject]@{Seconds=[math]::Round($elapsed,2);WorkingSetBytes=$process.WorkingSet64;PrivateBytes=$process.PrivateMemorySize64;Handles=$process.HandleCount}
        $samples | Export-Csv -NoTypeInformation -Encoding UTF8 -LiteralPath ($prefix+'-memory.csv')
        Write-Output ('RUNTIME_SAMPLE '+($samples[-1] | ConvertTo-Json -Compress))
        $nextSample+=30
    }
    Start-Sleep -Seconds 1
}
$process.WaitForExit();$code=$process.ExitCode
if($null -eq $code){throw 'Native process exit code unavailable; do not claim PASS'}
Get-Content -LiteralPath ($prefix+'-stdout.log') -Tail 6
Get-Content -LiteralPath ($prefix+'-stderr.log')
Write-Output "CONTINUOUS_RUNTIME_EXIT=$code"
if($code -ne 0){exit $code}
if(([DateTime]::UtcNow-$started).TotalSeconds -lt 600){throw 'Continuous runtime shorter than 600s'}
[pscustomobject]@{NativeExitCode=$code;WallSeconds=([DateTime]::UtcNow-$started).TotalSeconds;Samples=$samples.Count;ExeSHA256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash} | ConvertTo-Json | Set-Content -Encoding UTF8 -LiteralPath ($prefix+'-result.json')
Write-Output 'CONTINUOUS_RUNTIME_PASS'
