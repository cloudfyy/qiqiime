// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace qiqi::config::launcher_task {

enum class Operation { Register, Start, Disable, Suspend, Remove };

struct Request {
    Operation operation = Operation::Register;
    std::filesystem::path executable;
    std::filesystem::path working_directory;
    std::wstring task_name;
    std::wstring user_sid;
};

struct Result {
    std::string_view stage;
    HRESULT hr;
};

class Backend {
public:
    virtual ~Backend() = default;
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;
    Backend(Backend&&) = delete;
    Backend& operator=(Backend&&) = delete;

    virtual Result Register(const Request& request) noexcept = 0;
    // Successful lookup selects the task for the remaining scheduler operations.
    virtual HRESULT Find(std::wstring_view task_name) noexcept = 0;
    virtual HRESULT Start() noexcept = 0;
    virtual HRESULT Disable() noexcept = 0;
    virtual HRESULT StopListener() noexcept = 0;
    virtual HRESULT StopTask() noexcept = 0;
    virtual Result CountTaskInstances(LONG& count) noexcept = 0;
    virtual Result Remove(std::wstring_view task_name) noexcept = 0;

protected:
    Backend() noexcept = default;
};

HRESULT Run(Operation operation, const std::filesystem::path& executable,
    std::wstring_view task_name, Backend* backend = nullptr) noexcept;
HRESULT Sync(bool enabled, const std::filesystem::path& executable,
    std::wstring_view task_name, Backend* backend = nullptr) noexcept;

} // namespace qiqi::config::launcher_task
