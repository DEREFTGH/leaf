# build.ps1 - Always builds Leaf recorder from a clean base.
# Rule: no old version of the app may remain in the repository before/after the build.
# The final executable stays in the solution root named Leaf.exe.
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = $null
if (Test-Path $vswhere) {
    $found = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\Current\Bin\MSBuild.exe" 2>$null | Select-Object -First 1
    if ($found -and (Test-Path $found)) { $msbuild = $found }
}
if (-not $msbuild) { $msbuild = "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" }
if (-not (Test-Path $msbuild)) { throw "MSBuild not found. Install Visual Studio with the MSBuild component." }
$exeNames = @("Leaf.exe")
$oldExeNames = @("Aero.exe", "Aero Clips.exe", "Leaf Clips.exe")
$pdbNames = @("Leaf.pdb", "Aero.pdb", "Aero Clips.pdb")
$buildExe = Join-Path $root "x64\Release\Leaf.exe"
$destino = Join-Path $root "Leaf.exe"

# 1) Close any open instance (otherwise the .exe stays locked and cannot be deleted)
Get-Process -Name "Leaf", "Aero", "Aero Clips" -ErrorAction SilentlyContinue | Stop-Process -Force

# 2) Delete ALL old copies of the executable inside the repository
$antigos = @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -in $exeNames -or $_.Name -in $oldExeNames })
foreach ($f in $antigos) {
    Write-Host "Removing old version: $($f.FullName)"
    Remove-Item $f.FullName -Force
}

# 3) Remove old symbols so PDBs from different builds do not get mixed
$pdbs = @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -in $pdbNames })
foreach ($f in $pdbs) {
    Remove-Item $f.FullName -Force
}

# 3b) Embedded FFmpeg: the binary lives as a resource inside Leaf.exe, but it is NOT
# committed to GitHub (over 100 MB). If it is missing from resources\, download the
# official build (Gyan essentials) automatically - build time only; the final app
# still needs nothing external and uses no network.
$ffmpegRes = Join-Path $root "Leaf\resources\ffmpeg.exe"
if (-not (Test-Path $ffmpegRes) -or (Get-Item $ffmpegRes).Length -lt 1MB) {
    Write-Host "ffmpeg.exe not found in resources; downloading official build (essentials)..."
    $zip = Join-Path $env:TEMP "leaf-ffmpeg-essentials.zip"
    Invoke-WebRequest -Uri "https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip" -OutFile $zip
    $tmpDir = Join-Path $env:TEMP ("leaf-ffmpeg-" + [guid]::NewGuid().ToString("N"))
    Expand-Archive -LiteralPath $zip -DestinationPath $tmpDir -Force
    $exe = Get-ChildItem $tmpDir -Recurse -Filter "ffmpeg.exe" | Select-Object -First 1
    if (-not $exe) { throw "ffmpeg.exe not found inside the downloaded package" }
    Copy-Item -LiteralPath $exe.FullName -Destination $ffmpegRes -Force
    Write-Host "ffmpeg.exe installed at Leaf\resources\ffmpeg.exe"
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
    Remove-Item $tmpDir -Recurse -Force -ErrorAction SilentlyContinue
}

# 4) Build Release x64
& $msbuild (Join-Path $root "Leaf.slnx") /p:Configuration=Release /p:Platform=x64 /m /v:minimal /nologo
if ($LASTEXITCODE -ne 0) { throw "Build failed (exit $LASTEXITCODE)" }

# 5) Move the MSBuild binary to the root, renamed to Leaf.exe
if (-not (Test-Path $buildExe)) { throw "Executable was not generated at $buildExe" }
Move-Item -LiteralPath $buildExe -Destination $destino -Force

# 5b) Post-build cleanup: delete any other copy of the app (exe/pdb) generated
# by MSBuild or previous builds, so nothing accumulates in the repository.
# (ffmpeg.exe is NOT deleted: it is the app's embedded resource in resources\.)
foreach ($f in @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { ($_.Name -in $exeNames -or $_.Name -in $oldExeNames) -and $_.FullName -ne $destino })) {
    Write-Host "Removing old post-build copy: $($f.FullName)"
    Remove-Item $f.FullName -Force
}
foreach ($f in @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -in $pdbNames })) {
    Remove-Item $f.FullName -Force
}
# Stale .ini files in build folders (settings live in
# %LOCALAPPDATA%\Leaf and in the .ini next to Leaf.exe at the root).
foreach ($f in @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { ($_.Name -eq "Leaf.ini" -or $_.Name -eq "Aero Clips.ini") -and $_.FullName -match "\\x64\\" })) {
    Remove-Item $f.FullName -Force
}

# 6) Verify there is exactly one app executable, in the right place
if (-not (Test-Path $destino)) { throw "Executable not found at $destino" }
$copias = @(Get-ChildItem $root -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -in $exeNames })
if ($copias.Count -ne 1 -or $copias[0].FullName -ne $destino) {
    throw "Expected 1 executable at $destino, found $($copias.Count): $($copias.FullName -join ', ')"
}

Write-Host "BUILD OK - single executable: $destino"
