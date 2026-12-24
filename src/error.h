#pragma once
#include <stdexcept>

// Kullanıcıya gösterilecek bütün hatalar bu türdendir.
struct DbError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
