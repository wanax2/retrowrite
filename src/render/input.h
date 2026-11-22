// input.h - keyboard and mouse events as the shell hands them to looks
#pragma once

struct Key {
    int vk = 0;  // Windows virtual-key code
    bool ctrl = false, shift = false, alt = false;
};

enum MouseEv { ME_DOWN, ME_UP, ME_MOVE, ME_DBL, ME_RDOWN };
