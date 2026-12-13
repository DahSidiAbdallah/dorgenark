# Stricter compiler warnings for Dorgenark's own C++ (src/ and tests/), shared
# by src/CMakeLists.txt and tests/CMakeLists.txt.
#
#   rg_strict_warnings(<target> [AS_ERRORS])
#
# -Wall -Wextra: the usual set (unused things, sign mix-ups, missing returns,
# switch cases left out, ...). -Wshadow: a name declared over another of the
# same name in the same function, an easy way to read or write the wrong one.
# -Wimplicit-fallthrough: a switch case running into the next without saying so.
# -Wformat=2: printf-style format strings that don't match their arguments.
# Left out: -Wmissing-field-initializers, since `{a, b}` leaving the rest of a
# struct at its defaults is a style this code uses on purpose.
#
# GNU-style flags (clang, as setup.py builds with, or GCC); MSVC gets /W4.
function(rg_strict_warnings target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "AS_ERRORS" "" "")
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
        if(arg_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wshadow -Wimplicit-fallthrough -Wformat=2
            -Wno-missing-field-initializers)
        if(arg_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
