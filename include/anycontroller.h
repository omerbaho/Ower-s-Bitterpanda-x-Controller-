/*
 * AnyController — Use any gamepad on jailbroken PS5
 */

#ifndef ANYCONTROLLER_H
#define ANYCONTROLLER_H

#include <stdint.h>
#include <stdbool.h>

/* What people see. The code, its files on the console and its pairings keep the
 * name of the project that this is a modified version of. */
#define APP_NAME "Ower's Bitterpanda x controller"

#define ANYCONTROLLER_VERSION_MAJOR 0
#define ANYCONTROLLER_VERSION_MINOR 6
#define ANYCONTROLLER_VERSION_PATCH 0
#define ANYCONTROLLER_VERSION_SUFFIX "-panel41"         /* such as "-beta.1", or "" for a final version */

#define POLL_INTERVAL_US  8333  /* ~120Hz */
#define MAX_CONTROLLERS   4

#define ANYCONTROLLER_TEXT_(x) #x
#define ANYCONTROLLER_TEXT(x)  ANYCONTROLLER_TEXT_(x)
#define ANYCONTROLLER_VERSION  ANYCONTROLLER_TEXT(ANYCONTROLLER_VERSION_MAJOR) "." \
                               ANYCONTROLLER_TEXT(ANYCONTROLLER_VERSION_MINOR) "." \
                               ANYCONTROLLER_TEXT(ANYCONTROLLER_VERSION_PATCH) ANYCONTROLLER_VERSION_SUFFIX

/* Versions with a suffix are test versions: they show debug messages on the
 * screen and keep a copy of the PS5's log. Final ones never do. */
#define ANYCONTROLLER_TEST     0      /* no copy of the PS5's own log */

typedef enum {
    CTRL_TYPE_UNKNOWN = 0,
    CTRL_TYPE_SWITCH_PRO,
    CTRL_TYPE_XBOX_ONE,
    CTRL_TYPE_XBOX_360,
    CTRL_TYPE_GENERIC_HID,
    CTRL_TYPE_DS3_USB,
    CTRL_TYPE_NS2_USB,
} ControllerType;

typedef enum {
    CTRL_STATE_DISCONNECTED = 0,
    CTRL_STATE_CONNECTING,
    CTRL_STATE_CONNECTED,
} ControllerState;

#endif /* ANYCONTROLLER_H */
