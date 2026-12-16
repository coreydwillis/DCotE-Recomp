// The multiplayer line on Linux (rt_cocoa_notice): the text drawn into a picture, with no Direct3D, so a test can check it.
// White DejaVu Sans Bold on black at 63% (as cocoa32.m draws it on macOS), lines no wider than max_w pixels.
#pragma once
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include "notice_font.h"

namespace notice_text {
enum { PAD_X = 12, PAD_Y = 6, BACK = 161 };   // 161: 63% of 255

inline const NoticeGlyph &glyph(uint32_t c) {
    size_t i = c >= 32 && c <= 126 ? c - 32 : c >= 160 && c <= 255 ? 95 + (c - 160) : '?' - 32;
    return notice_glyphs[i];
}
// UTF-8 to code points; what is not UTF-8 is read as Latin-1, so nothing is lost
inline std::vector<uint32_t> decode(const char *s) {
    std::vector<uint32_t> out;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        uint32_t c = *p;
        int n = c >= 0xF0 && c < 0xF8 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (c >= 0x80 && c < 0xC0) n = 0;
        int k = 1;
        if (n) {
            c &= 0x3F >> n;
            for (; k <= n && (p[k] & 0xC0) == 0x80; k++) c = c << 6 | (p[k] & 0x3F);
            if (k <= n) { c = *p; k = 1; }
        }
        out.push_back(c == '\t' || c == '\n' || c == '\r' ? ' ' : c);
        p += k;
    }
    return out;
}
inline int width(const std::vector<uint32_t> &t, size_t a, size_t b) {
    int w = 0;
    for (size_t i = a; i < b; i++) w += glyph(t[i]).advance;
    return w;
}
// lines as [begin, end) in t: broken at spaces, a word wider than a line at any letter
inline std::vector<std::pair<size_t, size_t>> wrap(const std::vector<uint32_t> &t, int max_w) {
    std::vector<std::pair<size_t, size_t>> lines;
    size_t i = 0, n = t.size();
    while (i < n) {
        while (i < n && t[i] == ' ') i++;
        if (i == n) break;
        size_t end = i, fit = i;   // fit: the end of the last whole word that fits
        int w = 0;
        while (end < n) {
            int a = glyph(t[end]).advance;
            if (w + a > max_w && end > i) break;
            w += a;
            end++;
            if (end == n || t[end] == ' ') fit = end;
        }
        size_t stop = end == n ? n : fit > i ? fit : end;
        while (stop > i && t[stop - 1] == ' ') stop--;
        lines.push_back({i, stop});
        i = stop;
    }
    return lines;
}
// the picture: ARGB, w by h, top row first. False for no text.
inline bool paint(const char *text, int max_w, std::vector<uint32_t> &px, int &w, int &h) {
    std::vector<uint32_t> t = decode(text ? text : "");
    auto lines = wrap(t, max_w > 40 ? max_w : 40);
    if (lines.empty()) return false;
    int widest = 0;
    for (auto &l : lines) widest = std::max(widest, width(t, l.first, l.second));
    w = widest + 2 * PAD_X;
    h = (int)lines.size() * NOTICE_FONT_LINE + 2 * PAD_Y;
    std::vector<uint8_t> cover((size_t)w * h, 0);
    for (size_t li = 0; li < lines.size(); li++) {
        int lw = width(t, lines[li].first, lines[li].second);
        int pen = PAD_X + (widest - lw) / 2, top = PAD_Y + (int)li * NOTICE_FONT_LINE;
        for (size_t i = lines[li].first; i < lines[li].second; i++) {
            const NoticeGlyph &g = glyph(t[i]);
            for (int y = 0; y < g.h; y++)
                for (int x = 0; x < g.w; x++) {
                    size_t k = (size_t)y * g.w + x;
                    int v = (notice_font_bits[g.at + k / 2] >> (k % 2 ? 0 : 4)) & 15;
                    int X = pen + g.x + x, Y = top + g.y + y;
                    if (v && X >= 0 && X < w && Y >= 0 && Y < h) {
                        uint8_t &c = cover[(size_t)Y * w + X];
                        c = std::max<uint8_t>(c, (uint8_t)(v * 17));
                    }
                }
            pen += g.advance;
        }
    }
    // over the game's picture with source alpha: white at coverage a over black at 63% needs alpha 63% + 37% a and
    // colour a / alpha
    px.resize(cover.size());
    for (size_t i = 0; i < cover.size(); i++) {
        uint32_t a = cover[i], alpha = BACK + a * (255 - BACK) / 255, c = alpha ? a * 255 / alpha : 0;
        px[i] = alpha << 24 | c << 16 | c << 8 | c;
    }
    return true;
}
}   // namespace notice_text
