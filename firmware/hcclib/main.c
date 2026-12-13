/*
 * Starting and leaving a program. crt0.s calls _main, which splits the command line into argv
 * as the DOS's shell does -- words, or "a quoted phrase" -- calls main(argc, argv), and passes
 * what that returns to exit(). The line comes from DOS_ARGS, whole: the basepage has a copy too,
 * as on the Atari, but cut at 126 characters, which a long ar or ld line passes. There is no
 * program name for argv[0], as on the Atari, so it is "prog". exit() runs the atexit functions,
 * then stdio's cleanup if stdio was used, and leaves through DOS_EXIT, which unwinds to the shell
 * from any depth.
 */

long	dos();

int	errno;
int	(*_clnup)();		/* set by stdio when a stream is opened: flush and close them */

#define NATEXIT	8
static int (*_atex[NATEXIT])();
static int _natex;

#define MAXARGS	64
static char *_argv[MAXARGS + 1];
static char _args[256];		/* the shell's line is 255 characters at most */

_main()
{
	register char *a, *p;
	register int argc;

	a = (char *)dos(8, 0L, (char *)0, 0L);		/* DOS_ARGS */
	p = _args;
	_argv[0] = "prog";
	argc = 1;
	for (;;) {
		while (*a == ' ')
			a++;
		if (*a == 0 || argc >= MAXARGS)
			break;
		_argv[argc++] = p;
		if (*a == '"') {
			a++;
			while (*a && *a != '"')
				*p++ = *a++;
			if (*a == '"')
				a++;
		} else
			while (*a && *a != ' ')
				*p++ = *a++;
		*p++ = 0;	/* the line is under 256 characters, so all of it fits */
	}
	_argv[argc] = 0;
	exit(main(argc, _argv));
}

atexit(f)
int (*f)();
{
	if (_natex >= NATEXIT)
		return -1;
	_atex[_natex++] = f;
	return 0;
}

exit(status)
int status;
{
	while (_natex > 0)
		(*_atex[--_natex])();
	if (_clnup)
		(*_clnup)();
	_exit(status);
}

_exit(status)
int status;
{
	dos(14, (long)status, (char *)0, 0L);
}
