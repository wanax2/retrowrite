// picture_linux.cpp - reading a picture file into pixels (Ventura Publisher's frames), which the
// Windows build leaves to the Windows Imaging Component. PNG, JPEG, BMP, GIF, TGA via stb_image.
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_PSD
#include "third_party/stb_image.h"

#include <cstdint>
#include <cstdio>
#include <vector>

#include "winlin.h"

bool rwLoadPicture(const wchar_t* path, int& w, int& h, std::vector<uint32_t>& px) {
    FILE* f = _wfopen(path, L"rb");
    if (!f) return false;
    int n = 0;
    unsigned char* data = stbi_load_from_file(f, &w, &h, &n, 4);
    fclose(f);
    if (!data) return false;
    bool ok = w > 0 && h > 0 && (unsigned long long)w * h < 40000000ull;
    if (ok) {
        px.resize((size_t)w * h);
        for (size_t i = 0; i < px.size(); ++i) {
            unsigned r = data[i * 4], g = data[i * 4 + 1], b = data[i * 4 + 2], a = data[i * 4 + 3];
            r = (r * a + 255 * (255 - a)) / 255;  // over white paper
            g = (g * a + 255 * (255 - a)) / 255;
            b = (b * a + 255 * (255 - a)) / 255;
            px[i] = (r << 16) | (g << 8) | b;
        }
    }
    stbi_image_free(data);
    return ok;
}

// a picture held in memory, with its transparency kept (the window icon): 0xAARRGGBB
bool rwDecodePicture(const unsigned char* data, size_t n, int& w, int& h, std::vector<uint32_t>& argb) {
    int comp = 0;
    unsigned char* px = stbi_load_from_memory(data, (int)n, &w, &h, &comp, 4);
    if (!px) return false;
    argb.resize((size_t)w * h);
    for (size_t i = 0; i < argb.size(); ++i)
        argb[i] = ((uint32_t)px[i * 4 + 3] << 24) | ((uint32_t)px[i * 4] << 16) | ((uint32_t)px[i * 4 + 1] << 8) | px[i * 4 + 2];
    stbi_image_free(px);
    return true;
}
