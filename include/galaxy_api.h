// 大恒 Galaxy SDK 的 C 接口头文件入口。
//
// 为什么需要这一层：SDK 的 GXDef.h 里有一句不带底层类型的前置声明
//     enum GX_AUTO_CONNECTION_STATUS_ENTRY;
// MSVC 把它当扩展接受，但 GCC / Clang 在 C++ 下直接报错
// （use of enum ... without previous declaration）。这里先按标准写法
// （带底层类型）预声明一次，再包含官方头文件，这样 MinGW g++ 也能编译。
#pragma once

#if defined(__GNUC__) && !defined(_MSC_VER)
enum GX_AUTO_CONNECTION_STATUS_ENTRY : int;
#endif

#include <GxIAPI.h>
