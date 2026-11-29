#ifndef FALSO_JNI_H
#define FALSO_JNI_H

#include "apk/apk_reader.h"
#include <stdint.h>

typedef void *jobject;
typedef void *jclass;
typedef void *jstring;
typedef void *jarray;
typedef void *jbyteArray;
typedef void *jmethodID;
typedef void *jfieldID;
typedef int32_t jint;
typedef int64_t jlong;
typedef int8_t  jbyte;
typedef uint8_t jboolean;
typedef uint16_t jchar;
typedef int16_t jshort;
typedef float jfloat;
typedef double jdouble;
typedef jint jsize;

void falso_jni_init(ApkArchive *apk, const char *save_dir);
void falso_jni_shutdown(void);
void *falso_jni_get_vm(void);
void *falso_jni_get_env(void);
int falso_jni_get_ui_status(void);
int falso_jni_should_quit(void);

#endif /* FALSO_JNI_H */
