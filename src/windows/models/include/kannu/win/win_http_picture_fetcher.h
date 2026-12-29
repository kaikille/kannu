#pragma once

#include "kannu/win/map_pictures.h"

namespace kannu::win {

// Asks by WinHTTP, which checks the certificate of an https:// server and goes through the proxy
// Windows is set to.
PictureFetcher winHttpPictureFetcher();

}  // namespace kannu::win
