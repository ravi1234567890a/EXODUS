#pragma once
// Result<T>: recoverable failures (missing file, bad data, no GPU). Programming errors use EXO_ASSERT.
#include "core/assert.h"

#include <string>
#include <utility>
#include <variant>

namespace exo {

struct Error {
    std::string message;
};

template <typename T> class [[nodiscard]] Result {
public:
    Result(T value) : m_state(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : m_state(std::in_place_index<1>, std::move(error)) {}

    [[nodiscard]] bool ok() const { return m_state.index() == 0; }
    explicit operator bool() const { return ok(); }

    T& value() {
        EXO_ASSERT(ok(), "{}", std::get<1>(m_state).message);
        return std::get<0>(m_state);
    }
    T& operator*() { return value(); }
    T* operator->() { return &value(); }
    [[nodiscard]] const std::string& error() const { return std::get<1>(m_state).message; }

private:
    std::variant<T, Error> m_state;
};

struct Ok {};
using Status = Result<Ok>;

} // namespace exo
