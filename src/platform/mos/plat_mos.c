/*
 * plat_mos.c -- piattaforma MorphOS (PPC nativo, ppc-morphos-gcc + SDK)
 *
 * MorphOS ha la stessa API di AmigaOS 3.x per exec, dos, timer, input e
 * bsdsocket: si riusa plat_os3.c. Cambia solo l'avvio: niente start.s, il
 * caricatore chiama __start (prima funzione del primo oggetto linkato) e
 * l'eseguibile va marcato come nativo con __abox__.
 *
 * NG-nfs-handler -- LGPL-2.1
 * Copyright (C) 2026 VagaPPC (Benedetto Lorello)
 */
#include <exec/types.h>
#include <exec/execbase.h>
#include <dos/dosextens.h>

struct HandlerStartup;
void handler_main(const struct HandlerStartup *hs);

extern struct ExecBase   *SysBase;
extern struct DosLibrary *DOSBase;

ULONG __abox__ = 1;               /* eseguibile PPC nativo */

static int plat_mos_entry(void);

/* Deve restare la prima funzione del file (e plat_mos.o il primo oggetto):
 * -fno-toplevel-reorder nel Makefile */
int __start(char *argstr, int arglen, struct ExecBase *sysbase)
{
    (void)argstr; (void)arglen; (void)sysbase;
    return plat_mos_entry();
}

#define PLAT_OWN_ENTRY
#include "../os3/plat_os3.c"

static int plat_mos_entry(void)
{
    struct Process *me;

    SysBase = *(struct ExecBase **)4;
    me = (struct Process *)FindTask(NULL);
    DOSBase = (struct DosLibrary *)OpenLibrary((CONST_STRPTR)"dos.library", 39);
    if (!DOSBase) {
        /* senza dos non si puo' rispondere al pacchetto: lo si consuma */
        WaitPort(&me->pr_MsgPort);
        GetMsg(&me->pr_MsgPort);
        return 0;
    }
    handler_main(NULL);
    CloseLibrary((struct Library *)DOSBase);
    return 0;
}
