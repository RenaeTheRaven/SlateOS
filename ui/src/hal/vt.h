/* The text console under the UI: put out of the way, and given back. */
#ifndef CASCADIA_HAL_VT_H
#define CASCADIA_HAL_VT_H

/* KD_GRAPHICS on the foreground console, so fbcon stops drawing (kernel
 * messages, the cursor) over the UI.  0, or -1 if there is no console (the UI
 * still runs; the console may then draw over it). */
int vt_take(void);
/* KD_TEXT again: fbcon redraws the console. Safe to call more than once,
 * and from a separate process (cascadia-ui --restore-console). */
void vt_give_back(void);

#endif
