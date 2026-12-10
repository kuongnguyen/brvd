param(
    [string]$FirmwareBuild = 'build-p4-acceptance',
    [string]$NativeBuild = 'build-host-acceptance'
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\')
if ((Get-Location).Path -ne $root) { throw 'Run this audit from the repository root.' }
function Require([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}
function Invoke-BrvdGit {
    $output = & git -c "safe.directory=$root" @args
    $commandExit = $LASTEXITCODE
    if ($commandExit -ne 0) { throw ('Git audit failed: ' + ($args -join ' ') + '; exit=' + $commandExit) }
    return $output
}
function Resolve-Build([string]$Relative) {
    $path = [IO.Path]::GetFullPath((Join-Path $root $Relative))
    Require ($path.StartsWith($root + '\') -and (Test-Path -LiteralPath (Join-Path $path 'CMakeCache.txt'))) 'Invalid build directory.'
    return $path
}
$firmwarePath = Resolve-Build $FirmwareBuild
$nativePath = Resolve-Build $NativeBuild
$branch = Invoke-BrvdGit branch --show-current
Require ($branch -eq 'feature/p1-7-drive-focus-p4-emulator') 'Incorrect branch.'
$sourceCommit = Invoke-BrvdGit rev-parse HEAD
$mainCommit = Invoke-BrvdGit rev-parse main
Require ($mainCommit -eq '0bc571440bb37d8c16f4c10645b6eb4319215c55') 'Main baseline changed.'
$foundationCommit=Invoke-BrvdGit rev-parse feature/p1-development-foundation
Require ($foundationCommit -eq '5076a4bc611ed5e552e4f3c9bdbfdc8c402907b8') 'Foundation branch changed.'
$baselineDiff=@(Invoke-BrvdGit diff --name-only 5076a4bc611ed5e552e4f3c9bdbfdc8c402907b8 -- components main tests config CMakeLists.txt VERSION sdkconfig.defaults)
$permitted=@('components/brvd_app/scenarios.cpp','components/brvd_app/include/brvd/scenarios.hpp')
Require ($baselineDiff.Count -eq 2 -and @($baselineDiff | Where-Object {$_ -notin $permitted}).Count -eq 0) 'Unexpected foundation change outside minimal observer.'
Require ((@(Invoke-BrvdGit remote) -join ',') -eq 'origin') 'Unexpected remote list.'
Require ((Invoke-BrvdGit config --local --get remote.origin.url) -eq 'https://github.com/kuongnguyen/brvd.git') 'Unexpected origin URL.'
Require ((Invoke-BrvdGit config --local --get branch.main.remote) -eq 'origin') 'Unexpected main tracking remote.'
Require ((Invoke-BrvdGit config --local --get branch.main.merge) -eq 'refs/heads/main') 'Unexpected main tracking branch.'
Require ((Invoke-BrvdGit config --local --get branch.feature/p1-development-foundation.remote) -eq 'origin') 'Unexpected foundation tracking remote.'
Require ((Invoke-BrvdGit config --local --get branch.feature/p1-development-foundation.merge) -eq 'refs/heads/feature/p1-development-foundation') 'Unexpected foundation tracking branch.'
Invoke-BrvdGit fsck --full
$tracked = @(Invoke-BrvdGit ls-files)
$sourceFiles = @(& rg --files components main tests config)
Require ($LASTEXITCODE -eq 0) 'Source inventory failed.'
$inputs = @($sourceFiles + @('CMakeLists.txt','VERSION','sdkconfig.defaults'))
foreach ($inputPath in $inputs) {
    Require ($tracked -contains ($inputPath -replace '\\','/')) ('Untracked build input: ' + $inputPath)
}
$sourceDiff = @(Invoke-BrvdGit diff --name-only HEAD -- components main tests config CMakeLists.txt VERSION sdkconfig.defaults)
Require ($sourceDiff.Count -eq 0) 'Tested production/build inputs differ from committed source.'
$version = (Get-Content -LiteralPath VERSION -Raw).Trim()
Require ($version -eq '0.1.0') 'Incorrect release version.'
$description = Get-Content -LiteralPath (Join-Path $firmwarePath 'project_description.json') -Raw | ConvertFrom-Json
Require ($description.project_version -eq $version -and $description.target -eq 'esp32p4') 'Incorrect firmware version/target.'
$configuration = Get-Content -LiteralPath (Join-Path $firmwarePath 'sdkconfig') -Raw
Require ($configuration -match '(?m)^CONFIG_IDF_TARGET="esp32p4"\r?$') 'P4 target not configured.'
Require ($configuration -match '(?m)^CONFIG_ESPTOOLPY_FLASHSIZE="16MB"\r?$') 'Unexpected configured flash capacity.'
$generatedVersion = Get-Content -LiteralPath (Join-Path $nativePath 'generated/brvd/version_generated.hpp') -Raw
Require ($generatedVersion.Contains('"' + $version + '"')) 'Native version mismatch.'
$p4Commands = Get-Content -LiteralPath (Join-Path $firmwarePath 'compile_commands.json') -Raw | ConvertFrom-Json
$ownedCommands = @($p4Commands | Where-Object { ($_.file -replace '\\','/') -match '/Repository/(components|main)/' })
$hostCommands = Get-Content -LiteralPath (Join-Path $nativePath 'compile_commands.json') -Raw | ConvertFrom-Json
Require ($ownedCommands.Count -eq 12) ('Missing application firmware compilation units; actual=' + $ownedCommands.Count)
foreach ($entry in @($ownedCommands + $hostCommands)) {
    $dialects = [regex]::Matches($entry.command, '-std=[^\s]+')
    Require ($dialects.Count -gt 0 -and $dialects[$dialects.Count-1].Value -eq '-std=c++17') ('Incorrect effective C++17: ' + $entry.file)
}
foreach ($entry in $hostCommands) {
    Require ($entry.command -match 'D:[/\\]msys64[/\\]ucrt64[/\\]bin[/\\]g\+\+') 'Host cross-compiler contamination.'
}
$portableSources = @($sourceFiles | Where-Object { $_ -like 'components*' -and $_ -like '*.cpp' -and $_ -notmatch '(esp_clock|firmware)\.cpp$' })
foreach ($path in $portableSources) {
    $absolute = [IO.Path]::GetFullPath((Join-Path $root $path)) -replace '\\','/'
    Require (@($hostCommands | Where-Object { ($_.file -replace '\\','/') -eq $absolute }).Count -eq 1) ('Portable source not compiled by host: ' + $path)
}
$edges = @{}
foreach ($componentPath in @(Get-ChildItem -LiteralPath components -Directory)) {
    $content = Get-Content -LiteralPath (Join-Path $componentPath.FullName 'CMakeLists.txt') -Raw
    $requires = [regex]::Match($content, '(?s)REQUIRES\s+([^\)]+)')
    $dependencies = @()
    if ($requires.Success) {
        $tokens = $requires.Groups[1].Value -split '\s+' | Where-Object { $_ }
        foreach ($token in $tokens) {
            Require ($token -notmatch '^(bt|esp_wifi|esp_hosted.*|nimble.*|lvgl|esp_lcd|esp_driver_uart|esp_driver_twai)$') ('Prohibited application dependency: ' + $token)
            if ($token -like 'brvd_*') { $dependencies += $token }
        }
    }
    $edges[$componentPath.Name] = $dependencies
}
Require ($edges.Count -eq 7) 'Unexpected component count.'
function Visit-Component($Node, $Edges, $Visiting, $Done) {
    Require (!$Visiting.ContainsKey($Node)) ('Dependency cycle at ' + $Node)
    if ($Done.ContainsKey($Node)) { return }
    Require ($Edges.ContainsKey($Node)) ('Unknown component: ' + $Node)
    $Visiting[$Node] = $true
    foreach ($dependency in $Edges[$Node]) { Visit-Component $dependency $Edges $Visiting $Done }
    [void]$Visiting.Remove($Node)
    $Done[$Node] = $true
}
$visiting = @{}; $done = @{}
foreach ($node in $edges.Keys) { Visit-Component $node $edges $visiting $done }
[xml]$testEvidence = Get-Content -LiteralPath (Join-Path $nativePath 'regression.xml') -Raw
$cases = @($testEvidence.SelectNodes('//testcase'))
$failedCases = @($cases | Where-Object { $_.SelectSingleNode('failure') -or $_.SelectSingleNode('error') })
$skippedCases = @($cases | Where-Object { $_.SelectSingleNode('skipped') -or $_.status -eq 'notrun' })
Require ($cases.Count -eq 25 -and $failedCases.Count -eq 0 -and $skippedCases.Count -eq 0) 'Mandatory native test count/result mismatch.'
$expectedTests = @('S01','S02','S03','S04','S05','S06','S07','S08','S09','S10','determinism','allowlist','framing','fragmentation','tokens','malformed','overflow','correspondence','decoder','freshness','validity','version_board','lifecycle','clock','transport')
foreach ($name in $expectedTests) { Require (@($cases | Where-Object { $_.name -eq $name }).Count -eq 1) ('Missing/duplicate test: ' + $name) }
$scenarioSummary = @(Select-String -LiteralPath (Join-Path $nativePath 'scenarios.log') -Pattern '^S\d\d source=SIMULATED checks=\d+ signature=\d+ PASS$' | ForEach-Object { $_.Line })
Require ($scenarioSummary.Count -eq 10) 'Mandatory scenario evidence missing.'
$productionPaths = @(& rg --files components main config)
Require ($LASTEXITCODE -eq 0) 'Production inventory failed.'
$prohibited = 'esp_wifi_|esp_ble_|nimble_|esp_hosted_|twai_transmit|uart_write_bytes|esp_ota_|esp_flash_write|lvgl\.h|lv_[a-z]+|AKIA[0-9A-Z]{16}|BEGIN [A-Z ]*PRIVATE KEY'
foreach ($path in $productionPaths) {
    $content = Get-Content -LiteralPath $path -Raw
    Require ($content -notmatch $prohibited) ('Prohibited operation/dependency or secret in ' + $path)
}
Require (@($tracked | Where-Object { $_ -match '(^|/)(\.env|managed_components|Vendor-SDK)(/|$)|\.(pem|key|bin|elf|exe|o|log)$' }).Count -eq 0) 'Generated artifacts or secrets tracked.'
$preflight = [IO.File]::ReadAllBytes((Join-Path $root 'docs/reports/P1_PREFLIGHT_REPORT.md'))
$hasher = [Security.Cryptography.SHA256]::Create()
try { $prefixHash = [BitConverter]::ToString($hasher.ComputeHash($preflight,0,16828)).Replace('-','') } finally { $hasher.Dispose() }
Require ($prefixHash -eq '2ADC3B2D1FCB777D257F1D30138E8EB716EED3EB5B2451D822A45770C6E8375A') 'Pre-R4 evidence bytes changed.'
$artifactPaths = @('brvd.bin','brvd.elf','brvd.map','bootloader/bootloader.bin','partition_table/partition-table.bin','flasher_args.json','flash_args','sdkconfig')
$artifacts = foreach ($path in $artifactPaths) {
    $file = Get-Item -LiteralPath (Join-Path $firmwarePath $path)
    [pscustomobject]@{Path=($FirmwareBuild + '/' + $path);Bytes=$file.Length;SHA256=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash}
}
$partitionBytes = [IO.File]::ReadAllBytes((Join-Path $firmwarePath 'partition_table/partition-table.bin'))
$appPartitions = @()
for ($offset=0; $offset+32 -le $partitionBytes.Length; $offset+=32) {
    if ($partitionBytes[$offset] -ne 0xaa -or $partitionBytes[$offset+1] -ne 0x50) { break }
    if ($partitionBytes[$offset+2] -eq 0) {
        $appPartitions += [pscustomobject]@{Offset=[BitConverter]::ToUInt32($partitionBytes,$offset+4);Capacity=[BitConverter]::ToUInt32($partitionBytes,$offset+8);Label=[Text.Encoding]::ASCII.GetString($partitionBytes,$offset+12,16).TrimEnd([char]0)}
    }
}
Require ($appPartitions.Count -eq 1 -and $appPartitions[0].Label -eq 'factory') 'Unexpected development partition layout.'
$appSize = (Get-Item -LiteralPath (Join-Path $firmwarePath 'brvd.bin')).Length
Require ($appSize -le $appPartitions[0].Capacity) 'Firmware exceeds app partition.'
$flash = Get-Content -LiteralPath (Join-Path $firmwarePath 'flasher_args.json') -Raw | ConvertFrom-Json
$bootEntry = @($flash.flash_files.PSObject.Properties | Where-Object { $_.Value -like '*bootloader.bin' })
$partitionEntry = @($flash.flash_files.PSObject.Properties | Where-Object { $_.Value -like '*partition-table.bin' })
Require ($bootEntry.Count -eq 1 -and $partitionEntry.Count -eq 1) 'Missing flash-argument metadata.'
$bootOffset = [Convert]::ToInt32($bootEntry[0].Name,16)
$partitionOffset = [Convert]::ToInt32($partitionEntry[0].Name,16)
$bootCapacity = $partitionOffset - $bootOffset
$bootSize = (Get-Item -LiteralPath (Join-Path $firmwarePath 'bootloader/bootloader.bin')).Length
Require ($bootCapacity -ge $bootSize) 'Bootloader exceeds space before partition table.'
$elf = & riscv32-esp-elf-readelf -h (Join-Path $firmwarePath 'brvd.elf') 2>&1
$elfExit = $LASTEXITCODE
Require ($elfExit -eq 0) 'ELF inspection failed.'
$elfText = ($elf | ForEach-Object { $_.ToString() }) -join "`n"
Require ($elfText -match 'Class:\s+ELF32' -and $elfText -match 'Machine:\s+RISC-V') 'Incorrect firmware architecture.'
$operatingSystem = Get-CimInstance Win32_OperatingSystem | Select-Object Caption,Version,BuildNumber
[pscustomobject]@{
    Audit='PASS';SourceCommit=$sourceCommit;MainCommit=$mainCommit;Branch=$branch;Version=$version
    Target=$description.target;OS=$operatingSystem;TrackedBuildInputs=$inputs.Count
    ComponentGraph=$edges;PortableSources=$portableSources.Count;NativeCompilationUnits=$hostCommands.Count
    FirmwareCompilationUnits=$ownedCommands.Count;NativeTests=$cases.Count;FailedTests=$failedCases.Count;SkippedTests=$skippedCases.Count
    Scenarios=$scenarioSummary;PreR4PrefixSHA256=$prefixHash;SafetySourceScan='PASS; no prohibited API/dependency/secret matches'
    AppPartition=$appPartitions[0];AppRemaining=($appPartitions[0].Capacity-$appSize)
    BootloaderOffset=$bootOffset;PartitionTableOffset=$partitionOffset;BootloaderCapacity=$bootCapacity;BootloaderRemaining=($bootCapacity-$bootSize)
    FlashSettings=$flash.flash_settings;ElfHeader=$elfText;Artifacts=$artifacts
} | ConvertTo-Json -Depth 8

