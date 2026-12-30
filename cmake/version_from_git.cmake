# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Sven Lübke
#
# The program's version, from the highest git tag "v<major>.<minor>.<patch>" (by version, of all tags, as the
# README's version badge; not git describe, which only sees tags in the current branch's history), so the tag
# is the only place it is written. Included before project() in CMakeLists.txt; sets DIRMAESTRO_PROJECT_VERSION.
#   -DDIRMAESTRO_VERSION=1.2.3   sets it by hand (wins over the tag)
# Without git or a tag (a source archive, a checkout without tags) it is 0.0.0, with a warning.
# A new tag is noticed at the next build: CMake configures again when the tags change.
set(DIRMAESTRO_VERSION "" CACHE STRING "Version when it is not to come from the highest git tag v<major>.<minor>.<patch>")
set(DIRMAESTRO_PROJECT_VERSION "${DIRMAESTRO_VERSION}")
if(DIRMAESTRO_PROJECT_VERSION STREQUAL "")
    find_program(DIRMAESTRO_GIT git)
    if(DIRMAESTRO_GIT)
        execute_process(COMMAND "${DIRMAESTRO_GIT}" -C "${CMAKE_CURRENT_LIST_DIR}/.." tag --list "v[0-9]*" --sort=-version:refname
                        OUTPUT_VARIABLE _tags OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_VARIABLE _gitError ERROR_STRIP_TRAILING_WHITESPACE)
        string(REPLACE "\n" ";" _tags "${_tags}")
        foreach(_tag IN LISTS _tags)   # the first one of the form v1.2.3 (highest first)
            if(_tag MATCHES "^v([0-9]+\\.[0-9]+\\.[0-9]+)$")
                set(DIRMAESTRO_PROJECT_VERSION "${CMAKE_MATCH_1}")
                break()
            endif()
        endforeach()
        # configure again when the tags change: loose tags are files in refs/tags (a glob with CONFIGURE_DEPENDS
        # notices a new one; a folder itself can't be a dependency, Visual Studio warns MSB8064), packed ones are
        # in packed-refs
        file(GLOB _tagFiles CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../.git/refs/tags/*")
        if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../.git/packed-refs")
            list(APPEND _tagFiles "${CMAKE_CURRENT_LIST_DIR}/../.git/packed-refs")
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_tagFiles})
    endif()
endif()
if(DIRMAESTRO_PROJECT_VERSION STREQUAL "")
    message(WARNING "Directory Maestro: no git tag v<major>.<minor>.<patch> found; the version is 0.0.0 "
                    "(set it with -DDIRMAESTRO_VERSION=<x.y.z>). ${_gitError}")
    set(DIRMAESTRO_PROJECT_VERSION "0.0.0")
endif()
