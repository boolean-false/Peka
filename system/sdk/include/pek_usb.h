#ifndef PEKOS_USB_H
#define PEKOS_USB_H

#include <d2_os.h>
#include <d2_usb.h>
#include <string.h>

/* При port=0 выбираем первый подходящий разъём */
static inline int pek_usb_find(const char *protocol,unsigned port,d2_device *device) {
    for (unsigned i=0;!d2_request(D2_ENUM,i,0,0,device,0,sizeof(*device));i++) {
        if (device->kind!=D2_DEV_USB || !device->caps || (port && port!=device->value)) continue;
        d2_info info;
        if (!protocol || (!d2_describe(device->handle,&info) && !strcmp(info.model,protocol))) return 0;
    }
    return -19;
}

static inline int pek_usb_call(const d2_device *d,unsigned op,void *buf,unsigned input,unsigned output) {
    return d2_request(D2_USB_IO,d->handle,d->generation,op,buf,input,output);
}

static inline int pek_usb_next(d2_usb_change *event) {
    return d2_request(D2_USB_IO,0,0,D2_USB_EVENT,event,0,sizeof(*event));
}

#endif
