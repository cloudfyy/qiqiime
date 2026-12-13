# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

enable_language(C)

find_program(QIQI_MIDL_EXECUTABLE
    NAMES midl.exe midl
    PATHS
        "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
        "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/bin/x64"
    REQUIRED)

set(QIQI_BROKER_MIDL_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(QIQI_BROKER_RPC_HEADER
    "${QIQI_BROKER_MIDL_DIRECTORY}/configbroker.h")
set(QIQI_BROKER_RPC_IID
    "${QIQI_BROKER_MIDL_DIRECTORY}/configbroker_i.c")
set(QIQI_BROKER_RPC_PROXY
    "${QIQI_BROKER_MIDL_DIRECTORY}/configbroker_p.c")
set(QIQI_BROKER_RPC_DATA
    "${QIQI_BROKER_MIDL_DIRECTORY}/dlldata.c")
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(QIQI_BROKER_MIDL_ENV x64)
else()
    set(QIQI_BROKER_MIDL_ENV win32)
endif()
add_custom_command(
    OUTPUT
        "${QIQI_BROKER_RPC_HEADER}"
        "${QIQI_BROKER_RPC_IID}"
        "${QIQI_BROKER_RPC_PROXY}"
        "${QIQI_BROKER_RPC_DATA}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "${QIQI_BROKER_MIDL_DIRECTORY}"
    COMMAND "${QIQI_MIDL_EXECUTABLE}"
        /nologo
        /W4
        /char signed
        /env ${QIQI_BROKER_MIDL_ENV}
        /h "${QIQI_BROKER_RPC_HEADER}"
        /iid "${QIQI_BROKER_RPC_IID}"
        /proxy "${QIQI_BROKER_RPC_PROXY}"
        /dlldata "${QIQI_BROKER_RPC_DATA}"
        /out "${QIQI_BROKER_MIDL_DIRECTORY}"
        "${CMAKE_CURRENT_SOURCE_DIR}/configbroker.idl"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/configbroker.idl"
    COMMENT "Generating QiQi configuration broker proxy/stub"
    VERBATIM
)
add_custom_target(qiqi_generate_config_broker_rpc
    DEPENDS
        "${QIQI_BROKER_RPC_HEADER}"
        "${QIQI_BROKER_RPC_IID}"
        "${QIQI_BROKER_RPC_PROXY}"
        "${QIQI_BROKER_RPC_DATA}"
)

add_library(QiQiIMEConfigProxy SHARED
    "${QIQI_BROKER_RPC_IID}"
    "${QIQI_BROKER_RPC_PROXY}"
    "${QIQI_BROKER_RPC_DATA}"
    QiQiIMEConfigProxy.def
)
add_dependencies(QiQiIMEConfigProxy
    qiqi_generate_config_broker_rpc)
target_include_directories(QiQiIMEConfigProxy PRIVATE
    "${QIQI_BROKER_MIDL_DIRECTORY}"
)
target_compile_definitions(QiQiIMEConfigProxy PRIVATE
    REGISTER_PROXY_DLL
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)
target_compile_options(QiQiIMEConfigProxy PRIVATE
    /W3
)
target_link_libraries(QiQiIMEConfigProxy PRIVATE
    rpcrt4
    rpcns4
)
set_property(TARGET QiQiIMEConfigProxy PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(qiqi_config_broker_store STATIC
    configstore.cpp
    configstore.h
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES
    configstore.cpp
    configstore.h
)
target_include_directories(qiqi_config_broker_store PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)
target_link_libraries(qiqi_config_broker_store PUBLIC
    qiqi_cfgreg
    qiqi_cfgsync
    qiqi_cfgwire
    qiqi_log
    qiqi_skinreg
    qiqi_support
)
qiqi_forbid_link(qiqi_config_broker_store qiqi_ui)
qiqi_forbid_link(
    qiqi_config_broker_store
    qiqi_cfgclient)
qiqi_forbid_link(
    qiqi_config_broker_store
    qiqi_config)

add_library(qiqi_data_broker_store STATIC
    datastore.cpp
    datastore.h
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES
    datastore.cpp
    datastore.h
)
target_include_directories(qiqi_data_broker_store PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)
target_link_libraries(qiqi_data_broker_store PUBLIC
    qiqi_config_broker_store
    qiqi_datawire
    qiqi_engine
    qiqi_log
    qiqi_support
)
qiqi_forbid_link(qiqi_data_broker_store qiqi_cfgclient)
qiqi_forbid_link(qiqi_data_broker_store qiqi_config)
qiqi_forbid_link(qiqi_data_broker_store qiqi_dictclient)
qiqi_forbid_link(qiqi_data_broker_store qiqi_ui)

add_library(qiqi_broker_impl OBJECT
    logging.cpp
    logging.h
    registration.cpp
    registration.h
    runtime.cpp
    runtime.h
    server.cpp
    server.h
)
target_include_directories(
    qiqi_broker_impl PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
    "${QIQIIME_GENERATED_DIR}"
)
target_link_libraries(
    qiqi_broker_impl PUBLIC
    qiqi_brokerctrl
    qiqi_datawire
    qiqi_log
    qiqi_engine
    qiqi_config_broker_store
    qiqi_data_broker_store
    qiqi_support
    qiqi_win
    advapi32
    ole32
    oleaut32
    OneCoreUAP
    rpcrt4
    shell32
    uuid
)
set(QIQI_RESOURCE_FILE_TYPE VFT_APP)
set(QIQI_RESOURCE_FILE_SUBTYPE 0x0L)
foreach(target IN ITEMS QiQiIMEConfigBroker QiQiIMEConfigBrokerLow)
    set(QIQI_RESOURCE_FILENAME "${target}.exe")
    if(target STREQUAL "QiQiIMEConfigBrokerLow")
        set(QIQI_RESOURCE_DESCRIPTION "QiQiIME Configuration Broker (Low Reader)")
        set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-broker-low.ico")
    else()
        set(QIQI_RESOURCE_DESCRIPTION "QiQiIME Configuration Broker")
        set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-broker.ico")
    endif()
    set(QIQI_RESOURCE_COMMENTS "${QIQI_RESOURCE_DESCRIPTION} - https://github.com/cloudfyy/qiqiime")
    set(resource "${QIQIIME_GENERATED_DIR}/broker/${target}.rc")
    configure_file("${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in" "${resource}" @ONLY)
    set_source_files_properties("${resource}" PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}")

    add_executable("${target}" WIN32 main.cpp "${resource}")
    target_link_libraries("${target}" PRIVATE qiqi_broker_impl)
    foreach(dependency IN ITEMS qiqi_cfgclient qiqi_config qiqi_dictclient qiqi_ui)
        qiqi_forbid_link("${target}" "${dependency}")
    endforeach()
endforeach()
target_compile_definitions(QiQiIMEConfigBrokerLow PRIVATE QIQI_BROKER_LOW_READER)
add_dependencies(QiQiIMEConfigBroker QiQiIMEConfigBrokerLow)

set(QIQI_RESOURCE_FILENAME "QiQiIMEBrokerLauncher.exe")
set(QIQI_RESOURCE_DESCRIPTION "QiQiIME Broker Launcher (${QIQIIME_ARCH_NAME})")
set(QIQI_RESOURCE_COMMENTS "Starts the configuration writer on demand")
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-broker-launcher.ico")
set(resource "${QIQIIME_GENERATED_DIR}/broker/QiQiIMEBrokerLauncher.rc")
configure_file("${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in" "${resource}" @ONLY)
set_source_files_properties("${resource}" PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}")
add_executable(QiQiIMEBrokerLauncher WIN32 launcher.cpp logging.cpp "${resource}")
target_compile_definitions(QiQiIMEBrokerLauncher PRIVATE QIQI_BROKER_LAUNCHER)
target_link_libraries(QiQiIMEBrokerLauncher PRIVATE qiqi_brokerctrl qiqi_support shell32)
