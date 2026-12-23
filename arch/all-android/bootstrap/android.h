#include <jni.h>

/* The following is for DisplayError() function */
extern JavaVM   *Java_VM;
extern jobject   Java_Object;
extern jmethodID DisplayError_mid;
extern jmethodID HandleExit_mid;

/* Get JNI environment of the current thread */
JNIEnv *GetJavaEnv(void);
