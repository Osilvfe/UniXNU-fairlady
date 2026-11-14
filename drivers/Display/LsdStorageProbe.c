#include <sys/param.h>
#include <sys/systm.h>
#include <sys/namei.h>
#include <sys/mount.h>
#include <sys/vnode.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <kern/clock.h>
#include <uuid/uuid.h>
#include "volume-identities.h"

extern volatile unsigned native_ui_passes;
void native_lsd_storage_line(char *, size_t);
void native_lsd_storage_start(void);
#include "LsdStorageProbe.h"
