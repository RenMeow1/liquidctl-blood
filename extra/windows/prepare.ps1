# Blood 0.0.28 rejects the Linux I2c.System service at the Windows entry
# point. Stage a USB-only workspace without changing the source checkout.
$ErrorActionPreference = 'Stop'
$root = Resolve-Path "$PSScriptRoot/../.."
Push-Location $root
try {
    $stage = 'target/windows'
    New-Item -ItemType Directory -Force "$stage/blood/vendor" | Out-Null
    Copy-Item workspace.blood,blood-lint.json $stage
    Get-ChildItem blood -File | Where-Object { $_.Name -notlike 'smbus*.blood' } | Copy-Item -Destination "$stage/blood"
    git apply --directory=$stage extra/windows/usb-only.patch
    if ($LASTEXITCODE -ne 0) { throw 'Cannot prepare the USB-only entry point' }
    $deps = "$env:VCPKG_INSTALLATION_ROOT/installed/x64-windows-static-md"
    Copy-Item -Recurse -Force "$deps/include","$deps/lib" "$stage/blood/vendor/"
} finally {
    Pop-Location
}
