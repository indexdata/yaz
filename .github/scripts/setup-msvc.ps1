# Load the installed Visual Studio environment and persist it for later steps.
param(
    [Parameter(Mandatory)]
    [ValidateSet('x86', 'x64')]
    [string] $Architecture,

    [Parameter(Mandatory)]
    [ValidateSet(17, 18)]
    [int] $VisualStudioMajor
)

$ErrorActionPreference = 'Stop'
if (!$env:GITHUB_ENV) {
    throw 'This script requires a GitHub Actions environment file'
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$range = "[$VisualStudioMajor.0,$($VisualStudioMajor + 1).0)"
$installation = & $vswhere -latest -products '*' -version $range `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or !$installation) {
    throw "Visual Studio $VisualStudioMajor with the C++ tools was not found"
}

$before = @{}
Get-ChildItem Env: | ForEach-Object { $before[$_.Name] = $_.Value }
$launch = Join-Path $installation 'Common7/Tools/Launch-VsDevShell.ps1'
$target = if ($Architecture -eq 'x64') { 'amd64' } else { 'x86' }
& $launch -Arch $target -HostArch amd64 -SkipAutomaticLocation

if (!$env:VisualStudioVersion -or
    $env:VisualStudioVersion.Split('.')[0] -ne "$VisualStudioMajor" -or
    $env:VSCMD_ARG_TGT_ARCH -ne $Architecture) {
    throw 'Developer PowerShell did not select the requested Visual Studio and architecture'
}
Get-Command cl.exe, link.exe, nmake.exe -ErrorAction Stop | Select-Object Name, Source

# Include PATH, INCLUDE, LIB, LIBPATH and the redistributable location used by
# NSIS. Export only changes, preserving values containing '=' or newlines.
Get-ChildItem Env: | ForEach-Object {
    if (!$before.ContainsKey($_.Name) -or $before[$_.Name] -cne $_.Value) {
        $delimiter = "MSVC_$([guid]::NewGuid().ToString('N'))"
        @("$($_.Name)<<$delimiter", $_.Value, $delimiter) |
            Add-Content -LiteralPath $env:GITHUB_ENV -Encoding utf8
    }
}
