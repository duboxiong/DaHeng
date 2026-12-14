# 查找大恒 Galaxy 相机 SDK（GxIAPI 动态库）
#
# 输出变量：
#   DahengGalaxy_FOUND
#   DahengGalaxy_INCLUDE_DIR   GxIAPI.h 所在目录
#   DahengGalaxy_LIBRARY       链接用的库（Windows 是 GxIAPI.lib，Linux 是 libgxiapi.so）
#   DahengGalaxy_DLL           Windows 下的 GxIAPI.dll（找不到为空）
#
# 输出目标：
#   DahengGalaxy::GxIAPI
#
# 指定 SDK 位置的方式（按优先级）：
#   1) cmake -DDahengGalaxy_ROOT="D:/Galaxy_SDK"
#   2) 环境变量 GALAXY_SDK_ROOT / GALAXY_ROOT
#   3) 下面的默认安装路径

set(_dh_roots "")

if(DahengGalaxy_ROOT)
    list(APPEND _dh_roots "${DahengGalaxy_ROOT}")
endif()
if(DEFINED ENV{GALAXY_SDK_ROOT})
    list(APPEND _dh_roots "$ENV{GALAXY_SDK_ROOT}")
endif()
if(DEFINED ENV{GALAXY_ROOT})
    list(APPEND _dh_roots "$ENV{GALAXY_ROOT}")
endif()

# 驱动安装后的默认位置（新版安装器是 GalaxySDK，旧版是 Galaxy SDKS/Galaxy_camera_sdk）
list(APPEND _dh_roots
    "C:/Program Files/Daheng Imaging/GalaxySDK"
    "C:/Program Files/Daheng Imaging/Galaxy SDKS/Galaxy_camera_sdk"
    "C:/Program Files/Daheng Imaging/Galaxy_camera_sdk"
    "C:/Program Files (x86)/Daheng Imaging/GalaxySDK"
    "C:/Program Files (x86)/Daheng Imaging/Galaxy SDKS/Galaxy_camera_sdk"
    "D:/Program Files/Daheng Imaging/GalaxySDK"
    "D:/Program Files/Daheng Imaging/Galaxy SDKS/Galaxy_camera_sdk"
    "/opt/Galaxy_SDK"
    "/opt/Galaxy_camera_sdk"
    "/usr/local/Galaxy_SDK"
    "/usr/local/Galaxy_camera_sdk")

find_path(DahengGalaxy_INCLUDE_DIR
    NAMES GxIAPI.h
    HINTS ${_dh_roots}
    PATH_SUFFIXES inc include Include api
                  "Development/VC SDK/inc" "Development/C++ SDK/inc"
                  Galaxy_camera_sdk/inc Galaxy_camera_sdk/include Galaxy_camera_sdk)

# MinGW 工具链下 CMake 默认只找 libXXX.a / XXX.dll.a，而大恒 Windows 版只提供
# MSVC 格式的 GxIAPI.lib，这里临时把 .lib 也加进搜索后缀（之后恢复原值）
set(_dh_saved_lib_suffixes "${CMAKE_FIND_LIBRARY_SUFFIXES}")
if(WIN32 AND NOT MSVC)
    set(CMAKE_FIND_LIBRARY_SUFFIXES ".lib" ".dll.a" ".a" ${CMAKE_FIND_LIBRARY_SUFFIXES})
endif()

find_library(DahengGalaxy_LIBRARY
    NAMES GxIAPI gxiapi
    HINTS ${_dh_roots}
    PATH_SUFFIXES lib lib/x64 lib/x64/Release lib64 x64 bin/x64
                  "Development/VC SDK/lib/x64" "Development/VC SDK/lib"
                  Galaxy_camera_sdk/lib Galaxy_camera_sdk/lib/x64)

set(CMAKE_FIND_LIBRARY_SUFFIXES "${_dh_saved_lib_suffixes}")
unset(_dh_saved_lib_suffixes)

if(WIN32)
    set(_dh_dll_hints "")
    if(DahengGalaxy_LIBRARY)
        get_filename_component(_dh_lib_dir "${DahengGalaxy_LIBRARY}" DIRECTORY)
        list(APPEND _dh_dll_hints "${_dh_lib_dir}" "${_dh_lib_dir}/../runtime/x64" "${_dh_lib_dir}/../bin/x64")
    endif()
    find_file(DahengGalaxy_DLL
        NAMES GxIAPI.dll
        HINTS ${_dh_dll_hints} ${_dh_roots}
        PATH_SUFFIXES runtime/x64 bin/x64 bin lib/x64
                      "APIDll/Win64" APIDll
                      Galaxy_camera_sdk/runtime/x64)

    # GenICam 运行库：GxIAPI.dll 运行时依赖 GCBase / GenApi 等（V2.6 在 <root>/GenICam/bin/Win64_x64）。
    # 找到后由 CMakeLists 一起拷到 exe 旁边，这样 build 目录脱离 PATH 也能直接运行。
    set(_dh_genicam_hints "")
    foreach(_root ${_dh_roots})
        list(APPEND _dh_genicam_hints "${_root}/GenICam/bin/Win64_x64")
    endforeach()
    if(DahengGalaxy_INCLUDE_DIR)
        # 从 inc 目录往上推：<root>/Development/VC SDK/inc 或 <root>/inc
        get_filename_component(_dh_inc "${DahengGalaxy_INCLUDE_DIR}" ABSOLUTE)
        get_filename_component(_dh_up1 "${_dh_inc}" DIRECTORY)
        get_filename_component(_dh_up2 "${_dh_up1}" DIRECTORY)
        get_filename_component(_dh_up3 "${_dh_up2}" DIRECTORY)
        list(APPEND _dh_genicam_hints
            "${_dh_up3}/GenICam/bin/Win64_x64"
            "${_dh_up1}/GenICam/bin/Win64_x64")
    endif()
    foreach(_dh_candidate ${_dh_genicam_hints})
        file(GLOB _dh_genicam_dlls "${_dh_candidate}/*.dll")
        if(_dh_genicam_dlls)
            set(DahengGalaxy_GENICAM_BIN "${_dh_candidate}")
            break()
        endif()
    endforeach()
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(DahengGalaxy
    REQUIRED_VARS DahengGalaxy_LIBRARY DahengGalaxy_INCLUDE_DIR)

if(DahengGalaxy_FOUND)
    set(DahengGalaxy_LIBRARIES "${DahengGalaxy_LIBRARY}")

    if(NOT TARGET DahengGalaxy::GxIAPI)
        # 用 SHARED IMPORTED：链接时用 .lib（IMPORTED_IMPLIB），运行时用 .dll（IMPORTED_LOCATION）。
        # 注意不能用 UNKNOWN IMPORTED + 只给 IMPORTED_IMPLIB —— 那样 CMake 会直接去链 DLL，
        # MinGW 的 ld 链 DLL 会生成运行时 pseudo-reloc，进程启动就崩
        # （Mingw-w64 runtime failure: 32 bit pseudo relocation ... out of range）。
        if(WIN32 AND DahengGalaxy_DLL)
            add_library(DahengGalaxy::GxIAPI SHARED IMPORTED)
            set_target_properties(DahengGalaxy::GxIAPI PROPERTIES
                IMPORTED_IMPLIB "${DahengGalaxy_LIBRARY}"
                IMPORTED_LOCATION "${DahengGalaxy_DLL}")
        else()
            add_library(DahengGalaxy::GxIAPI UNKNOWN IMPORTED)
            set_target_properties(DahengGalaxy::GxIAPI PROPERTIES
                IMPORTED_LOCATION "${DahengGalaxy_LIBRARY}")
        endif()
        set_target_properties(DahengGalaxy::GxIAPI PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${DahengGalaxy_INCLUDE_DIR}")
        # 标成 SYSTEM：SDK 自己的头文件里有些 GCC 会告警的写法，不该算到我们的代码头上
        set_property(TARGET DahengGalaxy::GxIAPI APPEND PROPERTY
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${DahengGalaxy_INCLUDE_DIR}")
    endif()

    message(STATUS "大恒 Galaxy SDK: ${DahengGalaxy_INCLUDE_DIR}")
    message(STATUS "  库文件: ${DahengGalaxy_LIBRARY}")
    if(WIN32 AND DahengGalaxy_DLL)
        message(STATUS "  DLL  : ${DahengGalaxy_DLL}")
    endif()
else()
    message(FATAL_ERROR
        "找不到大恒 Galaxy SDK（GxIAPI.h / GxIAPI 库）。\n"
        "请先安装大恒 Galaxy 相机驱动（官网 www.daheng-imaging.com -> 下载中心 -> Galaxy 系列），然后重新配置：\n"
        "  cmake -S . -B build -DDahengGalaxy_ROOT=\"C:/Program Files/Daheng Imaging/Galaxy SDKS/Galaxy_camera_sdk\"\n"
        "或先 export GALAXY_SDK_ROOT=<SDK 目录> 再执行 cmake。")
endif()

mark_as_advanced(DahengGalaxy_INCLUDE_DIR DahengGalaxy_LIBRARY DahengGalaxy_DLL)
