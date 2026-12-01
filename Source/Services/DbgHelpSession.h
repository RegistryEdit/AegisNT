#pragma once
#include <mutex>
namespace AegisNT {
// DbgHelp 为进程全局资源且非线程安全，即使使用不同的会话句柄也是如此。
inline std::recursive_mutex& DbgHelpMutex() {
    static std::recursive_mutex Mutex;
    return Mutex;
}
}
