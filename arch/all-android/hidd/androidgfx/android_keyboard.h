#include <hidd/input.h>

#define CLID_Hidd_Kbd_Android "hidd.kbd.android"

struct kbd_data
{
    InputIrqCallBack_t callback;
    APTR   callbackdata;
};

struct KeyEvent;

void AKbd_ReportKey(struct kbd_data *data, struct KeyEvent *e);
