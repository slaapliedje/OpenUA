/* adlconvert: the command-line tool.
 *
 *   adlconvert info <file> [options]
 *   adlconvert render <file> -o <out.wav> [--rate <Hz>] [--tail <ms>] [options]
 *   adlconvert dump <file> [options]
 *   adlconvert export <file> --target <machine> -o <out> [export options] [options]
 *
 * options: --imf-rate <Hz>, and for XMIDI --bank <file.AD> --song <n> --loops <n>
 *          --ail-build 1991|later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gtl.h"
#include "export.h"
#include "import.h"
#include "render.h"
#include "wav.h"
#include "xmidi.h"

static void usage(void)
{
	fputs("usage: adlconvert info <file> [options]\n"
		"       adlconvert render <file> -o <out.wav> [--rate <Hz>] [--tail <ms>] [options]\n"
		"       adlconvert dump <file> [options]    (the register writes: microseconds, register, value)\n"
		"Reads DOSBox DRO captures (0.1 and 2.0), id Software IMF (.imf at 560 Hz, .wlf at 700 Hz)\n"
		"and Miles XMIDI (.xmi), played as the AIL Ad Lib driver plays it.\n"
		"       adlconvert export <file> --target ste|tt|falcon|amiga -o <out> [export options] [options]\n"
		"options: --imf-rate <Hz>    IMF ticks a second\n"
		"         --bank <file>      the AIL timbre bank (.AD) for an XMIDI file\n"
		"         --song <n>         which song of an XMIDI file, from 0 (default 0)\n"
		"         --loops <n>        times through a loop for ever before stopping (default 1;\n"
		"                            2 for export, so the loop is the warmed-up second time)\n"
		"         --ail-build 1991|later   the AIL Ad Lib driver to play XMIDI as: the 1991 build\n"
		"                            (Ultima VII, Serpent Isle) or the later 2.x one (default)\n"
		"export:  --rate <Hz>        STE/TT 6258 12517 25033 50066; Falcon 12517 25033 50066\n"
		"                            and its codec's 49170 32780 24585 19668 16390;\n"
		"                            Amiga any, as the nearest period (or --period <n>, --ntsc)\n"
		"         --stereo           two channels (Atari)    --bits 16   (Falcon, stereo)\n"
		"         --format adpc|u6pc|8svx|raw|wav   (default adpc; 8svx for the Amiga)\n"
		"         --gain <dB>        fixed gain instead of normalising   --dither\n"
		"         --loop <s> <s>     loop points in seconds   --end <s>  cut a song that ends\n",
		stderr);
	exit(2);
}

static uint8_t *read_file(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	uint8_t *data = NULL;
	long length;

	if (f == NULL)
		return NULL;
	if (fseek(f, 0, SEEK_END) == 0 && (length = ftell(f)) >= 0 && fseek(f, 0, SEEK_SET) == 0
		&& (data = malloc((size_t) length + 1)) != NULL
		&& fread(data, 1, (size_t) length, f) != (size_t) length) {
		free(data);
		data = NULL;
	}
	fclose(f);
	*size = data ? (size_t) length : 0;
	return data;
}

static uint32_t number(const char *option, const char *text)
{
	char *end;
	unsigned long value = strtoul(text, &end, 10);

	if (*text == '\0' || *end != '\0' || value == 0 || value > 1000000) {
		fprintf(stderr, "adlconvert: %s wants a number from 1 to 1000000, not %s\n", option, text);
		exit(2);
	}
	return (uint32_t) value;
}

/* Counts how many of the nine (or eighteen) channels key on at once, at most. */
static int peak_voices(const struct adl_stream *s)
{
	uint8_t keyed[2][9] = { { 0 } };
	int now = 0, peak = 0;

	for (size_t i = 0; i < s->count; i++) {
		const struct adl_write *w = &s->writes[i];
		int bank = w->reg >> 8, reg = w->reg & 0xff;

		if (reg >= 0xb0 && reg <= 0xb8) {
			int on = (w->value & 0x20) != 0;

			now += on - keyed[bank][reg - 0xb0];
			keyed[bank][reg - 0xb0] = (uint8_t) on;
			if (now > peak)
				peak = now;
		}
	}
	return peak;
}

static uint32_t count(const char *option, const char *text)
{
	char *end;
	unsigned long value = strtoul(text, &end, 10);

	if (*text == '\0' || *end != '\0' || value > 1000) {
		fprintf(stderr, "adlconvert: %s wants a number from 0 to 1000, not %s\n", option, text);
		exit(2);
	}
	return (uint32_t) value;
}

static int is_xmidi(const uint8_t *data, size_t size)
{
	if (size < 12 || (memcmp(data, "FORM", 4) != 0 && memcmp(data, "CAT ", 4) != 0))
		return 0;
	for (size_t i = 8; i + 4 <= size && i < 64; i++)
		if (memcmp(data + i, "XMID", 4) == 0)
			return 1;
	return 0;
}

static void print_stream(const char *name, const struct adl_stream *s)
{
	printf("%s: %s, %s, %zu writes, %.3f s, at most %d channels keyed on at once\n", name,
		s->format, adl_chip_name(s->chip), s->count, s->length / 1e6, peak_voices(s));
	if (s->loop_end)
		printf("  loops from %.3f s to %.3f s\n", s->loop_start / 1e6, s->loop_end / 1e6);
}

static void print_report(const struct adl_xmi_report *r)
{
	printf("  %u notes", r->notes);
	if (r->tvfx_notes)
		printf(" (%lu on TVFX timbres)", r->tvfx_notes);
	if (r->whole_bank)
		printf(", no timbre list (the whole bank was installed)");
	if (r->missing_timbres)
		printf(", %u timbres missing from the bank", r->missing_timbres);
	if (r->dropped)
		printf(", %lu notes dropped (OPL3 timbres)", r->dropped);
	putchar('\n');
}

static double seconds(const char *option, const char *text)
{
	char *end;
	double value = strtod(text, &end);

	if (*text == '\0' || *end != '\0' || value < -1000 || value > 100000) {
		fprintf(stderr, "adlconvert: %s wants a number, not %s\n", option, text);
		exit(2);
	}
	return value;
}

/* The machines' sound hardware. */
#define PAL_CLOCK  3546895
#define NTSC_CLOCK 3579545

static const uint32_t ste_rates[] = { 6258, 12517, 25033, 50066, 0 };
/* the Falcon has no 6258 Hz; its codec's rates are 25.175 MHz / 256 / (prescale + 1) */
static const uint32_t falcon_rates[] = { 12517, 25033, 50066, 49170, 32780, 24585, 19668, 16390, 0 };

struct target {
	const char *name;
	const uint32_t *rates;     /* NULL: any, by Paula's period */
	uint32_t rate;
	int bits16;
	int stereo;
	enum adl_pcm_format format;
};

static const struct target targets[] = {
	{ "ste", ste_rates, 12517, 0, 1, ADL_FORMAT_ADPC },
	{ "tt", ste_rates, 12517, 0, 1, ADL_FORMAT_ADPC },
	{ "falcon", falcon_rates, 24585, 1, 1, ADL_FORMAT_ADPC },
	{ "amiga", NULL, 0, 0, 0, ADL_FORMAT_8SVX },
};

static int export_stream(const struct adl_stream *s, const char *target_name, const char *output,
	uint32_t rate, uint32_t period, int ntsc, int stereo, int bits, const char *format_name,
	int dither, int fixed_gain, double gain_db, double loop_start, double loop_end, double end)
{
	static const char *const format_names[] = { "adpc", "u6pc", "8svx", "raw", "wav" };
	const struct target *t = NULL;
	struct adl_export_options o = { 0 };
	struct adl_export e;
	enum adl_pcm_format format;
	char err[256];

	for (size_t i = 0; i < sizeof targets / sizeof targets[0]; i++)
		if (target_name && strcmp(target_name, targets[i].name) == 0)
			t = &targets[i];
	if (t == NULL) {
		fputs("adlconvert: export needs --target ste, tt, falcon or amiga\n", stderr);
		return 2;
	}
	format = t->format;
	if (format_name) {
		size_t i;

		for (i = 0; i < 5 && strcmp(format_name, format_names[i]) != 0; i++)
			;
		if (i == 5) {
			fprintf(stderr, "adlconvert: no format %s (adpc, u6pc, 8svx, raw, wav)\n", format_name);
			return 2;
		}
		format = (enum adl_pcm_format) i;
	}
	if (t->rates) {
		size_t i;

		if (rate == 0)
			rate = t->rate;
		for (i = 0; t->rates[i] && t->rates[i] != rate; i++)
			;
		if (t->rates[i] == 0) {
			fprintf(stderr, "adlconvert: the %s plays", t->name);
			for (i = 0; t->rates[i]; i++)
				fprintf(stderr, " %u", (unsigned) t->rates[i]);
			fputs(" Hz\n", stderr);
			return 2;
		}
		if (period) {
			fputs("adlconvert: --period is for the Amiga\n", stderr);
			return 2;
		}
	} else {
		uint32_t clock = ntsc ? NTSC_CLOCK : PAL_CLOCK;

		/* Paula plays at the clock over the period; DMA reaches no faster than period 124 */
		if (period == 0)
			period = rate ? (uint32_t) ((clock + rate / 2) / rate) : 214;
		if (period < 124 || period > 65535) {
			fprintf(stderr, "adlconvert: Amiga period %u is outside 124 to 65535\n", (unsigned) period);
			return 2;
		}
		rate = (clock + period / 2) / period;
	}
	if (bits == 16 && !t->bits16) {
		fprintf(stderr, "adlconvert: the %s plays 8-bit samples\n", t->name);
		return 2;
	}
	if (stereo && !t->stereo) {
		fprintf(stderr, "adlconvert: the %s export is mono\n", t->name);
		return 2;
	}
	if (bits == 16)
		stereo = 1;   /* the Falcon's 16-bit mode is stereo only */

	o.rate = rate;
	o.channels = stereo ? 2 : 1;
	o.bits = bits;
	o.dither = dither;
	o.normalize = !fixed_gain;
	o.gain_db = gain_db;
	o.tail = 3000000;
	if (loop_end > 0) {
		o.loop_start = (uint64_t) (loop_start * 1e6 + 0.5);
		o.loop_end = (uint64_t) (loop_end * 1e6 + 0.5);
	}
	if (end > 0)
		o.end = (uint64_t) (end * 1e6 + 0.5);
	if (!adl_export(s, &o, &e, err, sizeof err)) {
		fprintf(stderr, "adlconvert: %s\n", err);
		return 1;
	}
	if (!adl_export_write(output, &e, format, err, sizeof err)) {
		fprintf(stderr, "adlconvert: %s\n", err);
		adl_export_free(&e);
		return 1;
	}
	printf("%s: %s, %s, %u Hz", output, t->name, format_names[format], (unsigned) e.rate);
	if (!t->rates)
		printf(" (period %u %s)", (unsigned) period, ntsc ? "NTSC" : "PAL");
	printf(", %d-bit %s, %.3f s, %zu bytes\n", e.bits, e.channels == 2 ? "stereo" : "mono",
		(double) e.frames / e.rate, e.frames * (size_t) e.channels * (size_t) (e.bits / 8));
	if (e.loop_end)
		printf("  loops from sample %zu to %zu (%.3f s to %.3f s)\n", e.loop_start, e.loop_end,
			(double) e.loop_start / e.rate, (double) e.loop_end / e.rate);
	else
		printf("  does not loop\n");
	printf("  gain %+.1f dB", e.gain_db);
	if (e.clipped)
		printf(", %zu samples clipped", e.clipped);
	putchar('\n');
	adl_export_free(&e);
	return 0;
}

int main(int argc, char **argv)
{
	struct adl_import_options options = { 0 };
	struct adl_xmi_options xmi_options = { 1, 0, ADL_AIL_LATER };
	const char *command, *input = NULL, *output = NULL, *bank_path = NULL;
	uint32_t rate = 49716, tail_ms = 1000;
	long song = -1;
	const char *target = NULL, *format = NULL;
	uint32_t out_rate = 0, period = 0;
	int ntsc = 0, stereo = 0, bits = 8, dither = 0, fixed_gain = 0, loops_given = 0;
	double gain_db = 0, loop_start = 0, loop_end = 0, end = 0;
	struct adl_stream s;
	char err[256];
	uint8_t *data;
	size_t size;
	int ok;

	if (argc < 3)
		usage();
	command = argv[1];
	for (int i = 2; i < argc; i++) {
		if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
			output = argv[++i];
		else if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc)
			rate = out_rate = number(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--tail") == 0 && i + 1 < argc)
			tail_ms = number(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--imf-rate") == 0 && i + 1 < argc)
			options.imf_rate = number(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--bank") == 0 && i + 1 < argc)
			bank_path = argv[++i];
		else if (strcmp(argv[i], "--song") == 0 && i + 1 < argc)
			song = count(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--loops") == 0 && i + 1 < argc)
			xmi_options.loops = number(argv[i], argv[i + 1]), i++, loops_given = 1;
		else if (strcmp(argv[i], "--ail-build") == 0 && i + 1 < argc) {
			i++;
			if (strcmp(argv[i], "1991") == 0)
				xmi_options.build = ADL_AIL_1991;
			else if (strcmp(argv[i], "later") == 0)
				xmi_options.build = ADL_AIL_LATER;
			else
				usage();
		} else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc)
			target = argv[++i];
		else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc)
			format = argv[++i];
		else if (strcmp(argv[i], "--period") == 0 && i + 1 < argc)
			period = number(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--ntsc") == 0)
			ntsc = 1;
		else if (strcmp(argv[i], "--stereo") == 0)
			stereo = 1;
		else if (strcmp(argv[i], "--bits") == 0 && i + 1 < argc)
			bits = (int) number(argv[i], argv[i + 1]), i++;
		else if (strcmp(argv[i], "--dither") == 0)
			dither = 1;
		else if (strcmp(argv[i], "--gain") == 0 && i + 1 < argc)
			gain_db = seconds(argv[i], argv[i + 1]), i++, fixed_gain = 1;
		else if (strcmp(argv[i], "--loop") == 0 && i + 2 < argc)
			loop_start = seconds(argv[i], argv[i + 1]), loop_end = seconds(argv[i], argv[i + 2]), i += 2;
		else if (strcmp(argv[i], "--end") == 0 && i + 1 < argc)
			end = seconds(argv[i], argv[i + 1]), i++;
		else if (argv[i][0] != '-' && input == NULL)
			input = argv[i];
		else
			usage();
	}
	if (input == NULL)
		usage();
	if (strcmp(command, "info") != 0 && strcmp(command, "render") != 0
		&& strcmp(command, "dump") != 0 && strcmp(command, "export") != 0)
		usage();
	if (bits != 8 && bits != 16)
		usage();
	if (loop_end != 0 && (loop_start < 0 || loop_end <= loop_start))
		usage();
	/* an export loops the second time round, which the first has warmed up */
	if (strcmp(command, "export") == 0 && !loops_given)
		xmi_options.loops = 2;
	if ((data = read_file(input, &size)) == NULL) {
		perror(input);
		return 1;
	}

	if (is_xmidi(data, size)) {
		struct adl_xmi xmi;
		struct adl_gtl bank;
		struct adl_xmi_report report;
		uint8_t *bank_data;
		size_t bank_size;

		if (bank_path == NULL) {
			fprintf(stderr, "adlconvert: %s is XMIDI: name its timbre bank with --bank\n", input);
			return 2;
		}
		if ((bank_data = read_file(bank_path, &bank_size)) == NULL) {
			perror(bank_path);
			return 1;
		}
		ok = adl_gtl_parse(bank_data, bank_size, &bank, err, sizeof err);
		free(bank_data);
		if (!ok) {
			fprintf(stderr, "adlconvert: %s: %s\n", bank_path, err);
			return 1;
		}
		ok = adl_xmi_parse(data, size, &xmi, err, sizeof err);
		free(data);
		if (!ok) {
			fprintf(stderr, "adlconvert: %s: %s\n", input, err);
			return 1;
		}
		if (strcmp(command, "info") == 0 && song < 0) {
			printf("%s: XMIDI, %zu song%s\n", input, xmi.count, xmi.count == 1 ? "" : "s");
			for (size_t i = 0; i < xmi.count; i++) {
				char name[32];

				snprintf(name, sizeof name, "song %zu", i);
				if (!adl_xmi_play(&xmi.songs[i], &bank, &xmi_options, &s, &report, err, sizeof err))
					printf("%s: %s\n", name, err);
				else {
					print_stream(name, &s);
					print_report(&report);
				}
				adl_stream_free(&s);
			}
			adl_xmi_free(&xmi);
			adl_gtl_free(&bank);
			return 0;
		}
		if (song < 0)
			song = 0;
		if ((size_t) song >= xmi.count) {
			fprintf(stderr, "adlconvert: %s holds %zu songs, from 0\n", input, xmi.count);
			return 1;
		}
		ok = adl_xmi_play(&xmi.songs[song], &bank, &xmi_options, &s, &report, err, sizeof err);
		adl_xmi_free(&xmi);
		adl_gtl_free(&bank);
		if (!ok) {
			fprintf(stderr, "adlconvert: %s song %ld: %s\n", input, song, err);
			adl_stream_free(&s);
			return 1;
		}
		if (strcmp(command, "info") == 0) {
			print_stream(input, &s);
			print_report(&report);
			adl_stream_free(&s);
			return 0;
		}
	} else {
		ok = adl_import(input, data, size, &options, &s, err, sizeof err);
		free(data);
		if (!ok) {
			fprintf(stderr, "adlconvert: %s: %s\n", input, err);
			adl_stream_free(&s);
			return 1;
		}
	}

	if (strcmp(command, "info") == 0) {
		print_stream(input, &s);
	} else if (strcmp(command, "dump") == 0) {
		for (size_t i = 0; i < s.count; i++)
			printf("%llu %03x %02x\n", (unsigned long long) s.writes[i].time, s.writes[i].reg,
				s.writes[i].value);
	} else if (strcmp(command, "export") == 0) {
		int status;

		if (output == NULL)
			usage();
		status = export_stream(&s, target, output, out_rate, period, ntsc, stereo, bits, format,
			dither, fixed_gain, gain_db, loop_start, loop_end, end);
		adl_stream_free(&s);
		return status;
	} else {
		struct adl_pcm pcm;

		if (output == NULL)
			usage();
		if (!adl_render(&s, rate, (uint64_t) tail_ms * 1000, &pcm)) {
			fputs("adlconvert: out of memory\n", stderr);
			return 1;
		}
		if (!adl_write_wav(output, &pcm)) {
			perror(output);
			return 1;
		}
		printf("%s: %zu frames at %u Hz\n", output, pcm.frames, (unsigned) rate);
		adl_pcm_free(&pcm);
	}
	adl_stream_free(&s);
	return 0;
}
