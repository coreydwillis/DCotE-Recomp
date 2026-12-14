// Windows and macOS find a file whatever the case of its name; Linux file systems don't. The game writes the same name
// in more than one way, so a path that is not there is looked up part by part without regard to case.
#include "compat.h"
#include <dirent.h>
#include <strings.h>

void rt_fix_case(char *path, size_t n) {
    (void)n;   // a part never changes its length
    struct stat st;
    if (!*path || lstat(path, &st) == 0) return;
    for (char *part = path; *part;) {
        while (*part == '/') part++;
        if (!*part) return;
        char *end = strchrnul(part, '/'), after = *end;
        *end = 0;
        if (lstat(path, &st) != 0) {
            char first = *part;
            *part = 0;                              // path is now the folder of the part
            DIR *d = opendir(*path ? path : ".");
            *part = first;
            int found = 0;
            for (struct dirent *e; d && !found && (e = readdir(d));)
                if (strlen(e->d_name) == (size_t)(end - part) && !strcasecmp(e->d_name, part)) {
                    memcpy(part, e->d_name, (size_t)(end - part));
                    found = 1;
                }
            if (d) closedir(d);
            if (!found) { *end = after; return; }   // a new file, or no file: the rest stays as it is
        }
        *end = after;
        part = end;
    }
}
