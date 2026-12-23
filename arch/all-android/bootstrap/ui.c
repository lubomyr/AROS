/*
    Copyright (C) 1995-2014, The AROS Development Team. All rights reserved.
*/

#include <stdarg.h>
#include <stdio.h>

#include "android.h"
#include "bootstrap.h"

void DisplayError(char *fmt, ...)
{
    va_list args;
    jstring str;
    JNIEnv *env = GetJavaEnv();

    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    str = (*env)->NewStringUTF(env, buf);
    (*env)->CallVoidMethod(env, Java_Object, DisplayError_mid, str);
}
