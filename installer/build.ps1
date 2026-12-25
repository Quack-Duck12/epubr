# Build the Windows MSI and optional portable ZIP (the program, its modules folder, themes and fonts).
# Requires MinGW/GNU Make and WiX on PATH.
# Usage: .\installer\build.ps1 [-Version 1.2.3] [-SkipCompile] [-NoPortableZip]
[CmdletBinding()]
param(
    [string]$Version = '',   # default: the version in include\epubr\version.h
    [switch]$SkipCompile,
    [switch]$NoPortableZip
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$VersionHeader = Join-Path $ProjectRoot 'include\epubr\version.h'
# One source of truth for the version: include\epubr\version.h. -Version overrides it for one build.
if (-not $Version) {
    $hv = [regex]::Match((Get-Content $VersionHeader -Raw), '#define EPUBR_VERSION "([^"]+)"')
    if (-not $hv.Success) { throw "Could not read EPUBR_VERSION from $VersionHeader." }
    $Version = $hv.Groups[1].Value
}
$DistRoot = Join-Path $ProjectRoot 'dist'
$StageDir = Join-Path $DistRoot 'epubr'
$ExePath = Join-Path $ProjectRoot 'epubr.exe'
$ModulesDir = Join-Path $ProjectRoot 'modules'
$WxsPath = Join-Path $PSScriptRoot 'Package.wxs'
$MsiPath = Join-Path $DistRoot "epubr-$Version-windows-x64.msi"

function Require-Command([string]$Name, [string]$Hint) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) {
        throw "$Name was not found. $Hint"
    }
}

Require-Command 'wix' 'Install the WiX Toolset CLI and ensure wix.exe is on PATH.'

# Install the standard MSI wizard extension if it is not already cached.
# WiX 7 uses the extension version matching the installed WiX CLI.
& wix extension add -g WixToolset.UI.wixext
if ($LASTEXITCODE -ne 0) {
    throw 'Could not install WixToolset.UI.wixext. Run: wix extension add -g WixToolset.UI.wixext'
}

# The application version is compiled into the program and every module (include\epubr\version.h); the release version
# is written there for the build and the original is put back afterwards.
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    throw "Invalid MSI version '$Version'. Use a three-part numeric version such as 1.0.0 or 1.2.3."
}
$VersionHeaderOriginal = Get-Content $VersionHeader -Raw
$VersionHeaderText = [regex]::Replace($VersionHeaderOriginal, '#define EPUBR_VERSION "[^"]*"', "#define EPUBR_VERSION `"$Version`"")
if (-not $SkipCompile -and $VersionHeaderText -ne $VersionHeaderOriginal) {
    [System.IO.File]::WriteAllText($VersionHeader, $VersionHeaderText)
}

$make = Get-Command 'mingw32-make' -ErrorAction SilentlyContinue
if (-not $make) { $make = Get-Command 'make' -ErrorAction SilentlyContinue }
if (-not $make) { throw 'GNU Make was not found. Install MinGW/MSYS2 make and ensure it is on PATH.' }

if (-not $SkipCompile) {
    Push-Location $ProjectRoot
    try {
        & $make.Source 'MODE=release' 'build'
        if ($LASTEXITCODE -ne 0) { throw "Compilation failed with exit code $LASTEXITCODE." }
    }
    finally {
        Pop-Location
        if ($VersionHeaderText -ne $VersionHeaderOriginal) { [System.IO.File]::WriteAllText($VersionHeader, $VersionHeaderOriginal) }
    }
}

if (-not (Test-Path $ExePath -PathType Leaf)) {
    throw "Expected executable not found: $ExePath"
}

# The modules of a normal build, asked of the makefile (it finds every folder in modules_src), so a new module is packaged
# without editing this script. The program loads them from the modules folder next to epubr.exe; a release without one
# cannot start, so a missing library stops the build.
Push-Location $ProjectRoot
try { $RequiredModules = @((& $make.Source '-s' 'print-modules') -split '\s+' | Where-Object { $_ }) }
finally { Pop-Location }
if ($RequiredModules.Count -eq 0) { throw 'The makefile reported no modules (make print-modules).' }

$BuiltManifest = Join-Path $ProjectRoot 'epubr.manifest'
if (-not (Test-Path $BuiltManifest -PathType Leaf) -or (Get-Content $BuiltManifest -TotalCount 1) -ne "epubr-modules 1 $Version") {
    throw "epubr.manifest is missing or was built as another version than $Version. Rebuild without -SkipCompile."
}
Push-Location $ProjectRoot
try { $CoreModules = @((& $make.Source '-s' 'print-core') -split '\s+' | Where-Object { $_ }) }
finally { Pop-Location }
if ($CoreModules.Count -eq 0) { throw 'The makefile reported no core libraries (make print-core).' }
$OptionalModules = @($RequiredModules | Where-Object { $CoreModules -notcontains $_ })
if (Test-Path $StageDir) { Remove-Item $StageDir -Recurse -Force }
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null
Copy-Item $ExePath (Join-Path $StageDir 'epubr.exe')

# Core libraries go next to epubr.exe, optional modules into modules\.
$StageModules = Join-Path $StageDir 'modules'
New-Item -ItemType Directory -Path $StageModules -Force | Out-Null
foreach ($m in $CoreModules) {
    $dll = Join-Path $ProjectRoot "epubr_$m.dll"
    if (-not (Test-Path $dll -PathType Leaf)) { throw "Library not found: $dll. Run make or omit -SkipCompile." }
    Copy-Item $dll $StageDir
}
foreach ($m in $OptionalModules) {
    $dll = Join-Path $ModulesDir "epubr_$m.dll"
    if (-not (Test-Path $dll -PathType Leaf)) { throw "Module not found: $dll. Run make or omit -SkipCompile." }
    Copy-Item $dll $StageModules
}
# The installation records: the program loads a library without asking only if its checksum is listed here.
function Write-Manifest([string]$Dir, [string[]]$Names) {
    $lines = @("epubr-modules 1 $Version") + @($Names | ForEach-Object {
        "$((Get-FileHash (Join-Path $Dir "epubr_$_.dll") -Algorithm SHA256).Hash.ToLowerInvariant()) epubr_$_.dll"
    })
    [System.IO.File]::WriteAllText((Join-Path $Dir 'epubr.manifest'), (($lines -join "`n") + "`n"))
}
Write-Manifest $StageDir $CoreModules
Write-Manifest $StageModules $OptionalModules
# The MSI component groups are generated from the staged files: one component per library.
$CoreComponents = ($CoreModules | ForEach-Object {
    "      <Component Id=`"Core_$_`" Guid=`"*`"><File Source=`"dist\epubr\epubr_$_.dll`" KeyPath=`"yes`" /></Component>"
}) -join "`n"
$ModuleComponents = ($OptionalModules | ForEach-Object {
    "      <Component Id=`"Module_$_`" Guid=`"*`"><File Source=`"dist\epubr\modules\epubr_$_.dll`" KeyPath=`"yes`" /></Component>"
}) -join "`n"
$ModulesWxsText = @"
<?xml version="1.0" encoding="UTF-8"?>
<Wix xmlns="http://wixtoolset.org/schemas/v4/wxs">
  <Fragment>
    <ComponentGroup Id="CoreFiles" Directory="INSTALLFOLDER">
$CoreComponents
      <Component Id="CoreManifest" Guid="*"><File Id="CoreManifestFile" Source="dist\epubr\epubr.manifest" KeyPath="yes" /></Component>
    </ComponentGroup>
    <ComponentGroup Id="Modules" Directory="MODULESFOLDER">
$ModuleComponents
      <Component Id="ModuleManifest" Guid="*"><File Id="ModuleManifestFile" Source="dist\epubr\modules\epubr.manifest" KeyPath="yes" /></Component>
    </ComponentGroup>
  </Fragment>
</Wix>
"@
Copy-Item (Join-Path $ProjectRoot 'LICENSE') $StageDir
Copy-Item (Join-Path $ProjectRoot 'LICENSE-miniz') $StageDir
Copy-Item (Join-Path $ProjectRoot 'LICENSE-tinycthread') $StageDir
Copy-Item (Join-Path $ProjectRoot 'LICENSE-lexbor') $StageDir
Copy-Item (Join-Path $ProjectRoot 'NOTICE-lexbor') $StageDir

# Bundled themes (read by the program from a themes folder next to epubr.exe).
$ThemesDir = Join-Path $ProjectRoot 'assets\themes'
if (Test-Path $ThemesDir -PathType Container) {
    Copy-Item $ThemesDir (Join-Path $StageDir 'themes') -Recurse
}

# Bundled fonts (read by the program from a fonts folder next to epubr.exe; assets\fonts holds Comic Relief and a README).
# Package.wxs lists these files one by one: add a Component there for every font file you add to assets\fonts.
$FontsDir = Join-Path $ProjectRoot 'assets\fonts'
if (Test-Path $FontsDir -PathType Container) {
    Copy-Item $FontsDir (Join-Path $StageDir 'fonts') -Recurse
}

# Set only the ProductVersion define without accidentally changing InstallerVersion.
# Work on a temporary copy so the checked-in Package.wxs remains unchanged.
if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    throw "Invalid MSI version '$Version'. Use a three-part numeric version such as 1.0.0 or 1.2.3."
}
$WxsText = Get-Content $WxsPath -Raw
$PackageVersionPattern = '(<\?define ProductVersion=")[^"]+(")'
$VersionMatch = [regex]::Match(
    $WxsText,
    $PackageVersionPattern,
    [System.Text.RegularExpressions.RegexOptions]::Singleline
)
if (-not $VersionMatch.Success) {
    throw 'Could not locate the ProductVersion define in Package.wxs.'
}
$WxsText = [regex]::Replace(
    $WxsText,
    $PackageVersionPattern,
    [System.Text.RegularExpressions.MatchEvaluator]{ param($m) $m.Groups[1].Value + $Version + $m.Groups[2].Value },
    [System.Text.RegularExpressions.RegexOptions]::Singleline
)
$TempWxs = Join-Path $PSScriptRoot '.Package.generated.wxs'
Set-Content -Path $TempWxs -Value $WxsText -Encoding utf8
$TempModulesWxs = Join-Path $PSScriptRoot '.Modules.generated.wxs'
Set-Content -Path $TempModulesWxs -Value $ModulesWxsText -Encoding utf8
try {
    # WiX resolves Source/SourceFile paths relative to its working directory.
    # Run it from the project root so Package.wxs can reference:
    #   assets\epubr.ico, epubr.exe, and dist\epubr\LICENSE files.
    Push-Location $ProjectRoot
    try {
        $WixArgs = @('build', $TempWxs, $TempModulesWxs, '-ext', 'WixToolset.UI.wixext', '-o', $MsiPath)
        & wix @WixArgs
        $WixExitCode = $LASTEXITCODE
    }
    finally {
        Pop-Location
    }
    if ($WixExitCode -ne 0) { throw "WiX build failed with exit code $WixExitCode." }
}
finally {
    if (Test-Path $TempWxs) { Remove-Item $TempWxs -Force }
    if (Test-Path $TempModulesWxs) { Remove-Item $TempModulesWxs -Force }
}

if (-not $NoPortableZip) {
    $ZipPath = Join-Path $DistRoot "epubr-$Version-portable-windows-x64.zip"
    if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
    Compress-Archive -Path (Join-Path $StageDir '*') -DestinationPath $ZipPath -CompressionLevel Optimal
    Write-Host "Portable ZIP: $ZipPath" -ForegroundColor Green
}

# Remove temporary staging directory.
if (Test-Path $StageDir) {
    Remove-Item $StageDir -Recurse -Force
}

Write-Host "MSI installer: $MsiPath" -ForegroundColor Green
Write-Host 'The .epub handler is registered as an available Open With option; existing defaults are not overwritten.' -ForegroundColor Cyan
