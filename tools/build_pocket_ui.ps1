# PocketJS の UI (samples/*/ui、 pocket/ui/*) を .pkb にコンパイルする
#
# 使い方: .\tools\build_pocket_ui.ps1 -PocketJs <pocketjs の checkout> [-Ui samples/pocket_hello/ui] [-Out samples/pocket_hello/hello.pkb]
# 要るもの: bun、PocketJS (文字計測の口を足した fork: https://github.com/wamsoft/pocketjs の krkrz-text-provider)
param(
    [Parameter(Mandatory = $true)][string]$PocketJs,
    [string]$Ui = "samples/pocket_hello/ui",
    [string]$Out = "samples/pocket_hello/hello.pkb"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$uiDir = Resolve-Path (Join-Path $root $Ui)
$pocketJs = Resolve-Path $PocketJs
Push-Location $uiDir
try {
    bun install --silent
    # @pocketjs/framework は PocketJS の checkout をそのまま使う (npm の版は文字計測の口を持たないため)
    $fw = Join-Path $uiDir "node_modules/@pocketjs/framework"
    if (-not (Test-Path $fw)) {
        New-Item -ItemType Directory -Force (Split-Path $fw) | Out-Null
        New-Item -ItemType Junction -Path $fw -Target $pocketJs | Out-Null
    }
    # 縮めて出す (縮めないと、 束ねた JS に checkout のローカルパスがコメントで残り、 それが .pkb に入る)
    $env:POCKETJS_MINIFY = "1"
    bun (Join-Path $pocketJs "tools/pocket.ts") compile --config pocket.host.config.ts
    if ($LASTEXITCODE -ne 0) { throw "pocket compile failed ($LASTEXITCODE)" }
    $built = Get-ChildItem (Join-Path $uiDir "dist") -Filter *.pkb | Select-Object -First 1
    if (-not $built) { throw "no .pkb produced in $uiDir/dist" }
    Copy-Item $built.FullName (Join-Path $root $Out) -Force
    "wrote $Out"
} finally {
    Remove-Item Env:POCKETJS_MINIFY -ErrorAction SilentlyContinue
    Pop-Location
}
