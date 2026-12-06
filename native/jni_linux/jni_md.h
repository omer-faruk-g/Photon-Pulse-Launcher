// jni_md.h — Linux x86-64 (LP64) için JNI platform tanımları. WSL'de Windows JDK'nın jni.h'si kullanılırken
// include/win32 yerine bu klasör eklenir (Linux JDK kurmaya gerek kalmasın). Değerler Linux ABI'si ile aynı.
#ifndef HYBRID_JNI_MD_H
#define HYBRID_JNI_MD_H

#define JNIEXPORT __attribute__((visibility("default")))
#define JNIIMPORT __attribute__((visibility("default")))
#define JNICALL

typedef int jint;
typedef long jlong;  // LP64: 64 bit
typedef signed char jbyte;

#endif
