// The text of the settings XMLs inside the game: reading and changing it so that the game's own parser can still read it.
// No use of the runtime, so linux/tests/xml.c can test it alone.
#pragma once
#include "fixes.h"
#include <stdio.h>
#include <string.h>

// the first element of the text (after comments) is <root
static int xml_root_is(const char *t, size_t n, const char *root) {
    size_t i = 0, k = strlen(root);
    while (i + 4 <= n) {
        if (!memcmp(t + i, "<!--", 4)) {
            for (i += 4; i + 3 <= n && memcmp(t + i, "-->", 3); i++) { }
            i += 3;
        } else if (t[i] == '<') return i + 1 + k <= n && !memcmp(t + i + 1, root, k);
        else i++;
    }
    return 0;
}
// Takes text away: a comment of n characters. Spaces would count as text (xml_safe).
static void xml_hide(char *t, size_t n) {
    memset(t, ' ', n);
    if (n >= 7) { memcpy(t, "<!--", 4); memcpy(t + n - 3, "-->", 3); }
}
// 1: the game can read the text. This is its own parser (0x421C50): a line goes into 1024 bytes, and the reader stops at an
// empty one. The characters between two tags go into 256 bytes, without the line ends and the comments, but with the
// spaces; 128 of them before a tag stop the game (int 3 at 0x421C06). The name of a tag goes into 128 bytes.
static int xml_safe(const char *t, size_t size) {
    size_t text = 0, tag = 0, line = 0;
    int in_tag = 0, comment = 0;
    for (size_t i = 0; i < size && t[i]; i++) {
        char ch = t[i];
        if (ch == '\n') { if (i == line) return 0; line = i + 1; continue; }
        if (i - line >= 1022) return 0;
        if (ch == '\r') continue;
        if (comment) {
            if (ch == '-' && i + 1 < size && t[i + 1] == '>') { comment = in_tag = 0; i++; }
        } else if (in_tag) {
            if (ch == '>') { in_tag = 0; text = 0; }
            else if (ch == '!' && !tag) comment = 1;
            else if (!(ch == '/' && !tag) && ++tag >= 128) return 0;
        } else if (ch == '<') {
            if (text >= 128) return 0;
            in_tag = 1;
            tag = 0;
        } else if (++text >= 256) return 0;
    }
    return 1;
}
// Gives the text the length of the game's own: the rest is a comment, in lines. Empty lines get a space.
static int xml_fit(char *t, size_t size, size_t len) {
    size_t line = 0;
    while (size && strchr(" \t\r\n", t[size - 1])) size--;
    if (len > size) {
        xml_hide(t + size, len - size);
        for (size_t i = size + 99; i + 4 < len; i += 100) t[i] = '\n';
    }
    for (size_t i = 0; i < len; i++) {
        if (t[i] != '\n') continue;
        if (i == line) {
            if (!i) { t[i] = ' '; continue; }
            t[i - 1] = ' ';
        }
        line = i + 1;
    }
    return xml_safe(t, len);
}
static char *find_tag(char *at, char *end, const char *tag) {
    size_t n = strlen(tag);
    while (at < end && (at = memchr(at, '<', (size_t)(end - at)))) {
        if (end - at >= 4 && !memcmp(at, "<!--", 4)) {
            for (at += 4; end - at >= 3 && memcmp(at, "-->", 3); at++) { }
            if (end - at < 3) return NULL;
            at += 3;
        } else if ((size_t)(end - at) >= n && !memcmp(at, tag, n)) return at;
        else at++;
    }
    return NULL;
}
static char *find_value(char *start, char *end, const char *tag, size_t *width) {
    char open[48], close[48];
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close, sizeof close, "</%s>", tag);
    char *v = find_tag(start, end, open);
    if (!v) return NULL;
    v += strlen(open);
    char *next = memchr(v, '<', (size_t)(end - v));
    if (!next || (size_t)(end - next) < strlen(close) || memcmp(next, close, strlen(close))) return NULL;
    *width = (size_t)(next - v);
    return v;
}
// The intro videos, in a list for each language: <Video>name.xmv</Video>, and <VideoNoSkip> for one that a key does not
// skip (legal_skip: a key skips it too). When all are skipped the game skips its list itself (coc_enh_skip_intro).
static void skip_intros(char *s, char *end, int skips, int legal_skip) {
    static const struct { int bit; const char *name; } intros[] = {
        {INTRO_LEGAL, "legal"}, {INTRO_BETH_LOGO, "beth_logo"}, {INTRO_HF_LOGO, "hf_logo"},
        {INTRO_WARNING, "warning"}, {INTRO_COC_LOGO, "cocdcote_logo"}};
    static const char *const tags[] = {"Video", "VideoNoSkip"}, *const languages[] = {"", "_french", "_german"};
    for (size_t i = 0; i < sizeof intros / sizeof intros[0]; i++)
        for (int l = 0; l < 3; l++) for (int t = 0; t < 2; t++) {
            char entry[96], with[96], *e = s;
            int skip = (skips & intros[i].bit) != 0;
            if (!skip && !(t == 1 && legal_skip)) continue;
            snprintf(entry, sizeof entry, "<%s>%s%s.xmv</%s>", tags[t], intros[i].name, languages[l], tags[t]);
            snprintf(with, sizeof with, "<Video>%s%s.xmv</Video>", intros[i].name, languages[l]);
            while ((e = find_tag(e, end, entry))) {
                size_t n = skip ? 0 : strlen(with);
                memcpy(e, with, n);
                xml_hide(e + n, strlen(entry) - n);
                e += strlen(entry);
            }
        }
}
