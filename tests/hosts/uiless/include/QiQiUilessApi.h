// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

#if defined(_WIN32)
#if defined(QIQI_UILESS_BRIDGE_BUILD)
#define QIQI_UILESS_API __declspec(dllexport)
#else
#define QIQI_UILESS_API __declspec(dllimport)
#endif
#define QIQI_UILESS_CALL __cdecl
#else
#define QIQI_UILESS_API
#define QIQI_UILESS_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum {
    QIQI_UILESS_STAGE_NONE = 0,
    QIQI_UILESS_STAGE_COM_INITIALIZE = 1,
    QIQI_UILESS_STAGE_CREATE_THREAD_MANAGER = 2,
    QIQI_UILESS_STAGE_ACTIVATE_THREAD_MANAGER = 3,
    QIQI_UILESS_STAGE_QUERY_THREAD_INTERFACES = 4,
    QIQI_UILESS_STAGE_ADVISE_UI_SINK = 5,
    QIQI_UILESS_STAGE_QUERY_KEY_MANAGER = 6,
    QIQI_UILESS_STAGE_CREATE_DOCUMENT = 7,
    QIQI_UILESS_STAGE_CREATE_CONTEXT = 8,
    QIQI_UILESS_STAGE_PUSH_CONTEXT = 9,
    QIQI_UILESS_STAGE_ASSOCIATE_FOCUS = 10,
    QIQI_UILESS_STAGE_SET_FOCUS = 11,
    QIQI_UILESS_STAGE_READ_TEXT = 12,
    QIQI_UILESS_STAGE_READY = 13
};

#define QIQI_UILESS_NO_SELECTION UINT32_MAX

typedef struct QiQiUilessState {
    uint32_t struct_size;
    uint32_t revision;
    int32_t last_hresult;
    int32_t last_ui_hresult;
    uint32_t active;
    uint32_t focused;
    uint32_t candidate_visible;
    uint32_t candidate_count;
    uint32_t page_count;
    uint32_t current_page;
    uint32_t current_page_start;
    uint32_t current_page_end;
    uint32_t selected_index;
    uint32_t begin_count;
    uint32_t update_count;
    uint32_t end_count;
    uint32_t text_length;
    uint32_t composition_length;
} QiQiUilessState;

#ifdef __cplusplus
static_assert(
    sizeof(QiQiUilessState) == 72,
    "QiQi UILess state must remain a stable C ABI.");
#endif

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessInitialize(void* host_window);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessShutdown(void);

QIQI_UILESS_API uint32_t QIQI_UILESS_CALL
QiQiUilessGetLastStage(void);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessSetFocus(uint32_t focused);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessProcessKeyDown(
    uint32_t virtual_key,
    uint32_t key_data,
    int32_t* eaten);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessProcessKeyUp(
    uint32_t virtual_key,
    uint32_t key_data,
    int32_t* eaten);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessSelectCandidate(uint32_t index);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessAbortCandidate(void);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessClearText(void);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetState(QiQiUilessState* state);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetCandidate(
    uint32_t index,
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetText(
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required);

QIQI_UILESS_API int32_t QIQI_UILESS_CALL
QiQiUilessGetComposition(
    wchar_t* buffer,
    uint32_t capacity,
    uint32_t* required);

#ifdef __cplusplus
}
#endif
