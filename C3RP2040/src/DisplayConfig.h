#pragma once
// Shared display constants for GPU2Pico

namespace GPU {

constexpr int WIDTH = 128;
constexpr int HEIGHT = 64;
constexpr int PAGES = 8;           // SSD1315 pages (8 rows of 8 pixels)
constexpr int BYTES_PER_PAGE = 128;
constexpr int FRAME_SIZE = WIDTH * PAGES;  // 1024 bytes (1bpp)

} // namespace GPU