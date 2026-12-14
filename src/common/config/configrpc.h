// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/log/trace.h"

#include <windows.h>
#include <unknwn.h>

using QIQI_CONFIG_TRACE_CONTEXT =
    qiqi::trace::Context;
using QIQI_CONFIG_TRACE_RESULT =
    qiqi::trace::Result;

static_assert(
    sizeof(QIQI_CONFIG_TRACE_CONTEXT) ==
    52);
static_assert(
    sizeof(QIQI_CONFIG_TRACE_RESULT) ==
    64);

MIDL_INTERFACE("8E7B9D31-5A42-4C81-9F11-202610290020")
IQiQiConfigBroker : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE Read(
        ULONGLONG known_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Save(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Reset(
        ULONGLONG expected_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE PublishSyncDirectory(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
};

MIDL_INTERFACE("8E7B9D31-5A42-4C81-9F11-202610290022")
IQiQiDataBroker : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE Apply(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* result_size,
        byte** result,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
};

MIDL_INTERFACE("8E7B9D31-5A42-4C81-9F11-202610290023")
IQiQiWriteRelay : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE Submit(
        ULONG request_size, const byte* request, ULONG* receipt_size, byte** receipt) noexcept = 0;
};

MIDL_INTERFACE("8E7B9D31-5A42-4C81-9F11-202610290021")
AsyncIQiQiConfigBroker : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE Begin_Read(
        ULONGLONG known_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Finish_Read(
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Begin_Save(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Finish_Save(
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Begin_Reset(
        ULONGLONG expected_revision,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Finish_Reset(
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Begin_PublishSyncDirectory(
        ULONG request_size,
        byte* request,
        QIQI_CONFIG_TRACE_CONTEXT*
            trace_context,
        ULONG* snapshot_size) noexcept = 0;
    virtual HRESULT STDMETHODCALLTYPE Finish_PublishSyncDirectory(
        ULONG* snapshot_size,
        byte** snapshot,
        QIQI_CONFIG_TRACE_RESULT*
            trace_result) noexcept = 0;
};
