// vkt_jni_stub.cpp — v7.1 hibrit Vulkan hattı bu platformda derlenmedi (macOS: Apple OpenGL'de GL_EXT_memory_object
// yok; Android: oyun GL çevirmenleri üstünde; ya da derleme makinesinde glslangValidator yoktu). Java tarafı -100'ü
// "desteklenmiyor" olarak görür ve Sodium'un çizimi aynen sürer.
#include <jni.h>

extern "C" {
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktInit(JNIEnv*, jclass, jlong, jstring, jint, jobject) { return -100; }
JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_vktShutdown(JNIEnv*, jclass) {}
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktSprites(JNIEnv*, jclass, jobject, jint, jfloat, jfloat) { return -100; }
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktAtlas(JNIEnv*, jclass, jint, jint, jint) { return -100; }
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktUpload(JNIEnv*, jclass, jlong, jint, jint, jint, jobject, jint, jint, jint) { return -100; }
JNIEXPORT jboolean JNICALL Java_com_hybridengine_NativeBridge_vktRemove(JNIEnv*, jclass, jlong) { return JNI_FALSE; }
JNIEXPORT void JNICALL Java_com_hybridengine_NativeBridge_vktClear(JNIEnv*, jclass) {}
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktFrame(JNIEnv*, jclass, jobject, jint, jint, jboolean) { return -100; }
JNIEXPORT jint JNICALL Java_com_hybridengine_NativeBridge_vktStats(JNIEnv*, jclass, jobject) { return -100; }
}
