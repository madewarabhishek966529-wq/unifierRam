param(
    [string]$BuildDir = "build",
    [string]$InstallPrefix = "out\install",
    [string]$PackageDir = "out\packages",
    [ValidateSet("Ninja", "VisualStudio")]
    [string]$Generator = "Ninja"
)

$ErrorActionPreference = "Stop"

if ($Generator -eq "Ninja") {
    cmake -S . -B $BuildDir -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build $BuildDir
    ctest --test-dir $BuildDir --output-on-failure --verbose
    cmake --install $BuildDir --prefix $InstallPrefix
    cpack --config "$BuildDir\CPackConfig.cmake" -B $PackageDir
} else {
    cmake -S . -B $BuildDir -G "Visual Studio 17 2022" -A x64
    cmake --build $BuildDir --config Release
    ctest --test-dir $BuildDir -C Release --output-on-failure --verbose
    cmake --install $BuildDir --config Release --prefix $InstallPrefix
    cpack --config "$BuildDir\CPackConfig.cmake" -C Release -B $PackageDir
}
