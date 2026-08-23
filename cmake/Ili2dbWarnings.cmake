# Ili2dbWarnings.cmake — warning baseline for ili2db-cpp targets.
#
# Dependencies keep their own warning settings; this module only applies to
# ili2db-cpp code.

include_guard(GLOBAL)

function(ili2db_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()

    if(ILI2DB_WARNINGS_AS_ERRORS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /WX)
        else()
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
