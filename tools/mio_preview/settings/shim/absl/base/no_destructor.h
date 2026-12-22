#pragma once
#include <utility>
namespace absl { template <class T> class NoDestructor { T* p_; public: template <class... A> explicit NoDestructor(A&&... a) : p_(new T(std::forward<A>(a)...)) {} T& operator*() const { return *p_; } T* operator->() const { return p_; } T* get() const { return p_; } }; }
