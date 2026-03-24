// Copyright 2019 Google LLC.
#ifndef TextShadow_DEFINED
#define TextShadow_DEFINED

#ifndef SKPARAGRAPH_API
#define SKPARAGRAPH_API
#endif

#include "include/core/SkColor.h"
#include "include/core/SkPoint.h"

namespace skia {
namespace textlayout {

class TextShadow {
public:
    SkColor fColor = SK_ColorBLACK;
    SkPoint fOffset;
    double fBlurSigma = 0.0;
    // region Tencent Code Delete
    /*
    TextShadow();

    TextShadow(SkColor color, SkPoint offset, double blurSigma);
     */

    SKPARAGRAPH_API TextShadow();

    SKPARAGRAPH_API TextShadow(SkColor color, SkPoint offset, double blurSigma);
    // endregion

    bool operator==(const TextShadow& other) const;

    bool operator!=(const TextShadow& other) const;

    bool hasShadow() const;
};
}  // namespace textlayout
}  // namespace skia

#endif  // TextShadow_DEFINED
