/* Not part of the Sozobon sources: the Atari <ar.h> that ld, ar, nm and size include when built
 * natively, reconstructed for the board from crossar.h, the cross-build version beside them. The
 * board is big-endian and GCC aligns a long to 2 bytes on the 68000, as Sozobon did, so the longs
 * here land exactly where crossar.h's pairs of shorts do: a 28-byte header. */
#ifndef _AR_H
#define _AR_H

#define ARMAG1	0xff65
#define ARMAG2	0xff66

struct ar_hdr {
	char	ar_name[14];
	long	ar_date;
	char	ar_uid, ar_gid;
	short	ar_mode;
	long	ar_size;
	short	ar_fill;
};

#define ARHSZ	28

#endif
