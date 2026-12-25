// 自动关闭的 libuv 句柄。libuv 要求在关闭完成后才能释放内存，因此不能直接用 unique_ptr。
#pragma once
#include <uv.h>

#include <memory>

namespace cerdr {

struct CloseHandle {
    template <class T>
    void operator()(T* h) const {
        uv_close(reinterpret_cast<uv_handle_t*>(h),
                 [](uv_handle_t* h) { delete reinterpret_cast<T*>(h); });
    }
};
// 关闭之后不会再有回调，因此回调中可以放心使用 data 指向的对象
template <class T>
using Handle = std::unique_ptr<T, CloseHandle>;

}  // namespace cerdr
