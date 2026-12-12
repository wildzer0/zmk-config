/*
 * Schermata di stato verticale 32x128 per l'OLED 128x32 montato in verticale.
 * Si disegna in un buffer "logico" 32 larghi x 128 alti, ruotato mentre si
 * scrive nel canvas fisico 128x32. Nessun widget LVGL, solo pixel.
 *
 * Dall'alto: uscita (USB / BTn) + 5 pallini profilo, layer + etichetta
 * MAC/WIN, modificatori, batteria (% e tensione, "CARICA" con USB).
 * Quando scatta una combo, al posto di layer e modificatori compare per un
 * attimo il riquadro COMBO col nome del nodo (senza il prefisso "combo_").
 * Verso di rotazione: CONFIG_KB40H_UI_ROTATE_CCW.
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>
#include <ctype.h>

#include <dt-bindings/zmk/modifiers.h>
#include <zmk/display.h>
#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/keycode_state_changed.h>
#include <zmk/events/position_state_changed.h>
#if IS_ENABLED(CONFIG_ZMK_BLE)
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/ble.h>
#endif
#include <zmk/keymap.h>
#include <zmk/battery.h>
#include <zmk/endpoints.h>
#include <zmk/hid.h>
#include <zmk/usb.h>
#include <zmk/matrix.h>
#include <zmk/virtual_key_position.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define PHYS_W 128
#define PHYS_H 32
#define LOG_W 32
#define LOG_H 128
#define PAL_BYTES 8 /* palette di LV_IMG_CF_INDEXED_1BIT davanti ai pixel */
#define STRIDE (PHYS_W / 8)

#define INK 0 /* "nero" per LVGL; il pannello e' in inversione */
#define BG 1

#define MAC_LAYER 1 /* indice del layer MAC nel keymap */
#define COMBO_SHOW_MS 1500

static uint8_t phys_buf[LV_CANVAS_BUF_SIZE_INDEXED_1BIT(PHYS_W, PHYS_H)];
static lv_obj_t *canvas;

/* ---------- pixel ---------- */

static void put_px(int lx, int ly, int v) {
    if (lx < 0 || lx >= LOG_W || ly < 0 || ly >= LOG_H) {
        return;
    }
#if IS_ENABLED(CONFIG_KB40H_UI_ROTATE_CCW)
    int px = ly, py = PHYS_H - 1 - lx;
#else
    int px = PHYS_W - 1 - ly, py = lx;
#endif
    uint8_t *b = &phys_buf[PAL_BYTES + py * STRIDE + px / 8];
    uint8_t m = 0x80 >> (px % 8);
    if (v) {
        *b |= m;
    } else {
        *b &= ~m;
    }
}

static void fill_rect(int x, int y, int w, int h, int v) {
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            put_px(x + i, y + j, v);
        }
    }
}

static void frame_rect(int x, int y, int w, int h, int v) {
    fill_rect(x, y, w, 1, v);
    fill_rect(x, y + h - 1, w, 1, v);
    fill_rect(x, y, 1, h, v);
    fill_rect(x + w - 1, y, 1, h, v);
}

static void bitmap_rows(int x, int y, const char *const *rows, int n, int ink) {
    for (int j = 0; j < n; j++) {
        for (int i = 0; rows[j][i]; i++) {
            if (rows[j][i] == '#') {
                put_px(x + i, y + j, ink);
            }
        }
    }
}

/* ---------- testo grande: unscii 8x8 (i bitmap LVGL sono impacchettati) ---------- */

static void draw_char8(int x, int y, char c, int ink) {
    const lv_font_t *font = &lv_font_unscii_8;
    lv_font_glyph_dsc_t dsc;
    if (!lv_font_get_glyph_dsc(font, &dsc, (uint32_t)c, 0) || dsc.bpp != 1) {
        return;
    }
    const uint8_t *bm = lv_font_get_glyph_bitmap(font, (uint32_t)c);
    if (bm == NULL) {
        return;
    }
    int top = y + font->line_height - font->base_line - dsc.box_h - dsc.ofs_y;
    for (int j = 0; j < dsc.box_h; j++) {
        for (int i = 0; i < dsc.box_w; i++) {
            int bit = j * dsc.box_w + i;
            if (bm[bit / 8] & (0x80 >> (bit % 8))) {
                put_px(x + dsc.ofs_x + i, top + j, ink);
            }
        }
    }
}

static void text8_center(int y, const char *s, int ink) {
    int x = (LOG_W - 8 * (int)strlen(s)) / 2;
    for (; *s; s++, x += 8) {
        draw_char8(x, y, *s, ink);
    }
}

/* ---------- testo piccolo: font 3x5 ---------- */

static const char *const font35[][5] = {
    ['A' - 32] = {".#.", "#.#", "###", "#.#", "#.#"}, ['B' - 32] = {"##.", "#.#", "##.", "#.#", "##."},
    ['C' - 32] = {".##", "#..", "#..", "#..", ".##"}, ['D' - 32] = {"##.", "#.#", "#.#", "#.#", "##."},
    ['E' - 32] = {"###", "#..", "##.", "#..", "###"}, ['F' - 32] = {"###", "#..", "##.", "#..", "#.."},
    ['G' - 32] = {".##", "#..", "#.#", "#.#", ".##"}, ['H' - 32] = {"#.#", "#.#", "###", "#.#", "#.#"},
    ['I' - 32] = {"###", ".#.", ".#.", ".#.", "###"}, ['J' - 32] = {"..#", "..#", "..#", "#.#", ".#."},
    ['K' - 32] = {"#.#", "#.#", "##.", "#.#", "#.#"}, ['L' - 32] = {"#..", "#..", "#..", "#..", "###"},
    ['M' - 32] = {"#.#", "###", "###", "#.#", "#.#"}, ['N' - 32] = {"##.", "#.#", "#.#", "#.#", "#.#"},
    ['O' - 32] = {".#.", "#.#", "#.#", "#.#", ".#."}, ['P' - 32] = {"##.", "#.#", "##.", "#..", "#.."},
    ['Q' - 32] = {".#.", "#.#", "#.#", "##.", ".##"}, ['R' - 32] = {"##.", "#.#", "##.", "#.#", "#.#"},
    ['S' - 32] = {".##", "#..", ".#.", "..#", "##."}, ['T' - 32] = {"###", ".#.", ".#.", ".#.", ".#."},
    ['U' - 32] = {"#.#", "#.#", "#.#", "#.#", "###"}, ['V' - 32] = {"#.#", "#.#", "#.#", "#.#", ".#."},
    ['W' - 32] = {"#.#", "#.#", "###", "###", "#.#"}, ['X' - 32] = {"#.#", "#.#", ".#.", "#.#", "#.#"},
    ['Y' - 32] = {"#.#", "#.#", ".#.", ".#.", ".#."}, ['Z' - 32] = {"###", "..#", ".#.", "#..", "###"},
    ['0' - 32] = {"###", "#.#", "#.#", "#.#", "###"}, ['1' - 32] = {".#.", "##.", ".#.", ".#.", "###"},
    ['2' - 32] = {"##.", "..#", ".#.", "#..", "###"}, ['3' - 32] = {"##.", "..#", ".#.", "..#", "##."},
    ['4' - 32] = {"#.#", "#.#", "###", "..#", "..#"}, ['5' - 32] = {"###", "#..", "##.", "..#", "##."},
    ['6' - 32] = {".##", "#..", "###", "#.#", "###"}, ['7' - 32] = {"###", "..#", ".#.", ".#.", ".#."},
    ['8' - 32] = {"###", "#.#", "###", "#.#", "###"}, ['9' - 32] = {"###", "#.#", "###", "..#", "##."},
    [',' - 32] = {"...", "...", "...", ".#.", "#.."}, ['.' - 32] = {"...", "...", "...", "...", ".#."},
    ['%' - 32] = {"#.#", "..#", ".#.", "#..", "#.#"},
};

static void draw_char5(int x, int y, char c, int ink) {
    c = toupper((unsigned char)c);
    if (c < 32 || c >= 32 + (int)ARRAY_SIZE(font35) || font35[c - 32][0] == NULL) {
        return;
    }
    bitmap_rows(x, y, font35[c - 32], 5, ink);
}

static void text5_center(int cx_x0, int cx_w, int y, const char *s, int ink) {
    int w = 4 * (int)strlen(s) - 1;
    int x = cx_x0 + (cx_w - w) / 2;
    for (; *s; s++, x += 4) {
        draw_char5(x, y, *s, ink);
    }
}

/* ---------- stato ---------- */

struct state {
    bool usb;
    uint8_t profile;
    uint8_t layer; /* 0 = BASE, altrimenti indice del layer piu' alto (>= 2) */
    bool mac;
    uint8_t mods;
    uint8_t batt;
    int mv;
    bool charging;
    int combo; /* indice della combo in mostra, -1 = nessuna */
};

static struct state st = {.combo = -1};
static struct state drawn;
static bool drawn_valid;

static int battery_mv(void) {
#if DT_HAS_CHOSEN(zmk_battery)
    const struct device *dev = DEVICE_DT_GET(DT_CHOSEN(zmk_battery));
    struct sensor_value v;
    if (device_is_ready(dev) && sensor_channel_get(dev, SENSOR_CHAN_GAUGE_VOLTAGE, &v) == 0) {
        return v.val1 * 1000 + v.val2 / 1000;
    }
#endif
    return 0;
}

static void read_state(void) {
    struct zmk_endpoint_instance ep = zmk_endpoints_selected();
    st.usb = (ep.transport == ZMK_TRANSPORT_USB);
    st.profile = 0;
#if IS_ENABLED(CONFIG_ZMK_BLE)
    st.profile = zmk_ble_active_profile_index();
#endif
    st.layer = 0;
    for (int l = ZMK_KEYMAP_LAYERS_LEN - 1; l >= 2; l--) {
        if (zmk_keymap_layer_active(l)) {
            st.layer = l;
            break;
        }
    }
    st.mac = zmk_keymap_layer_active(MAC_LAYER);
    zmk_mod_flags_t m = zmk_hid_get_explicit_mods();
    st.mods = ((m & (MOD_LSFT | MOD_RSFT)) ? 1 : 0) | ((m & (MOD_LCTL | MOD_RCTL)) ? 2 : 0) |
              ((m & (MOD_LALT | MOD_RALT)) ? 4 : 0) | ((m & (MOD_LGUI | MOD_RGUI)) ? 8 : 0);
    st.batt = zmk_battery_state_of_charge();
    st.mv = battery_mv();
    st.charging = zmk_usb_is_powered() && st.batt < 100;
}

/* ---------- nomi combo (dai nodi devicetree) ---------- */

#if DT_HAS_COMPAT_STATUS_OKAY(zmk_combos)
#define COMBO_NAME(n) DT_NODE_FULL_NAME(n)
static const char *const combo_names[] = {
    DT_FOREACH_CHILD_STATUS_OKAY_SEP(DT_INST(0, zmk_combos), COMBO_NAME, (, ))};
#define COMBO_COUNT ARRAY_SIZE(combo_names)
#else
static const char *const combo_names[] = {""};
#define COMBO_COUNT 0
#endif

static void combo_label(int idx, char *out, size_t n) {
    const char *s = combo_names[idx];
    if (strncmp(s, "combo_", 6) == 0) {
        s += 6;
    }
    size_t i = 0;
    for (; s[i] && i < 4 && i < n - 1; i++) {
        out[i] = toupper((unsigned char)s[i]);
    }
    out[i] = 0;
}

/* ---------- disegno ---------- */

static const char *const mod_glyph[4][5] = {
    {".#.", "###", ".#.", ".#.", ".#."}, /* shift */
    {".#.", "#.#", "...", "...", "..."}, /* ctrl */
    {"##.", ".#.", ".#.", ".##", "..."}, /* alt */
    {"...", "#.#", "###", "#.#", "..."}, /* gui/cmd */
};

static const char *const bolt[10] = {"....##", "...###", "..###.", ".###..", "#####.",
                                     "######", "..###.", ".###..", ".##...", "##...."};

static void render(void) {
    memset(&phys_buf[PAL_BYTES], 0xFF, sizeof(phys_buf) - PAL_BYTES);
    char line[12];

    /* uscita + profili */
    if (st.usb) {
        text8_center(3, "USB", INK);
    } else {
        snprintf(line, sizeof(line), "BT%d", st.profile + 1);
        text8_center(3, line, INK);
    }
    for (int i = 0; i < 5; i++) {
        int x = 2 + i * 6;
        if (!st.usb && i == st.profile) {
            fill_rect(x, 14, 4, 4, INK);
            put_px(x, 14, BG);
            put_px(x + 3, 14, BG);
            put_px(x, 17, BG);
            put_px(x + 3, 17, BG);
        } else {
            frame_rect(x, 14, 4, 4, INK);
            put_px(x, 14, BG);
            put_px(x + 3, 14, BG);
            put_px(x, 17, BG);
            put_px(x + 3, 17, BG);
        }
    }
    fill_rect(1, 22, LOG_W - 2, 1, INK);

    if (st.combo >= 0 && st.combo < (int)COMBO_COUNT) {
        /* riquadro combo al posto di layer e modificatori */
        fill_rect(1, 25, LOG_W - 2, 37, INK);
        text5_center(1, LOG_W - 2, 31, "COMBO", BG);
        char name[8];
        combo_label(st.combo, name, sizeof(name));
        int x = (LOG_W - 8 * (int)strlen(name)) / 2;
        for (const char *p = name; *p; p++, x += 8) {
            draw_char8(x, 43, *p, BG);
        }
    } else {
        /* layer */
        text5_center(0, LOG_W, 25, "LAYER", INK);
        static const char *const names[] = {"BASE", "MAC", "LOW", "RAI", "ADJ"};
        text8_center(32, st.layer < ARRAY_SIZE(names) ? names[st.layer] : "?", INK);
        /* etichetta MAC / WIN */
        if (st.mac) {
            fill_rect(7, 42, 18, 9, INK);
            text5_center(7, 18, 44, "MAC", BG);
        } else {
            frame_rect(7, 42, 18, 9, INK);
            text5_center(7, 18, 44, "WIN", INK);
        }
        fill_rect(1, 53, LOG_W - 2, 1, INK);
        /* modificatori */
        for (int i = 0; i < 4; i++) {
            int x = i * 8;
            if (st.mods & (1 << i)) {
                fill_rect(x, 56, 7, 7, INK);
                bitmap_rows(x + 2, 57, mod_glyph[i], 5, BG);
            } else {
                frame_rect(x, 56, 7, 7, INK);
                bitmap_rows(x + 2, 57, mod_glyph[i], 5, INK);
            }
        }
    }
    fill_rect(1, 65, LOG_W - 2, 1, INK);

    /* batteria: corpo 10x22, cappuccio 4x2 */
    fill_rect(14, 68, 4, 2, INK);
    frame_rect(11, 70, 10, 22, INK);
    if (st.charging) {
        bitmap_rows(13, 76, bolt, 10, INK);
    } else {
        int h = 18 * st.batt / 100;
        fill_rect(13, 90 - h, 6, h, INK);
    }
    if (st.charging) {
        text5_center(0, LOG_W, 97, "CARICA", INK);
    } else {
        snprintf(line, sizeof(line), "%d%%", st.batt);
        text8_center(95, line, INK);
    }
    if (st.mv > 0) {
        snprintf(line, sizeof(line), "%d,%02dV", st.mv / 1000, (st.mv % 1000) / 10);
        text5_center(0, LOG_W, 108, line, INK);
    }
}

static void redraw_cb(struct k_work *work) {
    if (canvas == NULL) {
        return;
    }
    int combo = st.combo; /* lo imposta solo la combo, lo preserviamo */
    read_state();
    st.combo = combo;
    if (drawn_valid && memcmp(&drawn, &st, sizeof(st)) == 0) {
        return;
    }
    drawn = st;
    drawn_valid = true;
    render();
    lv_obj_invalidate(canvas);
}

K_WORK_DEFINE(redraw_work, redraw_cb);

static void combo_clear_cb(struct k_work *work) {
    st.combo = -1;
    k_work_submit_to_queue(zmk_display_work_q(), &redraw_work);
}

K_WORK_DELAYABLE_DEFINE(combo_clear_work, combo_clear_cb);

static int status_listener_cb(const zmk_event_t *eh) {
    if (!zmk_display_is_initialized()) {
        return ZMK_EV_EVENT_BUBBLE;
    }
    const struct zmk_position_state_changed *pe = as_zmk_position_state_changed(eh);
    if (pe != NULL) {
        int base = ZMK_VIRTUAL_KEY_POSITION_COMBO(0);
        if (pe->state && (int)pe->position >= base && (int)pe->position < base + (int)COMBO_COUNT) {
            st.combo = pe->position - base;
            k_work_reschedule_for_queue(zmk_display_work_q(), &combo_clear_work,
                                        K_MSEC(COMBO_SHOW_MS));
        } else {
            return ZMK_EV_EVENT_BUBBLE;
        }
    }
    k_work_submit_to_queue(zmk_display_work_q(), &redraw_work);
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(kb40h_status, status_listener_cb);
ZMK_SUBSCRIPTION(kb40h_status, zmk_layer_state_changed);
ZMK_SUBSCRIPTION(kb40h_status, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(kb40h_status, zmk_endpoint_changed);
ZMK_SUBSCRIPTION(kb40h_status, zmk_usb_conn_state_changed);
ZMK_SUBSCRIPTION(kb40h_status, zmk_keycode_state_changed);
ZMK_SUBSCRIPTION(kb40h_status, zmk_position_state_changed);
#if IS_ENABLED(CONFIG_ZMK_BLE)
ZMK_SUBSCRIPTION(kb40h_status, zmk_ble_active_profile_changed);
#endif

lv_obj_t *zmk_display_status_screen() {
    lv_obj_t *screen = lv_obj_create(NULL);

    canvas = lv_canvas_create(screen);
    lv_canvas_set_buffer(canvas, phys_buf, PHYS_W, PHYS_H, LV_IMG_CF_INDEXED_1BIT);
    lv_canvas_set_palette(canvas, 0, lv_color_black());
    lv_canvas_set_palette(canvas, 1, lv_color_white());
    lv_obj_align(canvas, LV_ALIGN_TOP_LEFT, 0, 0);

    read_state();
    drawn = st;
    drawn_valid = true;
    render();
    return screen;
}
