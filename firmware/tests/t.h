/* A very small test framework for code running on the board.
 *
 * Bring-up is done, so the project's failure mode has changed. The bugs left are intermittent
 * and layout-sensitive, and this project has twice declared one fixed on a three-run sample and
 * been wrong. What is needed now is not "it worked when I tried it" but a stated number of
 * trials with a stated failure count, per layer, repeatable after every change.
 *
 * Each suite is its own image so that a failure in one layer cannot take the others with it, and
 * so that a suite links only the layer it tests. The last line a suite prints is machine-readable
 * and is what tools/runtests.py looks for:
 *
 *     RESULT <suite> pass=<n> fail=<m>
 */
#ifndef T_H
#define T_H

void t_begin(const char *suite);

/* One assertion. `name` is printed on failure, and on success only in verbose builds, because a
 * passing suite should be quiet enough to read at a glance. */
void t_check(int ok, const char *name);

/* As t_check, but prints the two values when they differ -- the difference between "a test
 * failed" and knowing why without a rebuild. */
void t_checku(unsigned long got, unsigned long want, const char *name);

/* Record one trial of a repeated test. Call t_soak_end once afterwards to turn the tally into a
 * single pass/fail with the rate printed, so an intermittent fault shows as 3/50 rather than as
 * a suite that sometimes passes. */
void t_soak(int ok);
void t_soak_end(const char *name, unsigned long allowed);

int  t_end(void);   /* prints the RESULT line; returns the failure count */

#endif
