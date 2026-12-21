# Strict warnings for the tools and for the sources that have been brought up to them.
# The rest of the core is at the compiler's defaults: the full set over it is hundreds of -Wconversion and
# -Wold-style-cast warnings. (The fork no longer merges from upstream, so cleaning a file up and adding it to
# engine_sim_strict_warnings is welcome.)
#
#   engine_sim_warnings                 INTERFACE target: link it to a target whose sources are all ours
#   engine_sim_strict_warnings(<files>)  the same flags on individual sources of a mixed target
#   ENGINE_SIM_WERROR                    make those warnings errors (CI turns it on)

option(ENGINE_SIM_WERROR "Treat the strict warnings as errors" OFF)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set(ENGINE_SIM_STRICT_WARNINGS
        -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
        -Wnon-virtual-dtor -Wold-style-cast -Wnull-dereference -Wdouble-promotion)
    if (ENGINE_SIM_WERROR)
        list(APPEND ENGINE_SIM_STRICT_WARNINGS -Werror)
    endif ()
elseif (MSVC)
    set(ENGINE_SIM_STRICT_WARNINGS /W4 /permissive-)
    if (ENGINE_SIM_WERROR)
        list(APPEND ENGINE_SIM_STRICT_WARNINGS /WX)
    endif ()
else ()
    set(ENGINE_SIM_STRICT_WARNINGS)
endif ()

if (NOT TARGET engine_sim_warnings)
    add_library(engine_sim_warnings INTERFACE)
    target_compile_options(engine_sim_warnings INTERFACE ${ENGINE_SIM_STRICT_WARNINGS})
endif ()

function(engine_sim_strict_warnings)
    set_property(SOURCE ${ARGN} APPEND PROPERTY COMPILE_OPTIONS ${ENGINE_SIM_STRICT_WARNINGS})
endfunction()
