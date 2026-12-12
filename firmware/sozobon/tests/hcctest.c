/* A compile test for hcc on the board: tools/runtests.py's `ported` suite compiles this with the
 * board's hcc and compares the assembly with hcctest.s, which a host build of the same hcc made.
 * Not run, only compiled, so it reaches for breadth rather than meaning. K&R C, as hcc wants.
 * The float constants are the ones that caught the nodes.h overlay bug (see the note there). */
#define N 10
#define SQ(x) ((x) * (x))

struct pt { int x, y; long z; char tag[6]; };
union num { long l; int w[2]; char b[4]; };
struct bits { unsigned a:3, b:5, c:8; };

float tenth = 0.1, ten = 10.0, big = 1e10, small = 1e-10;
double half = 0.5;
char *msg = "hello, world\n";
static int table[N] = { 1, 2, 3, 5, 8, 13, 21, 34, 55, 89 };
long lv = 100000L;
unsigned char uc = 200;
int (*fp)();
extern int other();

static int
sum(a, n)
int *a;
register int n;
{
	register int s = 0;

	while (n-- > 0)
		s += *a++;
	return s;
}

long
lmath(a, b)
long a, b;
{
	return a * b + a / b - a % b + (a << 3) - (b >> 2);
}

int
classify(c)
int c;
{
	switch (c) {
	case 'a': case 'e': case 'i': case 'o': case 'u':
		return 1;
	case -1:
		return -1;
	case 1000:
		return 2;
	default:
		return c >= '0' && c <= '9' ? 3 : 0;
	}
}

float
fmath(f, g)
float f, g;
{
	return f * g + f / g - (f > g ? f : g) + 2.5;
}

struct pt *
move(p, dx)
struct pt *p;
int dx;
{
	static struct pt saved;

	saved = *p;
	p->x += dx;
	p->y = SQ(p->x) - p->z;
	p->tag[0] = 'm';
	return &saved;
}

int
main(argc, argv)
int argc;
char **argv;
{
	struct pt p;
	union num u;
	struct bits bf;
	int i, j;
	unsigned k;
	char buf[32], *q;

	p.x = 3; p.y = 4; p.z = lv;
	move(&p, 2);
	u.l = 0x12345678L;
	bf.a = 5; bf.b = u.w[1] & 31; bf.c = uc;
	for (i = 0, j = N - 1; i < j; i++, j--) {
		k = table[i];
		table[i] = table[j];
		table[j] = k;
	}
	for (q = buf, i = 0; msg[i] && q < buf + sizeof buf - 1; i++)
		*q++ = msg[i] ^ (i & 1 ? 0x20 : 0);
	*q = 0;
	fp = classify;
	i = (*fp)(argc > 1 ? argv[1][0] : 'x');
	if (fmath(tenth, ten) < big || half > small)
		i += sum(table, N) + (int)lmath(lv, 7L) + bf.a + bf.c + u.b[3];
	do {
		i >>= 1;
	} while (i > 100 && !(i & 0x40));
	return i == 42 ? other(&p) : (unsigned)k < 3;
}
