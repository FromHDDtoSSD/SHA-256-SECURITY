// SPDX-License-Identifier: MIT
#pragma once

// Some Windows SDK releases call unqualified min/max in the GDI+ headers.
// Keep NOMINMAX active and make these names available only inside Gdiplus.
#if defined(_MSC_VER) && defined(NOMINMAX)
#include <algorithm>
namespace Gdiplus {
using std::max;
using std::min;
}
#endif
