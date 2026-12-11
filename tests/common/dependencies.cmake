# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 4.4.4)

file(TO_CMAKE_PATH "${RULES_PATH}" RULES_PATH)
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef suffix)
set(directory "${OUTPUT_DIRECTORY}/link-boundaries-${suffix}")
set(template [=[
cmake_minimum_required(VERSION 4.4.4)
project(LinkBoundaryFixture LANGUAGES NONE)
include("@RULES_PATH@")
foreach(target core bridge ui model)
    add_library("${target}" INTERFACE)
endforeach()
@LINKS@
qiqi_forbid_link(core ui)
qiqi_validate_link_boundaries()
]=])

function(configure_fixture name expected_path)
    execute_process(
        COMMAND "${CMAKE_COMMAND}"
            -S "${directory}/${name}" -B "${directory}/${name}/build"
            -G "${GENERATOR}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(expected_path)
        string(REGEX REPLACE "[ \t\r\n]+" " " diagnostic "${output}${error}")
        string(FIND "${diagnostic}" ": ${expected_path}" found)
        if(result EQUAL 0 OR found EQUAL -1)
            message(FATAL_ERROR
                "${name} did not reject the expected dependency path: ${output}${error}")
        endif()
    elseif(NOT result EQUAL 0)
        message(FATAL_ERROR "${name} rejected valid dependencies: ${output}${error}")
    endif()
endfunction()

function(check_links name links expected_path)
    set(LINKS "${links}")
    string(CONFIGURE "${template}" source @ONLY)
    file(WRITE "${directory}/${name}/CMakeLists.txt" "${source}")
    configure_fixture("${name}" "${expected_path}")
endfunction()

function(check_test_dependencies name production_edges test_edges expected_path)
    set(project [=[
cmake_minimum_required(VERSION 4.4.4)
project(TestBoundaryFixture LANGUAGES NONE)
include("@RULES_PATH@")
add_subdirectory(production)
add_subdirectory(test)
qiqi_validate_test_dependencies("${CMAKE_CURRENT_SOURCE_DIR}/production" "${CMAKE_CURRENT_SOURCE_DIR}/test")
]=])
    string(CONFIGURE "${project}" source @ONLY)
    file(WRITE "${directory}/${name}/CMakeLists.txt" "${source}")
    file(WRITE "${directory}/${name}/production/CMakeLists.txt"
        "add_library(core INTERFACE)\nadd_library(bridge INTERFACE)\n${production_edges}\n")
    file(WRITE "${directory}/${name}/test/CMakeLists.txt"
        "add_library(test_support INTERFACE)\n${test_edges}\n")
    configure_fixture("${name}" "${expected_path}")
endfunction()

check_links(direct "target_link_libraries(core INTERFACE ui)" "core -> ui")
check_links(indirect
    "target_link_libraries(core INTERFACE bridge)\ntarget_link_libraries(bridge INTERFACE ui)"
    "core -> bridge -> ui")
check_links(private
    "target_link_libraries(core INTERFACE bridge)\ntarget_link_libraries(bridge INTERFACE \"$<LINK_ONLY:ui>\")"
    "core -> bridge -> ui")
check_links(alias
    "add_library(ui_alias ALIAS ui)\ntarget_link_libraries(core INTERFACE ui_alias)"
    "core -> ui")
check_links(allowed
    "target_link_libraries(ui INTERFACE core)\ntarget_link_libraries(core INTERFACE bridge model)\ntarget_link_libraries(bridge INTERFACE core model)"
    "")
check_test_dependencies(production_test_link
    "target_link_libraries(core INTERFACE test_support)" "" "core -> test_support")
check_test_dependencies(production_test_indirect
    "target_link_libraries(core INTERFACE bridge)\ntarget_link_libraries(bridge INTERFACE test_support)"
    "" "core -> bridge -> test_support")
check_test_dependencies(production_test_build
    "add_dependencies(core test_support)" "" "core -> test_support")
check_test_dependencies(test_consumer "" "target_link_libraries(test_support INTERFACE core)" "")
file(REMOVE_RECURSE "${directory}")
message(STATUS "Production/test and direct/transitive/private boundaries passed; valid consumers and cycles remain allowed")
