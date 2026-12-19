/* nx_jni.c — JNI-клей: NativeBridge ↔ нативный движок. */
#include <jni.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>

#include "ncx.h"
#include "nx_aot.h"

static JavaVM *g_jvm = NULL;
static jobject g_progress = NULL;       /* GlobalRef ProgressHandler */
static jmethodID g_progress_mid = NULL; /* onProgress(IILjava/lang/String;)V */

static void jni_progress(int stage, int pct, const char *msg) {
    if (!g_jvm || !g_progress) return;
    JNIEnv *env = NULL;
    int attached = 0;
    if ((*g_jvm)->GetEnv(g_jvm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*g_jvm)->AttachCurrentThread(g_jvm, &env, NULL) != 0) return;
        attached = 1;
    }
    jstring jmsg = (*env)->NewStringUTF(env, msg ? msg : "");
    (*env)->CallVoidMethod(env, g_progress, g_progress_mid, stage, pct, jmsg);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (jmsg) (*env)->DeleteLocalRef(env, jmsg);
    if (attached) (*g_jvm)->DetachCurrentThread(g_jvm);
}

JNIEXPORT jint JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void)reserved;
    g_jvm = vm;
    ncx_set_progress(jni_progress);
    return JNI_VERSION_1_6;
}

static const char *JSTR(JNIEnv *env, jstring s, char *buf, int cap) {
    buf[0] = 0;
    if (!s) return buf;
    const char *utf = (*env)->GetStringUTFChars(env, s, NULL);
    if (utf) {
        snprintf(buf, (size_t)cap, "%s", utf);
        (*env)->ReleaseStringUTFChars(env, s, utf);
    }
    return buf;
}

/* ——— NativeBridge methods ——— */

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeInit(JNIEnv *env, jclass cls, jstring jdir) {
    (void)cls;
    char dir[512];
    JSTR(env, jdir, dir, sizeof(dir));
    ncx_init(dir);
    char out[4096];
    ncx_diag_json(out, sizeof(out));
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeDiag(JNIEnv *env, jclass cls) {
    (void)cls;
    char out[4096];
    ncx_diag_json(out, sizeof(out));
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeClassify(JNIEnv *env, jclass cls, jstring jpath) {
    (void)cls;
    char path[600];
    JSTR(env, jpath, path, sizeof(path));
    return ncx_classify(path, NULL, 0);
}

JNIEXPORT void JNICALL
Java_com_nativecorex86_NativeBridge_nativeSetProgressHandler(JNIEnv *env, jclass cls, jobject h) {
    (void)cls;
    if (g_progress) {
        (*env)->DeleteGlobalRef(env, g_progress);
        g_progress = NULL;
        g_progress_mid = NULL;
    }
    if (h) {
        g_progress = (*env)->NewGlobalRef(env, h);
        jclass clsH = (*env)->FindClass(env, "com/nativecorex86/NativeBridge$ProgressHandler");
        if (clsH) {
            g_progress_mid = (*env)->GetMethodID(env, clsH, "onProgress", "(IILjava/lang/String;)V");
            (*env)->DeleteLocalRef(env, clsH);
        }
        ncx_set_progress(jni_progress);
    }
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativePrepare(JNIEnv *env, jclass cls,
                                                  jint kind, jstring jsrc, jstring jopts) {
    (void)cls;
    char src[600], opts[4096];
    JSTR(env, jsrc, src, sizeof(src));
    JSTR(env, jopts, opts, sizeof(opts));
    ncx_prepare((int)kind, src, opts);
    return (*env)->NewStringUTF(env, ncx_prepare_result());
}

JNIEXPORT jlong JNICALL
Java_com_nativecorex86_NativeBridge_nativeLaunch(JNIEnv *env, jclass cls,
                                                 jint mode, jstring jsrc, jstring jopts) {
    (void)cls;
    char src[600], opts[4096];
    JSTR(env, jsrc, src, sizeof(src));
    JSTR(env, jopts, opts, sizeof(opts));
    return (jlong)ncx_launch((int)mode, src, opts);
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeSendKey(JNIEnv *env, jclass cls, jstring jkey) {
    (void)cls;
    char key[128];
    JSTR(env, jkey, key, sizeof(key));
    char err[512] = "";
    int r = -1;
    /* QMP-канал (VM): команда быстро падает, если сокет не подключён */
    r = ncx_qmp_sendkey(key, err, sizeof(err));
    /* всегда дублируем в FIFO-канал (контейнер/X-бэкенд читает его) */
    int r2 = ncx_input_push(key);
    return (r == 0 || r2 == 0) ? 0 : -1;
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeMouseMode(JNIEnv *env, jclass cls, jboolean direct) {
    (void)env; (void)cls;
    /* прямой клик = абсолютные координаты (QMP input-send-event abs) */
    static int last_x = 512, last_y = 300;
    if (direct) return ncx_qmp_input_mouse(0, last_x, last_y, 0);
    return ncx_qmp_input_mouse(1, 0, 0, 0);
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeSnapshot(JNIEnv *env, jclass cls,
                                                   jboolean save, jstring jname) {
    (void)cls;
    char name[128];
    JSTR(env, jname, name, sizeof(name));
    char out[1024];
    ncx_snapshot(save ? 1 : 0, name, out, sizeof(out));
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeStatus(JNIEnv *env, jclass cls) {
    (void)cls;
    char out[8192];
    ncx_status_json(out, sizeof(out));
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeStop(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return ncx_stop();
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeSetFlags(JNIEnv *env, jclass cls, jstring jjson) {
    (void)cls;
    char json[4096];
    JSTR(env, jjson, json, sizeof(json));
    return ncx_set_flags(json);
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeFbInfo(JNIEnv *env, jclass cls) {
    (void)cls;
    const ncx_fb_meta_t *m = ncx_fb_meta();
    char out[256];
    if (!m) { out[0] = 0; return (*env)->NewStringUTF(env, out); }
    snprintf(out, sizeof(out), "{\"w\":%u,\"h\":%u,\"format\":\"rgb565\",\"frame\":%u}",
             m->w, m->h, m->frame_id);
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL
Java_com_nativecorex86_NativeBridge_nativeAotPrecompile(JNIEnv *env, jclass cls, jstring jpath) {
    (void)cls;
    char path[1024];
    JSTR(env, jpath, path, sizeof(path));
    char aotdir[1100];
    snprintf(aotdir, sizeof(aotdir), "%s/engine/aot", ncx_data_dir());
    ncx_mkdirs(aotdir);
    aot_stats_t st;
    int rc = ncx_aot_precompile(path, aotdir, &st);
    char out[320];
    snprintf(out, sizeof(out),
             "{\"ok\":%s,\"translated\":%d,\"unsupported\":%d,"
             "\"x86_bytes\":%lld,\"arm_bytes\":%lld,\"cache\":\"%s\"}",
             rc == 0 ? "true" : "false", st.translated, st.unsupported,
             (long long)st.x86_bytes, (long long)st.arm_bytes, aotdir);
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jint JNICALL
Java_com_nativecorex86_NativeBridge_nativeFbRender(JNIEnv *env, jclass cls, jintArray jarr) {
    (void)cls;
    if (!jarr) return -1;
    jsize n = (*env)->GetArrayLength(env, jarr);
    jint *pix = (*env)->GetIntArrayElements(env, jarr, NULL);
    if (!pix) return -1;
    int r = ncx_fb_render_argb((int *)pix, (int)n);
    (*env)->ReleaseIntArrayElements(env, jarr, pix, 0);
    return r;
}
