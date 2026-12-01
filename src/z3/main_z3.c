#include "apk/apk_reader.h"
#include "audio/miyoo_audio.h"
#include "gles/gles1_shim.h"
#include "jni/falso_jni.h"
#include "loader/bionic_bridge.h"
#include "loader/so_loader.h"
#include "platform/miyoo_fb.h"
#include "z3/miyoo_hud_icons.h"
#include "platform/miyoo_input.h"
#include "z3/miyoo_menu_ux.h"
#include "z3/miyoo_options_ui.h"
#include "platform/miyoo_rumble.h"
#include "z3/miyoo_title_ipa.h"

static int g_in_main_menu = 0;
static int g_was_in_main_menu = 0;
static int g_menu_sel = 1;
static int g_menu_draw_call = 0;

static const char *hook_get_title_menu_string(int idx) {
    static const char *const k_items[6] = {
        "Continue", "New Game", "Options", "Help", "Ranking", "Exit"
    };
    g_in_main_menu = 1;
    if ((g_menu_draw_call % 3) == 1) {
        g_menu_sel = idx;
    }
    g_menu_draw_call++;
    if (idx >= 0 && idx < 6) return k_items[idx];
    return "";
}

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

typedef void *(*game_inst_fn)(void);
typedef void *(*game_ptr_fn)(void *);
typedef int (*game_int_fn)(void *);

typedef void (*draw_quickslot_fn)(void *, int, int);
typedef int  (*gameui_keypress_qs_fn)(void *, int);
typedef void (*gameui_rotate_qs_fn)(void *);
typedef void (*draw_sysconfig_fn)(void *, int, int, int);
typedef void *(*create_fb_fn)(int, int);
typedef void *(*get_fb_fn)(int);
typedef void *(*get_devinfo_fn)(void);
typedef void  (*gfx_set_clip_fn)(void *, void *);

static game_inst_fn g_objmgr_inst = NULL;
static game_ptr_fn  g_objmgr_player = NULL;
static game_inst_fn g_gameui_inst = NULL;
static game_int_fn  g_gameui_ismenu = NULL;
static game_int_fn  g_gameui_iswmap = NULL;
static game_int_fn  g_sayui_isopen = NULL;
static gameui_keypress_qs_fn g_gameui_keypress_qs = NULL;
static gameui_rotate_qs_fn   g_gameui_rotate_qs = NULL;
static draw_quickslot_fn g_orig_draw_quickslot = NULL;
static draw_sysconfig_fn g_orig_draw_sysconfig = NULL;
static create_fb_fn      g_orig_create_fb = NULL;
static get_fb_fn         g_get_screen_fb = NULL;
static get_devinfo_fn    g_get_device_info = NULL;
static game_inst_fn      g_gfx_inst = NULL;
static gfx_set_clip_fn   g_gfx_set_clip = NULL;
static int g_quickslot_drawn = 0;
static int g_in_options_menu = 0;
static int g_was_in_options_menu = 0;

static void hook_draw_quickslot(void *ui, int a, int b) {
    g_quickslot_drawn = 1;
    if (miyoo_options_get_size() == MIYOO_SIZE_NATIVE) b += 60;
    if (g_orig_draw_quickslot) g_orig_draw_quickslot(ui, a, b);
}

static void hook_draw_system_config(void *sysmenu, int a, int b, int c) {
    g_in_options_menu = 1;
    if (sysmenu) miyoo_options_ui_enter((char *)sysmenu + 32);
    if (g_orig_draw_sysconfig) g_orig_draw_sysconfig(sysmenu, a, b, c);
}

static int hook_platform_fb_height(void) {
    return (miyoo_options_get_size() == MIYOO_SIZE_NATIVE) ? 300 : 240;
}

static int hook_gfx_get_height(void *gfx) {
    (void)gfx;
    return (miyoo_options_get_size() == MIYOO_SIZE_NATIVE) ? 300 : 240;
}

static void *hook_create_offscreen_fb(int w, int h) {
    int alloc_h = (w == 400 && h < 300) ? 300 : h;
    void *fb = g_orig_create_fb ? g_orig_create_fb(w, alloc_h) : NULL;
    if (fb && w == 400) {
        ((int *)fb)[1] = (miyoo_options_get_size() == MIYOO_SIZE_NATIVE) ? 300 : 240;
    }
    return fb;
}

static int hook_get_action_dir(void *obj) {
    if (!obj) return 0;
    int d = *((const signed char *)obj + 0x44);
    return (d >= 0 && d <= 3) ? d : 0;
}

static int hook_get_action_dir_old(void *obj) {
    if (!obj) return 0;
    int d = *((const signed char *)obj + 0x45);
    return (d >= 0 && d <= 3) ? d : 0;
}

static void on_display_size_changed(MiyooDisplaySize sz) {
    miyoo_fb_set_stretch(sz == MIYOO_SIZE_STRETCHED);
    int new_h = (sz == MIYOO_SIZE_NATIVE) ? 300 : 240;
    if (g_get_device_info) {
        int *di = (int *)g_get_device_info();
        if (di) di[3] = new_h;
    }
    if (g_get_screen_fb) {
        int *fb = (int *)g_get_screen_fb(0);
        if (fb) fb[1] = new_h;
    }
    if (g_gfx_inst) {
        int *gfx = (int *)g_gfx_inst();
        if (gfx) {
            gfx[19] = new_h;
            if (g_gfx_set_clip) g_gfx_set_clip(gfx, NULL);
        }
    }
}

static int is_pure_gameplay(void) {
    if (g_was_in_main_menu || g_in_main_menu) return 0;
    if (!g_objmgr_inst || !g_objmgr_player || !g_gameui_inst) return 0;
    void *om = g_objmgr_inst();
    if (!om || !g_objmgr_player(om)) return 0;
    void *ui = g_gameui_inst();
    if (!ui) return 0;
    if (g_gameui_ismenu && g_gameui_ismenu(ui)) return 0;
    if (g_gameui_iswmap && g_gameui_iswmap(ui)) return 0;
    if (g_sayui_isopen && g_sayui_isopen((char *)ui + 36)) return 0;
    return 1;
}

static void draw_hud_button_badges(uint16_t *rgb565, int w, int h, int pitch_px) {
    static const int k_cx[6] = { 84, 124, 164, 204, 244, 284 };
    const int cy = h - 9;
    const int half = HUD_ICON_SZ / 2;
    for (int s = 0; s < 6; s++) {
        int x0 = k_cx[s] - half;
        int y0 = cy - half;
        const uint32_t *ic = g_hud_icons[s];
        for (int iy = 0; iy < HUD_ICON_SZ; iy++) {
            int py = y0 + iy;
            if (py < 0 || py >= h) continue;
            uint16_t *row = rgb565 + py * pitch_px;
            for (int ix = 0; ix < HUD_ICON_SZ; ix++) {
                int px = x0 + ix;
                if (px < 0 || px >= w) continue;
                uint32_t argb = ic[iy * HUD_ICON_SZ + ix];
                uint8_t a = (uint8_t)(argb >> 24);
                if (a < 24) continue;
                uint8_t r = (uint8_t)(argb >> 16);
                uint8_t g = (uint8_t)(argb >> 8);
                uint8_t b = (uint8_t)argb;
                if (a >= 240) {
                    row[px] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                } else {
                    uint16_t dp = row[px];
                    uint8_t dr = (uint8_t)(((dp >> 11) & 0x1f) << 3);
                    uint8_t dg = (uint8_t)(((dp >> 5) & 0x3f) << 2);
                    uint8_t db = (uint8_t)((dp & 0x1f) << 3);
                    r = (uint8_t)((r * a + dr * (255 - a)) / 255);
                    g = (uint8_t)((g * a + dg * (255 - a)) / 255);
                    b = (uint8_t)((b * a + db * (255 - a)) / 255);
                    row[px] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
                }
            }
        }
    }
}

static void on_key_event(int is_down, int hal_key) {
    if (g_was_in_options_menu) {
        if (!miyoo_options_ui_handle_key(is_down, hal_key)) {
            if (g_fn_event && g_env) {
                g_fn_event(g_env, NULL, 2, -16, 0, 0);
                g_fn_event(g_env, NULL, 3, -16, 0, 0);
            }
        }
        return;
    }
    if (g_was_in_main_menu && miyoo_title_ipa_is_loaded()) {
        if (hal_key == -3) hal_key = -1;      /* LEFT  -> UP (prev button) */
        else if (hal_key == -4) hal_key = -2; /* RIGHT -> DOWN (next button) */
    }
    if (g_quickslot_drawn && is_pure_gameplay() && g_gameui_inst) {
        int gs_vkey = -1;
        switch (hal_key) {
            case '1': gs_vkey = 1;  break; /* B  -> Slot 1 */
            case '3': gs_vkey = 3;  break; /* Y  -> Slot 2 */
            case '7': gs_vkey = 7;  break; /* X  -> Slot 3 */
            case '9': gs_vkey = 9;  break; /* L1 -> Slot 4 */
            case '0': gs_vkey = 0;  break; /* R1 -> Slot 5 */
            case '*': gs_vkey = 10; break; /* R2 -> Slot 6 */
            default: break;
        }
        if (gs_vkey >= 0 && g_gameui_keypress_qs) {
            if (is_down) {
                void *ui = g_gameui_inst();
                if (ui) g_gameui_keypress_qs(ui, gs_vkey);
            }
            return;
        }
        if (hal_key == '#' && g_gameui_rotate_qs) {
            if (is_down) {
                void *ui = g_gameui_inst();
                if (ui) g_gameui_rotate_qs(ui);
            }
            return;
        }
    }
    if (hal_key == '1') { /* Physical B button outside pure gameplay -> Back (-16) */
        hal_key = -16;
    }
    if (g_fn_event && g_env) {
        g_fn_event(g_env, NULL, is_down ? 2 : 3, hal_key, 0, 0);
    }
}

static void on_touch_event(int type, int x_640, int y_480) {
    if (g_fn_event && g_env) {
        g_fn_event(g_env, NULL, type, x_640, y_480, 0);
    }
}

static void on_quit_event(void) {
    g_quit_requested = 1;
}

int main(int argc, char **argv) {
    const char *apk_path = "Zenonia 3.apk";
    int frames = 0; /* 0 = interactive until MENU / SIGTERM */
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
    /* Keep native C++ title/menu rendering visible (skip Android blackout & green placeholder) */
    {
        static const uint32_t nop_offs[] = {
            0x178512, /* CMvMenuState::DrawTitle: skip green placeholder CGxPZxAni::Draw */
            0x1785a4, /* CMvMenuState::DrawTitle: skip trailing black DrawFillRect(0,0,W,H,0) */
            0x1787ec, /* CMvMenuState::DrawMenu: skip trailing black DrawFillRect(0,0,W,H,0) */
        };
        for (size_t i = 0; i < sizeof(nop_offs) / sizeof(nop_offs[0]); i++) {
            uint16_t *p = (uint16_t *)(mod.load_bias + nop_offs[i]);
            p[0] = 0xbf00;
            p[1] = 0xbf00;
            __builtin___clear_cache((char *)p, (char *)(p + 2));
        }
        /* Fix CMvMenuState::KeyProcMenu: skip broken shortcut switch so UP/DOWN move cursor */
        {
            uint16_t *kp = (uint16_t *)(mod.load_bias + 0x179b10);
            kp[0] = 0xe06c; /* b.n 0x179bec */
            kp[1] = 0xbf00; /* nop */
            __builtin___clear_cache((char *)kp, (char *)(kp + 2));
        }
        /* Hide on-screen virtual touch controller (D-Pad, Attack, Quick-Slot wheel) */
        {
            uint16_t *vc = (uint16_t *)(mod.load_bias + 0x1b2200);
            vc[0] = 0x4770; /* bx lr */
            __builtin___clear_cache((char *)vc, (char *)(vc + 1));
        }
        /* Pin CMvGameUI::DrawGameMenu top-left HP/SP/Portrait Y to -40 (even in 400x300 NATIVE) */
        {
            uint16_t *gm = (uint16_t *)(mod.load_bias + 0x10d5b0);
            gm[0] = 0x2028; /* movs r0, #40 */
            gm[1] = 0x4240; /* negs r0, r0  */
            gm[2] = 0xbf00; /* nop          */
            __builtin___clear_cache((char *)gm, (char *)(gm + 3));
        }
        so_hook_symbol(&mod, "_Z18GetTitleMenuStringi", (void *)hook_get_title_menu_string);
        g_orig_draw_quickslot = (draw_quickslot_fn)so_find_symbol(&mod, "_ZN9CMvGameUI13DrawQuickSlotEii");
        so_hook_symbol(&mod, "_ZN9CMvGameUI13DrawQuickSlotEii", (void *)hook_draw_quickslot);
        g_orig_draw_sysconfig = (draw_sysconfig_fn)so_find_symbol(&mod, "_ZN13CMvSystemMenu16DrawSystemConfigEiii");
        so_hook_symbol(&mod, "_ZN13CMvSystemMenu16DrawSystemConfigEiii", (void *)hook_draw_system_config);
        g_orig_create_fb = (create_fb_fn)so_find_symbol(&mod, "MC_grpCreateOffScreenFrameBuffer");
        so_hook_symbol(&mod, "MC_grpCreateOffScreenFrameBuffer", (void *)hook_create_offscreen_fb);
        so_hook_symbol(&mod, "platformGetFramebufferHeight", (void *)hook_platform_fb_height);
        so_hook_symbol(&mod, "_ZN11CGsGraphics9GetHeightEv", (void *)hook_gfx_get_height);
        so_hook_symbol(&mod, "_ZNK9CMvObject12GetActionDirEv", (void *)hook_get_action_dir);
        so_hook_symbol(&mod, "_ZNK9CMvObject15GetActionDirOldEv", (void *)hook_get_action_dir_old);
        miyoo_menu_ux_init(&mod);
    }
    g_get_screen_fb   = (get_fb_fn)so_find_symbol(&mod, "MC_grpGetScreenFrameBuffer");
    g_get_device_info = (get_devinfo_fn)so_find_symbol(&mod, "getDeviceInfo");
    g_gfx_inst        = (game_inst_fn)so_find_symbol(&mod, "_ZN12CGsSingletonI11CGsGraphicsE10GetInstPtrEv");
    g_gfx_set_clip    = (gfx_set_clip_fn)so_find_symbol(&mod, "_ZN11CGsGraphics11SetClipRectEP7TGXRECT");
    g_objmgr_inst   = (game_inst_fn)so_find_symbol(&mod, "_ZN12CGsSingletonI12CMvObjectMgrE10GetInstPtrEv");
    g_objmgr_player = (game_ptr_fn)so_find_symbol(&mod, "_ZN12CMvObjectMgr9GetPlayerEv");
    g_gameui_inst   = (game_inst_fn)so_find_symbol(&mod, "_ZN12CGsSingletonI9CMvGameUIE10GetInstPtrEv");
    g_gameui_ismenu = (game_int_fn)so_find_symbol(&mod, "_ZN9CMvGameUI10IsMainMenuEv");
    g_gameui_iswmap = (game_int_fn)so_find_symbol(&mod, "_ZN9CMvGameUI14IsOpenWorldMapEv");
    g_sayui_isopen  = (game_int_fn)so_find_symbol(&mod, "_ZN8CMvSayUI8IsOpenedEv");
    g_gameui_keypress_qs = (gameui_keypress_qs_fn)so_find_symbol(&mod, "_ZN9CMvGameUI17KeyPressQuickSlotE6GsVKey");
    g_gameui_rotate_qs   = (gameui_rotate_qs_fn)so_find_symbol(&mod, "_ZN9CMvGameUI26DoActiveQuickSlotChangeAniEv");
    install_crash_handler();

    falso_jni_init(&apk, "userdata");
    void *vm = falso_jni_get_vm();
    void *env = falso_jni_get_env();
    g_env = env;

    if (!headless) {
        MiyooOptionApi opt_api = {
            .get_speed       = (int (*)(void *))so_find_symbol(&mod, "_ZNK17CMvOptionSaveData8GetSpeedEv"),
            .set_speed       = (void (*)(void *, signed char))so_find_symbol(&mod, "_ZN17CMvOptionSaveData8SetSpeedEa"),
            .get_bgm         = (int (*)(void *))so_find_symbol(&mod, "_ZNK17CMvOptionSaveData12GetVolumeBgmEv"),
            .set_bgm         = (void (*)(void *, signed char))so_find_symbol(&mod, "_ZN17CMvOptionSaveData12SetVolumeBgmEa"),
            .get_sfx         = (int (*)(void *))so_find_symbol(&mod, "_ZNK17CMvOptionSaveData12GetVolumeSfxEv"),
            .set_sfx         = (void (*)(void *, signed char))so_find_symbol(&mod, "_ZN17CMvOptionSaveData12SetVolumeSfxEa"),
            .get_vib         = (int (*)(void *))so_find_symbol(&mod, "_ZNK17CMvOptionSaveData6GetVibEv"),
            .set_vib         = (void (*)(void *, signed char))so_find_symbol(&mod, "_ZN17CMvOptionSaveData6SetVibEa"),
            .get_lang        = (int (*)(void *))so_find_symbol(&mod, "_ZN17CMvOptionSaveData11GetlanguageEv"),
            .set_lang        = (void (*)(void *, signed char))so_find_symbol(&mod, "_ZN17CMvOptionSaveData11SetlanguageEa"),
            .get_autosave    = (int (*)(void *))so_find_symbol(&mod, "_ZN17CMvOptionSaveData11GetAutoSaveEv"),
            .set_autosave    = (void (*)(void *, int))so_find_symbol(&mod, "_ZN17CMvOptionSaveData11SetAutoSaveEi"),
            .get_autorouting = (int (*)(void *))so_find_symbol(&mod, "_ZN17CMvOptionSaveData14GetAutoRoutingEv"),
            .set_autorouting = (void (*)(void *, int))so_find_symbol(&mod, "_ZN17CMvOptionSaveData14SetAutoRoutingEi"),
            .apply           = (void (*)(void *))so_find_symbol(&mod, "_ZN17CMvOptionSaveData5ApplyEv"),
            .save            = (void (*)(void *, int))so_find_symbol(&mod, "_ZN17CMvOptionSaveData10SaveOptionEi"),
        };
        miyoo_options_ui_init(&opt_api, "userdata/miyoo_display.cfg");
        miyoo_options_set_size_cb(on_display_size_changed);
        miyoo_fb_set_stretch(miyoo_options_get_size() == MIYOO_SIZE_STRETCHED);
        miyoo_rumble_init();
        miyoo_audio_init(&apk);
        miyoo_input_init();
        miyoo_title_ipa_init("ZENONIA 3 v1.2.1.ipa");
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
        fprintf(stderr, "[main] ERROR: missing JNI entrypoints (init=%p, render=%p)\n",
                (void *)fn_init, (void *)fn_render);
        falso_jni_shutdown();
        so_unload(&mod);
        apk_close(&apk);
        return 1;
    }

    if (fn_onload) {
        jint ver = fn_onload(vm, NULL);
        fprintf(stderr, "[main] JNI_OnLoad -> 0x%x\n", ver);
    }
    if (fn_init_ref) fn_init_ref(env, NULL);
    if (fn_nexus_one) fn_nexus_one(env, NULL, 1);
    if (fn_init) {
        fprintf(stderr, "[main] Calling NativeInit()...\n");
        fn_init(env, NULL);
    }
    if (fn_resize) {
        fprintf(stderr, "[main] Calling NativeResize(640, 480)...\n");
        fn_resize(env, NULL, 640, 480);
    }
    on_display_size_changed(miyoo_options_get_size());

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
        g_quickslot_drawn = 0;
        g_in_options_menu = 0;
        miyoo_menu_ux_reset_frame();
        if (fn_render) fn_render(env, NULL);

        if (fb_ok) {
            int sw = 0, sh = 0, spitch = 0;
            const uint16_t *rgb565 = NULL;
            if (g_in_options_menu) {
                rgb565 = miyoo_options_ui_render(&sw, &sh, &spitch);
            } else if (g_in_main_menu && miyoo_title_ipa_is_loaded()) {
                rgb565 = miyoo_title_ipa_render_hd(&sw, &sh, &spitch, g_menu_sel);
            } else {
                rgb565 = gles1_get_frame_rgb565(&sw, &sh, &spitch);
                if (rgb565) {
                    if (g_quickslot_drawn && is_pure_gameplay()) {
                        draw_hud_button_badges((uint16_t *)rgb565, sw, sh, spitch);
                    }
                    miyoo_menu_ux_draw_overlay((uint16_t *)rgb565, sw, sh, spitch);
                }
            }
            g_was_in_options_menu = g_in_options_menu;
            g_in_options_menu = 0;
            g_was_in_main_menu = g_in_main_menu;
            g_in_main_menu = 0;
            g_menu_draw_call = 0;
            if (rgb565) {
                int cx = 0, cy = 0;
                int show_cur = miyoo_input_get_cursor(&cx, &cy);
                miyoo_fb_present_async(&fb, rgb565, sw, sh, spitch, show_cur, cx, cy);
                if (f == dump_frame) {
                    FILE *pf = fopen("/tmp/frame.ppm", "wb");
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
                        fprintf(stderr, "[main] Dumped /tmp/frame.ppm (%dx%d)\n", sw, sh);
                    }
                }
            }
            miyoo_pace_frame(&next_frame_ns, 16666667ULL);
        }
        f++;
    }
    uint64_t elapsed_ms = (miyoo_now_ns() - t_start) / 1000000ULL;
    if (elapsed_ms > 0) {
        fprintf(stderr, "[main] Rendered %d frames in %llu ms (%.1f FPS)\n",
                f, (unsigned long long)elapsed_ms,
                (double)f * 1000.0 / (double)elapsed_ms);
    }

    if (fn_destroy) fn_destroy(env, NULL);
    if (!headless) {
        miyoo_title_ipa_shutdown();
        miyoo_input_shutdown();
        miyoo_audio_shutdown();
        miyoo_rumble_shutdown();
    }
    if (fb_ok) miyoo_fb_shutdown(&fb);
    falso_jni_shutdown();
    so_unload(&mod);
    apk_close(&apk);
    fprintf(stderr, "[main] Clean exit.\n");
    return 0;
}
