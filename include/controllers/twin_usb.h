/* The "Twin USB Joystick" adapter for two PlayStation pads, see twin_usb.c. */
#ifndef CONTROLLERS_TWIN_USB_H
#define CONTROLLERS_TWIN_USB_H

#include "../controller.h"

const ControllerDriver *twin_usb_get_driver(void);

#endif
