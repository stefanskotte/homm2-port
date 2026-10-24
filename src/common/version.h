/* The release's version, for the AmigaOS Version command ($VER strings) and the credits.
 * One place for the game, the launcher and the converters: change it for a release. */
#ifndef H2_VERSION_H
#define H2_VERSION_H

#define H2_VERSION "0.1"
#define H2_DATE "24.10.2026" /* dd.mm.yyyy, as Version prints it */

/* A program's $VER string: H2_VERSTAG("Heroes2.game") (kept by the linker: used). */
#define H2_VERSTAG(name) \
    static const char h2_verstag[] __attribute__((used)) = "$VER: " name " " H2_VERSION " (" H2_DATE ")"

#endif
