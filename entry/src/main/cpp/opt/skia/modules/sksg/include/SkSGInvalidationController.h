/*
 * Copyright 2017 Google Inc.
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef SkSGInvalidationController_DEFINED
#define SkSGInvalidationController_DEFINED

#ifndef SKSG_API
#define SKSG_API
#endif

#include "include/core/SkMatrix.h"
#include "include/core/SkRect.h"
#include "include/core/SkTypes.h"

#include <vector>

namespace sksg {

/**
 * Receiver for invalidation events.
 *
 * Tracks dirty regions for repaint.
 */
class InvalidationController {
public:
    // region Tencent Code Delete
    /*
    InvalidationController();
     */

    SKSG_API InvalidationController();
    // endregion
    InvalidationController(const InvalidationController&) = delete;
    InvalidationController& operator=(const InvalidationController&) = delete;
    // region Tencent Code Delete
    /*
    void inval(const SkRect&, const SkMatrix& ctm = SkMatrix::I());
     */
    SKSG_API void inval(const SkRect&, const SkMatrix& ctm = SkMatrix::I());
    // endregion
    const SkRect& bounds() const { return fBounds; }

    auto begin() const { return fRects.cbegin(); }
    auto   end() const { return fRects.cend();   }
    // region Tencent Code Delete
    /*
    void reset();
     */
    SKSG_API void reset();
    // endregion

private:
    std::vector<SkRect> fRects;
    SkRect              fBounds;
};

} // namespace sksg

#endif // SkSGInvalidationController_DEFINED
