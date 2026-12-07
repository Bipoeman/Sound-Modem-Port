/* Mode table consistency: GUI names vs HS table, HS ini index mapping. */
#include <stdio.h>
#include <string.h>
#include "UZ7HOStuff.h"
#include "hs_modes.h"

extern char modes_name[modes_count][MODE_NAME_LEN];

static int failures;
#define CHECK(c, ...) do { printf((c) ? "ok:   " : "FAIL: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) failures++; } while (0)

int main(void)
{
	int idx, s, seen[modes_count] = { 0 }, n48 = 0;

	/* Every HS ini index 0..18 maps to a distinct 48 kHz speed whose GUI
	 * name is exactly the HS SoundModem name. */
	for (idx = 0; idx < 19; idx++)
	{
		const hs_mode_t *m;

		s = hs_speed_from_hs_index(idx);
		m = s >= 0 ? hs_mode_for_speed(s) : NULL;
		CHECK(m != NULL && !seen[s], "HS index %2d -> speed %2d (%s)", idx, s, m ? m->name : "?");
		if (!m) continue;
		seen[s] = 1;
		CHECK(strcmp(modes_name[s], m->name) == 0, "  GUI name matches: \"%s\"", modes_name[s]);
		CHECK(strlen(m->name) < MODE_NAME_LEN, "  name fits MODE_NAME_LEN");
		CHECK(m->baud >= 1200 && m->baud <= 19200 && 48000 / m->baud * m->upsample >= 2,
		      "  baud %d with upsample %d has >= 2 samples/bit", m->baud, m->upsample);
	}
	CHECK(hs_speed_from_hs_index(19) == -1, "HS index 19 is unmapped");
	CHECK(hs_speed_from_hs_index(18) == SPEED_RUH24, "user's ini ModemType1=18 is G3RUH 2400");

	/* Standard 12 kHz modes are not 48 kHz and are always available. */
	for (s = 0; s < modes_count; s++)
		if (hs_speed_needs_48k(s)) n48++;
	CHECK(n48 == 19, "19 modes need 48 kHz (got %d)", n48);
	CHECK(!hs_speed_needs_48k(SPEED_1200) && hs_speed_available(SPEED_1200), "AFSK 1200 is a 12 kHz mode");
	CHECK(modes_count == 37, "modes_count is 37");

	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
