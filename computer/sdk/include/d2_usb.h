#ifndef PEKA_USB_H
#define PEKA_USB_H

#include <d2_devices.h>

enum { D2_USB_MAX=4096, D2_USB_EVENT=0, D2_USB_EMPTY=-11, D2_USB_SIZE=-90 };
typedef struct {
    unsigned size,version,handle,generation,op,buffer,input,output;
} d2_usb_request;

/* Событие разъёма. kind равен нулю после отключения */
typedef struct { unsigned port,kind,handle,generation; } d2_usb_change;

/* Ответ заменяет запрос. При успехе результат равен числу байтов ответа */
static inline int d2_usb_io(unsigned handle,unsigned generation,unsigned op,
                            void *data,unsigned input,unsigned output) {
    d2_usb_request r={sizeof(r),1,handle,generation,op,(unsigned)(__UINTPTR_TYPE__)data,input,output};
    return d2_sys(D2_USB,(int)(__UINTPTR_TYPE__)&r);
}

static inline int d2_usb_transfer(const d2_device *d,unsigned op,void *data,unsigned input,unsigned output) {
    return d2_usb_io(d->handle,d->generation,op,data,input,output);
}

static inline int d2_usb_next(d2_usb_change *event) {
    return d2_usb_io(0,0,D2_USB_EVENT,event,0,sizeof(*event));
}

#endif
