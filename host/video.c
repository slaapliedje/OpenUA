/*
 * The window, keyboard and mouse for the guest (ADR-0027), through SDL2.
 *
 * The guest's frame is kept here as palette indices with the palette
 * beside it, so a palette write recolours the window without new pixels.
 * The window is redrawn at most once a host frame (about 8 ms); a present
 * between two redraws waits for the next.
 *
 * Keys arrive as Atari scancodes with TOS Kbshift bits, from the key's
 * POSITION (a US layout), as a TOS keyboard sends them.
 */
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "m68k.h"
#include "uavm.h"

#define GW 320
#define GH 200

static SDL_Window   *s_win;
static SDL_Renderer *s_ren;
static SDL_Texture  *s_tex;
static int           s_headless;
static uint8_t       s_frame[GW * GH];
static uint8_t       s_pal[256][3];
static int           s_dirty;
static uint32_t      s_last_draw;

int video_init(void)
{
	const char *sc = getenv("UAVM_SCALE");
	int scale = sc != NULL && *sc >= '1' && *sc <= '6' ? *sc - '0' : 0;

	if (s_win != NULL || s_headless)
		return 0;
	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
		fprintf(stderr, "uavm: SDL: %s\n", SDL_GetError());
		return 1;
	}
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
	if (scale == 0) {
		/* the largest whole scale (up to 4) whose window, frame and title
		 * bar included, fits inside the screen's taskbar and docks: at 3
		 * a 1280x800 Windows screen hid the bottom row of buttons */
		SDL_Rect r;

		scale = 3;
		if (SDL_GetDisplayUsableBounds(0, &r) == 0)
			for (scale = 4; scale > 1; scale--)
				if (GW * scale + 16 <= r.w && GH * scale * 6 / 5 + 48 <= r.h)
					break;
	}
	s_win = SDL_CreateWindow("OpenUA", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
	                         GW * scale, GH * scale * 6 / 5, SDL_WINDOW_RESIZABLE);
	if (s_win == NULL) {
		fprintf(stderr, "uavm: SDL window: %s\n", SDL_GetError());
		return 1;
	}
	s_ren = SDL_CreateRenderer(s_win, -1, 0);
	if (s_ren == NULL)
		s_ren = SDL_CreateRenderer(s_win, -1, SDL_RENDERER_SOFTWARE);
	if (s_ren == NULL) {
		fprintf(stderr, "uavm: SDL renderer: %s\n", SDL_GetError());
		return 1;
	}
	/* 320x200 on square pixels is too flat: the machines it was drawn
	 * for showed it on a 4:3 screen, so each pixel is 1.2 times as tall */
	SDL_RenderSetLogicalSize(s_ren, GW, GH * 6 / 5);
	s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_ARGB8888,
	                          SDL_TEXTUREACCESS_STREAMING, GW, GH);
	SDL_ShowCursor(SDL_DISABLE);		/* the engine draws its own */
	s_dirty = 1;
	return 0;
}

static void draw(void)
{
	uint32_t *px;
	int pitch, x, y;
	SDL_Rect dst = { 0, 0, GW, GH * 6 / 5 };

	if (s_tex == NULL)
		return;
	if (SDL_LockTexture(s_tex, NULL, (void **)&px, &pitch) != 0)
		return;
	for (y = 0; y < GH; y++) {
		uint32_t *row = (uint32_t *)((uint8_t *)px + y * pitch);
		const uint8_t *src = s_frame + y * GW;
		for (x = 0; x < GW; x++) {
			const uint8_t *c = s_pal[src[x]];
			row[x] = 0xff000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
		}
	}
	SDL_UnlockTexture(s_tex);
	SDL_SetRenderDrawColor(s_ren, 0, 0, 0, 255);
	SDL_RenderClear(s_ren);
	SDL_RenderCopy(s_ren, s_tex, NULL, &dst);
	SDL_RenderPresent(s_ren);
}

void video_flush(int force)
{
	uint32_t now = host_ms();

	if (!s_dirty || (!force && now - s_last_draw < 8))
		return;
	s_dirty = 0;
	s_last_draw = now;
	draw();
}

void video_present(uint32_t pixels, uint32_t pitch, int y0, int y1)
{
	int y;

	if (y0 < 0) y0 = 0;
	if (y1 > GH) y1 = GH;
	if (pitch < GW)
		return;
	for (y = y0; y < y1; y++)
		if (in_ram(pixels + (uint32_t)y * pitch, GW))
			memcpy(s_frame + y * GW, g_ram + pixels + (uint32_t)y * pitch, GW);
	s_dirty = 1;
	video_flush(0);
}

void video_palette(uint32_t entries, int first, int count, int stride)
{
	int i;

	if (stride < 3)
		stride = 3;
	if (getenv("UAVM_PALTRACE") != NULL)
		fprintf(stderr, "uavm: palette %d+%d stride %d at %08x: %02x%02x%02x\n", first, count,
		        stride, entries, rd8(entries), rd8(entries + 1), rd8(entries + 2));
	for (i = 0; i < count && first + i < 256; i++) {
		uint32_t a = entries + (uint32_t)(i * stride);
		s_pal[first + i][0] = (uint8_t)rd8(a);
		s_pal[first + i][1] = (uint8_t)rd8(a + 1);
		s_pal[first + i][2] = (uint8_t)rd8(a + 2);
	}
	s_dirty = 1;
}

/* The frame as the guest has it (320x200, no aspect correction), as PPM. */
void video_shot(const char *path)
{
	FILE *f = fopen(path, "wb");
	int i;

	if (f == NULL)
		return;
	fprintf(f, "P6\n%d %d\n255\n", GW, GH);
	for (i = 0; i < GW * GH; i++)
		fwrite(s_pal[s_frame[i]], 1, 3, f);
	fclose(f);
	if (getenv("UAVM_RAWSHOT") != NULL) {
		char q[4096];
		snprintf(q, sizeof q, "%s.raw", path);
		if ((f = fopen(q, "wb")) != NULL) {
			fwrite(s_frame, 1, sizeof s_frame, f);
			fwrite(s_pal, 1, sizeof s_pal, f);
			fclose(f);
		}
	}
}

/* --- input ---------------------------------------------------------------- */

#define KB_RING 64
static uint16_t s_ring[KB_RING];		/* kbshift << 8 | scan */
static int      s_head, s_tail;
static int      s_kbshift;
static int      s_mx = GW / 2, s_my = GH / 2, s_btn, s_click;
static int      s_scr_w = GW, s_scr_h = GH;
static uint32_t s_last_pump;

/* SDL scancode -> Atari scancode, by the key's place on a US keyboard */
static uint8_t atari_scan(SDL_Scancode sc)
{
	static const char row_q[] = "qwertyuiop", row_a[] = "asdfghjkl", row_z[] = "zxcvbnm";
	const char *p;

	if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) {
		char c = (char)('a' + (sc - SDL_SCANCODE_A));
		if ((p = strchr(row_q, c)) != NULL) return (uint8_t)(0x10 + (p - row_q));
		if ((p = strchr(row_a, c)) != NULL) return (uint8_t)(0x1e + (p - row_a));
		if ((p = strchr(row_z, c)) != NULL) return (uint8_t)(0x2c + (p - row_z));
	}
	if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_0)
		return (uint8_t)(0x02 + (sc - SDL_SCANCODE_1));
	if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F10)
		return (uint8_t)(0x3b + (sc - SDL_SCANCODE_F1));
	switch (sc) {
	case SDL_SCANCODE_ESCAPE:       return 0x01;
	case SDL_SCANCODE_MINUS:        return 0x0c;
	case SDL_SCANCODE_EQUALS:       return 0x0d;
	case SDL_SCANCODE_BACKSPACE:    return 0x0e;
	case SDL_SCANCODE_TAB:          return 0x0f;
	case SDL_SCANCODE_LEFTBRACKET:  return 0x1a;
	case SDL_SCANCODE_RIGHTBRACKET: return 0x1b;
	case SDL_SCANCODE_RETURN:       return 0x1c;
	case SDL_SCANCODE_SEMICOLON:    return 0x27;
	case SDL_SCANCODE_APOSTROPHE:   return 0x28;
	case SDL_SCANCODE_GRAVE:        return 0x29;
	case SDL_SCANCODE_BACKSLASH:    return 0x2b;
	case SDL_SCANCODE_COMMA:        return 0x33;
	case SDL_SCANCODE_PERIOD:       return 0x34;
	case SDL_SCANCODE_SLASH:        return 0x35;
	case SDL_SCANCODE_SPACE:        return 0x39;
	case SDL_SCANCODE_HOME:         return 0x47;
	case SDL_SCANCODE_UP:           return 0x48;
	case SDL_SCANCODE_LEFT:         return 0x4b;
	case SDL_SCANCODE_RIGHT:        return 0x4d;
	case SDL_SCANCODE_DOWN:         return 0x50;
	case SDL_SCANCODE_INSERT:       return 0x52;
	case SDL_SCANCODE_DELETE:       return 0x53;
	case SDL_SCANCODE_F11:          return 0x61;	/* Undo */
	case SDL_SCANCODE_KP_MINUS:     return 0x4a;
	case SDL_SCANCODE_KP_PLUS:      return 0x4e;
	case SDL_SCANCODE_KP_DIVIDE:    return 0x65;
	case SDL_SCANCODE_KP_MULTIPLY:  return 0x66;
	case SDL_SCANCODE_KP_7:         return 0x67;
	case SDL_SCANCODE_KP_8:         return 0x68;
	case SDL_SCANCODE_KP_9:         return 0x69;
	case SDL_SCANCODE_KP_4:         return 0x6a;
	case SDL_SCANCODE_KP_5:         return 0x6b;
	case SDL_SCANCODE_KP_6:         return 0x6c;
	case SDL_SCANCODE_KP_1:         return 0x6d;
	case SDL_SCANCODE_KP_2:         return 0x6e;
	case SDL_SCANCODE_KP_3:         return 0x6f;
	case SDL_SCANCODE_KP_0:         return 0x70;
	case SDL_SCANCODE_KP_PERIOD:    return 0x71;
	case SDL_SCANCODE_KP_ENTER:     return 0x72;
	default:                        return 0;
	}
}

static int kbshift_of(SDL_Keymod m)
{
	int k = 0;

	if (m & KMOD_RSHIFT) k |= 0x01;
	if (m & KMOD_LSHIFT) k |= 0x02;
	if (m & KMOD_CTRL)   k |= 0x04;
	if (m & (KMOD_ALT | KMOD_GUI)) k |= 0x08;
	if (m & KMOD_CAPS)   k |= 0x10;
	return k;
}

static void mouse_to_game(int x, int y)
{
	/* SDL already maps window positions to the logical 320x240 */
	s_mx = x;
	s_my = y * 5 / 6;
	if (s_mx < 0) s_mx = 0;
	if (s_my < 0) s_my = 0;
	if (s_mx >= s_scr_w) s_mx = s_scr_w - 1;
	if (s_my >= s_scr_h) s_my = s_scr_h - 1;
}

static void handle(const SDL_Event *e)
{
	switch (e->type) {
	case SDL_QUIT:
		g_quit = 1;
		break;
	case SDL_KEYDOWN: {
		uint8_t sc = atari_scan(e->key.keysym.scancode);
		s_kbshift = kbshift_of((SDL_Keymod)e->key.keysym.mod);
		/* F12: a screenshot, the host's own key (the engine never sees
		 * it): $UAVM_SHOT, or uavm-shot.ppm in the game folder (uavm
		 * runs in it) */
		if (e->key.keysym.scancode == SDL_SCANCODE_F12) {
			if (!e->key.repeat)
				video_shot(getenv("UAVM_SHOT") != NULL ? getenv("UAVM_SHOT") : "uavm-shot.ppm");
			break;
		}
		if (sc != 0 && (s_head + 1) % KB_RING != s_tail) {
			s_ring[s_head] = (uint16_t)(s_kbshift << 8 | sc);
			s_head = (s_head + 1) % KB_RING;
		}
		break;
	}
	case SDL_KEYUP:
		s_kbshift = kbshift_of((SDL_Keymod)e->key.keysym.mod);
		break;
	case SDL_MOUSEMOTION:
		mouse_to_game(e->motion.x, e->motion.y);
		break;
	case SDL_MOUSEBUTTONDOWN:
		mouse_to_game(e->button.x, e->button.y);
		s_btn = 1;
		s_click = 1;
		break;
	case SDL_MOUSEBUTTONUP:
		mouse_to_game(e->button.x, e->button.y);
		s_btn = 0;
		break;
	case SDL_WINDOWEVENT:
		if (e->window.event == SDL_WINDOWEVENT_EXPOSED
		 || e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
			s_dirty = 1;
		break;
	default:
		break;
	}
}

/* UAVM_KEYS="ms:Key,ms:Key,...": keys pressed at those times (SDL key
 * names: Return, Escape, a, Up ...), for runs with no one at the keyboard. */
static void scripted_keys(uint32_t now)
{
	static const char *next;
	static int started;
	char name[32];
	unsigned long at;
	int n;

	if (!started) {
		started = 1;
		next = getenv("UAVM_KEYS");
	}
	while (next != NULL && *next && sscanf(next, "%lu:%31[^,]%n", &at, name, &n) == 2) {
		SDL_Scancode sc;
		uint8_t a;

		if (now < at)
			return;
		next += n;
		if (*next == ',')
			next++;
		sc = SDL_GetScancodeFromName(name);
		a = atari_scan(sc);
		if (a != 0 && (s_head + 1) % KB_RING != s_tail) {
			s_ring[s_head] = a;
			s_head = (s_head + 1) % KB_RING;
		}
	}
}

void input_pump(void)
{
	SDL_Event e;
	uint32_t now = host_ms();

	midi_pump();
	scripted_keys(now);

	if (s_win == NULL || now == s_last_pump)
		return;
	s_last_pump = now;
	while (SDL_PollEvent(&e))
		handle(&e);
	if (g_quit)
		m68k_end_timeslice();
}

void host_idle_until(uint32_t ms)
{
	SDL_Event e;
	int32_t wait = (int32_t)(ms - host_ms());

	video_flush(1);
	if (midi_busy() && wait > 2)
		wait = 2;		/* the MIDI port keeps its time */
	if (s_win == NULL) {
		if (wait > 0)
			SDL_Delay((uint32_t)wait);
		return;
	}
	if (wait > 0 && SDL_WaitEventTimeout(&e, wait)) {
		handle(&e);
		while (SDL_PollEvent(&e))
			handle(&e);
	}
}

int32_t input_kb_poll(void)
{
	uint16_t v;

	if (s_tail == s_head)
		return -1;
	v = s_ring[s_tail];
	s_tail = (s_tail + 1) % KB_RING;
	return v;
}

int input_kb_avail(void)   { return (s_head - s_tail + KB_RING) % KB_RING; }
int input_kb_shift(void)   { return s_kbshift; }
int32_t input_mouse_pos(void) { return (int32_t)((uint32_t)s_mx << 16 | (uint16_t)s_my); }
int input_mouse_btn(void)  { return s_btn | (s_click ? 2 : 0); }

int input_mouse_take(void)
{
	int c = s_click;

	s_click = 0;
	return c;
}

void input_init(int w, int h)
{
	s_scr_w = w > 0 ? w : GW;
	s_scr_h = h > 0 ? h : GH;
	s_mx = s_scr_w / 2;
	s_my = s_scr_h / 2;
}
