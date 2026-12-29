#pragma once

#include "kannu/win/map_pictures.h"

namespace kannu::win {

// Decodes with the Windows Imaging Component. WebP needs Windows' own extension for it, which most
// have, and without it such a picture is none.
PictureDecoder wicPictureDecoder();

}  // namespace kannu::win
