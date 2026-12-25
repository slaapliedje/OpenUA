/* Shared by the Mac backend's files (ADR-0028); Apple's headers first. */
#ifndef PLATFORM_MAC_TB_H
#define PLATFORM_MAC_TB_H

#include <Multiverse.h>

#define MAC_GW     320
#define MAC_GH     200
#define MAC_SCALE  2		/* the colour window; see mac_scale() */

void      mac_toolbox_init(void);	/* once, before anything draws  */
int       mac_has_color_qd(void);	/* Color QuickDraw (SysEnvirons)  */
int       mac_mono_screen(void);	/* none, or a 1-bit main screen   */
short     mac_scale(void);		/* window pixels per engine pixel */
void      mac_pump(void);		/* the event queue, once a tick  */
WindowPtr mac_window(void);		/* NULL before the display is up */
void      mac_redraw(void);		/* the whole frame again (update) */
void      mac_vbl_poll(void);		/* sound_mac.c: the engine's VBL */

/* input_mac.c: what mac_pump hands it */
void mac_input_key(unsigned char key_code, unsigned char ch, short modifiers);
void mac_input_click(void);

#endif
