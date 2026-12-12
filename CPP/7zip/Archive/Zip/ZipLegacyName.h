#ifndef ZIP7_INC_ZIP_LEGACY_NAME_H
#define ZIP7_INC_ZIP_LEGACY_NAME_H

#include "../../PropID.h"

namespace NArchive { namespace NZip {
// Private per-item property: a byte BSTR for legacy names without a Unicode override.
const PROPID kpidLegacyNameBytes = kpidUserDefined + 1;
}}

#endif
