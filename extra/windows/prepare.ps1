# Blood 0.0.28 rejects the Linux I2c.System service at the Windows entry
# point. Stage a USB-only workspace without changing the source checkout.
$ErrorActionPreference = 'Stop'
$root = Resolve-Path "$PSScriptRoot/../.."
Push-Location $root
try {
    $stage = 'target/windows'
    New-Item -ItemType Directory -Force "$stage/blood/vendor" | Out-Null

    # libusb enables MSVC /GL on individual source files in Base.props.
    # lld-link needs COFF objects. Override only this port in the build tree.
    $overlay = "$stage/ports"
    New-Item -ItemType Directory -Force "$overlay/libusb" | Out-Null
    Copy-Item -Recurse -Force "$env:VCPKG_INSTALLATION_ROOT/ports/libusb/*" "$overlay/libusb"
    $port = "$overlay/libusb/portfile.cmake"
    $recipe = Get-Content -Raw $port
    $install = 'vcpkg_msbuild_install('
    if (!$recipe.Contains($install)) { throw 'Unexpected libusb MSBuild recipe' }
    $override = @'
vcpkg_replace_string("${SOURCE_PATH}/msvc/Base.props"
    "<WholeProgramOptimization>true</WholeProgramOptimization>"
    "<WholeProgramOptimization>false</WholeProgramOptimization>")
vcpkg_msbuild_install(
'@
    Set-Content -Encoding utf8 $port $recipe.Replace($install, $override)
    vcpkg install "--overlay-ports=$overlay" libusb:x64-windows-static-md hidapi:x64-windows-static-md
    if ($LASTEXITCODE -ne 0) { throw 'Failed to install the Windows USB libraries' }

    Copy-Item workspace.blood,blood-lint.json $stage
    Get-ChildItem blood -File | Where-Object { $_.Name -notlike 'smbus*.blood' } | Copy-Item -Destination "$stage/blood"
    git apply --directory=$stage extra/windows/usb-only.patch
    if ($LASTEXITCODE -ne 0) { throw 'Cannot prepare the USB-only entry point' }
    $deps = "$env:VCPKG_INSTALLATION_ROOT/installed/x64-windows-static-md"
    Copy-Item -Recurse -Force "$deps/include","$deps/lib" "$stage/blood/vendor/"
} finally {
    Pop-Location
}
