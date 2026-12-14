# SPDX-FileCopyrightText: 2026 cloudfyy
# SPDX-License-Identifier: GPL-3.0-or-later

set(QIQI_RESOURCE_FILE_TYPE VFT_APP)
set(QIQI_RESOURCE_FILE_SUBTYPE 0x0L)
set(QIQI_RESOURCE_FILENAME "QiQiIMEBrokerLauncher.exe")
set(QIQI_RESOURCE_DESCRIPTION "QiQiIME Broker Launcher (${QIQIIME_ARCH_NAME})")
set(QIQI_RESOURCE_COMMENTS "Starts the configuration writer on demand")
set(QIQI_RESOURCE_ICON "${PROJECT_SOURCE_DIR}/data/qiqiime-broker-launcher.ico")
set(resource "${QIQIIME_GENERATED_DIR}/launcher/version.rc")
configure_file("${PROJECT_SOURCE_DIR}/src/common/support/version.rc.in" "${resource}" @ONLY)
set_source_files_properties("${resource}" PROPERTIES OBJECT_DEPENDS "${QIQI_RESOURCE_ICON}")

add_executable(QiQiIMEBrokerLauncher WIN32 main.cpp "${resource}")
target_link_libraries(QiQiIMEBrokerLauncher PRIVATE qiqi_brokerctrl qiqi_brokerdiag qiqi_cfgreg qiqi_win qiqi_support shell32)
foreach(dependency IN ITEMS qiqi_broker_impl qiqi_config_broker_store qiqi_data_broker_store)
    qiqi_forbid_link(QiQiIMEBrokerLauncher "${dependency}")
endforeach()
