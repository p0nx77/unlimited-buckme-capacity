$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$sdk = Join-Path $project 'third-party\vise'
$build = Join-Path $project 'build'
$release = Join-Path $project 'release'
$stage = Join-Path $build 'package'
$plugins = Join-Path $stage 'plugins'
New-Item -ItemType Directory -Force -Path $build,$release,$plugins | Out-Null
$asi = Join-Path $plugins 'BuckMe Capacity.asi'
& (Join-Path $project 'tools\Build-ViseAsi.cmd') (Join-Path $project 'src\plugin.cpp') $asi $build $sdk
if ($LASTEXITCODE -ne 0) { throw "ASI build failed ($LASTEXITCODE)." }
Copy-Item -LiteralPath (Join-Path $project 'BuckMe Capacity.ini') -Destination $plugins -Force
Copy-Item -LiteralPath (Join-Path $project 'README.txt') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $sdk 'LICENSE') -Destination (Join-Path $stage 'VISE-SDK-LICENSE.txt') -Force
$output = Join-Path $release 'BuckMe Capacity 1.0.0.zip'
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $output -Force
Write-Output $output
