// The changes of the settings XML (CoC-Recomp/xmltext.h), on a text with the layout of the game's lists of intro videos.
// A build once blanked two videos with spaces: 133 characters between two tags, and the game stopped at each start.
#include "../../../../CoC-Recomp/xmltext.h"
#include <stdlib.h>

static int failed;
static void check(int ok, const char *what) { if (!ok) { failed++; printf("FAILED: %s\n", what); } }

static size_t sample(char *t) {
    static const char *const lang[][2] = {{"ENGLISH", ""}, {"FRENCH", "_french"}, {"GERMAN", "_german"}}, in[] = "                       ";
    size_t n = (size_t)sprintf(t, "<DCoTESettings>\r\n");
    for (int i = 0; i < 3; i++) {
        const char *l = lang[i][1];
        n += (size_t)sprintf(t + n, "    <%s>\r\n            <Videos>\r\n", lang[i][0]);
        n += (size_t)sprintf(t + n, "%s<VideoNoSkip>legal%s.xmv</VideoNoSkip>\r\n%s<Video>beth_logo.xmv</Video>\r\n%s<Video>hf_logo.xmv</Video>\r\n", in, l, in, in);
        n += (size_t)sprintf(t + n, "%s<Video>warning%s.xmv</Video>\r\n%s<Video>cocdcote_logo%s.xmv</Video>\r\n            </Videos>\r\n    </%s>\r\n", in, l, in, l, lang[i][0]);
    }
    return n + (size_t)sprintf(t + n, "    <GodMode>0</GodMode>\r\n</DCoTESettings>\r\n");
}

int main(void) {
    static char own[8192], t[8192];
    size_t n = sample(own);
    check(xml_safe(own, n), "the game's own text is readable");

    // the old way: spaces in place of the first two videos
    memcpy(t, own, n);
    char *a = strstr(t, "<VideoNoSkip>"), *b = strstr(t, "                       <Video>hf_logo");
    for (; a < b; a++) if (*a != '\r' && *a != '\n') *a = ' ';
    check(!xml_safe(t, n), "spaces in place of two videos stop the game");

    for (int skips = 0; skips < INTRO_ALL; skips++) for (int legal = 0; legal < 2; legal++) {
        char what[80];
        memcpy(t, own, n);
        skip_intros(t, t + n, skips, legal);
        snprintf(what, sizeof what, "readable with the videos 0x%x skipped, legal_skip %d", skips, legal);
        check(xml_safe(t, n) && strlen(t) == n && xml_root_is(t, n, "DCoTESettings"), what);
        check(!find_tag(t, t + n, "<Video>beth_logo.xmv") == !!(skips & INTRO_BETH_LOGO), "the video is skipped only when chosen");
        check(!!find_tag(t, t + n, "<Video>legal_german.xmv</Video>") == (legal && !(skips & INTRO_LEGAL)), "a key skips the legal video");
        size_t width = 0;
        check(find_value(t, t + n, "GodMode", &width) && width == 1, "the rest is still there");
    }
    // a shorter text of a mod, with every amount of padding
    for (size_t len = n; len < n + 5000; len++) {
        memcpy(t, own, n);
        if (!xml_fit(t, n, len) || find_tag(t, t + len, "</DCoTESettings>") != strstr(own, "</DCoTESettings>") - own + t) { check(0, "readable after padding"); break; }
    }
    char gap[400];
    for (int k = 127; k < 129; k++) {
        int m = snprintf(gap, sizeof gap, "<A>%*s<B>", k, "");
        check(xml_safe(gap, (size_t)m) == (k < 128), "the limit is 128 characters");
    }
    check(!xml_safe("<A>\n\n</A>", 9), "an empty line ends the game's reading");
    printf(failed ? "settings XML: %d checks failed\n" : "settings XML: passed\n", failed);
    return failed != 0;
}
