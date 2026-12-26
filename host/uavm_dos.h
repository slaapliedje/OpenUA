/* Open Watcom (host/Makefile DOS=1) has no function-like -D and no
 * -include: the same settings as MUSASHI_DEFS and uavm_cb.h, forced in
 * with -fi. */
#define M68K_TRAP_HAS_CALLBACK M68K_OPT_SPECIFY_HANDLER
#define M68K_TRAP_CALLBACK(t)  uavm_trap(t)
#define M68K_EMULATE_040       M68K_OPT_OFF
int uavm_trap(int t);
