#include <hidd/input.h>

#define CLID_Hidd_Mouse_Android "hidd.mouse.android"

struct mouse_data
{
    InputIrqCallBack_t mouse_callback;
    APTR callbackdata;
};

struct PointerEvent;

void AMouse_ReportEvent(struct mouse_data *data, struct PointerEvent *pkt);
void AMouse_ReportTouch(struct mouse_data *data, struct PointerEvent *pkt);
void AMouse_ReportButton(struct mouse_data *data, UWORD button, UWORD action);
