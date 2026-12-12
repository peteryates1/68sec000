#ifndef _ERRNO_H
#define _ERRNO_H
/* Linux's numbers, set by the calls in unistd.h and fcntl.h, and by fopen, from the DOS's errors. */
extern int errno;
#define ENOENT  2
#define EIO     5
#define EBADF   9
#define ENOMEM  12
#define EACCES  13
#define EEXIST  17
#define EINVAL  22
#define EMFILE  24
#define ENOSPC  28
#endif
