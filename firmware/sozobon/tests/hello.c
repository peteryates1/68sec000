/* The smallest program hcc can make on the board: no C library yet, only crt0.s and the system
 * call stub dos.s from firmware/hcclib. The `ported` suite compiles, optimises, assembles and links
 * it on the board, checks the program is byte for byte what the host's tools made, and runs it. */
long dos();
char *msg = "hello from hcc, top, jas and ld\n";

_main()
{
	dos(1, 0L, msg, 0L);		/* DOS_PUTS */
	dos(14, 7L, (char *)0, 0L);	/* DOS_EXIT, status 7 */
}
