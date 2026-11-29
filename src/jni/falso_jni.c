#include "jni/falso_jni.h"
#include "audio/miyoo_audio.h"
#include "platform/miyoo_rumble.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define JNI_VERSION_1_6 0x00010006
#define JNI_OK 0
#define JNI_TRUE 1
#define JNI_FALSE 0

typedef struct {
    uint32_t magic;
    size_t len;
    uint8_t *data;
} FakeByteArray;

typedef struct {
    uint32_t magic;
    char *str;
} FakeString;

#define MAGIC_BYTEARRAY 0x42415252U
#define MAGIC_STRING    0x53545247U

typedef enum {
    M_UNKNOWN = 0,
    M_GWSWAPBUFFERS,
    M_ONEVENT,
    M_ONSOUNDPLAY,
    M_ONSTOPSOUND,
    M_ONUISTATUSCHANGE,
    M_CHANGEUISTATUS,
    M_ONVIBRATE,
    M_FINISHAPP,
    M_GETABSOLUEFILEPATH,
    M_GETGLOPTIONLINEAR,
    M_SAVEGLOPTIONLINEAR,
    M_GETLOCALEID,
    M_GETLANGUAGE,
    M_GETVERSION,
    M_GETPLAYERNAME,
    M_GETPLAYERNAMEBYTE,
    M_ISASSETEXIST,
    M_ISFILEEXIST,
    M_READASSETE,
    M_LOADFILE,
    M_SAVEFILE,
    M_ISNETAVAILABLE,
    M_NETCONNECT,
    M_HIDELOADINGDIALOG,
    M_ONMESSAGE,
    M_REQUESTIAP,
    M_OPENPURCHASEPOPUP,
    M_OPENPURCHASESUCCESS,
    M_SETPURCHASECHANGE,
    M_BLINKSBUTTON,
    M_SETSPEED,
    M_GETGPOINT,
    M_GETPHONEMODEL,
    M_GETPHONENUMBER,
    M_GETPLAYERNUMBERBYTE,
    M_CLEARPLAYERNAME,
    M_NETERRORDIALOG,
    M_NETERRORDIALOGEXCEPTION,
    M_OPENURL,
    M_OPENSTOREWITHPRODUCTID,
    M_PRINTERRORLOG,
    M_HIDE_UI_COMPONENT,
} NativesMethodId;

typedef struct {
    NativesMethodId id;
    const char *name;
    const char *sig;
} MethodMapEntry;

static const MethodMapEntry g_method_map[] = {
    { M_GWSWAPBUFFERS, "GWSwapBuffers", "()V" },
    { M_ONEVENT, "OnEvent", "(I)V" },
    { M_ONSOUNDPLAY, "OnSoundPlay", "(IIZ)V" },
    { M_ONSTOPSOUND, "OnStopSound", "()V" },
    { M_ONUISTATUSCHANGE, "OnUIStatusChange", "(I)V" },
    { M_CHANGEUISTATUS, "changeUIStatus", "(I)V" },
    { M_ONVIBRATE, "OnVibrate", "(I)V" },
    { M_FINISHAPP, "finishApp", "()V" },
    { M_GETABSOLUEFILEPATH, "getAbsolueFilePath", "()Ljava/lang/String;" },
    { M_GETGLOPTIONLINEAR, "getGLOptionLinear", "()I" },
    { M_SAVEGLOPTIONLINEAR, "saveGLOptionLinear", "(I)V" },
    { M_GETLOCALEID, "getLocaleID", "()I" },
    { M_GETLANGUAGE, "getLanguage", "(I)V" },
    { M_GETVERSION, "getVersion", "()Ljava/lang/String;" },
    { M_GETPLAYERNAME, "getPlayerName", "()Ljava/lang/String;" },
    { M_GETPLAYERNAMEBYTE, "getPlayerNameByte", "()[B" },
    { M_ISASSETEXIST, "isAssetExist", "(Ljava/lang/String;)I" },
    { M_ISFILEEXIST, "isFileExist", "(Ljava/lang/String;)I" },
    { M_READASSETE, "readAssete", "(Ljava/lang/String;)[B" },
    { M_LOADFILE, "loadFile", "(Ljava/lang/String;)[B" },
    { M_SAVEFILE, "saveFile", "(Ljava/lang/String;[B)V" },
    { M_ISNETAVAILABLE, "isNetAvailable", "()I" },
    { M_NETCONNECT, "netConnect", "()I" },
    { M_HIDELOADINGDIALOG, "hideLoadingDialog", "()V" },
    { M_ONMESSAGE, "OnMessage", "(Ljava/lang/String;)V" },
    { M_REQUESTIAP, "requestIAP", "(ILjava/lang/String;[B)V" },
    { M_OPENPURCHASEPOPUP, "openPurchasePopup", "(IILjava/lang/String;)V" },
    { M_OPENPURCHASESUCCESS, "openPurchaseSuccess", "()V" },
    { M_SETPURCHASECHANGE, "setPurchaseChange", "(I)V" },
    { M_BLINKSBUTTON, "blinkSButton", "(I)V" },
    { M_SETSPEED, "SetSpeed", "(I)V" },
    { M_GETGPOINT, "getGPoint", "(I)V" },
    { M_GETPHONEMODEL, "getPhoneModel", "()[B" },
    { M_GETPHONENUMBER, "getPhoneNumber", "()[B" },
    { M_GETPLAYERNUMBERBYTE, "getPlayerNumberByte", "()[B" },
    { M_CLEARPLAYERNAME, "clearPlayerName", "()V" },
    { M_NETERRORDIALOG, "NetErrorDialog", "(I)V" },
    { M_NETERRORDIALOGEXCEPTION, "NetErrorDialogException", "(Ljava/lang/String;)V" },
    { M_OPENURL, "openUrl", "(Ljava/lang/String;)V" },
    { M_OPENSTOREWITHPRODUCTID, "openStoreWithProductId", "(Ljava/lang/String;)V" },
    { M_PRINTERRORLOG, "printErrorLog", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Exception;)V" },
    { M_HIDE_UI_COMPONENT, "hideAboutComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hideHelpComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hideMenuComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hideMenuItemComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hidePurchaseComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hideReplyMoveComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "hideTitleComponent", "()V" },
    { M_HIDE_UI_COMPONENT, "trackPageViewDispatch", "(Ljava/lang/String;)V" },
};

static ApkArchive *g_apk = NULL;
static char g_save_dir[512] = "userdata";
static int g_gl_option_linear = 0;

static FakeString *make_fake_string(const char *s) {
    FakeString *fs = (FakeString *)malloc(sizeof(FakeString));
    fs->magic = MAGIC_STRING;
    fs->str = strdup(s ? s : "");
    return fs;
}

static FakeByteArray *make_fake_byte_array(const void *data, size_t len) {
    FakeByteArray *fa = (FakeByteArray *)malloc(sizeof(FakeByteArray));
    fa->magic = MAGIC_BYTEARRAY;
    fa->len = len;
    fa->data = (uint8_t *)malloc(len > 0 ? len : 1);
    if (data && len > 0) memcpy(fa->data, data, len);
    return fa;
}

static const char *get_fake_string_cstr(jstring s) {
    if (!s) return "";
    FakeString *fs = (FakeString *)s;
    if (fs->magic == MAGIC_STRING) return fs->str;
    return (const char *)s;
}

static void build_save_path(char *dst, size_t dst_sz, const char *rel) {
    while (*rel == '/' || *rel == '\\') rel++;
    snprintf(dst, dst_sz, "%s/%s", g_save_dir, rel);
}

static void build_asset_path(char *dst, size_t dst_sz, const char *rel) {
    while (*rel == '/' || *rel == '\\') rel++;
    if (strncmp(rel, "assets/", 7) == 0) {
        snprintf(dst, dst_sz, "%s", rel);
    } else {
        snprintf(dst, dst_sz, "assets/%s", rel);
    }
}

static int atomic_write_file(const char *path, const void *data, size_t len) {
    char tmp[608];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "wb");
    if (!fp) return -1;
    size_t written = len > 0 ? fwrite(data, 1, len, fp) : 0;
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    if (written != len) {
        unlink(tmp);
        return -1;
    }
    return rename(tmp, path);
}

/* Dispatch helpers */
static void dispatch_void(NativesMethodId id, va_list ap) {
    switch (id) {
        case M_GWSWAPBUFFERS:
            break;
        case M_ONSOUNDPLAY: {
            jint snd = va_arg(ap, jint);
            jint vol = va_arg(ap, jint);
            jint loop = va_arg(ap, jint);
            miyoo_audio_play(snd, vol, loop);
            break;
        }
        case M_ONSTOPSOUND:
            miyoo_audio_stop_all();
            break;
        case M_ONEVENT: {
            jint ev = va_arg(ap, jint);
            fprintf(stderr, "[FalsoJNI] OnEvent(%d)\n", ev);
            break;
        }
        case M_ONUISTATUSCHANGE:
        case M_CHANGEUISTATUS: {
            extern void falso_jni_set_ui_status_internal(int st);
            jint st = va_arg(ap, jint);
            falso_jni_set_ui_status_internal(st);
            fprintf(stderr, "[FalsoJNI] UIStatus(%d)\n", st);
            break;
        }
        case M_SAVEFILE: {
            jstring name = va_arg(ap, jstring);
            jbyteArray arr = va_arg(ap, jbyteArray);
            const char *cname = get_fake_string_cstr(name);
            FakeByteArray *fa = (FakeByteArray *)arr;
            if (fa && fa->magic == MAGIC_BYTEARRAY) {
                char path[600];
                build_save_path(path, sizeof(path), cname);
                atomic_write_file(path, fa->data, fa->len);
                fprintf(stderr, "[FalsoJNI] saveFile('%s', %zu bytes)\n", path, fa->len);
            }
            break;
        }
        case M_SAVEGLOPTIONLINEAR:
            g_gl_option_linear = va_arg(ap, jint);
            break;
        case M_FINISHAPP: {
            extern void falso_jni_request_quit_internal(void);
            falso_jni_request_quit_internal();
            fprintf(stderr, "[FalsoJNI] finishApp() called\n");
            break;
        }
        case M_ONVIBRATE: {
            jint ms = va_arg(ap, jint);
            miyoo_rumble_trigger(ms);
            break;
        }
        default:
            break;
    }
}

static jint dispatch_int(NativesMethodId id, va_list ap) {
    switch (id) {
        case M_ISASSETEXIST: {
            jstring name = va_arg(ap, jstring);
            char path[600];
            build_asset_path(path, sizeof(path), get_fake_string_cstr(name));
            return g_apk ? (jint)apk_file_size(g_apk, path) : 0;
        }
        case M_ISFILEEXIST: {
            jstring name = va_arg(ap, jstring);
            char path[600];
            build_save_path(path, sizeof(path), get_fake_string_cstr(name));
            struct stat st;
            return (stat(path, &st) == 0) ? (jint)st.st_size : 0;
        }
        case M_GETGLOPTIONLINEAR:
            return g_gl_option_linear;
        case M_GETLOCALEID:
            return 0; /* English */
        case M_ISNETAVAILABLE:
        case M_NETCONNECT:
            return 0; /* Offline */
        default:
            return 0;
    }
}

static jobject dispatch_object(NativesMethodId id, va_list ap) {
    switch (id) {
        case M_READASSETE: {
            jstring name = va_arg(ap, jstring);
            const char *raw_name = get_fake_string_cstr(name);
            char path[600];
            build_asset_path(path, sizeof(path), raw_name);
            void *buf = NULL;
            size_t sz = 0;
            if (g_apk && apk_read_file(g_apk, path, &buf, &sz) == 0) {
                FakeByteArray *fa = make_fake_byte_array(buf, sz);
                free(buf);
                return fa;
            }
            fprintf(stderr, "[FalsoJNI] readAssete MISS: '%s'\n", path);
            return NULL;
        }
        case M_LOADFILE: {
            jstring name = va_arg(ap, jstring);
            char path[600];
            build_save_path(path, sizeof(path), get_fake_string_cstr(name));
            fprintf(stderr, "[FalsoJNI] loadFile('%s')\n", path);
            FILE *fp = fopen(path, "rb");
            if (!fp) return NULL;
            fseek(fp, 0, SEEK_END);
            long sz = ftell(fp);
            fseek(fp, 0, SEEK_SET);
            if (sz < 0) { fclose(fp); return NULL; }
            void *buf = malloc((size_t)sz + 1);
            if (sz > 0 && fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
                free(buf);
                fclose(fp);
                return NULL;
            }
            fclose(fp);
            FakeByteArray *fa = make_fake_byte_array(buf, (size_t)sz);
            free(buf);
            return fa;
        }
        case M_GETABSOLUEFILEPATH:
            return make_fake_string(g_save_dir);
        case M_GETVERSION:
            return make_fake_string("1.0.2");
        case M_GETPLAYERNAME:
            return make_fake_string("Miyoo");
        case M_GETPLAYERNAMEBYTE:
        case M_GETPHONEMODEL:
        case M_GETPHONENUMBER:
        case M_GETPLAYERNUMBERBYTE:
            return make_fake_byte_array("Miyoo", 5);
        default:
            return NULL;
    }
}

/* JNI Functions */
static jint jni_GetVersion(void *env) { (void)env; return JNI_VERSION_1_6; }
static jclass jni_FindClass(void *env, const char *name) {
    (void)env;
    fprintf(stderr, "[FalsoJNI] FindClass('%s')\n", name ? name : "(null)");
    return (jclass)strdup(name ? name : "Unknown");
}
static jint jni_PushLocalFrame(void *env, jint cap) { (void)env; (void)cap; return JNI_OK; }
static jobject jni_PopLocalFrame(void *env, jobject res) { (void)env; return res; }
static jobject jni_NewGlobalRef(void *env, jobject obj) { (void)env; return obj; }
static void jni_DeleteGlobalRef(void *env, jobject obj) { (void)env; (void)obj; }
static void jni_DeleteLocalRef(void *env, jobject obj) { (void)env; (void)obj; }
static jboolean jni_ExceptionCheck(void *env) { (void)env; return JNI_FALSE; }
static void jni_ExceptionClear(void *env) { (void)env; }

static jmethodID lookup_method(const char *name, const char *sig) {
    for (size_t i = 0; i < sizeof(g_method_map) / sizeof(g_method_map[0]); i++) {
        if (strcmp(g_method_map[i].name, name) == 0 &&
            (!sig || strcmp(g_method_map[i].sig, sig) == 0)) {
            return (jmethodID)(uintptr_t)g_method_map[i].id;
        }
    }
    fprintf(stderr, "[FalsoJNI] WARN: unmapped method '%s' sig '%s'\n",
            name ? name : "", sig ? sig : "");
    return (jmethodID)(uintptr_t)M_UNKNOWN;
}

static jmethodID jni_GetMethodID(void *env, jclass clazz, const char *name, const char *sig) {
    (void)env; (void)clazz;
    return lookup_method(name, sig);
}

static jmethodID jni_GetStaticMethodID(void *env, jclass clazz, const char *name, const char *sig) {
    (void)env; (void)clazz;
    return lookup_method(name, sig);
}

static void jni_CallVoidMethod(void *env, jobject obj, jmethodID mid, ...) {
    (void)env; (void)obj;
    va_list ap; va_start(ap, mid);
    dispatch_void((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
}
static void jni_CallVoidMethodV(void *env, jobject obj, jmethodID mid, va_list ap) {
    (void)env; (void)obj;
    dispatch_void((NativesMethodId)(uintptr_t)mid, ap);
}
static void jni_CallStaticVoidMethod(void *env, jclass clazz, jmethodID mid, ...) {
    (void)env; (void)clazz;
    va_list ap; va_start(ap, mid);
    dispatch_void((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
}
static void jni_CallStaticVoidMethodV(void *env, jclass clazz, jmethodID mid, va_list ap) {
    (void)env; (void)clazz;
    dispatch_void((NativesMethodId)(uintptr_t)mid, ap);
}

static jint jni_CallIntMethod(void *env, jobject obj, jmethodID mid, ...) {
    (void)env; (void)obj;
    va_list ap; va_start(ap, mid);
    jint r = dispatch_int((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
    return r;
}
static jint jni_CallIntMethodV(void *env, jobject obj, jmethodID mid, va_list ap) {
    (void)env; (void)obj;
    return dispatch_int((NativesMethodId)(uintptr_t)mid, ap);
}
static jint jni_CallStaticIntMethod(void *env, jclass clazz, jmethodID mid, ...) {
    (void)env; (void)clazz;
    va_list ap; va_start(ap, mid);
    jint r = dispatch_int((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
    return r;
}
static jint jni_CallStaticIntMethodV(void *env, jclass clazz, jmethodID mid, va_list ap) {
    (void)env; (void)clazz;
    return dispatch_int((NativesMethodId)(uintptr_t)mid, ap);
}

static jobject jni_CallObjectMethod(void *env, jobject obj, jmethodID mid, ...) {
    (void)env; (void)obj;
    va_list ap; va_start(ap, mid);
    jobject r = dispatch_object((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
    return r;
}
static jobject jni_CallObjectMethodV(void *env, jobject obj, jmethodID mid, va_list ap) {
    (void)env; (void)obj;
    return dispatch_object((NativesMethodId)(uintptr_t)mid, ap);
}
static jobject jni_CallStaticObjectMethod(void *env, jclass clazz, jmethodID mid, ...) {
    (void)env; (void)clazz;
    va_list ap; va_start(ap, mid);
    jobject r = dispatch_object((NativesMethodId)(uintptr_t)mid, ap);
    va_end(ap);
    return r;
}
static jobject jni_CallStaticObjectMethodV(void *env, jclass clazz, jmethodID mid, va_list ap) {
    (void)env; (void)clazz;
    return dispatch_object((NativesMethodId)(uintptr_t)mid, ap);
}

static jstring jni_NewStringUTF(void *env, const char *bytes) {
    (void)env;
    return make_fake_string(bytes);
}
static jsize jni_GetStringUTFLength(void *env, jstring s) {
    (void)env;
    return (jsize)strlen(get_fake_string_cstr(s));
}
static const char *jni_GetStringUTFChars(void *env, jstring s, jboolean *isCopy) {
    (void)env;
    if (isCopy) *isCopy = JNI_FALSE;
    return get_fake_string_cstr(s);
}
static void jni_ReleaseStringUTFChars(void *env, jstring s, const char *utf) {
    (void)env; (void)s; (void)utf;
}

static jsize jni_GetArrayLength(void *env, jarray arr) {
    (void)env;
    FakeByteArray *fa = (FakeByteArray *)arr;
    return (fa && fa->magic == MAGIC_BYTEARRAY) ? (jsize)fa->len : 0;
}
static jbyteArray jni_NewByteArray(void *env, jsize len) {
    (void)env;
    return make_fake_byte_array(NULL, (size_t)len);
}
static jbyte *jni_GetByteArrayElements(void *env, jbyteArray arr, jboolean *isCopy) {
    (void)env;
    if (isCopy) *isCopy = JNI_FALSE;
    FakeByteArray *fa = (FakeByteArray *)arr;
    if (fa && fa->magic == MAGIC_BYTEARRAY) return (jbyte *)fa->data;
    return NULL;
}
static void jni_ReleaseByteArrayElements(void *env, jbyteArray arr, jbyte *elems, jint mode) {
    (void)env; (void)arr; (void)elems; (void)mode;
}
static void jni_GetByteArrayRegion(void *env, jbyteArray arr, jsize start, jsize len, jbyte *buf) {
    (void)env;
    FakeByteArray *fa = (FakeByteArray *)arr;
    if (fa && fa->magic == MAGIC_BYTEARRAY && buf && start >= 0 && (size_t)(start + len) <= fa->len) {
        memcpy(buf, fa->data + start, (size_t)len);
    }
}
static void jni_SetByteArrayRegion(void *env, jbyteArray arr, jsize start, jsize len, const jbyte *buf) {
    (void)env;
    FakeByteArray *fa = (FakeByteArray *)arr;
    if (fa && fa->magic == MAGIC_BYTEARRAY && buf && start >= 0 && (size_t)(start + len) <= fa->len) {
        memcpy(fa->data + start, buf, (size_t)len);
    }
}

static jint jni_GetJavaVM(void *env, void **vm) {
    (void)env;
    if (vm) *vm = falso_jni_get_vm();
    return JNI_OK;
}

static void *g_jni_env_table[233];
static const void *g_jni_env_ptr = g_jni_env_table;

static jint vm_DestroyJavaVM(void *vm) { (void)vm; return JNI_OK; }
static jint vm_AttachCurrentThread(void *vm, void **penv, void *args) {
    (void)vm; (void)args;
    if (penv) *penv = (void *)&g_jni_env_ptr;
    return JNI_OK;
}
static jint vm_DetachCurrentThread(void *vm) { (void)vm; return JNI_OK; }
static jint vm_GetEnv(void *vm, void **penv, jint version) {
    (void)vm; (void)version;
    if (penv) *penv = (void *)&g_jni_env_ptr;
    return JNI_OK;
}
static jint vm_AttachCurrentThreadAsDaemon(void *vm, void **penv, void *args) {
    return vm_AttachCurrentThread(vm, penv, args);
}

static void *g_java_vm_table[8] = {
    NULL, NULL, NULL,
    (void *)vm_DestroyJavaVM,
    (void *)vm_AttachCurrentThread,
    (void *)vm_DetachCurrentThread,
    (void *)vm_GetEnv,
    (void *)vm_AttachCurrentThreadAsDaemon
};
static const void *g_java_vm_ptr = g_java_vm_table;

static void *jni_unimplemented(void) {
    fprintf(stderr, "[FalsoJNI] ERROR: unimplemented JNIEnv slot called!\n");
    return NULL;
}

void falso_jni_init(ApkArchive *apk, const char *save_dir) {
    g_apk = apk;
    if (save_dir && *save_dir) {
        snprintf(g_save_dir, sizeof(g_save_dir), "%s", save_dir);
    }
    mkdir(g_save_dir, 0755);

    for (size_t i = 0; i < 233; i++) {
        g_jni_env_table[i] = (void *)jni_unimplemented;
    }

    g_jni_env_table[4]   = (void *)jni_GetVersion;
    g_jni_env_table[6]   = (void *)jni_FindClass;
    g_jni_env_table[17]  = (void *)jni_ExceptionClear;
    g_jni_env_table[19]  = (void *)jni_PushLocalFrame;
    g_jni_env_table[20]  = (void *)jni_PopLocalFrame;
    g_jni_env_table[21]  = (void *)jni_NewGlobalRef;
    g_jni_env_table[22]  = (void *)jni_DeleteGlobalRef;
    g_jni_env_table[23]  = (void *)jni_DeleteLocalRef;
    g_jni_env_table[33]  = (void *)jni_GetMethodID;

    g_jni_env_table[34]  = (void *)jni_CallObjectMethod;
    g_jni_env_table[35]  = (void *)jni_CallObjectMethodV;
    g_jni_env_table[49]  = (void *)jni_CallIntMethod;
    g_jni_env_table[50]  = (void *)jni_CallIntMethodV;
    g_jni_env_table[61]  = (void *)jni_CallVoidMethod;
    g_jni_env_table[62]  = (void *)jni_CallVoidMethodV;

    g_jni_env_table[113] = (void *)jni_GetStaticMethodID;
    g_jni_env_table[114] = (void *)jni_CallStaticObjectMethod;
    g_jni_env_table[115] = (void *)jni_CallStaticObjectMethodV;
    g_jni_env_table[129] = (void *)jni_CallStaticIntMethod;
    g_jni_env_table[130] = (void *)jni_CallStaticIntMethodV;
    g_jni_env_table[141] = (void *)jni_CallStaticVoidMethod;
    g_jni_env_table[142] = (void *)jni_CallStaticVoidMethodV;

    g_jni_env_table[167] = (void *)jni_NewStringUTF;
    g_jni_env_table[168] = (void *)jni_GetStringUTFLength;
    g_jni_env_table[169] = (void *)jni_GetStringUTFChars;
    g_jni_env_table[170] = (void *)jni_ReleaseStringUTFChars;
    g_jni_env_table[171] = (void *)jni_GetArrayLength;
    g_jni_env_table[176] = (void *)jni_NewByteArray;
    g_jni_env_table[184] = (void *)jni_GetByteArrayElements;
    g_jni_env_table[192] = (void *)jni_ReleaseByteArrayElements;
    g_jni_env_table[200] = (void *)jni_GetByteArrayRegion;
    g_jni_env_table[208] = (void *)jni_SetByteArrayRegion;
    g_jni_env_table[219] = (void *)jni_GetJavaVM;
    g_jni_env_table[228] = (void *)jni_ExceptionCheck;
}

void falso_jni_shutdown(void) {
    g_apk = NULL;
}

void *falso_jni_get_vm(void) {
    return (void *)&g_java_vm_ptr;
}

static volatile int g_ui_status = 0;
static volatile int g_quit_flag = 0;

void falso_jni_set_ui_status_internal(int st) {
    g_ui_status = st;
}

int falso_jni_get_ui_status(void) {
    return g_ui_status;
}

void falso_jni_request_quit_internal(void) {
    g_quit_flag = 1;
}

int falso_jni_should_quit(void) {
    return g_quit_flag;
}

void *falso_jni_get_env(void) {
    return (void *)&g_jni_env_ptr;
}
