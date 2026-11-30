/*
 * NFSPrefs -- MUI_NewObject() and MUI_MakeObject() as real functions
 *
 * They pass their own arguments on the stack as the tag list. That works
 * only in a function of its own: in a separate file, so that gcc cannot
 * inline them into the caller (it did, dropping the arguments: MUI got
 * garbage tags and MorphOS froze or crashed).
 *
 * License: LGPL-2.1
 * Copyright (C) 2026 VagaPPC (Benedetto Lorello)
 */
#include <exec/types.h>
#include <intuition/classusr.h>
#define NO_INLINE_VARARGS
#include <libraries/mui.h>
#include <proto/muimaster_lib.h>
#undef MUI_NewObject
#undef MUI_MakeObject

__attribute__((noinline)) __stdargs Object *MUI_NewObject(CONST_STRPTR cl, Tag tag1, ...)
{
    return MUI_NewObjectA(cl, (struct TagItem *)&tag1);
}

__attribute__((noinline)) __stdargs Object *MUI_MakeObject(LONG type, ...)
{
    return MUI_MakeObjectA(type, (ULONG *)(&type + 1));
}
