# Copies the freshly built program into the development install folder (DIRMAESTRO_DIST_DIR).
# A copy running from there keeps its exe locked against overwriting, but Windows lets a running exe
# be renamed: it is moved aside to <name>.old-<n>, the new one goes in its place, and the next start
# runs the new build. The moved-aside files are removed by a later build once nothing runs them.
# If even that fails this only warns, so the rest of the build (the tests) still finishes.
# Usage: cmake -DCONFIG=<config> -DSRC=<exe> -DDST=<folder> -P copy_to_dist.cmake
if(NOT CONFIG STREQUAL "Release")
    return()   # Debug and the others: dist holds Release builds only
endif()
file(MAKE_DIRECTORY "${DST}")
get_filename_component(_name "${SRC}" NAME)
set(_target "${DST}/${_name}")

# leftovers of earlier builds (still locked while an old copy runs: then they stay for now)
file(GLOB _old "${_target}.old-*")
foreach(_f IN LISTS _old)
    file(REMOVE "${_f}")
endforeach()

file(COPY_FILE "${SRC}" "${_target}" ONLY_IF_DIFFERENT RESULT _result)
if(_result AND EXISTS "${_target}")
    # locked (running): move it aside under a free name, then copy again
    string(TIMESTAMP _stamp "%Y%m%d%H%M%S")
    set(_aside "${_target}.old-${_stamp}")
    file(RENAME "${_target}" "${_aside}" RESULT _moved)
    if(NOT _moved)
        file(COPY_FILE "${SRC}" "${_target}" RESULT _result)
        if(NOT _result)
            message(STATUS "${_name}: the running copy in ${DST} was moved aside; the next start runs the new build")
        endif()
    endif()
endif()
if(_result)
    message(WARNING "${_name}: not copied to ${DST} (${_result}). Close the program running from there and build again.")
endif()
