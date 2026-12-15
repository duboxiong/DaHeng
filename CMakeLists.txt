cmake_minimum_required(VERSION 3.16)
project(daheng_camera VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "构建类型" FORCE)
endif()

option(DAHENG_FETCH_YAMLCPP "找不到系统 yaml-cpp 时用 FetchContent 下载源码编译" ON)

# ---------------------------------------------------------------- 依赖：大恒 SDK
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
find_package(DahengGalaxy REQUIRED)

# ---------------------------------------------------------------- 依赖：yaml-cpp
# 查找顺序：
#   1) find_package（vcpkg / Ubuntu 的 libyaml-cpp-dev / 自带 cmake 配置的安装）
#   2) 按编译器前缀手工找（MSYS2 的 /ucrt64、/mingw64 等，cmake 默认不搜索这里）
#   3) FetchContent 下载源码（需要 git + 网络，可用 -DDAHENG_FETCH_YAMLCPP=OFF 关掉）
set(DAHENG_YAML_TARGET "")

find_package(yaml-cpp QUIET)
if(TARGET yaml-cpp::yaml-cpp)
    set(DAHENG_YAML_TARGET yaml-cpp::yaml-cpp)
    message(STATUS "yaml-cpp: find_package 找到 (yaml-cpp::yaml-cpp)")
elseif(TARGET yaml-cpp)
    set(DAHENG_YAML_TARGET yaml-cpp)
    message(STATUS "yaml-cpp: find_package 找到 (yaml-cpp)")
endif()

if(NOT DAHENG_YAML_TARGET)
    # 从编译器推断安装前缀：<prefix>/bin/g++.exe -> <prefix>
    get_filename_component(_cxx_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(_cxx_prefix "${_cxx_bin}" DIRECTORY)

    find_path(DAHENG_YAML_INCLUDE_DIR
        NAMES yaml-cpp/yaml.h
        HINTS "${_cxx_prefix}/include" "${_cxx_prefix}/include/yaml-cpp")
    find_library(DAHENG_YAML_LIBRARY
        NAMES yaml-cpp
        HINTS "${_cxx_prefix}/lib" "${_cxx_prefix}/lib64")
    find_file(DAHENG_YAML_DLL
        NAMES libyaml-cpp.dll yaml-cpp.dll
        HINTS "${_cxx_prefix}/bin")

    if(DAHENG_YAML_INCLUDE_DIR AND DAHENG_YAML_LIBRARY)
        add_library(yaml-cpp::yaml-cpp UNKNOWN IMPORTED)
        set_target_properties(yaml-cpp::yaml-cpp PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${DAHENG_YAML_INCLUDE_DIR}")
        if(DAHENG_YAML_DLL)
            # Windows 动态库：链接用 .dll.a/.a，运行时用 .dll
            set_target_properties(yaml-cpp::yaml-cpp PROPERTIES
                IMPORTED_IMPLIB "${DAHENG_YAML_LIBRARY}"
                IMPORTED_LOCATION "${DAHENG_YAML_DLL}")
        else()
            set_target_properties(yaml-cpp::yaml-cpp PROPERTIES
                IMPORTED_LOCATION "${DAHENG_YAML_LIBRARY}")
        endif()
        set(DAHENG_YAML_TARGET yaml-cpp::yaml-cpp)
        message(STATUS "yaml-cpp: 按编译器前缀找到 ${DAHENG_YAML_INCLUDE_DIR}")
        message(STATUS "  ${DAHENG_YAML_LIBRARY}")
    endif()
endif()

if(DAHENG_YAML_TARGET)
    # 已确定目标
elseif(DAHENG_FETCH_YAMLCPP)
    include(FetchContent)
    set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
    set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(yaml-cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG 0.8.0
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(yaml-cpp)
    set(DAHENG_YAML_TARGET yaml-cpp)
    message(STATUS "yaml-cpp: 使用 FetchContent 下载的版本")
else()
    message(FATAL_ERROR
        "找不到 yaml-cpp。请任选一种方式：\n"
        "  1) Ubuntu: sudo apt install libyaml-cpp-dev\n"
        "  2) MSYS2: pacman -S mingw-w64-ucrt-x86_64-yaml-cpp\n"
        "  3) Windows(vcpkg): vcpkg install yaml-cpp，再用 -DCMAKE_TOOLCHAIN_FILE 指定 vcpkg\n"
        "  4) 指定搜索前缀: cmake -DCMAKE_PREFIX_PATH=<yaml-cpp 安装目录> ...\n"
        "  5) 允许自动下载: cmake -DDAHENG_FETCH_YAMLCPP=ON ...（需要 git 和网络）")
endif()

# 线程库：MSVC / MinGW 一般都能找到；万一 FindThreads 失败也不影响编译
# （Windows 上的 g++ 会自动链接 winpthread，不需要额外参数）
set(DAHENG_PLATFORM_LIBS "")
find_package(Threads QUIET)
if(TARGET Threads::Threads)
    list(APPEND DAHENG_PLATFORM_LIBS Threads::Threads)
endif()

# ---------------------------------------------------------------- 可执行文件
add_executable(daheng_camera
    src/main.cpp
    src/camera_config.cpp
    src/daheng_camera.cpp
    src/frame_saver.cpp
    src/image_io.cpp)

target_include_directories(daheng_camera PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_link_libraries(daheng_camera PRIVATE
    DahengGalaxy::GxIAPI
    ${DAHENG_YAML_TARGET}
    ${DAHENG_PLATFORM_LIBS})

if(MSVC)
    # /utf-8：源码里有中文注释和中文日志，必须告诉 MSVC 按 UTF-8 解析
    target_compile_options(daheng_camera PRIVATE /utf-8 /W3)
else()
    target_compile_options(daheng_camera PRIVATE -Wall -Wextra)
endif()

# Linux：把 SDK 的 lib 目录写进 RPATH，运行时不设 LD_LIBRARY_PATH 也能找到 libgxiapi.so
if(UNIX AND DahengGalaxy_LIBRARY)
    get_filename_component(DAHENG_SDK_LIBDIR "${DahengGalaxy_LIBRARY}" DIRECTORY)
    set_target_properties(daheng_camera PROPERTIES
        BUILD_RPATH "${DAHENG_SDK_LIBDIR}"
        INSTALL_RPATH "${DAHENG_SDK_LIBDIR}")
endif()

# 把默认配置拷到可执行文件旁边，这样在 build 目录里直接运行也能找到 config/camera.yaml
add_custom_command(TARGET daheng_camera POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:daheng_camera>/config"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/config/camera.yaml"
            "$<TARGET_FILE_DIR:daheng_camera>/config/camera.yaml"
    COMMENT "复制 config/camera.yaml")

# Windows 下把 GxIAPI.dll 拷到 exe 旁边（没找到就跳过，SDK 安装时一般已加入 PATH）
if(WIN32 AND DahengGalaxy_DLL)
    add_custom_command(TARGET daheng_camera POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${DahengGalaxy_DLL}" "$<TARGET_FILE_DIR:daheng_camera>"
        COMMENT "复制 GxIAPI.dll")
endif()

# GxIAPI.dll 依赖 GenICam 的十几个运行库（GCBase/GenApi 等），一并拷到 exe 旁边，
# 这样 build 目录是自包含的：不配 PATH、直接双击也能运行
if(WIN32 AND DahengGalaxy_GENICAM_BIN)
    add_custom_command(TARGET daheng_camera POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${DahengGalaxy_GENICAM_BIN}" "$<TARGET_FILE_DIR:daheng_camera>"
        COMMENT "复制 GenICam 运行库")
endif()

# yaml-cpp 在 MinGW 下通常是动态库（libyaml-cpp.dll），也拷一份到 exe 旁边，
# 否则从资源管理器双击运行会提示找不到 DLL
if(WIN32 AND TARGET yaml-cpp::yaml-cpp)
    get_target_property(_yaml_cpp_dll yaml-cpp::yaml-cpp IMPORTED_LOCATION_RELEASE)
    if(NOT _yaml_cpp_dll)
        get_target_property(_yaml_cpp_dll yaml-cpp::yaml-cpp IMPORTED_LOCATION)
    endif()
    if(_yaml_cpp_dll AND EXISTS "${_yaml_cpp_dll}")
        add_custom_command(TARGET daheng_camera POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${_yaml_cpp_dll}" "$<TARGET_FILE_DIR:daheng_camera>"
            COMMENT "复制 yaml-cpp 运行库")
    endif()
endif()

# MinGW 的 C++ 运行库（libstdc++ / libgcc / libwinpthread）也拷到 exe 旁边，
# 否则脱离 MSYS2 终端（比如资源管理器双击）会报找不到 DLL
if(WIN32 AND NOT MSVC)
    get_filename_component(_mingw_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(_rt libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
        if(EXISTS "${_mingw_bin}/${_rt}")
            add_custom_command(TARGET daheng_camera POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_mingw_bin}/${_rt}" "$<TARGET_FILE_DIR:daheng_camera>"
                COMMENT "复制 ${_rt}")
        endif()
    endforeach()
endif()

install(TARGETS daheng_camera RUNTIME DESTINATION bin)
install(FILES config/camera.yaml DESTINATION share/daheng_camera/config)
