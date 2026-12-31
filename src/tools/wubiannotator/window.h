// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>

#include <filesystem>

namespace qiqi::wubi_annotation {

int RunAnnotator(HINSTANCE instance, int show, std::filesystem::path table);

} // namespace qiqi::wubi_annotation
