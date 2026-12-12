#ifndef _UNISTD_H
#define _UNISTD_H
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
long read(int fd, void *buf, unsigned long n);
long write(int fd, const void *buf, unsigned long n);
long lseek(int fd, long off, int whence);
int  close(int fd);
int  unlink(const char *path);
int  isatty(int fd);
int  getpid(void);
long lread(int fd, void *buf, long n);          /* the Atari dLibs names */
long lwrite(int fd, const void *buf, long n);
#endif
