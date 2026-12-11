#pragma once

#include "imgui.h"
#include "ui/top_bar/instagram_icon.h"
#include "ui/top_bar/padlock_icons.h"
#include <cstring>

namespace md::ui {

// Crisp 1:1 pixel-aligned 19x19 alpha masks baked from high-resolution sources
// with clean BOX-filtered anti-aliasing, packed into ImGui's font atlas
// (single draw call, zero extra D3D11 textures) and dynamically tinted per state.
static constexpr int kTopBarIconSize = 19;

// Unicode U+21BA (↺) Anticlockwise Open Circle Arrow
static constexpr unsigned char kIconRefreshAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,  96, 177, 174, 178, 174, 175, 165,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 228, 255, 255, 255, 255, 255, 255,   0,   0,
      0,   0,   0,  16,  23,   0,   0,   0,   0,   0, 222, 254, 255, 186,  54,  61,  55,   0,   0,
      0,   0,   0, 174, 227,  27,   0,   0,   0,   0, 226, 245, 235, 254,  91,   0,   0,   0,   0,
      0,   0,  77, 255, 217,  23,   0,   0,   0,   0, 231, 226,  66, 247, 243,  24,   0,   0,   0,
      0,   0, 184, 255,  74,   0,   0,   0,   0,   0, 228, 241,   0, 144, 255,  98,   0,   0,   0,
      0,   0, 240, 242,  15,   0,   0,   0,   0,   0, 234, 246,   0,  65, 254, 152,   0,   0,   0,
      0,   0, 255, 224,   0,   0,   0,   0,   0,   0,  48,  53,   0,  49, 255, 169,   0,   0,   0,
      0,   0, 238, 243,  17,   0,   0,   0,   0,   0,   0,   0,   0,  71, 254, 150,   0,   0,   0,
      0,   0, 178, 255,  84,   0,   0,   0,   0,   0,   0,   0,   0, 156, 255,  92,   0,   0,   0,
      0,   0,  69, 255, 218,  20,   0,   0,   0,   0,   0,   0,  66, 249, 233,  17,   0,   0,   0,
      0,   0,   0, 153, 255, 205,  55,   0,   0,   0,   0,  90, 240, 255,  89,   0,   0,   0,   0,
      0,   0,   0,   0, 170, 255, 255, 191, 149, 156, 211, 255, 255, 116,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 101, 210, 255, 255, 255, 254, 184,  63,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,  49,  77,  72,  37,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

static constexpr unsigned char kIconSettingsAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0, 102, 247,  81,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0, 174, 255, 154,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0, 124, 183,  31,  43, 148, 255, 255, 254, 142,  34,  38, 192, 110,   0,   0,   0,
      0,   0,   0, 186, 255, 255, 255, 255, 168,  72, 174, 255, 255, 255, 255, 168,   0,   0,   0,
      0,   0,   0,  31, 255,  97,  59,  21,   0,   0,   0,  26,  59, 116, 255,  20,   0,   0,   0,
      0,   0,   0,  47, 255,  59,   0,   0, 115, 170, 115,   0,   0,  83, 255,  32,   0,   0,   0,
      0,   0,   0, 157, 255,   0,   0, 210, 222, 149, 222, 210,   0,  32, 255, 138,   0,   0,   0,
      0,  93, 166, 255, 162,   0, 115, 222,   0,   0,   0, 222, 115,   0, 181, 253, 160,  84,   0,
      0, 247, 255, 255,  72,   0, 169, 149,   0,   0,   0, 149, 169,   0,  94, 255, 255, 228,   0,
      0,  74, 145, 253, 168,   0, 115, 222,   0,   0,   0, 222, 115,   0, 187, 245, 138,  67,   0,
      0,   0,   0, 151, 255,  25,   0, 210, 222, 149, 222, 210,   0,  40, 255, 131,   0,   0,   0,
      0,   0,   0,  38, 255,  59,   0,   0, 115, 170, 115,   0,   0,  83, 255,  26,   0,   0,   0,
      0,   0,   0,  38, 255, 115,  83,  35,   0,   0,   0,  41,  83, 132, 255,  26,   0,   0,   0,
      0,   0,   0, 195, 255, 255, 255, 255, 187,  91, 193, 255, 255, 255, 255, 176,   0,   0,   0,
      0,   0,   0, 110, 165,  20,  28, 129, 255, 255, 246, 123,  21,  26, 174,  96,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0, 171, 255, 151,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,  89, 229,  72,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

// Unicode U+26CA (⛊) Shield symbol
static constexpr unsigned char kIconShieldAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0, 170, 255, 252, 255, 255, 255, 255, 255, 255, 255, 255, 255, 252, 255, 154,   0,   0,
      0,   0, 141, 255, 252, 255, 255, 255, 255, 255, 255, 255, 255, 255, 252, 255, 125,   0,   0,
      0,   0, 110, 255, 252, 255, 255, 255, 255, 255, 255, 255, 255, 255, 253, 255,  94,   0,   0,
      0,   0,  81, 255, 253, 255, 255, 255, 255, 255, 255, 255, 255, 255, 254, 255,  67,   0,   0,
      0,   0,  54, 254, 255, 255, 255, 255, 255, 255, 255, 255, 255, 254, 255, 249,  42,   0,   0,
      0,   0,  31, 243, 255, 254, 255, 255, 255, 255, 255, 255, 255, 254, 255, 235,  21,   0,   0,
      0,   0,  12, 226, 255, 254, 255, 255, 255, 255, 255, 255, 255, 253, 255, 216,   4,   0,   0,
      0,   0,   0, 207, 253, 253, 255, 255, 255, 255, 255, 255, 255, 252, 253, 195,   0,   0,   0,
      0,   0,   0, 180, 255, 250, 255, 255, 255, 255, 255, 255, 255, 249, 255, 165,   0,   0,   0,
      0,   0,   0,  38, 222, 255, 252, 255, 255, 255, 255, 255, 251, 255, 214,  31,   0,   0,   0,
      0,   0,   0,   0,  33, 220, 255, 251, 255, 255, 255, 251, 255, 212,  26,   0,   0,   0,   0,
      0,   0,   0,   0,   0,  31, 218, 255, 251, 255, 251, 255, 210,  24,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,  29, 216, 255, 249, 255, 209,  22,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,  26, 207, 255, 200,  20,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,  28, 170,  21,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

static constexpr unsigned char kIconPadlockAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,  62, 192, 228, 201,  77,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 169, 183,  64,   0,  53, 163, 186,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0, 146, 131,   0,  34, 125,  42,   0,  96, 180,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0, 217,   0, 102, 205, 150, 197, 119,   0, 200,  44,   0,   0,   0,   0,   0,
      0,   0,   0,  91, 169,   0, 229,   0,   0,   0, 228,   0, 122, 141,   0,   0, 155,   0,   0,
      0,   0,   0, 122, 134,   0, 249,   0,   0,   0, 203,  44, 109, 142,  36, 209,  77,   0,   0,
      0,   0,   0, 125, 134,   0, 252,   0,   0,   0,  67, 231, 216,  28,   0,   0,   0,   0,   0,
      0,   0,   0, 125, 134,   0, 252,   0,   0,   0,   0,   0,   0,   0,  36, 186,  30,   0,   0,
      0,   0,  77, 242, 253, 209, 255, 209, 209, 209, 209, 209, 209, 208,  97,  55, 195,   0,   0,
      0,   0, 225,  70,  70,  70,  70,  70,  70,  70,  70,  70,  70,  70, 214,  51,   0,   0,   0,
      0,  67, 209,   0,   0,   0,   0, 119, 240, 141,   0,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0,  72, 180,   0, 155, 109,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0, 129, 132,   0,  83, 169,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0,   0, 232,   0, 219,  40,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0,   0, 238,   0, 238,   0,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0,   0, 238,   0, 238,   0,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  70, 209,   0,   0,   0,   0, 194, 228, 209,   0,   0,   0,   0, 185,  99,   0,   0,   0,
      0,  21, 225,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 213,  62,   0,   0,   0,
      0,   0, 112, 226, 228, 228, 228, 228, 228, 228, 228, 228, 228, 228, 134,   0,   0,   0,   0,
};

static constexpr unsigned char kIconPlayAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 122, 218,  70,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 172,  31,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 247, 119,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 255, 212,  65,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 255, 255, 255, 166,  18,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 255, 255, 255, 255, 186,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 255, 255, 255, 186,  29,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 255, 225,  84,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 255, 255, 138,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 143, 255, 255, 190,  42,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0, 129, 234,  88,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

static constexpr unsigned char kIconPauseAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,  27,  47,  21,   0,   0,   0,  18,  47,  31,   0,   0,   0,   0,   0,
      0,   0,   0,   0,  39, 255, 255, 241,   0,   0,   0, 229, 255, 255,  56,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  73, 255, 255, 255,  28,   0,   0, 255, 255, 255,  93,   0,   0,   0,   0,
      0,   0,   0,   0,  44, 255, 255, 248,   0,   0,   0, 238, 255, 255,  63,   0,   0,   0,   0,
      0,   0,   0,   0,   0,  42,  68,  34,   0,   0,   0,  29,  68,  47,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

static constexpr unsigned char kIconStopAlpha[kTopBarIconSize * kTopBarIconSize] = {
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,  22, 165, 191, 191, 191, 191, 191, 191, 191, 169,  32,   0,   0,   0,   0,
      0,   0,   0,   0, 165, 255, 255, 255, 255, 255, 255, 255, 255, 255, 183,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 191, 255, 255, 255, 255, 255, 255, 255, 255, 255, 209,   0,   0,   0,   0,
      0,   0,   0,   0, 169, 255, 255, 255, 255, 255, 255, 255, 255, 255, 189,   0,   0,   0,   0,
      0,   0,   0,   0,  32, 183, 209, 209, 209, 209, 209, 209, 209, 189,  42,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
      0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

struct TopBarIconAtlas {
    bool   ready = false;
    ImVec2 uv_refresh_min{},     uv_refresh_max{};
    ImVec2 uv_settings_min{},    uv_settings_max{};
    ImVec2 uv_shield_min{},      uv_shield_max{};
    ImVec2 uv_padlock_min{},     uv_padlock_max{};
    ImVec2 uv_play_min{},        uv_play_max{};
    ImVec2 uv_pause_min{},       uv_pause_max{};
    ImVec2 uv_stop_min{},        uv_stop_max{};
    ImVec2 uv_instagram_min{},   uv_instagram_max{};
    ImVec2 uv_lock_closed_min{}, uv_lock_closed_max{};
    ImVec2 uv_lock_key_min{},    uv_lock_key_max{};
    ImVec2 uv_lock_open_min{},   uv_lock_open_max{};
};

inline TopBarIconAtlas& top_bar_icon_atlas() {
    static TopBarIconAtlas inst;
    return inst;
}

// Call once after loading fonts and BEFORE ImGui_ImplDX11_NewFrame() builds/uploads the font texture.
inline void bake_top_bar_icons_into_font_atlas(ImFontAtlas* atlas) {
    if (!atlas) return;
    int id_refresh     = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_settings    = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_shield      = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_padlock     = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_play        = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_pause       = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_stop        = atlas->AddCustomRectRegular(kTopBarIconSize, kTopBarIconSize);
    int id_instagram   = atlas->AddCustomRectRegular(kInstagramIconSize, kInstagramIconSize);
    int id_lock_closed = atlas->AddCustomRectRegular(kPadlockIconSize, kPadlockIconSize);
    int id_lock_key    = atlas->AddCustomRectRegular(kPadlockIconSize, kPadlockIconSize);
    int id_lock_open   = atlas->AddCustomRectRegular(kPadlockIconSize, kPadlockIconSize);

    unsigned char* alpha_pixels = nullptr;
    int tex_w = 0, tex_h = 0;
    atlas->GetTexDataAsAlpha8(&alpha_pixels, &tex_w, &tex_h);
    if (!alpha_pixels || tex_w <= 0 || tex_h <= 0) return;

    auto copy_rect = [&](int rect_id, const unsigned char* src, ImVec2& uv0, ImVec2& uv1) {
        const ImFontAtlasCustomRect* r = atlas->GetCustomRectByIndex(rect_id);
        if (!r || !r->IsPacked()) return;
        for (int y = 0; y < kTopBarIconSize; ++y) {
            std::memcpy(
                alpha_pixels + static_cast<size_t>(r->Y + y) * static_cast<size_t>(tex_w) + static_cast<size_t>(r->X),
                src + static_cast<size_t>(y) * static_cast<size_t>(kTopBarIconSize),
                static_cast<size_t>(kTopBarIconSize)
            );
        }
        atlas->CalcCustomRectUV(r, &uv0, &uv1);
    };

    auto& dst = top_bar_icon_atlas();
    copy_rect(id_refresh,  kIconRefreshAlpha,  dst.uv_refresh_min,  dst.uv_refresh_max);
    copy_rect(id_settings, kIconSettingsAlpha, dst.uv_settings_min, dst.uv_settings_max);
    copy_rect(id_shield,   kIconShieldAlpha,   dst.uv_shield_min,   dst.uv_shield_max);
    copy_rect(id_padlock,  kIconPadlockAlpha,  dst.uv_padlock_min,  dst.uv_padlock_max);
    copy_rect(id_play,     kIconPlayAlpha,     dst.uv_play_min,     dst.uv_play_max);
    copy_rect(id_pause,    kIconPauseAlpha,    dst.uv_pause_min,    dst.uv_pause_max);
    copy_rect(id_stop,     kIconStopAlpha,     dst.uv_stop_min,     dst.uv_stop_max);

    // Trigger RGBA32 atlas generation (converting all glyphs + alpha icons), then write full-color RGBA icons
    unsigned char* rgba_pixels = nullptr;
    atlas->GetTexDataAsRGBA32(&rgba_pixels, &tex_w, &tex_h);
    if (rgba_pixels) {
        auto copy_rgba_rect = [&](int rect_id, const uint8_t* src, int sz, ImVec2& uv0, ImVec2& uv1) {
            const ImFontAtlasCustomRect* r = atlas->GetCustomRectByIndex(rect_id);
            if (!r || !r->IsPacked()) return;
            const size_t row_bytes = static_cast<size_t>(sz) * 4;
            for (int y = 0; y < sz; ++y) {
                std::memcpy(
                    rgba_pixels + (static_cast<size_t>(r->Y + y) * static_cast<size_t>(tex_w) + static_cast<size_t>(r->X)) * 4,
                    src + static_cast<size_t>(y) * row_bytes,
                    row_bytes
                );
            }
            atlas->CalcCustomRectUV(r, &uv0, &uv1);
        };

        copy_rgba_rect(id_instagram,   kIconInstagramRGBA,  kInstagramIconSize, dst.uv_instagram_min,   dst.uv_instagram_max);
        copy_rgba_rect(id_lock_closed, kIconLockClosedRGBA, kPadlockIconSize,   dst.uv_lock_closed_min, dst.uv_lock_closed_max);
        copy_rgba_rect(id_lock_key,    kIconLockKeyRGBA,    kPadlockIconSize,   dst.uv_lock_key_min,    dst.uv_lock_key_max);
        copy_rgba_rect(id_lock_open,   kIconLockOpenRGBA,   kPadlockIconSize,   dst.uv_lock_open_min,   dst.uv_lock_open_max);
    }

    dst.ready = true;
}

} // namespace md::ui
