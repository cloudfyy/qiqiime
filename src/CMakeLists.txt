# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQIIME_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated")

function(qiqi_forbid_link target forbidden)
    foreach(property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(links "${target}" "${property}")
        if(links AND "${forbidden}" IN_LIST links)
            message(FATAL_ERROR
                "${target} must not link ${forbidden}; "
                "the dependency direction is reversed")
        endif()
    endforeach()
endfunction()

add_subdirectory(common)
add_subdirectory(broker)
add_subdirectory(ime)
add_subdirectory(tools)

set_source_files_properties("${QIQIIME_GENERATED_DIR}/common/version.rc"
    TARGET_DIRECTORY qiqiime
    PROPERTIES OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/data/qiqiime.ico"
)
