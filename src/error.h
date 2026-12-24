#pragma once
#include <stdexcept>

// Every error shown to the user has this type.
struct DbError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
