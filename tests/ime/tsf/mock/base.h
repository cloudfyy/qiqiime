// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <windows.h>
#include <msctf.h>
#include <olectl.h>
#include <wrl/client.h>
#include <gsl/gsl>
#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include "common/support/comobj.h"
#include "common/support/guids.h"
#include "common/log/logger.h"

namespace qiqi::test {

using Microsoft::WRL::ComPtr;

} // namespace qiqi::test
