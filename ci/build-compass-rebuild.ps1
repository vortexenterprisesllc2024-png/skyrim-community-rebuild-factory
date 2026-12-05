# Infinity UI / Compass Navigation Overhaul (alexsylex, MIT) rebuilt for Skyrim AE 1.7.104 / Address Library format 5.
# Source: sources/compass-rebuild/<Name>/ (upstream snapshot, see UPSTREAM.txt). Each mod builds against the exact
# CommonLib commit and vcpkg baseline its author used; cmake/ports/commonlibsse-ng/claude-backport.cmake adds the
# format-5 loader, the SKSE AddressLibraryV5 flag and (CNO) the 1.7.99 PlayerCharacter shift.
param(
    [Parameter(Mandatory)][string]$Name,
    [string]$ExtraDefs = '',
    [string]$OutRoot = "$env:GITHUB_WORKSPACE\releases\compass-rebuild"
)
. "$PSScriptRoot\common.ps1"

$proj = "$env:GITHUB_WORKSPACE\sources\compass-rebuild\$Name"
$OutDir = "$OutRoot\$Name"
$work = "$env:RUNNER_TEMP\src\$Name"
if (-not (Test-Path "$proj\source\main.cpp")) { throw "plugin source missing: $proj\source\main.cpp" }
$vcpkgHead = Initialize-Vcpkg -Ref 'master'

Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path $work | Out-Null
Copy-Item -Recurse -Force "$proj\*" $work
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Push-Location $work
$flags = "/permissive- /Zc:preprocessor /EHsc -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE $ExtraDefs"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
    "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake" `
    -DVCPKG_TARGET_TRIPLET=x64-windows-static-md `
    "-DVCPKG_OVERLAY_PORTS=$work\cmake\ports" `
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL `
    "-DCMAKE_CXX_FLAGS=$flags" 2>&1 | Tee-Object -FilePath "$env:RUNNER_TEMP\configure-$Name.log" | Select-Object -Last 60
if ($LASTEXITCODE -ne 0) {
    Copy-Item "$env:RUNNER_TEMP\configure-$Name.log" "$OutDir\configure-FAILED.log"
    Get-ChildItem "$env:VCPKG_ROOT\buildtrees\commonlibsse-ng" -Filter *.log -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 3 | ForEach-Object { Write-Host "==== $($_.Name)"; Get-Content $_.FullName -Tail 80; Copy-Item $_.FullName "$OutDir\vcpkg-$($_.Name)" }
    Pop-Location; throw "configure failed for $Name"
}
cmake --build build --config RelWithDebInfo 2>&1 | Tee-Object -FilePath "$env:RUNNER_TEMP\build-$Name.log" | Select-String -Pattern 'error|Build succeeded|FAILED' | Select-Object -First 300
if ($LASTEXITCODE -ne 0) { Copy-Item "$env:RUNNER_TEMP\build-$Name.log" "$OutDir\build-FAILED.log"; Pop-Location; throw "build failed for $Name" }

$dll = Get-ChildItem -Recurse -Filter "$Name.dll" build | Select-Object -First 1
if (-not $dll) { Pop-Location; throw "$Name.dll not produced" }
Write-Host "built $($dll.FullName) ($($dll.Length) bytes)"
@'
import sys, pefile, struct
pe = pefile.PE(sys.argv[1])
assert pe.FILE_HEADER.Machine == 0x8664, 'not x64'
ex = {e.name.decode(): e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
assert {'SKSEPlugin_Load', 'SKSEPlugin_Version'} <= set(ex), ex
d = pe.get_data(ex['SKSEPlugin_Version'], 0x350)
ex_flags, flags = struct.unpack_from('<II', d, 0x304)
print('exports OK; versionIndependenceEx=0x%X versionIndependence=0x%X name=%s' % (ex_flags, flags, d[8:8+64].split(b'\0')[0].decode()))
assert ex_flags & 2, 'AddressLibraryV5 flag missing'
assert flags & 1, 'AddressLibrary flag missing'
'@ | Out-File -Encoding ascii "$work\verify.py"
Invoke-Checked python '-m' pip install --quiet pefile
Invoke-Checked python "$work\verify.py" $dll.FullName

Remove-Item "$OutDir\*FAILED.log" -ErrorAction SilentlyContinue
Copy-Item -Force $dll.FullName $OutDir
Copy-Item -Force "$proj\LICENSE" "$OutDir\LICENSE-upstream-MIT.txt"
(Get-FileHash $dll.FullName -Algorithm SHA256).Hash | Out-File -Encoding ascii "$OutDir\$Name.dll.sha256"
Pop-Location
Get-ChildItem $OutDir | Format-Table Name, Length
