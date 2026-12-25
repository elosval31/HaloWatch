// HaloWatch — циферблат и карусель из WearKit на своей библиотеке Halo.
//
// Главный — циферблат по макету (face.h): дата, время, плашка погоды; всё, что меняется, — с анимацией (цифры и буквы
// прокручиваются, значок погоды сменяется). Нажатие — меняется всё сразу (показ), нажатие на плашку — погода прямо
// поверх циферблата (переход Zoom, Fade или Slide — долгое нажатие; назад — свайп вверх от нижнего края:
// halo_nav_face_open). Свайп вверх по циферблату — переход Fade к галерее, свайп вниз от её верхнего края — обратно на
// циферблат (halo_nav_face); с любого экрана галереи — свой жест на циферблат (Pages и Weather — вверх от нижнего края,
// Settings и заглушки — оба). Пришли на циферблат — в следующий раз галерея с начала.
//
// Галерея — карусель из WearKit один в один: лента карточек Wear OS
// (TransformingLazyColumn: у краёв круга карточки уменьшаются и бледнеют, инерция, «резина» за краями), время по
// дуге сверху (при прокрутке уезжает), индикатор прокрутки справа (гаснет через 2 с), нажатие на карточку —
// переход Android 16, назад — свайп от левого края за пальцем. Числа — те же, что в projects/WearKit.
//
// Интерфейс на экране — по-английски, шрифт Google Sans Flex со скруглёнными концами (как на Wear OS 6). Пять карточек:
// «Pages» — пример WearKit «Страницы» (точки и листание), «Weather» — погода по макету (weather.h), «Settings» —
// разделы настроек (settings.h; «Display» — яркость ползунком из WearKit, display.h), «Alarm» и «Music» — заглушки:
// экран с названием по центру. Кнопка BOOT гасит и включает экран (плата работает дальше), PWR — блокировка:
// нажатие — касания не работают, яркость — самая низкая; долгое нажатие — снова как было (display.h).
//
// Что откуда (lib/Halo, docs/halo.md): лента — halo_list_* (перенос ленты AmoledWear), переходы — halo_nav_* (как в
// AmoledWear, но оба экрана вживую, без снимков), дуги — HI_ARC, время по дуге — halo_text_arc. Отдельного чипа часов
// реального времени на плате нет: дата и время синхронизируются по NTP через Wi-Fi (UTC+8, clock_begin / clock_poll ниже).
// На экран уходит только изменившееся: в покое кадры не рисуются вовсе.
// Команды: face / face off (циферблат / галерея), open N (0 — «Страницы» … 4, 5 — кнопка у края), back, page N, demo, wx (погода сейчас), fx N, tick [N], day,
// tap/press/swipe/drag/fling (искусственный палец); приборы — trace, rec, shot, prof, sys, log.
#pragma GCC optimize("O3", "fast-math")
#include <Halo.h>
#include <WiFi.h>
#include <HTTPClient.h>  // included above #define DP: mbedtls rsa.h uses DP as a parameter name
#include <ArduinoJson.h>
#include <Preferences.h>
#if __has_include("wifi_creds.h")
#include "wifi_creds.h"
#else
#include "wifi_creds.example.h"
#endif
#include "src/halo_assets.h"

#define W 466
#define CX 233.0f
#define DP 2.0f  // 1 dp Wear OS ≈ 2 пикселя этого экрана
// No RTC chip on the board: time is synced over NTP and kept by the ESP32 while powered. Timezone and 12/24h format
// are configurable in Settings (NVS); until NTP sets a plausible date halo_clock_valid() is false and face shows "--:--".
static bool clock_24h = true;
static uint8_t clock_tz_idx = 0;  // 0 = Zhuhai UTC+8, 1 = Santo Domingo UTC-4
static const char *const CLOCK_TZ_STR[2] = {"CST-8", "AST4"};  // POSIX TZ: CST-8 = UTC+8, AST4 = UTC-4 (no DST)

static void clock_apply_tz() {
  setenv("TZ", CLOCK_TZ_STR[clock_tz_idx ? 1 : 0], 1), tzset();
}

// Wi-Fi credentials: seeded from wifi_creds.h into NVS ("wifinet") on first boot, then editable over serial
#define WIFI_MAX_SAVED 6
static char wifi_ssid[WIFI_MAX_SAVED][33], wifi_pass[WIFI_MAX_SAVED][65];
static int wifi_nets_n, wifi_idx;
static uint32_t wifi_try_ms, wifi_poll_ms, wifi_conn_ms, wifi_win_start_ms, wifi_next_ms;
static bool wifi_was_conn, wifi_force_on, wifi_win_active;
static volatile bool wx_kick;

#define WIFI_SYNC_EVERY_MS (15UL * 60UL * 1000UL)
#define WIFI_FAIL_RETRY_MS (5UL * 60UL * 1000UL)

static void wifi_save_nets() {  // loopTask only (serial command handler or setup)
  Preferences p;
  if (p.begin("wifinet", false)) {
    p.putInt("n", wifi_nets_n);
    for (int i = 0; i < WIFI_MAX_SAVED; i++) {
      char k[8];
      snprintf(k, sizeof(k), "s%d", i), p.putString(k, i < wifi_nets_n ? wifi_ssid[i] : "");
      snprintf(k, sizeof(k), "p%d", i), p.putString(k, i < wifi_nets_n ? wifi_pass[i] : "");
    }
    p.end();
  }
}

static void wifi_load_nets() {
  Preferences p;
  if (p.begin("wifinet", false)) {
    int n = p.getInt("n", -1);
    if (n >= 0 && n <= WIFI_MAX_SAVED) {
      wifi_nets_n = n;
      for (int i = 0; i < wifi_nets_n; i++) {
        char k[8];
        snprintf(k, sizeof(k), "s%d", i), strlcpy(wifi_ssid[i], p.getString(k, "").c_str(), 33);
        snprintf(k, sizeof(k), "p%d", i), strlcpy(wifi_pass[i], p.getString(k, "").c_str(), 65);
      }
    }
    p.end();
  }
  if (wifi_nets_n == 0) {  // seed from wifi_creds.h on first boot
    for (int i = 0; i < (int)(sizeof(WIFI_DEFAULT_NETS) / sizeof(WIFI_DEFAULT_NETS[0])) && i < WIFI_MAX_SAVED; i++) {
      strlcpy(wifi_ssid[wifi_nets_n], WIFI_DEFAULT_NETS[i].ssid, 33);
      strlcpy(wifi_pass[wifi_nets_n], WIFI_DEFAULT_NETS[i].pass, 65);
      wifi_nets_n++;
    }
    wifi_save_nets();
  }
}

static inline bool halo_clock_valid() {
  return time(nullptr) >= 1767225600;  // 2026-01-01
}
static void clock_print() {
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  char buf[40];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  Serial.printf("clock: %s local (epoch %ld, synced %d)\n", buf, (long)now, (int)halo_clock_valid());
}
static void clock_connect(int idx) {
  if (wifi_nets_n <= 0) return;
  wifi_idx = ((idx % wifi_nets_n) + wifi_nets_n) % wifi_nets_n;
  wifi_try_ms = millis();
  if (WiFi.getMode() != WIFI_STA) WiFi.mode(WIFI_STA);
  WiFi.disconnect(false);
  Serial.printf("wifi: connecting to %s...\n", wifi_ssid[wifi_idx]);
  WiFi.begin(wifi_ssid[wifi_idx], wifi_pass[wifi_idx]);
}
static void wifi_radio_off(uint32_t backoff_ms) {
  WiFi.disconnect(false);
  WiFi.mode(WIFI_OFF);
  wifi_was_conn = false;
  wifi_win_active = false;
  wifi_conn_ms = 0;
  wifi_next_ms = millis() + backoff_ms;
  Serial.printf("wifi: radio off (next sync in %lu s)\n", (unsigned long)(backoff_ms / 1000));
}
static void wifi_window_start() {
  if (wifi_nets_n <= 0) {
    wifi_next_ms = millis() + WIFI_SYNC_EVERY_MS;
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);
  wifi_win_active = true;
  wifi_win_start_ms = wifi_try_ms = millis();
  wifi_conn_ms = 0;
  wifi_was_conn = false;
  Serial.println("wifi: sync window start");
  clock_connect(wifi_idx);
}
static void clock_begin() {
  clock_apply_tz();
  wifi_load_nets();
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);
  wifi_window_start();
  halo_command("time", [](const char *a) {  // time [epoch] — manual fallback; no args just prints the clock
    if (*a) {
      const struct timeval tv = {(time_t)strtoul(a, nullptr, 10), 0};
      settimeofday(&tv, nullptr);
    }
    clock_print();
  });
  halo_command("wifi", [](const char *a) {  // runs on loopTask (halo_loop)
    if (!strcmp(a, "on")) {
      wifi_force_on = true;
      wifi_radio_off(0);
      wifi_window_start();
      return;
    }
    if (!strcmp(a, "off")) {
      wifi_force_on = false;
      wifi_radio_off(WIFI_SYNC_EVERY_MS);
      return;
    }
    if (!strncmp(a, "add ", 4)) {
      const char *sp = strchr(a + 4, ' ');
      if (!sp || sp == a + 4 || !sp[1]) {
        Serial.println("wifi: usage: wifi add <SSID> <password>");
        return;
      }
      char ssid[33], pass[65];
      size_t sl = min((size_t)(sp - (a + 4)), (size_t)32);
      memcpy(ssid, a + 4, sl), ssid[sl] = 0;
      strlcpy(pass, sp + 1, sizeof(pass));
      int found = -1;
      for (int i = 0; i < wifi_nets_n; i++)
        if (!strcmp(wifi_ssid[i], ssid)) found = i;
      if (found < 0) {
        if (wifi_nets_n >= WIFI_MAX_SAVED) {
          Serial.println("wifi: list is full (6 networks)");
          return;
        }
        found = wifi_nets_n++;
      }
      strlcpy(wifi_ssid[found], ssid, 33);
      strlcpy(wifi_pass[found], pass, 65);
      wifi_save_nets();
      wifi_idx = found;
      if (!wifi_win_active) wifi_window_start();
      wifi_idx = found;
      clock_connect(wifi_idx);
      Serial.printf("wifi: saved [%d] %s (%d networks)\n", found, wifi_ssid[found], wifi_nets_n);
      return;
    }
    if (!strncmp(a, "del ", 4)) {
      const int d = atoi(a + 4);
      if (d < 0 || d >= wifi_nets_n) {
        Serial.printf("wifi: bad index (0..%d)\n", wifi_nets_n - 1);
        return;
      }
      for (int i = d; i + 1 < wifi_nets_n; i++) {
        strcpy(wifi_ssid[i], wifi_ssid[i + 1]), strcpy(wifi_pass[i], wifi_pass[i + 1]);
      }
      wifi_nets_n--;
      wifi_save_nets();
      Serial.printf("wifi: deleted index %d, %d left\n", d, wifi_nets_n);
      if (wifi_idx >= wifi_nets_n) wifi_idx = 0;
      if (wifi_win_active && wifi_nets_n > 0) clock_connect(wifi_idx);
      else if (!wifi_nets_n) wifi_radio_off(WIFI_SYNC_EVERY_MS);
      return;
    }
    Serial.printf("wifi: status %d, mode %s, ssid %s, ip %s, rssi %d\n", (int)WiFi.status(),
                  wifi_force_on ? "forced on" : wifi_win_active ? "sync window" : "radio off (duty cycle)",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
    for (int i = 0; i < wifi_nets_n; i++) Serial.printf("  wifi[%d] %s%s\n", i, wifi_ssid[i], i == wifi_idx ? " (last used)" : "");
    clock_print();
  });
}
static void clock_poll() {
  if (millis() - wifi_poll_ms < 200) return;
  const uint32_t now = millis();
  wifi_poll_ms = now;
  const bool conn = WiFi.status() == WL_CONNECTED;

  if (wifi_force_on) {
    if (conn) {
      if (!wifi_was_conn) {
        Serial.printf("wifi: connected to %s, ip %s, rssi %d\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                      WiFi.RSSI());
        WiFi.setSleep(true);
        configTzTime(CLOCK_TZ_STR[clock_tz_idx ? 1 : 0], "ntp.aliyun.com", "time1.cloud.tencent.com", "pool.ntp.org");
        wx_kick = true;
      }
    } else if (wifi_try_ms == 0) {
      wifi_win_active = true;
      clock_connect(wifi_idx);
    } else if (now - wifi_try_ms > 12000) {
      clock_connect(wifi_idx + 1);
    }
    wifi_was_conn = conn;
    return;
  }

  if (!wifi_win_active) {
    if ((int32_t)(now - wifi_next_ms) >= 0) wifi_window_start();
    return;
  }

  if (conn) {
    if (!wifi_conn_ms) wifi_conn_ms = now;
    if (!wifi_was_conn) {
      Serial.printf("wifi: connected to %s, ip %s, rssi %d\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                    WiFi.RSSI());
      WiFi.setSleep(true);
      configTzTime(CLOCK_TZ_STR[clock_tz_idx ? 1 : 0], "ntp.aliyun.com", "time1.cloud.tencent.com", "pool.ntp.org");
      wx_kick = true;
    }
    const uint32_t limit = halo_clock_valid() ? 18000UL : 35000UL;
    if (now - wifi_conn_ms > limit) wifi_radio_off(WIFI_SYNC_EVERY_MS);
  } else if (now - wifi_win_start_ms > 30000UL) {
    const uint32_t back = halo_clock_valid() ? WIFI_FAIL_RETRY_MS : 60000UL;
    Serial.println("wifi: sync window timed out");
    wifi_radio_off(back);
  } else if (now - wifi_try_ms > 12000) {
    clock_connect(wifi_idx + 1);
  }
  wifi_was_conn = conn;
}
// Цвета — как в AmoledWear
#define TEXT 0xFFF8EE     // тёплый белый
#define DIM 0x9E9E9E      // второстепенное
#define CARD_HI 0x2E3034  // кнопка (surfaceContainerHigh)

static HaloSpringK K_M3_DEFAULT, K_PRESS, K_RELEASE, K_SC_VIS, K_PAGER;
struct Press {  // нажатие кнопки (ниже — press_update)
  HaloSpring s;
  bool going_down;
};

// Текст по середине букв (mid — halo_text_mid) в (x, y): так ставит текст WearKit (text_center). on — на чём лежит
// (сплошная карточка, круг или &halo_black): края букв тогда — готовыми цветами, без смешивания
static void text_mid(HaloItem &it, const HaloFont &f, const char *s, float mid, float x, float y, float sc,
                     uint32_t color, float alpha, const HaloItem *on) {
  it.kind = HI_TEXT, it.font = &f, it.text = s, it.align = 1, it.color = color, it.on_black = false, it.on = on;
  it.x = x, it.y = y + (f.line / 2.0f - mid) * sc, it.scale = sc, it.alpha = alpha;
}
// Текст от левого края x, базовая линия — на y
static void text_base(HaloItem &it, const HaloFont &f, const char *s, float x, float y, float sc, uint32_t color,
                      float alpha, const HaloItem *on) {
  it.kind = HI_TEXT, it.font = &f, it.text = s, it.align = 0, it.color = color, it.on_black = false, it.on = on;
  it.x = x, it.y = y + (f.line / 2.0f - f.ascent) * sc, it.scale = sc, it.alpha = alpha;
}

// ---------- Нажатие (как у кнопок Wear OS: RoundButton.kt) ----------
// 0 — отпущена, 1 — нажата. Нажатие — очень быстрая пружина (fast × 9), отпускание — медленная с отскоком. Даже
// короткий тап доигрывает нажатие хотя бы до 0,75 — и только потом отпускает: нажатие всегда видно
static void press_update(Press &p, bool held, float dt, const HaloSpringK &k_down = K_PRESS) {
  if (held) p.going_down = true;
  else if (p.going_down && p.s.x >= 0.75f) p.going_down = false;
  p.s.target = p.going_down ? 1 : 0;
  halo_spring_run(p.s, p.going_down ? k_down : K_RELEASE, dt);
}

// ---------- Карточки ----------
struct Entry {
  const char *title, *sub, *icon;  // значок — Font Awesome (шрифт ic24)
  uint32_t color;
};
static Entry ENTRIES[] = {
    {"Stopwatch", "timer & countdown", "", 0x78D9EC},
    {"Alarm", "rings at 7:30", "", 0xFDD663},
    {"Music", "piano classics", "", 0xF6B5EA},
    {"Weather", "now and hourly", "", 0xFFB030},
    {"Settings", "display brightness", "", 0xA8C7FA},
};
#define N_ENTRIES (int)(sizeof(ENTRIES) / sizeof(ENTRIES[0]))

// ---------- Меню: лента карточек ----------
#define M_ITEM_H 104.0f  // кнопка с подписью: 52 dp
#define M_ITEM_W 410.0f
#define M_HEAD_H 64.0f
#define TT_R 219.0f      // радиус середины букв времени сверху (отступ от края 2 dp)
// Кнопка у края в конце ленты (EdgeButton, как пример WearKit «Кнопка у края»): сверху — скруглённые углы, бока — по
// изгибу экрана с отступом 20 px, низ — плавной дугой в 3 dp от края (эллипс: внизу нет острия). Растёт снизу, пока ленту листают к концу: высота — ровно по
// прокрутке, а скачок больше 16 dp без прокрутки — пружиной 400/1 (ScreenScaffold.kt). Ниже 30 dp гаснет фон, ниже
// 38 dp — надпись (EdgeButton.kt). Нажатие «сжимает» верхние углы, как у карточек; открывает заглушку «More»
#define EB_FULL 107.0f         // во весь рост: 140 px (70 dp) выдвигалась слишком далеко — край по пробе пальцем
#define EB_R 227.0f            // низ — по кругу экрана с отступом 3 dp
#define EB_W 300.0f
#define EB_ID N_ENTRIES        // open N_ENTRIES — экран кнопки
static HaloList menu;
static Press m_press[N_ENTRIES];
static int m_armed = -1, open_req = -1, cur;  // cur — открытый пункт
static volatile int cmd_open = -1;
static float tt_k = 1;             // время сверху: 1 — на месте, 0 — уехало (ScrollAway)
static float ui_lock;              // блокировка (display.h): 0..1 — время сверху гаснет за первую половину, потом замок
static int pw_bright = -1;         // Always On (power.h): яркость панели в нём (−1 — своя у display.h)
static bool pw_keep_lit;           // гаснем в Always On или уже в нём: на нуле яркости панель не выключать
static HaloSpring sc_pos;          // индикатор прокрутки: положение (догоняет за 500 мс)
static HaloSpring sc_vis;          // и видимость: виден, пока листают, гаснет через 2 с покоя (пружина k=400)
static uint32_t sc_idle_ms;
static HaloMask tt_mask;           // время сверху, «запечённое» по дуге в маску (раз в минуту)
static float tt_x, tt_y, mid_head, mid_icon, mid_time;
static char time_str[8] = "--:--";
static int clock_h = -1, clock_m = -1;
static HaloItem m_head, m_time, m_sc[3];
static HaloItem m_bg[N_ENTRIES], m_disc[N_ENTRIES], m_icon[N_ENTRIES], m_title[N_ENTRIES], m_sub[N_ENTRIES];
static HaloSpring eb_h;  // видимая высота кнопки у края, px
static HaloSpringK K_EB;
static Press eb_press;
static bool eb_armed;
static float mid_eb;
static HaloItem m_eb, m_eb_txt;

// Пришли на циферблат (halo_nav_face зовёт enter главного): в следующий раз галерея — с начала, как при запуске
static void menu_enter() {
  halo_list_reset(menu);
  m_armed = -1, tt_k = 1;
  halo_spring_set(sc_pos, 0), halo_spring_set(sc_vis, 0);
  for (auto &p : m_press) halo_spring_set(p.s, 0), p.going_down = false;
  halo_spring_set(eb_h, 0), halo_spring_set(eb_press.s, 0), eb_press.going_down = eb_armed = false;
}

static void menu_update(float dt) {
  HaloFinger &f = halo_finger;
  halo_list_update(menu, dt);
  // Кнопка у края: во весь рост в конце ленты, ниже — на сколько не долистали (за краем, в «резине», — во весь рост)
  eb_h.target = halo_clamp01(1 - (menu.scroll - halo_list_min(menu)) / EB_FULL) * EB_FULL;
  const bool scrolling = f.owner == &menu || menu.flinging || menu.back_on;
  if (scrolling || fabsf(eb_h.target - eb_h.x) <= 16 * DP) eb_h.x = eb_h.target, eb_h.v = 0;
  halo_spring_run(eb_h, K_EB, dt);
  // Нажатие на карточку (или на кнопку у края — она поверх ленты) — анимация нажатия, отпустил — открыть
  if (f.pressed) {
    const int i = halo_list_hit(menu, f.y0);
    m_armed = i >= 1 ? i - 1 : -1;
    if (m_armed >= 0 && fabsf(f.x0 - CX) > M_ITEM_W / 2 * menu.fx[i].s) m_armed = -1;
    eb_armed = eb_h.x > 60 && f.y0 > CX + EB_R - eb_h.x && fabsf(f.x0 - CX) < EB_W / 2;
    if (eb_armed) m_armed = -1;
  }
  if (f.dragging) m_armed = -1, eb_armed = false;
  if (f.tap && m_armed >= 0) open_req = m_armed;
  if (f.tap && eb_armed) open_req = EB_ID;
  for (int i = 0; i < N_ENTRIES; i++) press_update(m_press[i], i == m_armed && f.down, dt);
  press_update(eb_press, eb_armed && f.down, dt);
  if (!f.down) m_armed = -1, eb_armed = false;
  // Время сверху уезжает и уменьшается за первые 36 dp прокрутки (ScrollAway: сдвиг 24 dp, до 0,5)
  tt_k = 1 - halo_clamp01((menu.top - menu.scroll) / (36 * DP));
  sc_pos.target = halo_list_progress(menu);
  halo_spring_run(sc_pos, K_M3_DEFAULT, dt);
  if (menu.moving || f.owner == &menu) sc_idle_ms = halo_ms();
  sc_vis.target = halo_ms() - sc_idle_ms < 2000;
  halo_spring_run(sc_vis, K_SC_VIS, dt);
}

static void menu_layout(const HaloView &v) {
  const HaloListFx &h = menu.fx[0];
  if (menu.moving && v.a > 0 && v.s >= 0.999f) halo_subpixel = true;  // лента едет — буквы с долей пикселя, иначе дрожат
  text_mid(m_head, t_title, "Gallery", mid_head, CX, h.top + M_HEAD_H / 2, 1, TEXT, h.a_bg, &halo_black);
  m_head.on_black = true;
  halo_view_commit(m_head, v);
  for (int k = 0; k < N_ENTRIES; k++) {
    const HaloListFx &f = menu.fx[k + 1];
    const Entry &d = ENTRIES[k];
    const bool vis = halo_list_item_visible(menu, k + 1);
    const float s = f.s, h = M_ITEM_H * s, w = M_ITEM_W * s, x0 = CX - w / 2, y0 = f.top;
    const float p = halo_clamp01(m_press[k].s.x), ac = vis ? f.a_c : 0, ix = x0 + 56 * s, iy = y0 + h / 2;
    // Фон: нажатая кнопка — меньше скругление (форма «сжимается»: 26 dp → 18 dp)
    HaloItem &bg = m_bg[k];
    bg.kind = HI_RRECT, bg.x = CX, bg.y = y0 + h / 2, bg.w = M_ITEM_W, bg.h = M_ITEM_H, bg.scale = s;
    bg.r = 52 + (36 - 52) * p, bg.color = CARD_HI, bg.alpha = vis ? f.a_bg : 0, bg.on_black = true;
    // Круг значка — непрозрачный поверх карточки, значок и текст — с прозрачностью содержимого
    HaloItem &dc = m_disc[k];
    dc.kind = HI_CIRCLE, dc.x = ix, dc.y = iy, dc.r = 32, dc.scale = s, dc.color = d.color, dc.alpha = ac;
    dc.on_black = true;
    text_mid(m_icon[k], ic24, d.icon, mid_icon, ix, iy, s, 0x1B1B1F, ac, &dc);
    text_base(m_title[k], t24, d.title, x0 + 104 * s, y0 + 46 * s, s, TEXT, ac, &bg);
    text_base(m_sub[k], t20, d.sub, x0 + 104 * s, y0 + 80 * s, s, DIM, ac, &bg);
    halo_view_commit(bg, v), halo_view_commit(dc, v), halo_view_commit(m_icon[k], v);
    halo_view_commit(m_title[k], v), halo_view_commit(m_sub[k], v);
  }
  // Кнопка у края: фон гаснет ниже 30 dp высоты, надпись — ниже 38 dp; нажатие «сжимает» верхние углы 48 → 32
  const float eh = eb_h.x, ep = halo_clamp01(eb_press.s.x), e_top = CX + EB_R - eh;
  const float e_bg = halo_clamp01((eh - 4 * DP) / (26 * DP)), e_txt = halo_clamp01((eh - 30 * DP) / (8 * DP));
  m_eb.kind = HI_EDGE, m_eb.x = CX, m_eb.y = CX, m_eb.r = EB_R, m_eb.h = eh, m_eb.w = EB_W, m_eb.v = 48 + (32 - 48) * ep;
  m_eb.scale = 1, m_eb.color = CARD_HI, m_eb.alpha = eh > 1 ? e_bg : 0, m_eb.on_black = true;
  text_mid(m_eb_txt, t24, "More", mid_eb, CX, e_top + fminf(eh, EB_FULL) * 0.4f, 1, TEXT, eh > 1 ? e_txt : 0,
           &m_eb);
  halo_view_commit(m_eb, v), halo_view_commit(m_eb_txt, v);
  // Время по дуге сверху: при прокрутке уезжает вверх на 24 dp, уменьшается и гаснет до 0,5 — и пропадает
  // (маска, запечённая раз в минуту; масштаб — от верхней середины)
  const float k = 0.5f + 0.5f * tt_k, top = tt_y - 24 * DP * (1 - tt_k), left = CX - (CX - tt_x) * k;
  m_time.kind = HI_MASK, m_time.mask = &tt_mask, m_time.color = 0xC6C6C6, m_time.on_black = true, m_time.on = &halo_black;
  m_time.x = left + tt_mask.w * k / 2, m_time.y = top + tt_mask.h * k / 2, m_time.scale = k;
  m_time.alpha = tt_k > 0.02f && tt_mask.bits ? k * (1 - halo_clamp01(ui_lock * 2)) : 0;
  halo_view_commit(m_time, v);
  // Индикатор прокрутки справа (ScrollIndicator): дорожка 50 dp по дуге, ползунок 0,3..0,7 её длины, зазоры 3 dp,
  // толщина 6 dp, круглые концы
  const float r = 233 - 2 * DP - 3 * DP, len = 50 * DP / r, gap = (6 + 3) * DP / r;
  const float a0 = HALO_PI / 2 - len / 2, size = len * constrain(halo_list_visible(menu), 0.3f, 0.7f);
  const float t0 = a0 + (len - size) * halo_clamp01(sc_pos.x), t1 = t0 + size, a = sc_vis.x > 0.01f ? sc_vis.x : 0;
  const float from[3] = {a0, t1 + gap, t0}, to[3] = {t0 - gap, a0 + len, t1};  // дорожка до, дорожка после, ползунок
  for (int i = 0; i < 3; i++) {
    HaloItem &it = m_sc[i];
    it.kind = HI_ARC, it.x = CX, it.y = CX, it.r = r, it.w = 6 * DP, it.scale = 1, it.a0 = from[i], it.a1 = to[i];
    it.color = i == 2 ? 0xC6C6C6 : 0x333333, it.on_black = true, it.alpha = from[i] < to[i] ? a : 0;
    halo_view_commit(it, v);
  }
}

static void menu_draw() {
  halo_item_draw(m_head);
  for (int k = 0; k < N_ENTRIES; k++) {
    halo_item_draw(m_bg[k]), halo_item_draw(m_disc[k]), halo_item_draw(m_icon[k]);
    halo_item_draw(m_title[k]), halo_item_draw(m_sub[k]);
  }
  halo_item_draw(m_eb), halo_item_draw(m_eb_txt);
  halo_item_draw(m_time);
  for (auto &it : m_sc) halo_item_draw(it);
}

// Время сверху: сменилась минута — запечь по дуге заново
static void clock_tick() {
  static uint32_t checked;
  if (halo_ms() - checked < 250 || !halo_clock_valid()) return;
  checked = halo_ms();
  const time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_min == clock_m && t.tm_hour == clock_h) return;
  clock_h = t.tm_hour, clock_m = t.tm_min;
  const int chh = clock_24h ? clock_h : (clock_h % 12 ? clock_h % 12 : 12);
  snprintf(time_str, sizeof(time_str), "%d:%02d", chh, clock_m);  // 12/24h by Settings
  halo_text_arc(tt_mask, t24, time_str, mid_time, TT_R, 0, false, 1, &tt_x, &tt_y);
}

static void menu_build() {
  float heights[N_ENTRIES + 1];
  heights[0] = M_HEAD_H;
  for (int i = 0; i < N_ENTRIES; i++) heights[i + 1] = M_ITEM_H;
  // Низ последней карточки в конце ленты — 333 (было 300: лента и кнопка у края выдвигались слишком далеко; край
  // поставлен там, где его оставил пользователь, — на 33 px ниже), до кнопки — 20 px
  halo_list_init(menu, heights, N_ENTRIES + 1, 64, 333, true);
  mid_head = halo_text_mid(t_title, "Gallery");
  mid_icon = halo_text_mid(ic24, ENTRIES[1].icon);  // все значки — по одной середине (как в WearKit)
  mid_time = halo_text_mid(t24, "0123456789");
  mid_eb = halo_text_mid(t24, "More");
  K_EB = halo_spring(halo_stiff(400), 1);
  halo_text_arc(tt_mask, t24, time_str, mid_time, TT_R, 0, false, 1, &tt_x, &tt_y);
}

// ---------- Заглушки: название по центру ----------
static HaloItem st_title;
static float st_mid;

static const char *st_text;  // название: карточки или кнопки у края

static void stub_enter() {
  st_text = cur < N_ENTRIES ? ENTRIES[cur].title : "More";
  st_mid = halo_text_mid(t_title, st_text);
}
static void stub_layout(const HaloView &v) {
  text_mid(st_title, t_title, st_text, st_mid, CX, CX, 1, TEXT, 1, &halo_black);
  st_title.on_black = true;
  halo_view_commit(st_title, v);
}
static void stub_draw() {
  halo_item_draw(st_title);
}

#include "weather.h"  // экран «Weather» (погода по макету design/weather_mockup.webp)
#include "face.h"     // циферблат (по макету design/face_mockup.webp)
#include "display.h"  // экран Display: яркость, кнопка BOOT гасит экран, PWR — блокировка
#include "battery.h"  // экран Battery: уровень, заряд, график за сутки; история — во флеше
#include "music.h"    // музыка: треки в разделе флеша, декодер IMA ADPCM, звук через Halo
#include "player.h"   // экран Music: плеер WearKit на Halo
static volatile bool al_ringing, tm_run;  // будильник звонит — держит бодрствование и не даёт гаснуть экрану (power.h, alarm.h)
#include "power.h"    // Always On и сон: 15 с без касаний и движения — тусклые часы, плата спит до следующей минуты
#include "alarm.h"    // один будильник: настройка времени, On/Off, сигнал на динамике
#include "settings.h" // настройки: разделы (Display) и хранение во флеше
#include "stopwatch.h"  // Stopwatch и Timer вместо демо «Страницы» (карусель из 2 страниц)

// ---------- Кадр ----------
// Жест на циферблат — под то, как экран движется: листалки с точками (Pages, Weather) — вверх от нижнего края, как
// назад с погоды поверх циферблата; Settings — оба, но только от самого края (вниз — от верхних 90 px, вверх — от
// нижних 70), остальное — прокрутка списка; заглушки — оба; сама галерея — только вниз от верхнего края
static const HaloScreen MENU = {menu_enter, menu_update, menu_layout, menu_draw};
static const HaloScreen STUB = {stub_enter, nullptr, stub_layout, stub_draw, false, HALO_HOME_BOTH};
static const HaloScreen ALARM = {alarm_enter, alarm_update, alarm_layout, alarm_draw, false, HALO_HOME_BOTH};
static const HaloScreen FACE = {nullptr, face_update, face_layout, face_draw};

static void update(float dt) {
  halo_finger_update();  // палец — раз в кадр, в начале
  power_tick(dt);        // Always On и сон, кнопка BOOT — до циферблата: в Always On цифры сменяются без прокрутки
  alarm_tick(dt);        // будильник: проверка времени, длительность звонка, тап для отключения
  timers_tick(dt);       // секундомер/таймер — идут даже с циферблата, звонят по окончании
  clock_tick();
  wx_poll();      // погода Open-Meteo (на задаче кадров — общие строки и HaloRoll не меняются из loopTask)
  face_tick(dt);  // время, дата и анимации циферблата — в каждом кадре, даже когда он закрыт галереей
  display_tick(dt);     // яркость (плавно) и блокировка — где бы ни были
  player_tick(dt);      // музыка и анимации плеера — играет и при закрытом экране
  if (pw_mode == PW_AOD) return power_layout();  // Always On: только тусклые дата и часы
  if (cmd_open >= 0) open_req = cmd_open, cmd_open = -1;
  if (open_req >= 0 && halo_nav_at_home()) {  // открыть: переход Android 16
    cur = open_req;
    halo_nav_open(cur == 0 ? PAGES : cur == 1 ? ALARM : cur == 2 ? PLAYER : cur == 3 ? WEATHER : cur == 4 ? SETTINGS : STUB);
  }
  open_req = -1;
  halo_nav_update(dt);  // свайпы к циферблату и назад, переходы, update и раскладка экранов
  display_overlay_layout();  // подсказка блокировки — поверх всего
  alarm_overlay_layout();  // звонящий будильник — поверх всего
}

static void draw() {  // оба ядра, каждое — свою часть пачки строк
  if (pw_mode == PW_AOD) return power_draw();
  halo_nav_draw();
  display_overlay_draw();
  alarm_overlay_draw();
}

void setup() {
  clock_begin();     // время по NTP через Wi-Fi (UTC+8)
  K_M3_DEFAULT = halo_spring(HALO_M3_DEFAULT);
  K_PRESS = halo_spring(0.222f / 3, 0.70f);  // нажатие: в 3 раза быстрее expressive fast (жёсткость × 9)
  K_RELEASE = halo_spring(HALO_M3X_SLOW);    // отпускание — медленно, с лёгким отскоком
  K_SC_VIS = halo_spring(halo_stiff(400), 1);
  K_PAGER = halo_spring(HALO_M3_PAGER);
  menu_build();
  pages_build();
  weather_build();
  settings_load();  // яркость — из флеша
  face_build();
  display_build();
  battery_load();   // история батареи — из флеша
  battery_build();
  music_begin();    // треки — из раздела флеша (tools/halo_music.py)
  player_build();
  settings_build();
  alarm_build();         // будильник: время и On/Off из флеша, команда alarm
  halo_nav_begin(MENU);  // главный — меню; команда back — назад
  halo_nav_face(FACE);   // под ним — циферблат: с него запуск
  halo_command("open", [](const char *a) { cmd_open = constrain(atoi(a), 0, EB_ID); });
  halo_command("page", [](const char *a) { pg.target = constrain(atoi(a), 0, PG_N - 1); });
  HaloConfig cfg;
  cfg.name = "HaloWatch";
  cfg.brightness = dp_start_level();  // сохранённая яркость (или самая низкая, если заблокировано) — с первого кадра
  halo_begin(update, draw, cfg);
  power_build();         // датчик движения (будит, когда плату берут в руки) и команды aod, idle, sleep
  Serial.println("setup done");
}

void loop() {
  halo_loop();
  clock_poll();          // подключение к Wi-Fi и запуск NTP (не блокируя кадры)
  settings_save_poll();  // яркость — во флеш (не из задачи кадров)
  alarm_save_poll();      // будильник — во флеш
  battery_poll();        // уровень батареи раз в 5 с, история — во флеш
}
