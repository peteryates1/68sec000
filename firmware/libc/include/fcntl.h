#ifndef _FCNTL_H
#define _FCNTL_H
/* Linux's values. O_BINARY is for code written for the Atari or DOS, where it meant "no newline
 * translation" -- which files here never have. */
#define O_RDONLY  0
#define O_WRONLY  1
#define O_RDWR    2
#define O_CREAT   0100
#define O_TRUNC   01000
#define O_APPEND  02000
#define O_BINARY  0
int open(const char *path, int flags, ...);
int creat(const char *path, int mode);
#endif
