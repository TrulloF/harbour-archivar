#ifndef ARCHIVAR_LOCALE_H
#define ARCHIVAR_LOCALE_H

// libarchive converts file names through the C locale. Without a UTF-8 one
// names with umlauts are lost, and the root helper started by devel-su may
// get no LANG at all. Call before the QCoreApplication is made. The J2 has only "xx_XX.utf8" locales (no C.UTF-8).

#include <clocale>
#include <cstdlib>
#include <cstring>
#include <langinfo.h>

inline void ensureUtf8Locale()
{
    setlocale(LC_ALL, "");
    if (strcmp(nl_langinfo(CODESET), "UTF-8") == 0)
        return;
    for (const char* l : { "C.UTF-8", "C.utf8", "de_DE.utf8", "en_GB.utf8", "en_US.utf8" }) {
        if (setlocale(LC_CTYPE, l) && strcmp(nl_langinfo(CODESET), "UTF-8") == 0) {
            // QCoreApplication calls setlocale(LC_ALL, "") again: put it
            // in the environment so that call keeps it
            setenv(getenv("LC_ALL") && *getenv("LC_ALL") ? "LC_ALL" : "LC_CTYPE", l, 1);
            return;
        }
    }
}

#endif
