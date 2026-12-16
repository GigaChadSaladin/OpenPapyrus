# NOTICE: This is a template for the local paths needed to build, on Windows and on Linux
# Copy this file, rename it to `local-env.cmake` and fill in the paths. Use forward slashes on Windows too
# *Do not check the local-env.cmake file into git*

# ---- All systems ----

# CLIB-NG path (eg ~/SKSEMods/CommonLibSSE-NG/ or C:/SKSEMods/CommonLibSSE-NG)
set(CLIB_PATH "/path/to/CommonLibSSE-NG/" CACHE PATH "")

# VCPKG ROOT (eg ~/.local/share/vcpkg or C:/vcpkg)
set(ENV{VCPKG_ROOT} "/path/to/vcpkg/")

# ---- Linux only, leave as-is on Windows ----

# Check `linux-cross-compile` folder for more information

# LLVM MINGW used for directxtk linux custom port (eg /opt/llvm-mingw/bin)
set(LLVM_MINGW_BIN "/path/to/llvm-mingw/bin" CACHE PATH "")

# XWIN SYSROOT holding the necessary Windows SDK/CRT data for cross-compiling (eg ~/.xwin-out/)
# This will be set when using xwin from CLIB-NG guide, should contain `sdk` and `crt` within
set(XWIN_SYSROOT "/path/to/xwin-out/" CACHE PATH "")
