# Warnings are applied PER TARGET (not globally) so we hold our own code to a
# strict standard without breaking the build on warnings inside GoogleTest or
# Google Benchmark, which we do not control.

function(fulcrum_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(FULCRUM_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
        return()
    endif()

    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow               # local shadows outer variable
        -Wconversion           # implicit narrowing, e.g. int64 -> int32
        -Wsign-conversion      # implicit signed <-> unsigned (Price vs Qty!)
        -Wold-style-cast
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wnull-dereference
        -Wdouble-promotion     # float silently promoted to double
        -Wimplicit-fallthrough
    )

    if(FULCRUM_WARNINGS_AS_ERRORS)
        target_compile_options(${target} PRIVATE -Werror)
    endif()
endfunction()
