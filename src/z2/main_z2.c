#include "apk/apk_reader.h"
#include "audio/miyoo_audio.h"
#include "gles/gles1_shim.h"
#include "jni/falso_jni.h"
#include "loader/bionic_bridge.h"
#include "loader/so_loader.h"
#include "platform/miyoo_fb.h"
#include "platform/miyoo_input.h"
#include "platform/miyoo_rumble.h"
#include "z2/miyoo_hud_badges_z2.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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

typedef int (*gameui_flag_fn)(void *ui);
typedef int (*gameui_qs_fn)(void *ui, int gs_vkey);
typedef int (*gameui_use_qs_fn)(void *ui, int slot);
typedef void *(*objmgr_player_fn)(void *om);
typedef int (*player_action_fn)(void *player, int reserve_if_moving);
typedef void (*player_move_fn)(void *player, int dir);
typedef int (*player_flag_fn)(void *player);
typedef int (*fairy_skill_fn)(void *fairy);
typedef void (*sound_stop_fn)(void *snd);
typedef void *(*get_devinfo_fn)(void);
typedef void *(*create_fb_fn)(int w, int h);
typedef void *(*get_fb_fn)(int idx);
typedef void *(*get_inst_fn)(void);
typedef void (*gfx_set_clip_fn)(void *gfx, void *rect);
typedef void (*buf_set_clip_fn)(void *buf, int x, int y, int w, int h);

extern void miyoo_audio_stop_bgm(void);

static void **g_gameui_singleton_ptr = NULL;
static gameui_flag_fn g_gameui_ismain = NULL;
static gameui_flag_fn g_gameui_iswmap = NULL;
static gameui_flag_fn g_sayui_isopen = NULL;
static void **g_scriptmgr_singleton_ptr = NULL;
static gameui_flag_fn g_scriptmgr_isrun = NULL;
static gameui_qs_fn g_gameui_keypress_qs = NULL;
static gameui_use_qs_fn g_gameui_use_qs = NULL;

static void **g_objmgr_singleton_ptr = NULL;
static objmgr_player_fn g_objmgr_get_player = NULL;
static objmgr_player_fn g_objmgr_get_fairy = NULL;
static player_action_fn g_player_on_action = NULL;
static player_move_fn g_orig_move_key_proc = NULL;
static player_flag_fn g_player_is_attacking = NULL;
static fairy_skill_fn g_fairy_on_skill = NULL;
static sound_stop_fn g_orig_forced_stop_bgm = NULL;
static sound_stop_fn g_orig_multi_forced_stop_bgm = NULL;
static sound_stop_fn g_orig_sound_suspend = NULL;
static sound_stop_fn g_orig_multi_suspend = NULL;
static get_devinfo_fn g_get_device_info = NULL;
static create_fb_fn g_orig_create_fb = NULL;
static get_fb_fn g_get_screen_fb = NULL;
static get_inst_fn g_gfx_inst = NULL;
static get_inst_fn g_main_buf_fn = NULL;
static gfx_set_clip_fn g_gfx_set_clip = NULL;
static buf_set_clip_fn g_buf_set_clip = NULL;
typedef void (*sayui_get_rect_fn)(int16_t *out_rect, int frame_idx);
static sayui_get_rect_fn g_orig_sayui_get_rect = NULL;

static int g_attack_pending = 0;

static int is_pure_gameplay(void);

static void hook_sayui_get_window_rect(int16_t *out_rect, int frame_idx) {
    if (g_orig_sayui_get_rect) {
        g_orig_sayui_get_rect(out_rect, frame_idx);
        if (out_rect) {
            out_rect[1] += 60;
        }
    }
}

static int hook_noop_printf(const char *fmt, ...) {
    (void)fmt;
    return 0;
}

static int hook_noop_puts(const char *s) {
    (void)s;
    return 0;
}

static int hook_noop_android_log(int prio, const char *tag, const char *fmt, ...) {
    (void)prio; (void)tag; (void)fmt;
    return 0;
}

typedef int (*fn_get_dir_t)(void *);
static fn_get_dir_t g_orig_get_action_dir_old = NULL;
static fn_get_dir_t g_orig_get_action_dir = NULL;

/* CMvObject::SetAttribSize uses GetActionDirOld()/GetActionDir() directly to index
 * a 4-element stack array; an uninitialized -1 reads stack garbage (~2390) and
 * triggers millions of DelAttrib() calls during NPC/map loads. Clamp to [0..3]. */
static int hook_get_action_dir_old(void *obj) {
    int d = g_orig_get_action_dir_old ? g_orig_get_action_dir_old(obj) : 0;
    return (d >= 0 && d <= 3) ? d : 0;
}

static int hook_get_action_dir(void *obj) {
    int d = g_orig_get_action_dir ? g_orig_get_action_dir(obj) : 0;
    return (d >= 0 && d <= 3) ? d : 0;
}


typedef int (*fn_gamestate_update_t)(void *);
static fn_gamestate_update_t g_orig_gamestate_update = NULL;
static int g_logic_frame_toggle = 0;

static int hook_gamestate_update(void *self) {
    if (is_pure_gameplay()) {
        g_logic_frame_toggle ^= 1;
        if (g_logic_frame_toggle) {
            return 0; /* 30 Hz logic during gameplay while keeping 60 FPS render */
        }
    }
    return g_orig_gamestate_update ? g_orig_gamestate_update(self) : 0;
}

static int hook_platform_fb_height(void) {
    return 300;
}

static int hook_gfx_get_height(void *gfx) {
    (void)gfx;
    return 300;
}

static void hook_buf_set_clip(void *buf, int x, int y, int w, int h) {
    if (!buf) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > 400) w = 400 - x;
    if (y < 0) { h += y; y = 0; }
    if (y == 0 && h == 240) h = 300;
    if (y + h > 300) h = 300 - y;
    if (w < 0 || h < 0) return;
    int16_t *clip = (int16_t *)((char *)buf + 72);
    clip[0] = (int16_t)x;
    clip[1] = (int16_t)y;
    clip[2] = (int16_t)w;
    clip[3] = (int16_t)h;
}

static void hook_buf_set_clip_rect(void *buf, const int16_t *rect) {
    if (!rect) {
        hook_buf_set_clip(buf, 0, 0, 400, 300);
    } else {
        hook_buf_set_clip(buf, rect[0], rect[1], rect[2], rect[3]);
    }
}

static void *hook_create_offscreen_fb(int w, int h) {
    int alloc_h = (w == 400 && h < 300) ? 300 : h;
    void *fb = g_orig_create_fb ? g_orig_create_fb(w, alloc_h) : NULL;
    if (fb && w == 400) {
        ((int *)fb)[1] = 300;
    }
    return fb;
}

static void hook_player_controller_draw(void *ctrl) {
    (void)ctrl;
    /* Hide on-screen virtual touch D-Pad and buttons on Miyoo Mini Plus */
}

static void hook_forced_stop_bgm(void *snd) {
    void *ui = g_gameui_singleton_ptr ? *g_gameui_singleton_ptr : NULL;
    if (ui) {
        /* Keep map BGM playing during pause menus and NPC/quest popups */
        return;
    }
    miyoo_audio_stop_bgm();
    if (g_orig_forced_stop_bgm) g_orig_forced_stop_bgm(snd);
}

static void hook_multi_forced_stop_bgm(void *snd) {
    void *ui = g_gameui_singleton_ptr ? *g_gameui_singleton_ptr : NULL;
    if (ui) {
        return;
    }
    miyoo_audio_stop_bgm();
    if (g_orig_multi_forced_stop_bgm) g_orig_multi_forced_stop_bgm(snd);
}

static void hook_sound_suspend(void *snd) {
    miyoo_audio_stop_bgm();
    if (g_orig_sound_suspend) g_orig_sound_suspend(snd);
}

static void hook_multi_suspend(void *snd) {
    miyoo_audio_stop_bgm();
    if (g_orig_multi_suspend) g_orig_multi_suspend(snd);
}

static void try_pending_attack(void *player) {
    if (g_attack_pending <= 0 || !player || !g_player_on_action) return;
    g_player_on_action(player, 1);
    if (g_player_is_attacking && g_player_is_attacking(player)) {
        g_attack_pending = 0;
    }
}

static void hook_move_key_proc(void *player, int dir) {
    if (g_attack_pending > 0 && is_pure_gameplay()) {
        try_pending_attack(player);
        if (g_attack_pending > 0) {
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
    if (g_sayui_isopen && g_sayui_isopen((char *)ui + 36)) return 0;
    if (g_scriptmgr_singleton_ptr && *g_scriptmgr_singleton_ptr &&
        g_scriptmgr_isrun && g_scriptmgr_isrun(*g_scriptmgr_singleton_ptr)) {
        return 0;
    }
    return 1;
}

static void on_key_event(int pressed, int gsvkey) {
    if (is_pure_gameplay() && g_gameui_singleton_ptr) {
        /* B, Y, X, R1 -> Quick-Slots 1..4 (like Zenonia 1); L1 -> Fairy Skill */
        int slot_idx = -1;
        switch (gsvkey) {
            case '1': slot_idx = 0; break; /* B  -> Slot 1 */
            case '3': slot_idx = 1; break; /* Y  -> Slot 2 */
            case '7': slot_idx = 2; break; /* X  -> Slot 3 */
            case '0': slot_idx = 3; break; /* R1 -> Slot 4 */
            default: break;
        }
        if (slot_idx >= 0 && g_gameui_use_qs) {
            if (pressed) {
                void *ui = *g_gameui_singleton_ptr;
                if (ui) {
                    g_gameui_use_qs(ui, slot_idx);
                }
            }
            return;
        }
        if (gsvkey == '9') { /* L1 -> Fairy Skill */
            if (pressed && g_objmgr_singleton_ptr && g_objmgr_get_fairy && g_fairy_on_skill) {
                void *om = *g_objmgr_singleton_ptr;
                void *fairy = om ? g_objmgr_get_fairy(om) : NULL;
                if (fairy) g_fairy_on_skill(fairy);
            }
            return;
        }
        /* Attack (A = -5) while walking: queue OnAction without interrupting held D-Pad */
        if (gsvkey == -5 && miyoo_input_is_dpad_held() &&
            g_objmgr_singleton_ptr && g_objmgr_get_player && g_player_on_action) {
            if (pressed) {
                void *om = *g_objmgr_singleton_ptr;
                void *player = om ? g_objmgr_get_player(om) : NULL;
                if (player) {
                    g_attack_pending = 20;
                    try_pending_attack(player);
                }
            }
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
    const char *apk_path = "Zenonia 2.apk";
    int frames = 0;
    int headless = 0;
    int dump_frame = -1;
    int auto_continue = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--dump-frame") == 0 && i + 1 < argc) {
            dump_frame = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = 1;
        } else if (strcmp(argv[i], "--auto-continue") == 0) {
            auto_continue = 1;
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
    g_sayui_isopen = (gameui_flag_fn)so_find_symbol(&mod, "_ZN8CMvSayUI8IsOpenedEv");
    g_scriptmgr_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI16CMvGameScriptMgrE13ms_pSingletonE");
    g_scriptmgr_isrun = (gameui_flag_fn)so_find_symbol(&mod, "_ZN16CMvGameScriptMgr5IsRunEv");
    g_gameui_keypress_qs = (gameui_qs_fn)so_find_symbol(&mod, "_ZN9CMvGameUI17KeyPressQuickSlotE6GsVKey");
    g_gameui_use_qs = (gameui_use_qs_fn)so_find_symbol(&mod, "_ZN9CMvGameUI12UseQuickSlotEi");

    g_objmgr_singleton_ptr = (void **)so_find_symbol(&mod, "_ZN12CGsSingletonI12CMvObjectMgrE13ms_pSingletonE");
    g_objmgr_get_player = (objmgr_player_fn)so_find_symbol(&mod, "_ZN12CMvObjectMgr9GetPlayerEv");
    g_objmgr_get_fairy = (objmgr_player_fn)so_find_symbol(&mod, "_ZN12CMvObjectMgr8GetFairyEv");
    g_player_on_action = (player_action_fn)so_find_symbol(&mod, "_ZN9CMvPlayer8OnActionEb");
    g_orig_move_key_proc = (player_move_fn)so_find_symbol(&mod, "_ZN9CMvPlayer11MoveKeyProcE7EnumDir");
    g_player_is_attacking = (player_flag_fn)so_find_symbol(&mod, "_ZNK15CMvBattleObject11IsAttackingEv");
    g_fairy_on_skill = (fairy_skill_fn)so_find_symbol(&mod, "_ZN14CMvFairyObject7OnSkillEv");
    g_orig_forced_stop_bgm = (sound_stop_fn)so_find_symbol(&mod, "_ZN8CGsSound13ForcedStopBGMEv");
    g_orig_multi_forced_stop_bgm = (sound_stop_fn)so_find_symbol(&mod, "_ZN13CGsMultiSound13ForcedStopBGMEv");
    g_orig_sound_suspend = (sound_stop_fn)so_find_symbol(&mod, "_ZN8CGsSound7SuspendEv");
    g_orig_multi_suspend = (sound_stop_fn)so_find_symbol(&mod, "_ZN13CGsMultiSound7SuspendEv");
    g_get_device_info = (get_devinfo_fn)so_find_symbol(&mod, "getDeviceInfo");
    g_get_screen_fb = (get_fb_fn)so_find_symbol(&mod, "MC_grpGetScreenFrameBuffer");
    g_orig_create_fb = (create_fb_fn)so_find_symbol(&mod, "MC_grpCreateOffScreenFrameBuffer");
    g_gfx_inst = (get_inst_fn)so_find_symbol(&mod, "_ZN12CGsSingletonI11CGsGraphicsE10GetInstPtrEv");
    g_main_buf_fn = (get_inst_fn)so_find_symbol(&mod, "GcxGetMainScreenBuffer");
    g_gfx_set_clip = (gfx_set_clip_fn)so_find_symbol(&mod, "_ZN11CGsGraphics11SetClipRectEP7TGXRECT");
    g_buf_set_clip = (buf_set_clip_fn)so_find_symbol(&mod, "_ZN16CGcxScreenBuffer11SetClipRectEiiii");

    so_hook_symbol(&mod, "printf", (void *)hook_noop_printf);
    so_hook_symbol(&mod, "puts", (void *)hook_noop_puts);
    so_hook_symbol(&mod, "__android_log_print", (void *)hook_noop_android_log);
    so_hook_symbol(&mod, "__android_log_vprint", (void *)hook_noop_android_log);
    g_orig_get_action_dir_old = (fn_get_dir_t)so_find_symbol(&mod, "_ZNK9CMvObject15GetActionDirOldEv");
    if (g_orig_get_action_dir_old) {
        so_hook_symbol(&mod, "_ZNK9CMvObject15GetActionDirOldEv", (void *)hook_get_action_dir_old);
    }
    g_orig_get_action_dir = (fn_get_dir_t)so_find_symbol(&mod, "_ZNK9CMvObject12GetActionDirEv");
    if (g_orig_get_action_dir) {
        so_hook_symbol(&mod, "_ZNK9CMvObject12GetActionDirEv", (void *)hook_get_action_dir);
    }
    so_hook_symbol(&mod, "platformGetDeviceHeight", (void *)hook_platform_fb_height);
    so_hook_symbol(&mod, "platformGetFramebufferHeight", (void *)hook_platform_fb_height);
    so_hook_symbol(&mod, "_ZN11CGsGraphics9GetHeightEv", (void *)hook_gfx_get_height);
    so_hook_symbol(&mod, "_ZNK16CGcxScreenBuffer14GetFrameHeightEv", (void *)hook_gfx_get_height);
    so_hook_symbol(&mod, "_ZN16CGcxScreenBuffer11SetClipRectEiiii", (void *)hook_buf_set_clip);
    so_hook_symbol(&mod, "_ZN16CGcxScreenBuffer11SetClipRectEP7TGXRECT", (void *)hook_buf_set_clip_rect);
    so_hook_symbol(&mod, "MC_grpCreateOffScreenFrameBuffer", (void *)hook_create_offscreen_fb);
    g_orig_sayui_get_rect = (sayui_get_rect_fn)so_find_symbol(&mod, "_ZN8CMvSayUI13GetWindowRectEi");
    if (g_orig_sayui_get_rect) {
        so_hook_symbol(&mod, "_ZN8CMvSayUI13GetWindowRectEi", (void *)hook_sayui_get_window_rect);
    }
    /* CMvLayer::Draw: draw full height (mov r2, r0; nop instead of sub.w r2, r0, #32) */
    {
        uint16_t *ld = (uint16_t *)(mod.load_bias + 0x11d924);
        ld[0] = 0x4602;
        ld[1] = 0xbf00;
        __builtin___clear_cache((char *)ld, (char *)(ld + 2));
    }
    /* CMvGameUI::DrawGameMenu: pass y_off = 60 to CGsUIObj::DrawAll(0, 60, 1, 0) */
    {
        uint16_t *da = (uint16_t *)(mod.load_bias + 0x10b238);
        da[0] = 0x2200; /* movs r2, #0 */
        da[1] = 0x920e; /* str  r2, [sp, #56] */
        da[2] = 0x9200; /* str  r2, [sp, #0]  */
        da[3] = 0x2100; /* movs r1, #0 */
        da[4] = 0x223c; /* movs r2, #60 */
        da[5] = 0x9b10; /* ldr  r3, [sp, #64] */
        __builtin___clear_cache((char *)da, (char *)(da + 6));
    }
    /* CMvGameUI::DrawClock: shift clock Y from 205 down to 265 (r0 is 200 here, adds r0, #65) */
    {
        uint16_t *dc = (uint16_t *)(mod.load_bias + 0x10d626);
        dc[0] = 0x3041; /* adds r0, #65 */
        __builtin___clear_cache((char *)dc, (char *)(dc + 1));
    }
    /* CMvGameUI::DrawFairyInfo: shift fairy overlay Y by +60 (mvn.w r0, #59 -> -60) */
    {
        static const uint32_t fairy_offs[2] = { 0x10cbb6, 0x10cc20 };
        for (size_t i = 0; i < 2; i++) {
            uint16_t *fi = (uint16_t *)(mod.load_bias + fairy_offs[i]);
            fi[0] = 0xf06f;
            fi[1] = 0x003b;
            __builtin___clear_cache((char *)fi, (char *)(fi + 2));
        }
    }
    /* CMvGameUI::DrawHeroGage: force y_off = 60 in r1 for HP, SP, and EXP */
    {
        static const uint32_t gage_offs[3] = { 0x10ce8e, 0x10d084, 0x10d226 };
        for (size_t i = 0; i < 3; i++) {
            uint16_t *hg = (uint16_t *)(mod.load_bias + gage_offs[i]);
            hg[0] = 0x213c; /* movs r1, #60 */
            __builtin___clear_cache((char *)hg, (char *)(hg + 1));
        }
    }
    /* CMvGameUI::DrawGameMenu: shift Lv number Y by +60 (add.w r3, r1, #55) */
    {
        uint16_t *lv = (uint16_t *)(mod.load_bias + 0x10b2b6);
        lv[0] = 0xf101;
        lv[1] = 0x0337;
        __builtin___clear_cache((char *)lv, (char *)(lv + 2));
    }
    /* CMvGameUI::DrawHeroFace: shift portrait Y by +60 (mvn.w r0, #59 -> -60) */
    {
        uint16_t *hf = (uint16_t *)(mod.load_bias + 0x10ca14);
        hf[0] = 0xf06f;
        hf[1] = 0x003b;
        __builtin___clear_cache((char *)hf, (char *)(hf + 2));
    }
    /* CMvGameUI::DrawQuickSlot: shift skill icon Y by +60 (7 -> 67) and item icon Y by +60 (12 -> 72) */
    {
        uint16_t *qs = (uint16_t *)(mod.load_bias + 0x10d3d6);
        qs[0] = 0x3043; /* adds r0, #67 */
        __builtin___clear_cache((char *)qs, (char *)(qs + 1));
        uint16_t *qi = (uint16_t *)(mod.load_bias + 0x10d51e);
        qi[0] = 0x2148; /* movs r1, #72 */
        __builtin___clear_cache((char *)qi, (char *)(qi + 1));
    }
    /* CMvSayUI::DrawSayUI: shift dialog UI & name box (CGsUIObj::Draw) Y by +60 (0 -> 60), keep X=0 */
    {
        uint16_t *ds = (uint16_t *)(mod.load_bias + 0x108422);
        ds[0] = 0x223c; /* movs r2, #60 (y = 60) */
        uint16_t *ds_x = (uint16_t *)(mod.load_bias + 0x10842c);
        ds_x[0] = 0x2100; /* movs r1, #0 (x = 0) */
        __builtin___clear_cache((char *)ds, (char *)(ds_x + 1));
        uint16_t *dn = (uint16_t *)(mod.load_bias + 0x1085ca);
        dn[0] = 0x223c; /* movs r2, #60 (y = 60) */
        uint16_t *dn_x = (uint16_t *)(mod.load_bias + 0x1085d6);
        dn_x[0] = 0x2100; /* movs r1, #0 (x = 0) */
        __builtin___clear_cache((char *)dn, (char *)(dn_x + 1));
    }
    so_hook_symbol(&mod, "_ZN10GVUISystem4DrawEv", (void *)hook_player_controller_draw);
    so_hook_symbol(&mod, "_ZN14GVUIController4DrawEv", (void *)hook_player_controller_draw);
    so_hook_symbol(&mod, "_ZN20GVUIPlayerController4DrawEv", (void *)hook_player_controller_draw);
    so_hook_symbol(&mod, "_ZN6CMvApp16DrawTouchClrIconEv", (void *)hook_player_controller_draw);
    so_hook_symbol(&mod, "_ZN6CMvApp16DrawTouchClrIconEii", (void *)hook_player_controller_draw);
    so_hook_symbol(&mod, "_ZN9CMvPlayer11MoveKeyProcE7EnumDir", (void *)hook_move_key_proc);
    so_hook_symbol(&mod, "_ZN8CGsSound13ForcedStopBGMEv", (void *)hook_forced_stop_bgm);
    so_hook_symbol(&mod, "_ZN13CGsMultiSound13ForcedStopBGMEv", (void *)hook_multi_forced_stop_bgm);
    so_hook_symbol(&mod, "_ZN8CGsSound7SuspendEv", (void *)hook_sound_suspend);
    so_hook_symbol(&mod, "_ZN13CGsMultiSound7SuspendEv", (void *)hook_multi_suspend);

    install_crash_handler();
    mkdir("userdata", 0755);
    falso_jni_init(&apk, "userdata");
    void *vm = falso_jni_get_vm();
    void *env = falso_jni_get_env();
    g_env = env;

    if (!headless) {
        miyoo_fb_set_stretch(0); /* 400x240 aspect-preserving */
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
        fprintf(stderr, "[main_z2] ERROR: missing JNI entrypoints (init=%p, render=%p)\n",
                (void *)fn_init, (void *)fn_render);
        falso_jni_shutdown();
        so_unload(&mod);
        apk_close(&apk);
        return 1;
    }

    if (fn_onload) {
        jint ver = fn_onload(vm, NULL);
        fprintf(stderr, "[main_z2] JNI_OnLoad -> 0x%x\n", ver);
    }
    if (fn_init_ref) fn_init_ref(env, NULL);
    if (fn_nexus_one) fn_nexus_one(env, NULL, 1);
    if (fn_init) {
        fprintf(stderr, "[main_z2] Calling NativeInit()...\n");
        fn_init(env, NULL);
    }
    if (fn_resize) {
        fprintf(stderr, "[main_z2] Calling NativeResize(640, 480)...\n");
        fn_resize(env, NULL, 640, 480);
    }
    if (g_get_device_info) {
        int *di = (int *)g_get_device_info();
        if (di) {
            di[3] = 300;
            di[5] = 300;
            di[7] = 300;
        }
    }
    if (g_get_screen_fb) {
        int *sfb = (int *)g_get_screen_fb(0);
        if (sfb) sfb[1] = 300;
    }
    if (g_main_buf_fn && g_buf_set_clip) {
        void *mbuf = g_main_buf_fn();
        if (mbuf) g_buf_set_clip(mbuf, 0, 0, 400, 300);
    }
    if (g_gfx_inst && g_gfx_set_clip) {
        void *gfx = g_gfx_inst();
        if (gfx) g_gfx_set_clip(gfx, NULL);
    }

    uint64_t next_frame_ns = miyoo_now_ns();
    uint64_t t_start = next_frame_ns;
    int f = 0;

    while (!g_quit_requested && !falso_jni_should_quit() && (frames <= 0 || f < frames)) {
        if (!headless) {
            miyoo_input_poll(on_key_event, on_touch_event, on_quit_event);
            miyoo_input_update_cursor(on_touch_event);
        }
        if (auto_continue && (f == 130 || f == 190 || f == 240)) {
            on_key_event(1, -5);
            on_key_event(0, -5);
        }
        gles1_reset_frame_stats();
        if (g_main_buf_fn) {
            uint8_t *mbuf = (uint8_t *)g_main_buf_fn();
            if (mbuf) {
                int16_t *clip = (int16_t *)(mbuf + 72);
                if (clip[3] < 300) clip[3] = 300;
            }
        }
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

        if (frames > 0 && (f < 5 || (f % 300) == 0)) {
            int dbg_w = 0, dbg_h = 0, dbg_p = 0;
            gles1_get_frame_rgb565(&dbg_w, &dbg_h, &dbg_p);
            int16_t *c = g_main_buf_fn ? (int16_t *)((char *)g_main_buf_fn() + 72) : NULL;
            fprintf(stderr, "[main_z2] frame=%d tex=%dx%d pitch=%d ui=%d clip=%d,%d,%d,%d\n",
                    f, dbg_w, dbg_h, dbg_p, falso_jni_get_ui_status(),
                    c ? c[0] : -1, c ? c[1] : -1, c ? c[2] : -1, c ? c[3] : -1);
        }

        if (fb_ok) {
            int sw = 0, sh = 0, spitch = 0;
            const uint16_t *rgb565 = gles1_get_frame_rgb565(&sw, &sh, &spitch);
            if (rgb565) {
                if (is_pure_gameplay()) {
                    z2_draw_hud_button_badges((uint16_t *)rgb565, sw, sh, spitch);
                }
                int cx = 0, cy = 0;
                int show_cur = miyoo_input_get_cursor(&cx, &cy);
                miyoo_fb_present_async(&fb, rgb565, sw, sh, spitch, show_cur, cx, cy);
                if (f == dump_frame) {
                    FILE *pf = fopen("/tmp/z2_frame.ppm", "wb");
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
                        fprintf(stderr, "[main_z2] Dumped /tmp/z2_frame.ppm (%dx%d)\n", sw, sh);
                    }
                }
            }
            uint64_t frame_ns = is_pure_gameplay() ? 33333333ULL : 16666667ULL;
            miyoo_pace_frame(&next_frame_ns, frame_ns);
        }
        f++;
    }

    uint64_t elapsed_ms = (miyoo_now_ns() - t_start) / 1000000ULL;
    if (elapsed_ms > 0) {
        fprintf(stderr, "[main_z2] Rendered %d frames in %llu ms (%.1f FPS)\n",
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
    fprintf(stderr, "[main_z2] Clean exit.\n");
    return 0;
}
