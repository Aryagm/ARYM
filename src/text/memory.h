#pragma once
#include <memory>
#include <sys/mman.h>
#include <vector>
// Give large per-file buffers back to the OS as soon as the job releases them.
template <class T> struct PageAllocator {
  using value_type = T;
  PageAllocator() = default;
  template <class U> PageAllocator(const PageAllocator<U> &) noexcept {}
  T *allocate(size_t n) {
    if (n > SIZE_MAX / sizeof(T))
      throw std::bad_alloc();
    size_t bytes = n * sizeof(T);
    if (bytes < 131072)
      return std::allocator<T>{}.allocate(n);
    void *p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED)
      throw std::bad_alloc();
    return static_cast<T *>(p);
  }
  void deallocate(T *p, size_t n) noexcept {
    if (n * sizeof(T) < 131072)
      std::allocator<T>{}.deallocate(p, n);
    else
      munmap(p, n * sizeof(T));
  }
  template <class U> bool operator==(const PageAllocator<U> &) const noexcept {
    return true;
  }
};
template <class T> using Buffer = std::vector<T, PageAllocator<T>>;
