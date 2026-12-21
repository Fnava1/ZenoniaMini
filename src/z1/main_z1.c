#include "apk/apk_reader.h"
#include "audio/miyoo_audio.h"
#include "gles/gles1_shim.h"
#include "jni/falso_jni.h"
#include "loader/bionic_bridge.h"
#include "loader/so_loader.h"
#include "platform/miyoo_fb.h"
#include "platform/miyoo_input.h"
#include "platform/miyoo_rumble.h"
#include "z1/miyoo_hud_badges_z1.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>

static volatile sig_atomic_t g_quit_requested = 0;

static void term_handler(int sig) {
    (void)sig;
    g_quit_requested = 1;
}

static uintptr_t g_mod_bias = 0;
static uintptr_t g_mod_end = 0;

static void crash_handler(int sig, siginfo_t *info, void *uctx) {
    ucontext_t *uc = (ucontext_t *)uctx;
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.arm_pc;
    uintptr_t lr = (uintptr_t)uc->uc_mcontext.arm_lr;
    uintptr_t sp = (uintptr_t)uc->uc_mcontext.arm_sp;
    fprintf(stderr,
            "\n[CRASH] sig=%d si_addr=%p pc=%p (off=0x%lx) lr=%p (off=0x%lx) sp=%p\n"
            "  r0=0x%lx r1=0x%lx r2=0x%lx r3=0x%lx\n",
            sig, info ? info->si_addr : NULL,
            (void *)pc, (pc >= g_mod_bias && pc < g_mod_end) ? (unsigned long)(pc - g_mod_bias) : 0UL,
            (void *)lr, (lr >= g_mod_bias && lr < g_mod_end) ? (unsigned long)(lr - g_mod_bias) : 0UL,
            (void *)sp,
            (unsigned long)uc->uc_mcontext.arm_r0,
            (unsigned long)uc->uc_mcontext.arm_r1,
            (unsigned long)uc->uc_mcontext.arm_r2,
            (unsigned long)uc->uc_mcontext.arm_r3);
    fprintf(stderr, "  stack module offsets:");
    uintptr_t *stk = (uintptr_t *)sp;
    for (int i = 0; i < 64; i++) {
        uintptr_t v = stk[i];
        if (v >= g_mod_bias && v < g_mod_end) {
            fprintf(stderr, " 0x%lx", (unsigned long)(v - g_mod_bias));
        }
    }
    fprintf(stderr, "\n");
    fflush(stderr);
    _exit(128 + sig);
}

static void install_crash_handler(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
}

typedef jint (*jni_onload_fn)(void *vm, void *reserved);
typedef void (*native_void_fn)(void *env, jobject obj);
typedef void (*native_resize_fn)(void *env, jobject obj, jint w, jint h);
typedef void (*native_bool_fn)(void *env, jobject obj, jboolean flag);
typedef void (*native_event_fn)(void *env, jobject obj, jint type, jint p1, jint p2, jint p3);

static native_event_fn g_fn_event = NULL;
static void *g_env = NULL;

typedef void *(*gameui_inst_fn)(void);
typedef int (*gameui_flag_fn)(void *ui);
typedef int (*gameui_qs_fn)(void *ui, int gs_vkey);
typedef void *(*uimgr_popup_fn)(void *uimgr);
typedef int (*scriptmgr_flag_fn)(void *sm);

typedef void *(*objmgr_player_fn)(void *om);
typedef void (*player_action_fn)(void *player);
typedef void (*player_move_fn)(void *player, int dir);
typedef int (*player_flag_fn)(void *player);
typedef void (*sound_stop_fn)(void *snd);

extern void miyoo_audio_stop_bgm(void);

static void **g_gameui_singleton_ptr = NULL;
static gameui_flag_fn g_gameui_ismain = NULL;
static gameui_flag_fn g_gameui_iswmap = NULL;
static gameui_flag_fn g_sayui_isopen = NULL;
static gameui_qs_fn g_gameui_keypress_qs = NULL;

static void **g_scriptmgr_singleton_ptr = NULL;
static scriptmgr_flag_fn g_scriptmgr_isrun = NULL;
static void **g_uimgr_singleton_ptr = NULL;
static uimgr_popup_fn g_uimgr_get_popup = NULL;

static void **g_objmgr_singleton_ptr = NULL;
static objmgr_player_fn g_objmgr_get_player = NULL;
static player_action_fn g_player_on_action = NULL;
static player_move_fn g_orig_move_key_proc = NULL;
static player_flag_fn g_player_is_attacking = NULL;
static sound_stop_fn g_orig_forced_stop_bgm = NULL;
static sound_stop_fn g_orig_sound_suspend = NULL;

static int g_attack_pending = 0;

static int is_pure_gameplay(void);

static void hook_forced_stop_bgm(void *snd) {
    void *ui = g_gameui_singleton_ptr ? *g_gameui_singleton_ptr : NULL;
    if (ui) {
        /* Keep map BGM playing during pause menus and NPC/quest popups */
        return;
    }
    miyoo_audio_stop_bgm();
    if (g_orig_forced_stop_bgm) g_orig_forced_stop_bgm(snd);
}

static void hook_sound_suspend(void *snd) {
    miyoo_audio_stop_bgm();
    if (g_orig_sound_suspend) g_orig_sound_suspend(snd);
}

static void try_pending_attack(void *player) {
    if (g_attack_pending <= 0 || !player || !g_player_on_action) return;
    g_player_on_action(player);
    if (!is_pure_gameplay() || (g_player_is_attacking && g_player_is_attacking(player))) {
        g_attack_pending = 0;
    }
}

static void hook_move_key_proc(void *player, int dir) {
    if (g_attack_pending > 0 && is_pure_gameplay()) {
        try_pending_attack(player);
        if (g_attack_pending > 0) {
            /* Let current tile step finish without queuing another step */
            return;
        }
    }
    if (g_orig_move_key_proc) g_orig_move_key_proc(player, dir);
}

static int is_pure_gameplay(void) {
    if (!g_gameui_singleton_ptr) return 0;
    void *ui = *g_gameui_singleton_ptr;
    if (!ui) return 0;
    if (g_gameui_ismain && g_gameui_ismain(ui)) return 0;
    if (g_gameui_iswmap && g_gameui_iswmap(ui)) return 0;
    if (g_sayui_isopen && g_sayui_isopen((char *)ui + 4)) return 0;
    if (g_scriptmgr_singleton_ptr && g_scriptmgr_isrun) {
        void *sm = *g_scriptmgr_singleton_ptr;
        if (sm && g_scriptmgr_isrun(sm)) return 0;
    }
    if (g_uimgr_singleton_ptr && g_uimgr_get_popup) {
        void *um = *g_uimgr_singleton_ptr;
        if (um && g_uimgr_get_popup(um)) return 0;
    }
    return 1;
}

static int g_swallowed_attack = 0;
static int g_swallowed_qs = 0;

static void on_key_event(int pressed, int gsvkey) {
    if (!pressed) {
        if (gsvkey == -5 && g_swallowed_attack) {
            g_swallowed_attack = 0;
            return;
        }
        if ((gsvkey == '1' || gsvkey == '3' || gsvkey == '7' || gsvkey == '0') && g_swallowed_qs) {
            g_swallowed_qs = 0;
            return;
        }
    }
    if (is_pure_gameplay() && g_gameui_singleton_ptr) {
        int qs_vkey = -1;
        switch (gsvkey) {
            case '1': qs_vkey = 1; break; /* B  -> Slot 1 */
            case '3': qs_vkey = 3; break; /* Y  -> Slot 2 */
            case '7': qs_vkey = 7; break; /* X  -> Slot 3 */
            case '0': qs_vkey = 9; break; /* R1 -> Slot 4 */
            default: break;
        }
        if (qs_vkey >= 0 && g_gameui_keypress_qs && pressed) {
            void *ui = *g_gameui_singleton_ptr;
            if (ui) g_gameui_keypress_qs(ui, qs_vkey);
            g_swallowed_qs = 1;
            return;
        }
        /* Attack (A = -5) while walking: queue OnAction without interrupting held D-Pad */
        if (gsvkey == -5 && pressed && miyoo_input_is_dpad_held() &&
            g_objmgr_singleton_ptr && g_objmgr_get_player && g_player_on_action) {
            void *om = *g_objmgr_singleton_ptr;
            void *player = om ? g_objmgr_get_player(om) : NULL;
            if (player) {
                g_attack_pending = 10;
                try_pending_attack(player);
            }
            g_swallowed_attack = 1;
            return;
        }
    } else {
        /* Menus: B -> Back (-16), L1 -> Prev Tab ('1'), R1 -> Next Tab ('3') */
        if (gsvkey == '1') gsvkey = -16;
        else if (gsvkey == '9') gsvkey = '1';
        else if (gsvkey == '0') gsvkey = '3';
    }
    if (g_fn_event && g_env) {
        g_fn_event(g_env, NULL, pressed ? 2 : 3, gsvkey, 0, 0);
    }
}

static void on_touch_event(int action, int x, int y) {
    if (g_fn_event && g_env) {
        g_fn_event(g_env, NULL, action, x, y, 0);
    }
}

static void on_quit_event(void) {
    g_quit_requested = 1;
}

int main(int argc, char **argv) {
    const char *apk_path = "Zenonia1.apk";
    int frames = 0;
    int headless = 0;
    int dump_frame = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--dump-frame") == 0 && i + 1 < argc) {
            dump_frame = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = 1;
        } else {
            apk_path = argv[i];
        }
    }

    signal(SIGINT, term_handler);
    signal(SIGTERM, term_handler);

    MiyooFb fb;
    int fb_ok = (!headless && miyoo_fb_init(&fb) == 0);

    ApkArchive apk;
    if (apk_open(&apk, apk_path) != 0) {
        fprintf(stderr, "Failed to open APK: %s\n", apk_path);
        return 1;
    }
    apk_preload_ram(&apk);

    void *so_buf = NULL;
    size_t so_size = 0;
    if (apk_read_file(&apk, "lib/armeabi-v7a/libgameDSO.so", &so_buf, &so_size) != 0) {
        fprintf(stderr, "Failed to extract lib/armeabi-v7a/libgameDSO.so\n");
        apk_close(&apk);
        return 1;
    }

    SoModule mod;
    if (so_load_from_memory(&mod, so_buf, so_size, bionic_resolve_symbol) != 0) {
        fprintf(stderr, "Failed to load libgameDSO.so\n");
        free(so_buf);
        apk_close(&apk);
        return 1;
    }
    free(so_buf);
    g_mod_bias = mod.load_bias;
    g_mod_end = mod.load_bias + mod.size;

    g_gameui_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI9CMvGameUIE13ms_pSingletonE");
    g_gameui_ismain = (gameui_flag_fn)so_find_symbol(&mod, "_ZNK9CMvGameUI12IsOpenMainUIEv");
    g_gameui_iswmap = (gameui_flag_fn)so_find_symbol(&mod, "_ZN9CMvGameUI14IsOpenWorldMapEv");
    g_sayui_isopen = (gameui_flag_fn)so_find_symbol(&mod, "_ZN6CSayUI8IsOpenedEv");
    g_gameui_keypress_qs = (gameui_qs_fn)so_find_symbol(&mod, "_ZN9CMvGameUI17KeyPressQuickSlotE6GsVKey");

    g_scriptmgr_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI14CGameScriptMgrE13ms_pSingletonE");
    g_scriptmgr_isrun = (scriptmgr_flag_fn)so_find_symbol(&mod, "_ZN14CGameScriptMgr5IsRunEv");
    g_uimgr_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI8CGsUIMgrE13ms_pSingletonE");
    g_uimgr_get_popup = (uimgr_popup_fn)so_find_symbol(&mod, "_ZN8CGsUIMgr15GetCurrentPopupEv");

    g_objmgr_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI12CMvObjectMgrE13ms_pSingletonE");
    g_objmgr_get_player = (objmgr_player_fn)so_find_symbol(&mod, "_ZN12CMvObjectMgr9GetPlayerEv");
    g_player_on_action = (player_action_fn)so_find_symbol(&mod, "_ZN9CMvPlayer8OnActionEv");
    g_orig_move_key_proc = (player_move_fn)so_find_symbol(&mod, "_ZN9CMvPlayer11MoveKeyProcE7EnumDir");
    g_player_is_attacking = (player_flag_fn)so_find_symbol(&mod, "_ZNK12CMvCharacter11IsAttackingEv");
    g_orig_forced_stop_bgm = (sound_stop_fn)so_find_symbol(&mod, "_ZN8CGsSound13ForcedStopBGMEv");
    g_orig_sound_suspend = (sound_stop_fn)so_find_symbol(&mod, "_ZN8CGsSound7SuspendEv");

    so_hook_symbol(&mod, "_ZN9CMvPlayer11MoveKeyProcE7EnumDir", (void *)hook_move_key_proc);
    so_hook_symbol(&mod, "_ZN8CGsSound13ForcedStopBGMEv", (void *)hook_forced_stop_bgm);
    so_hook_symbol(&mod, "_ZN8CGsSound7SuspendEv", (void *)hook_sound_suspend);

    install_crash_handler();
    falso_jni_init(&apk, "userdata");
    void *vm = falso_jni_get_vm();
    void *env = falso_jni_get_env();
    g_env = env;

    if (!headless) {
        miyoo_fb_set_stretch(0); /* 320x240 is exact 4:3 -> 2x to 640x480 */
        miyoo_rumble_init();
        miyoo_audio_init(&apk);
        miyoo_input_init();
    }

    jni_onload_fn fn_onload = (jni_onload_fn)so_find_symbol(&mod, "JNI_OnLoad");
    native_void_fn fn_init_ref = (native_void_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_InitializeJNIGlobalRef");
    native_bool_fn fn_nexus_one = (native_bool_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_NativeIsNexusOne");
    native_void_fn fn_init = (native_void_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_NativeInit");
    native_resize_fn fn_resize = (native_resize_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_NativeResize");
    native_void_fn fn_render = (native_void_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_NativeRender");
    native_void_fn fn_destroy = (native_void_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_NativeDestroyClet");
    g_fn_event = (native_event_fn)so_find_symbol(
        &mod, "Java_com_gamevil_nexus2_Natives_handleCletEvent");

    if (!fn_init || !fn_render) {
        fprintf(stderr, "[main_z1] ERROR: missing JNI entrypoints (init=%p, render=%p)\n",
                (void *)fn_init, (void *)fn_render);
        falso_jni_shutdown();
        so_unload(&mod);
        apk_close(&apk);
        return 1;
    }

    if (fn_onload) {
        jint ver = fn_onload(vm, NULL);
        fprintf(stderr, "[main_z1] JNI_OnLoad -> 0x%x\n", ver);
    }
    if (fn_init_ref) fn_init_ref(env, NULL);
    if (fn_nexus_one) fn_nexus_one(env, NULL, 1);
    if (fn_init) {
        fprintf(stderr, "[main_z1] Calling NativeInit()...\n");
        fn_init(env, NULL);
    }
    if (fn_resize) {
        fprintf(stderr, "[main_z1] Calling NativeResize(640, 480)...\n");
        fn_resize(env, NULL, 640, 480);
    }

    uint64_t next_frame_ns = miyoo_now_ns();
    uint64_t t_start = next_frame_ns;
    int f = 0;
    int ui1_auto_advanced = 0;

    while (!g_quit_requested && !falso_jni_should_quit() && (frames <= 0 || f < frames)) {
        if (!headless) {
            miyoo_input_poll(on_key_event, on_touch_event, on_quit_event);
            miyoo_input_update_cursor(on_touch_event);
        }
        if (!ui1_auto_advanced && falso_jni_get_ui_status() == 1) {
            ui1_auto_advanced = 1;
            on_key_event(1, -5);
            on_key_event(0, -5);
        }
        gles1_reset_frame_stats();
        if (g_attack_pending > 0) {
            if (is_pure_gameplay() && g_objmgr_singleton_ptr && g_objmgr_get_player) {
                void *om = *g_objmgr_singleton_ptr;
                void *player = om ? g_objmgr_get_player(om) : NULL;
                try_pending_attack(player);
            } else {
                g_attack_pending = 0;
            }
            if (g_attack_pending > 0) g_attack_pending--;
        }
        if (fn_render) fn_render(env, NULL);

        if (f < 5 || (f % 300) == 0) {
            int dbg_w = 0, dbg_h = 0, dbg_p = 0;
            gles1_get_frame_rgb565(&dbg_w, &dbg_h, &dbg_p);
            fprintf(stderr, "[main_z1] frame=%d tex=%dx%d pitch=%d ui=%d\n",
                    f, dbg_w, dbg_h, dbg_p, falso_jni_get_ui_status());
        }

        if (fb_ok) {
            int sw = 0, sh = 0, spitch = 0;
            const uint16_t *rgb565 = gles1_get_frame_rgb565(&sw, &sh, &spitch);
            if (rgb565) {
                if (is_pure_gameplay()) {
                    z1_draw_hud_button_badges((uint16_t *)rgb565, sw, sh, spitch);
                }
                int cx = 0, cy = 0;
                int show_cur = miyoo_input_get_cursor(&cx, &cy);
                miyoo_fb_present_async(&fb, rgb565, sw, sh, spitch, show_cur, cx, cy);
                if (f == dump_frame) {
                    FILE *pf = fopen("/tmp/z1_frame.ppm", "wb");
                    if (pf) {
                        fprintf(pf, "P6\n%d %d\n255\n", sw, sh);
                        for (int y = 0; y < sh; y++) {
                            for (int x = 0; x < sw; x++) {
                                uint16_t c = rgb565[y * spitch + x];
                                uint8_t rgb[3] = {
                                    (uint8_t)(((c >> 11) & 0x1F) * 255 / 31),
                                    (uint8_t)(((c >> 5) & 0x3F) * 255 / 63),
                                    (uint8_t)((c & 0x1F) * 255 / 31)
                                };
                                fwrite(rgb, 1, 3, pf);
                            }
                        }
                        fclose(pf);
                        fprintf(stderr, "[main_z1] Dumped /tmp/z1_frame.ppm (%dx%d)\n", sw, sh);
                    }
                }
            }
            miyoo_pace_frame(&next_frame_ns, 16666667ULL);
        }
        f++;
    }

    uint64_t elapsed_ms = (miyoo_now_ns() - t_start) / 1000000ULL;
    if (elapsed_ms > 0) {
        fprintf(stderr, "[main_z1] Rendered %d frames in %llu ms (%.1f FPS)\n",
                f, (unsigned long long)elapsed_ms,
                (double)f * 1000.0 / (double)elapsed_ms);
    }

    if (fn_destroy) fn_destroy(env, NULL);
    if (!headless) {
        miyoo_input_shutdown();
        miyoo_audio_shutdown();
        miyoo_rumble_shutdown();
    }
    if (fb_ok) miyoo_fb_shutdown(&fb);
    falso_jni_shutdown();
    so_unload(&mod);
    apk_close(&apk);
    fprintf(stderr, "[main_z1] Clean exit.\n");
    return 0;
}
