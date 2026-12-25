// settings.h — the "Settings" screen: a list of cards. "Display": brightness (display.h); "Always On": toggle switch
// kept in the list (dim Always On clock vs dark screen when idle, power.h); "Dim after": idle seconds before dimming
// (15 s, 30 s, 1 min, 2 min, 5 min, or Never = idle 0); "Battery": level and history (battery.h); "Alarm volume"
// (alarm.h). A tap on a card with a screen opens it over Settings (back — swipe from the left edge, to the face — down
// from the top or up from the bottom edge).
//
// What is set here is kept in flash (NVS, namespace "halowatch": "bright", "lock", "aod", "idle", "fmt24", "tz_idx"): read in setup()
// before halo_begin, written from loop() (a flash write stalls the other core for a moment — not in the middle of a
// frame); brightness and idle timeout 0.8 s after the last change, lock and Always On at once. Serial aod/idle commands
// change the same variables and are saved too.
// Included from HaloWatch.ino after display.h and battery.h (and power.h / alarm.h).
#include <Preferences.h>

static char pw_aod_sub[24], pw_idle_sub[16];

static void settings_fmt_timeout(char *buf, size_t n, int s) {
  if (s <= 0) snprintf(buf, n, "Never");
  else if (s % 60 == 0) snprintf(buf, n, "%d min", s / 60);
  else snprintf(buf, n, "%d s", s);
}

// ---------- "Dim after" timeout picker ----------
static const int TO_VALS[6] = {15, 30, 60, 120, 300, 0};
static const float TO_X[2] = {150.0f, 316.0f}, TO_Y[3] = {206.0f, 268.0f, 330.0f};
static HaloItem to_head, to_cur, to_btn[6], to_txt[6];
static Press to_press[6];
static float to_mid_head, to_mid_cur, to_mid_btn[6];
static char to_lbl[6][12], to_big[16];

static void timeout_build_texts() {
  for (int j = 0; j < 6; j++) settings_fmt_timeout(to_lbl[j], sizeof(to_lbl[j]), TO_VALS[j]);
  settings_fmt_timeout(to_big, sizeof(to_big), pw_idle_s);
  to_mid_head = halo_text_mid(t_title, "Dim after");
  to_mid_cur = halo_text_mid(t_title, to_big);
  for (int j = 0; j < 6; j++) to_mid_btn[j] = halo_text_mid(t_title, to_lbl[j]);
}

static void timeout_enter() {
  timeout_build_texts();
  for (auto &p : to_press) halo_spring_set(p.s, 0), p.going_down = false;
}

static void timeout_update(float dt) {
  HaloFinger &f = halo_finger;
  if (f.pressed && !f.owner) {
    for (int j = 0; j < 6; j++) {
      const int c = j % 2, r = j / 2;
      if (fabsf(f.x - TO_X[c]) <= 77 && fabsf(f.y - TO_Y[r]) <= 27) {
        halo_finger_claim(&to_head);
        pw_idle_s = TO_VALS[j];
        pw_active_us = esp_timer_get_time();
        timeout_build_texts();
        halo_nav_back();
        return;
      }
    }
  }
  for (int j = 0; j < 6; j++) {
    bool held = false;
    if (f.down && f.owner == &to_head)
      for (int k = 0; k < 6; k++)
        if (k == j && fabsf(f.x0 - TO_X[k % 2]) <= 77 && fabsf(f.y0 - TO_Y[k / 2]) <= 27) held = true;
    press_update(to_press[j], held, dt);
  }
}

static void timeout_layout(const HaloView &v) {
  text_mid(to_head, t_title, "Dim after", to_mid_head, CX, 64, 1, TEXT, 1, &halo_black);
  to_head.on_black = true;
  halo_view_commit(to_head, v);
  to_mid_cur = halo_text_mid(t_title, to_big);
  text_mid(to_cur, t_title, to_big, to_mid_cur, CX, 134, 1.5f, TEXT, 1, &halo_black);
  to_cur.on_black = true;
  halo_view_commit(to_cur, v);
  for (int j = 0; j < 6; j++) {
    const int c = j % 2, r = j / 2;
    const float p = halo_clamp01(to_press[j].s.x), sel = TO_VALS[j] == pw_idle_s ? 1.0f : 0.0f;
    HaloItem &b = to_btn[j], &t = to_txt[j];
    b.kind = HI_RRECT, b.x = TO_X[c], b.y = TO_Y[r], b.w = 150, b.h = 50, b.r = 25 + (14 - 25) * p;
    b.scale = 1, b.on_black = true, b.alpha = 1;
    b.color = sel > 0.5f ? 0xFDD663 : CARD_HI;
    halo_view_commit(b, v);
    text_mid(t, t_title, to_lbl[j], to_mid_btn[j], b.x, b.y, 0.95f, sel > 0.5f ? 0x231B00 : TEXT, 1, &b);
    t.on_black = true;
    halo_view_commit(t, v);
  }
}

static void timeout_draw() {
  halo_item_draw(to_head), halo_item_draw(to_cur);
  for (int j = 0; j < 6; j++) halo_item_draw(to_btn[j]), halo_item_draw(to_txt[j]);
}

static const HaloScreen TIMEOUT_SCREEN = {timeout_enter, timeout_update, timeout_layout, timeout_draw, false,
                                          HALO_HOME_BOTH};

// ---------- Settings list ----------
enum : uint8_t { SE_OPEN, SE_TOGGLE_AOD, SE_TOGGLE_FMT24, SE_TOGGLE_TZ };
static char clock_fmt_sub[24], clock_tz_sub[28];
struct SeRow {
  const char *title, *sub, *icon;  // the icon — Font Awesome (ic24)
  uint32_t color;
  const HaloScreen *screen;
  uint8_t action;
};
static const SeRow SE_ROWS[] = {
    {"Display", "brightness", "\uf042", 0xFDD663, &DISPLAY_SCREEN, SE_OPEN},
    {"Clock format", clock_fmt_sub, "\uf042", 0xC58AF9, nullptr, SE_TOGGLE_FMT24},
    {"Timezone", clock_tz_sub, "\uf054", 0xF6B5EA, nullptr, SE_TOGGLE_TZ},
    {"Always On", pw_aod_sub, "\uf185", 0x78D9EC, nullptr, SE_TOGGLE_AOD},
    {"Dim after", pw_idle_sub, "\uf013", 0xA8C7FA, &TIMEOUT_SCREEN, SE_OPEN},
    {"Battery", "level and history", "\uf240", 0x5CF08A, &BATTERY_SCREEN, SE_OPEN},
    {"Alarm volume", al_vol_sub, "\uf028", 0xBAC3FF, &ALARM_VOL_SCREEN, SE_OPEN},
};
#define SE_IDX_AOD 3
#define SE_N (int)(sizeof(SE_ROWS) / sizeof(SE_ROWS[0]))
static HaloList se_list;
static Press se_press[SE_N];
static int se_armed = -1;
static float se_mid_head, se_mid_icon[SE_N];
static HaloItem se_head, se_bg[SE_N], se_disc[SE_N], se_icon[SE_N], se_title[SE_N], se_sub[SE_N], se_tog[SE_N], se_knob[SE_N];
static Preferences se_prefs;
static int se_saved = -1, se_seen = -1;  // the brightness in flash; the last one seen and when it changed
static uint32_t se_changed_at;
static bool se_lock_saved, pw_aod_saved, fmt24_saved;
static uint8_t tz_idx_saved;
static int pw_idle_saved = -1, pw_idle_seen = -1;
static uint32_t pw_idle_chg_at;

static void settings_refresh_texts() {
  snprintf(clock_fmt_sub, sizeof(clock_fmt_sub), clock_24h ? "24-hour format" : "12-hour format");
  snprintf(clock_tz_sub, sizeof(clock_tz_sub), clock_tz_idx ? "Santo Domingo (UTC-4)" : "Zhuhai (UTC+8)");
  snprintf(pw_aod_sub, sizeof(pw_aod_sub), pw_aod_on ? "dim clock when idle" : "screen turns off");
  settings_fmt_timeout(pw_idle_sub, sizeof(pw_idle_sub), pw_idle_s);
}

static void settings_load() {
  se_prefs.begin("halowatch", false);
  dp_value = se_saved = se_seen = constrain((int)se_prefs.getUChar("bright", DP_DEFAULT), 0, DP_STEPS);
  dp_locked = se_lock_saved = se_prefs.getBool("lock", false);
  pw_aod_on = pw_aod_saved = se_prefs.getBool("aod", true);
  pw_idle_s = pw_idle_saved = pw_idle_seen = constrain(se_prefs.getInt("idle", PW_IDLE_S), 0, 3600);
  clock_24h = fmt24_saved = se_prefs.getBool("fmt24", true);
  clock_tz_idx = tz_idx_saved = constrain(se_prefs.getUChar("tz_idx", 0), 0, 1);
  clock_apply_tz();
  settings_refresh_texts();
}

static void settings_save_poll() {  // from loop()
  if (halo_finger.down) return;  // flash writes stall caches — never mid-touch
  if (dp_locked != se_lock_saved) se_lock_saved = dp_locked, se_prefs.putBool("lock", se_lock_saved);  // at once
  if (pw_aod_on != pw_aod_saved) pw_aod_saved = pw_aod_on, se_prefs.putBool("aod", pw_aod_saved);
  if (clock_24h != fmt24_saved) fmt24_saved = clock_24h, se_prefs.putBool("fmt24", fmt24_saved);
  if (clock_tz_idx != tz_idx_saved) tz_idx_saved = clock_tz_idx, se_prefs.putUChar("tz_idx", tz_idx_saved);
  const int v = dp_value;
  if (v != se_seen) se_seen = v, se_changed_at = millis();
  if (v != se_saved && millis() - se_changed_at > 800) {
    se_prefs.putUChar("bright", v), se_saved = v;
    LOG("brightness %d/%d (%d) saved\n", v, DP_STEPS, DP_LEVEL[v]);
  }
  if (pw_idle_s != pw_idle_seen) pw_idle_seen = pw_idle_s, pw_idle_chg_at = millis();
  if (pw_idle_s != pw_idle_saved && millis() - pw_idle_chg_at > 800) {
    pw_idle_saved = pw_idle_s;
    se_prefs.putInt("idle", pw_idle_saved);
    LOG("idle timeout %d s saved\n", pw_idle_saved);
  }
}

static void settings_build() {
  float h[SE_N + 1];
  h[0] = M_HEAD_H;
  for (int i = 0; i < SE_N; i++) h[i + 1] = M_ITEM_H;
  halo_list_init(se_list, h, SE_N + 1, 64, 330, true);
  se_mid_head = halo_text_mid(t_title, "Settings");
  for (int i = 0; i < SE_N; i++) se_mid_icon[i] = halo_text_mid(ic24, SE_ROWS[i].icon);
  settings_refresh_texts();
}

static void settings_enter() {  // from the top
  halo_list_reset(se_list);
  se_armed = -1;
  for (auto &p : se_press) halo_spring_set(p.s, 0), p.going_down = false;
}

static void settings_update(float dt) {
  settings_refresh_texts();
  HaloFinger &f = halo_finger;
  halo_list_update(se_list, dt);
  if (f.pressed) {  // which row the finger came down on (rows are the list's items 1..)
    const int i = halo_list_hit(se_list, f.y0) - 1;
    se_armed = i >= 0 && i < SE_N && fabsf(f.x0 - CX) < M_ITEM_W / 2 * se_list.fx[i + 1].s ? i : -1;
  }
  if (f.dragging) se_armed = -1;
  if (f.tap && se_armed >= 0) {
    if (SE_ROWS[se_armed].action == SE_TOGGLE_AOD) {
      pw_aod_on = !pw_aod_on;
      settings_refresh_texts();
      LOG("aod: %s\n", pw_aod_on ? "on" : "off");
    } else if (SE_ROWS[se_armed].action == SE_TOGGLE_FMT24) {
      clock_24h = !clock_24h;
      fc_min = fc_hour = -1, clock_m = clock_h = -1;
      settings_refresh_texts();
      Serial.printf("clock: format %s\n", clock_24h ? "24h" : "12h");
    } else if (SE_ROWS[se_armed].action == SE_TOGGLE_TZ) {
      clock_tz_idx = clock_tz_idx ? 0 : 1;
      clock_apply_tz();
      fc_min = fc_hour = fc_yday = -1, fc_check = true, clock_m = clock_h = -1;
      settings_refresh_texts();
      Serial.printf("clock: timezone %s\n", clock_tz_idx ? "Santo Domingo UTC-4" : "Zhuhai UTC+8");
    } else if (SE_ROWS[se_armed].screen) {
      halo_nav_open(*SE_ROWS[se_armed].screen);
    }
  }
  for (int i = 0; i < SE_N; i++) press_update(se_press[i], i == se_armed && f.down, dt);
  if (!f.down) se_armed = -1;
}

static void settings_layout(const HaloView &v) {
  const HaloListFx &h = se_list.fx[0];
  if (se_list.moving && v.a > 0 && v.s >= 0.999f) halo_subpixel = true;
  text_mid(se_head, t_title, "Settings", se_mid_head, CX, h.top + M_HEAD_H / 2, 1, TEXT, h.a_bg, &halo_black);
  se_head.on_black = true;
  halo_view_commit(se_head, v);
  for (int k = 0; k < SE_N; k++) {  // a card as in the gallery: a colored circle with the icon, the title, the subtitle
    const HaloListFx &f = se_list.fx[k + 1];
    const SeRow &d = SE_ROWS[k];
    const bool vis = halo_list_item_visible(se_list, k + 1);
    const float s = f.s, hh = M_ITEM_H * s, w = M_ITEM_W * s, x0 = CX - w / 2, y0 = f.top;
    const float p = halo_clamp01(se_press[k].s.x), ac = vis ? f.a_c : 0, ix = x0 + 56 * s, iy = y0 + hh / 2;
    HaloItem &bg = se_bg[k];  // pressed — the corners squeeze (26 dp -> 18 dp)
    bg.kind = HI_RRECT, bg.x = CX, bg.y = y0 + hh / 2, bg.w = M_ITEM_W, bg.h = M_ITEM_H, bg.scale = s;
    bg.r = 52 + (36 - 52) * p, bg.color = CARD_HI, bg.alpha = vis ? f.a_bg : 0, bg.on_black = true;
    HaloItem &dc = se_disc[k];
    dc.kind = HI_CIRCLE, dc.x = ix, dc.y = iy, dc.r = 32, dc.scale = s, dc.color = d.color, dc.alpha = ac;
    dc.on_black = true;
    text_mid(se_icon[k], ic24, d.icon, se_mid_icon[k], ix, iy, s, 0x1B1B1F, ac, &dc);
    text_base(se_title[k], t24, d.title, x0 + 104 * s, y0 + 46 * s, s, TEXT, ac, &bg);
    text_base(se_sub[k], t20, d.sub, x0 + 104 * s, y0 + 80 * s, s, DIM, ac, &bg);
    halo_view_commit(bg, v), halo_view_commit(dc, v), halo_view_commit(se_icon[k], v);
    halo_view_commit(se_title[k], v), halo_view_commit(se_sub[k], v);

    // Toggle switch on the right of the Always On row (alpha 0 on other rows)
    HaloItem &tg = se_tog[k], &kn = se_knob[k];
    const float ta = k == SE_IDX_AOD ? ac : 0, tx = x0 + (M_ITEM_W - 52) * s;
    tg.kind = HI_RRECT, tg.x = tx, tg.y = iy, tg.w = 56, tg.h = 32, tg.r = 16, tg.scale = s;
    tg.color = pw_aod_on ? 0x5CF08A : 0x5A5E66, tg.alpha = ta, tg.on_black = true;
    kn.kind = HI_CIRCLE, kn.x = tx + (pw_aod_on ? 11 : -11) * s, kn.y = iy, kn.r = 12, kn.scale = s;
    kn.color = 0xFFFFFF, kn.alpha = ta, kn.on_black = true;
    halo_view_commit(tg, v), halo_view_commit(kn, v);
  }
}

static void settings_draw() {
  halo_item_draw(se_head);
  for (int k = 0; k < SE_N; k++) {
    halo_item_draw(se_bg[k]), halo_item_draw(se_disc[k]), halo_item_draw(se_icon[k]);
    halo_item_draw(se_title[k]), halo_item_draw(se_sub[k]);
    halo_item_draw(se_tog[k]), halo_item_draw(se_knob[k]);
  }
}

// To the face — both ways, as on the gallery list: down from the top edge or up from the bottom edge (only from the very
// edge: the rest of the screen scrolls the list)
static const HaloScreen SETTINGS = {settings_enter, settings_update, settings_layout, settings_draw, false, HALO_HOME_BOTH};
