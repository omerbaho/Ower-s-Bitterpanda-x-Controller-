/* What src/trigger_fx.c and the code it puts into a game share. */
#ifndef TRIGGER_FX_SHARED_H
#define TRIGGER_FX_SHARED_H

#include <stdint.h>

#define FX_MAGIC 0x31584654u            /* "TFX1" */

typedef struct {
    uint32_t mode;
    uint8_t  reserved[4], data[48];
} FxTrigger;

typedef struct {                        /* the game's command */
    uint8_t   mask, reserved[7];
    FxTrigger trigger[2];               /* L2, R2 */
} FxCommand;
_Static_assert(sizeof(FxCommand) == 120, "the game's layout");

typedef struct {
    uint32_t magic, on;
    uint8_t  travel[2], pad[2];         /* how far the triggers are pulled */
    uint32_t sets, gets;                /* counted by the game */
    FxTrigger trigger[2];
} FxShared;

#endif /* TRIGGER_FX_SHARED_H */
