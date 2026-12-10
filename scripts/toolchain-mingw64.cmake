# SPDX-License-Identifier: MIT
# delta-hawk / scripts/toolchain-mingw64.cmake
# CMake 交叉编译工具链文件：Linux/macOS -> Windows x64
#
# 用法：
#   cmake -B build-mingw -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-mingw64.cmake \
#         -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-mingw --parallel
#
# 依赖：
#   macOS        brew install mingw-w64
#   Debian/Ubuntu sudo apt install g++-mingw-w64-x86-64
#   Fedora       sudo dnf install mingw64-gcc-c++

set(CMAKE_SYSTEM_NAME      Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

# 允许用环境变量覆盖前缀（比如 i686-w64-mingw32 编 32 位）
if(DEFINED ENV{MINGW_PREFIX})
    set(_mingw_prefix $ENV{MINGW_PREFIX})
else()
    set(_mingw_prefix x86_64-w64-mingw32)
endif()

set(CMAKE_C_COMPILER   ${_mingw_prefix}-gcc)
set(CMAKE_CXX_COMPILER ${_mingw_prefix}-g++)
set(CMAKE_RC_COMPILER  ${_mingw_prefix}-windres)
set(CMAKE_AR           ${_mingw_prefix}-ar)
set(CMAKE_RANLIB       ${_mingw_prefix}-ranlib)

# 静态链接运行库：避免产物依赖 libgcc_s_seh-1.dll / libstdc++-6.dll /
# libwinpthread-1.dll —— 这三个 DLL 在干净的 Windows 上都没有，
# 缺了就是双击闪退（Windows 只会弹一个 0xc000007b 或干脆什么都不弹）
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-static -static-libgcc -static-libstdc++ -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic")

# 不在宿主机找库/头文件，只在目标 sysroot 找
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# 跳过宿主机上无意义的探测（DX11/OpenGL 头只在目标侧有意义）
set(CMAKE_CROSSCOMPILING_EMULATOR "" CACHE STRING "" FORCE)
