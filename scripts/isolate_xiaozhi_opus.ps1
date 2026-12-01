param(
    [Parameter(Mandatory = $true)] [string] $ToolchainBin,
    [Parameter(Mandatory = $true)] [string] $OriginalArchive,
    [Parameter(Mandatory = $true)] [string] $BuildDirectory,
    [Parameter(Mandatory = $true)] [string] $OutputArchive
)

$ErrorActionPreference = 'Stop'

# ESP Audio Codec 2.4.1, ESP32-S3, before changing symbol names.
$expectedHash = 'FAF4C0D76030B58F22DF8258EC1B9C436B7445A7D875DE3B26A8C888F4D9657A'
$originalPath = (Resolve-Path -LiteralPath $OriginalArchive).Path
if ((Get-FileHash -LiteralPath $originalPath -Algorithm SHA256).Hash -ne $expectedHash) {
    throw 'The input is not the expected ESP32-S3 ESP Audio Codec 2.4.1 archive.'
}

$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputArchive)
if ($outputPath -eq $originalPath) { throw 'Choose a separate output archive.' }

$nm = Join-Path $ToolchainBin 'xtensa-esp32s3-elf-nm.exe'
$objcopy = Join-Path $ToolchainBin 'xtensa-esp32s3-elf-objcopy.exe'
$musicOpus = Join-Path $BuildDirectory 'libraries/ESP8266Audio/libopus'
$musicArchives = @(Get-ChildItem -LiteralPath $musicOpus -Filter 'objs.a' -Recurse | ForEach-Object FullName)
if (!$musicArchives.Count) { throw 'Build the project first to produce the ESP8266Audio Opus archives.' }

function Get-ArchiveSymbols([string[]] $Archives, [string[]] $Options) {
    & $nm -j --no-demangle @Options @Archives 2>$null
    if ($LASTEXITCODE -ne 0) { throw 'Unable to inspect archive symbols.' }
}

$musicSymbols = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($symbol in (Get-ArchiveSymbols $musicArchives @('-g', '--defined-only'))) {
    [void] $musicSymbols.Add($symbol)
}

$sharedSymbols = @(Get-ArchiveSymbols @($originalPath) @('-g', '--defined-only') |
    Where-Object { $musicSymbols.Contains($_) } | Sort-Object -CaseSensitive -Unique)
if ($sharedSymbols.Count -eq 0) { throw 'No Opus definitions overlap. Check the build directory.' }

New-Item -ItemType Directory -Path (Split-Path -Parent $outputPath) -Force | Out-Null
$mappingPath = "$outputPath.symbols"
$sharedSymbols | ForEach-Object { "$_ clock_xiao_$_" } | Set-Content -LiteralPath $mappingPath -Encoding ascii
& $objcopy "--redefine-syms=$mappingPath" $originalPath $outputPath
if ($LASTEXITCODE -ne 0) { throw 'Unable to isolate the ESP Audio Codec symbols.' }

$rewritten = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($symbol in (Get-ArchiveSymbols @($outputPath) @('-g'))) {
    [void] $rewritten.Add($symbol)
}
foreach ($symbol in $sharedSymbols) {
    if ($rewritten.Contains($symbol) -or !$rewritten.Contains("clock_xiao_$symbol")) {
        throw "Incomplete isolation for $symbol."
    }
}

Write-Host "Isolated $($sharedSymbols.Count) shared symbols in $outputPath"
