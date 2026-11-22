// canvas_gdi.h - the host's Canvas (Windows GDI + DIB section); only main.cpp creates one
#pragma once
#include <windows.h>
#include "canvas.h"

class GdiCanvas : public Canvas {
public:
    struct Impl;
    GdiCanvas();
    ~GdiCanvas() override;
    void resize(int w, int h, double scale);  // keeps the pixels when the size is unchanged
    HDC dc();                                  // for BitBlt to the window
    uint32_t* bits();                          // 0x00RRGGBB, top-down rows of w pixels

    void fill(int x, int y, int cw, int ch, uint32_t rgb) override;
    void line(int x0, int y0, int x1, int y1, uint32_t rgb) override;
    void clip(int x, int y, int cw, int ch) override;
    void unclip() override;
    int text(int x, int y, const std::u32string& s, int font, uint32_t rgb, int maxw = -1) override;
    int textWidth(const std::u32string& s, int font) override;
    int fontHeight(int font) override;
    int fontAscent(int font) override;
    int createFont(const wchar_t* face, double points, bool bold, bool italic, bool underline) override;
    void image(int x, int y, int dw, int dh, const uint32_t* px, int pw, int ph) override;

private:
    Impl* p;
};
