#ifndef FH_JNI_SHIM_H_
#define FH_JNI_SHIM_H_
/* On Android this is the real JNI. On PC the same "native..." entry points compile as plain C functions
   so the PC menu can call them directly (pass NULL for env and class). */
#ifdef __ANDROID__
#include <jni.h>
#else
typedef void JNIEnv;
typedef void* jclass;
typedef void* jobject;
typedef int jint;
typedef long long jlong;
typedef float jfloat;
typedef unsigned char jboolean;
#ifndef JNIEXPORT
#define JNIEXPORT
#endif
#ifndef JNICALL
#define JNICALL
#endif
#endif
#endif
