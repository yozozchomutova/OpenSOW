// ThirdParty.c - implementations of the single-header libraries (all linked into the executable)
//   stb_image, stb_image_write, stb_truetype: public domain / MIT (github.com/nothings/stb)
//   pl_mpeg: MIT (github.com/phoboslab/pl_mpeg)
#define _CRT_SECURE_NO_WARNINGS
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#include "stb/stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb/stb_truetype.h"

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg/pl_mpeg.h"
