/* Sampling profiler for the Amiga builds (make PROFILE=1).
 *
 * A CIA timer interrupts the CPU about HOMM2PROFHZ times a second (default 1000); each time the
 * PC of the interrupted code is counted, per 4 bytes of the program's code hunk, per 16 bytes
 * anywhere else (ROM, libraries). prof_exit() writes the counts with the program's code address
 * and the entry points of the OS libraries' functions to a text file, which tools/profmap.py
 * maps to functions (nm of the executable) and to library calls (the NDK's FD files).
 *
 * Controlled by environment variables (SetEnv in the autorun script):
 *   HOMM2PROF    unset: off; "all": from prof_init() to prof_exit(); "zone": only between
 *                prof_begin() and prof_end() (nestable): the frames' work of the map, castle and
 *                battle screens; "focus": only between prof_focus_begin() and prof_focus_end(),
 *                for a one-off look at one part (e.g. the hero test's walk)
 *   HOMM2PROFHZ  the sampling rate (100..5000, default 1000)
 *   HOMM2PROFOUT the dump file (default HOMM2:prof/prof.txt; a second run in the same script
 *                writes prof.txt.2, and so on)
 *
 * Without PROFILE every call compiles to nothing. */
#ifndef H2_PROFILE_H
#define H2_PROFILE_H

#ifdef PROFILE
void prof_init(void);
void prof_begin(void);
void prof_end(void);
void prof_focus_begin(void);
void prof_focus_end(void);
void prof_exit(void);
#else
#define prof_init() ((void)0)
#define prof_begin() ((void)0)
#define prof_end() ((void)0)
#define prof_focus_begin() ((void)0)
#define prof_focus_end() ((void)0)
#define prof_exit() ((void)0)
#endif

#endif
