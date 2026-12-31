#requires -Version 5.1
<#
.SYNOPSIS
  Build bcore for aarch64-unknown-linux-musl (static musl, BLOOD_CPU=generic),
  strip it, and verify the ELF is fully static and free of ARMv8.2+ instructions
  (Airoha AN7581 is Cortex-A53 / ARMv8.0-A).

.DESCRIPTION
  Requirements verified with Blood 0.0.28:
    - BLOOD_CPU=generic
    - BLOOD_MUSL_SYSROOT=<repo>/sysroot-arm64
    - aarch64-unknown-linux-musl target with --opt 3 --lto full
    - llvm-strip --strip-all (LLVM bin dir) and readelf (or LLVM readobj fallback)
    - ARMv8.2+ instruction scan via llvm-objdump: forbidden LSE/dot count must be 0;
      optional HWCAP-gated crypto mnemonics are reported separately (CRYPTO_OPT)

  Default output:
    dist/bcore-aarch64-linux-musl           (unstripped)
    dist/bcore-aarch64-linux-musl.stripped  (stripped, deploy this)
#>
param(
    [switch]$SkipTests,
    [switch]$KeepRawOnly,
    [switch]$StrictCrypto,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $root

$sysroot = Join-Path $root "sysroot-arm64"
if (-not (Test-Path (Join-Path $sysroot "usr\include\stdlib.h"))) {
    throw "musl sysroot missing: $sysroot (expected usr\include\stdlib.h)"
}

function Find-Tool {
    param([string]$Name, [string[]]$Extra = @())
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($d in $Extra) {
        $p = Join-Path $d "$Name.exe"
        if (Test-Path $p) { return $p }
        $p = Join-Path $d $Name
        if (Test-Path $p) { return $p }
    }
    return $null
}

$llvmDirs = @()
if ($env:LLVM_BIN) { $llvmDirs += $env:LLVM_BIN }
$llvmDirs += "C:\Program Files\LLVM\bin"
$llvmDirs += "C:\Program Files\LLVM\bin64"

$strip = Find-Tool "llvm-strip" $llvmDirs
$objdump = Find-Tool "llvm-objdump" $llvmDirs
$readelf = Find-Tool "readelf" $llvmDirs
$blood = Find-Tool "blood" @("$env:LOCALAPPDATA\Programs\Blood\bin")
if (-not $strip) { throw "llvm-strip not found (set LLVM_BIN or add LLVM bin to PATH)" }
if (-not $objdump) { throw "llvm-objdump not found (set LLVM_BIN or add LLVM bin to PATH)" }
if (-not $readelf) { throw "readelf not found (install binutils/WinLibs or add to PATH)" }
if (-not $blood) { throw "blood not found on PATH" }

$env:BLOOD_CPU = "generic"
$env:BLOOD_MUSL_SYSROOT = $sysroot
Remove-Item Env:BLOOD_CC -ErrorAction SilentlyContinue

$dist = if ($OutDir) { $OutDir } else { Join-Path $root "dist" }
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$raw = Join-Path $dist "bcore-aarch64-linux-musl"
$stripped = Join-Path $dist "bcore-aarch64-linux-musl.stripped"

Write-Host "[build-arm64] BLOOD_CPU=$env:BLOOD_CPU BLOOD_MUSL_SYSROOT=$env:BLOOD_MUSL_SYSROOT"

if (-not $SkipTests) {
    Write-Host "[build-arm64] blood check --all-errors"
    & $blood check --all-errors
    if ($LASTEXITCODE -ne 0) { throw "blood check failed ($LASTEXITCODE)" }
    Write-Host "[build-arm64] blood test"
    & $blood test
    if ($LASTEXITCODE -ne 0) { throw "blood test failed ($LASTEXITCODE)" }
}

Write-Host "[build-arm64] blood build main.blood --target aarch64-unknown-linux-musl --opt 3 --lto full"
& $blood build main.blood --target aarch64-unknown-linux-musl -o $raw --opt 3 --lto full
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $raw)) { throw "blood build failed ($LASTEXITCODE)" }

if ($KeepRawOnly) {
    Copy-Item -Force $raw $stripped
} else {
    Copy-Item -Force $raw $stripped
}
& $strip --strip-all $stripped
if ($LASTEXITCODE -ne 0) { throw "llvm-strip failed ($LASTEXITCODE)" }

# --- Static linkage verification -------------------------------------------------
Push-Location $dist
try {
    $phdr = (& $readelf -l "bcore-aarch64-linux-musl.stripped" 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "readelf -l failed" }
    if ($phdr -match "INTERP") { throw "FAIL: PT_INTERP present (not static)" }
    if (-not ($phdr -match "LOAD")) { throw "FAIL: no LOAD segments found" }

    $dyn = (& $readelf -d "bcore-aarch64-linux-musl.stripped" 2>&1) -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "readelf -d failed" }
} finally {
    Pop-Location
}
if ($dyn -match "NEEDED") { throw "FAIL: DT_NEEDED present (dynamic dependency)" }
$no_dyn = ($dyn -match "There is no dynamic section") -or ($dyn -match "This file has no dynamic section")

# --- ARMv8.2+ / LSE / FP16 instruction scan --------------------------------------
$forbidden = '^(sdot|udot|bfdot|fmlal|ldadd|stadd|ldclr|stclr|ldset|stset|ldeor|steor|swp|cas|ldapr|sqrdmlah|smmla|ummla|bfmmla|casp|ldxp|stxp)'
$disasm = & $objdump -d --no-show-raw-insn $stripped 2>&1
if ($LASTEXITCODE -ne 0) { throw "llvm-objdump failed" }
$cryptoOpt = '^(aese|aesd|aesmc|aesimc|pmull|pmull2|sha1[a-z0-9]*|sha256[a-z0-9]*|sha512[a-z0-9]*)$'
$bad = 0
$samples = @()
$cryptoCount = 0
$cryptoSamples = @()
foreach ($line in $disasm) {
    if ($line -match '^\s*[0-9a-f]+:\s+([a-z][a-z0-9.]*)\s*(.*)$') {
        $mn = $Matches[1]
        if ($mn -match $forbidden) {
            $bad++
            if ($samples.Count -lt 8) { $samples += $line.Trim() }
        }
        if ($mn -match $cryptoOpt) {
            $cryptoCount++
            if ($cryptoSamples.Count -lt 8) { $cryptoSamples += $line.Trim() }
        }
    }
}
if ($bad -ne 0) {
    Write-Host ($samples -join "`n")
    throw "FAIL: ARMv8.2+ / LSE instruction count = $bad, expected 0"
}
if ($StrictCrypto -and $cryptoCount -ne 0) {
    Write-Host ($cryptoSamples -join "`n")
    throw "FAIL: optional crypto instruction count = $cryptoCount (StrictCrypto)"
}

# --- Report ----------------------------------------------------------------------
function Get-Sha256([string]$Path) {
    (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash.ToLowerInvariant()
}
$rawInfo = Get-Item -LiteralPath $raw
$strInfo = Get-Item -LiteralPath $stripped
Write-Host ""
Write-Host "[build-arm64] PASS"
Write-Host ("  raw      : {0}  size={1}  sha256={2}" -f $raw, $rawInfo.Length, (Get-Sha256 $raw))
Write-Host ("  stripped : {0}  size={1}  sha256={2}" -f $stripped, $strInfo.Length, (Get-Sha256 $stripped))
Write-Host ("  static   : PT_INTERP=absent  DT_NEEDED=absent  no_dynamic_section={0}" -f $no_dyn)
Write-Host ("  ARMv8.2+ : no forbidden LSE/dot ARMv8.2+ instructions (count=0); optional crypto mnemonics reported separately")
Write-Host ("  CRYPTO_OPT: aese/aesd/aesmc/aesimc/pmull/pmull2/sha1*/sha256*/sha512* count={0} (HWCAP-gated __blood_* paths; verify A53 runtime)" -f $cryptoCount)
