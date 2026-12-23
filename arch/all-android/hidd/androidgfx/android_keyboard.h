#include <hidd/input.h>

#define CLID_Hidd_Kbd_Android "hidd.kbd.android"

struct kbd_data
{
    InputIrqCallBack_t callback;
    APTR   callbackdata;
    struct Library *keymapbase;
    UBYTE  held;               /* Modifier keys being held down, bit 0 is RAWKEY_LSHIFT */
};

struct KeyEvent;

void AKbd_ReportKey(struct kbd_data *data, struct KeyEvent *e);
void AKbd_ReportChar(struct kbd_data *data, UBYTE c);
