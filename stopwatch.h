// stopwatch.h — replaces the WearKit "Pages" demo with two useful swipeable pages (worm-dot indicator kept):
// page 0: Stopwatch (start/pause/resume, lap while running, reset while stopped, hundredths, last lap shown);
// page 1: Countdown Timer (-1m/-10s/+10s/+1m steppers while editing, 1m/3m/5m/10m presets that start at once, start/pause,
// reset). The countdown keeps the CPU awake via tm_run (power.h) so it finishes on the exact second even with the screen
// dimmed; at zero it rings the speaker chime through alarm's ring overlay ("Timer / Done", alarm volume, tap to stop).
// Serial: sw [start|pause|reset|lap], timer [N (seconds, starts) | stop]. Included after alarm.h / power.h.

#define PG_N 2
static HaloSpring pg;  // pager position (fractional while dragging); also used by the "page N" command
static float pg_g0;
static bool pg_drag;

// ---------- Stopwatch ----------
static bool sw_running;
static uint32_t sw_acc_ms, sw_start_ms, sw_lap_total_ms;
static int sw_armed = -1, sw_cmd;  // sw_cmd: 1 toggle start/pause, 2 lap/reset, 3 reset (serial)
static char sw_big_str[16], sw_cs_str[8], sw_lap_str[24];
static float sw_mid_head, sw_mid_main, sw_mid_cs, sw_mid_lap;
static HaloItem sw_head, sw_main, sw_cs, sw_btn[2], sw_btxt[2], sw_lap;
static Press sw_press[2];
static const float SW_BX[2] = {153.0f, 313.0f}, SW_BY = 266.0f;
static const char *const SW_LBL_START = "Start", *const SW_LBL_PAUSE = "Pause", *const SW_LBL_RESUME = "Resume";
static char sw_b0_lbl[10], sw_b1_lbl[10];

static uint32_t sw_elapsed() { return sw_acc_ms + (sw_running ? (halo_ms() - sw_start_ms) : 0); }

static void sw_start_pause() {
  if (sw_running) {
    sw_acc_ms = sw_elapsed(), sw_running = false;
  } else {
    sw_start_ms = halo_ms(), sw_running = true;
  }
}

static uint32_t sw_lap_boundary;  // elapsed time at the last lap press

static void sw_lap_reset() {
  if (sw_running) {
    const uint32_t tot = sw_elapsed(), lap = tot - sw_lap_boundary;
    sw_lap_boundary = tot;
    snprintf(sw_lap_str, sizeof(sw_lap_str), "Lap %lu:%02lu.%02lu", (unsigned long)(lap / 60000),
             (unsigned long)((lap / 1000) % 60), (unsigned long)((lap / 10) % 100));
  } else {
    sw_acc_ms = 0, sw_lap_boundary = 0, sw_lap_str[0] = 0;
  }
}

static void sw_refresh_labels() {
  snprintf(sw_b0_lbl, sizeof(sw_b0_lbl), sw_running ? SW_LBL_PAUSE : sw_acc_ms ? SW_LBL_RESUME : SW_LBL_START);
  snprintf(sw_b1_lbl, sizeof(sw_b1_lbl), sw_running ? "Lap" : "Reset");
}

// ---------- Countdown timer (tm_run is shared volatile in HaloWatch.ino for power.h) ----------
static uint16_t tm_dur_s = 60;
static uint32_t tm_rem_ms = 60000, tm_end_ms;
static uint8_t tm_state;  // 0 edit, 1 running (tm_run true), 2 paused
static int tm_armed = -1, tm_serial_cmd, tm_serial_s;
static char tm_big_str[12], tm_act_lbl[10];
static HaloItem tm_head, tm_main, tm_btn[10], tm_btxt[10];
static Press tm_press[10];
static const float TM_AX[2] = {153.0f, 313.0f}, TM_AY = 312.0f;
static const float TM_SX[4] = {90.0f, 186.0f, 280.0f, 376.0f}, TM_SY = 184.0f, TM_PY = 236.0f;
static const char *const TM_STEP_LBL[4] = {"-1m", "-10s", "+10s", "+1m"};
static const int TM_PRESETS[4] = {60, 180, 300, 600};
static const char *const TM_PRE_LBL[4] = {"1m", "3m", "5m", "10m"};
static float tm_mid_head, tm_mid_main;

static void timer_set_state(int s) {
  tm_state = (uint8_t)s;
  tm_run = (s == 1);
}

static uint32_t timer_rem(uint32_t now) {
  if (tm_state == 1) {
    const int32_t left = (int32_t)(tm_end_ms - now);
    return left > 0 ? (uint32_t)left : 0;
  }
  return tm_state == 2 ? tm_rem_ms : (uint32_t)tm_dur_s * 1000u;
}

static void timer_start_dur(int sec) {
  tm_dur_s = constrain(sec, 1, 5940);
  const uint32_t now = halo_ms();
  tm_end_ms = now + (uint32_t)tm_dur_s * 1000u;
  timer_set_state(1);
}

static void timer_action(int which) {  // which: 0 main (start/pause), 1 reset
  const uint32_t now = halo_ms();
  if (which == 0) {
    if (tm_state == 1) {
      tm_rem_ms = timer_rem(now);
      timer_set_state(2);
    } else {
      uint32_t r = tm_state == 2 ? tm_rem_ms : (uint32_t)tm_dur_s * 1000u;
      if (!r) return;
      tm_end_ms = now + r;
      timer_set_state(1);
    }
  } else {
    tm_rem_ms = (uint32_t)tm_dur_s * 1000u;
    timer_set_state(0);
  }
}

// ---------- Pager (same WearKit motion and worm-dot indicator as the old Pages screen) ----------
static HaloItem pg_dot[PG_N], pg_worm, pg_pull;

static void pages_build() {
  sw_mid_head = halo_text_mid(t24, "Stopwatch");
  sw_mid_main = halo_text_mid(f_time, "00:00");
  sw_mid_cs = halo_text_mid(t_title, ".00");
  sw_mid_lap = halo_text_mid(t_title, "Lap 0:00.00");
  sw_refresh_labels();
  for (int i = 0; i < 2; i++) halo_spring_set(sw_press[i].s, 0), sw_press[i].going_down = false;
  for (int i = 0; i < 10; i++) halo_spring_set(tm_press[i].s, 0), tm_press[i].going_down = false;
  tm_mid_head = halo_text_mid(t24, "Timer");
  tm_mid_main = halo_text_mid(f_time, "00:00");

  halo_command("sw", [](const char *a) {
    if (!strcmp(a, "start")) sw_cmd = 4;
    else if (!strcmp(a, "pause")) sw_cmd = 5;
    else if (!strcmp(a, "lap")) sw_cmd = 6;
    else if (!strcmp(a, "reset")) sw_cmd = 3;
    else if (*a) sw_cmd = 1;
    const uint32_t e = sw_elapsed();
    Serial.printf("sw: %lu ms (running %d)\n", (unsigned long)e, (int)sw_running);
  });
  halo_command("timer", [](const char *a) {
    if (!strcmp(a, "stop")) tm_serial_cmd = 1;
    else if (*a) tm_serial_cmd = 2, tm_serial_s = atoi(a);
    Serial.printf("timer: state %d, dur %d s, left %lu ms\n", tm_state, tm_dur_s, (unsigned long)timer_rem(halo_ms()));
  });
}

static void pages_enter() {
  halo_spring_set(pg, 0);
  sw_armed = tm_armed = -1;
}

static void timers_tick(float dt) {
  if (tm_serial_cmd == 1) { tm_serial_cmd = 0; timer_action(1); }
  if (tm_serial_cmd == 2) { tm_serial_cmd = 0; timer_start_dur(tm_serial_s); }
  if (sw_cmd) {
    const int c = sw_cmd;
    sw_cmd = 0;
    if (c == 1) sw_start_pause();
    else if (c == 2) sw_lap_reset();
    else if (c == 3) sw_acc_ms = 0, sw_running = false, sw_lap_boundary = 0, sw_lap_str[0] = 0;
    else if (c == 4 && !sw_running) sw_start_pause();
    else if (c == 5 && sw_running) sw_start_pause();
    else if (c == 6 && sw_running) sw_lap_reset();
  }

  const uint32_t now = halo_ms();
  if (tm_state == 1 && (int32_t)(tm_end_ms - now) <= 0) {
    timer_action(1);
    Serial.println("timer: time is up");
    alarm_start_ring_custom("Timer", "Done");
  }

  sw_refresh_labels();
  const uint32_t es = sw_elapsed();
  snprintf(sw_big_str, sizeof(sw_big_str), "%02lu:%02lu", (unsigned long)(es / 60000), (unsigned long)((es / 1000) % 60));
  snprintf(sw_cs_str, sizeof(sw_cs_str), ".%02lu", (unsigned long)((es / 10) % 100));

  const uint32_t rem_ms = timer_rem(now), tms = tm_state == 1 ? (rem_ms + 999) / 1000u : rem_ms / 1000u;
  snprintf(tm_big_str, sizeof(tm_big_str), "%02lu:%02lu", (unsigned long)(tms / 60), (unsigned long)(tms % 60));
  snprintf(tm_act_lbl, sizeof(tm_act_lbl), tm_state == 1 ? "Pause" : tm_state == 2 ? "Resume" : "Start");

}

static void pages_update(float dt) {
  HaloFinger &f = halo_finger;
  const bool sw_page = pg.target == 0 && !pg_drag && fabsf(pg.x) < 0.15f;
  const bool tm_page = pg.target == 1 && !pg_drag && fabsf(pg.x - 1) < 0.15f;

  if (f.pressed && !f.owner) {
    if (sw_page) {
      for (int i = 0; i < 2; i++)
        if (fabsf(f.x - SW_BX[i]) <= 74 && fabsf(f.y - SW_BY) <= 32) {
          sw_armed = i;
          halo_finger_claim(&sw_head);
          break;
        }
    } else if (tm_page) {
      for (int i = 0; i < 10; i++) {
        const float bx = i < 2 ? TM_AX[i] : TM_SX[(i - 2) % 4];
        const float by = i < 2 ? TM_AY : (i < 6 ? TM_SY : TM_PY);
        const float hw = i < 2 ? 74 : 44, hh = i < 2 ? 30 : 24;
        if (fabsf(f.x - bx) <= hw && fabsf(f.y - by) <= hh) {
          tm_armed = i;
          halo_finger_claim(&sw_head);
          break;
        }
      }
    }
  }
  if (f.dragging) sw_armed = tm_armed = -1;
  if (f.tap) {
    if (sw_page && sw_armed >= 0) {
      if (sw_armed == 0) sw_start_pause();
      else sw_lap_reset();
    } else if (tm_page && tm_armed >= 0) {
      const int a = tm_armed;
      if (a < 2) timer_action(a);
      else if (a < 6 && tm_state == 0) {
        static const int STEP[4] = {-60, -10, 10, 60};
        tm_dur_s = constrain((int)tm_dur_s + STEP[a - 2], 0, 5940);
        tm_rem_ms = (uint32_t)tm_dur_s * 1000u;
      } else if (a >= 6) {
        timer_start_dur(TM_PRESETS[a - 6]);
      }
    }
    sw_armed = tm_armed = -1;
  }
  for (int i = 0; i < 2; i++) press_update(sw_press[i], i == sw_armed && f.down, dt);
  for (int i = 0; i < 10; i++) press_update(tm_press[i], i == tm_armed && f.down, dt);
  if (!f.down) sw_armed = tm_armed = -1;

  // Horizontal paging (left edge kept for swipe back)
  if (f.drag_start && f.horiz && !f.owner && f.x0 > 30 * DP && halo_finger_claim(&pg)) pg_g0 = pg.x, pg_drag = true;
  if (pg_drag && f.owner == &pg) {
    if (f.down) {
      const float raw = pg_g0 - (f.x - f.x0) / W;
      pg.x = raw < 0 ? halo_rubber(raw * W) / W : raw > PG_N - 1 ? PG_N - 1 + halo_rubber((raw - PG_N + 1) * W) / W : raw;
      pg.v = -f.vx / W;
    } else {
      const int p = (int)lroundf(pg_g0);
      int to = p;
      const float fr = pg.x - p;
      if (fr > 0.1f || f.vx < -400) to = p + 1;
      if (fr < -0.1f || f.vx > 400) to = p - 1;
      pg.target = constrain(to, 0, PG_N - 1);
      pg_drag = false;
    }
  }
  if (!pg_drag) halo_spring_run(pg, K_PAGER, dt);
}

static void pages_layout(const HaloView &v) {
  const float p = pg.x;
  for (int i = 0; i < PG_N; i++) {
    const float off = i - p, f = halo_clamp01(fabsf(off)), s = 1 - 0.45f * f;
    const float k = fabsf(off) < 0.999f ? 1 - 0.5f * f : 0;
    const float pivot = off < 0 ? 0 : W;
    const float cx = pivot + (CX + off * W - pivot) * s;
    auto X = [&](float x) { return cx + (x - CX) * s; };
    auto Y = [&](float y) { return CX + (y - CX) * s; };
    if (i == 0) {  // Stopwatch
      text_mid(sw_head, t24, "Stopwatch", sw_mid_head, X(CX), Y(58), s, DIM, k, &halo_black);
      sw_head.on_black = true;
      text_mid(sw_main, f_time, sw_big_str, sw_mid_main, X(CX), Y(136), 0.5f * s, TEXT, k, &halo_black);
      sw_main.on_black = true;
      text_mid(sw_cs, t_title, sw_cs_str, sw_mid_cs, X(CX), Y(198), 1.05f * s, 0x78D9EC, k, &halo_black);
      sw_cs.on_black = true;
      halo_view_commit(sw_head, v), halo_view_commit(sw_main, v), halo_view_commit(sw_cs, v);
      for (int b = 0; b < 2; b++) {
        HaloItem &btn = sw_btn[b], &t = sw_btxt[b];
        const float pr = halo_clamp01(sw_press[b].s.x);
        btn.kind = HI_RRECT, btn.x = X(SW_BX[b]), btn.y = Y(SW_BY), btn.w = 140, btn.h = 56, btn.r = 28 + (14 - 28) * pr;
        btn.scale = s, btn.alpha = 1, btn.on_black = true;
        uint32_t tc = 0x142018;
        if (b == 0) btn.color = sw_running ? 0xFDD663 : 0x5CF08A;
        else {
          btn.color = CARD_HI, tc = (sw_running || sw_acc_ms) ? TEXT : DIM;
        }
        halo_view_commit(btn, v);
        const char *lbl = b == 0 ? sw_b0_lbl : sw_b1_lbl;
        text_mid(t, t_title, lbl, halo_text_mid(t_title, lbl), btn.x, btn.y, 0.92f * s, tc, k, &btn);
        t.on_black = true;
        halo_view_commit(t, v);
      }
      text_mid(sw_lap, t_title, sw_lap_str, halo_text_mid(t_title, *sw_lap_str ? sw_lap_str : "0"), X(CX), Y(338),
               0.9f * s, DIM, *sw_lap_str ? k : 0, &halo_black);
      sw_lap.on_black = true;
      halo_view_commit(sw_lap, v);
    } else {  // Countdown timer
      text_mid(tm_head, t24, "Timer", tm_mid_head, X(CX), Y(52), s, DIM, k, &halo_black);
      tm_head.on_black = true;
      text_mid(tm_main, f_time, tm_big_str, tm_mid_main, X(CX), Y(116), 0.5f * s, TEXT, k, &halo_black);
      tm_main.on_black = true;
      halo_view_commit(tm_head, v), halo_view_commit(tm_main, v);

      for (int j = 0; j < 10; j++) {
        const bool act = j < 2;
        const float bx = act ? TM_AX[j] : TM_SX[(j - 2) % 4];
        const float by = act ? TM_AY : (j < 6 ? TM_SY : TM_PY);
        const float bw = act ? 140 : 84, bh = act ? 54 : (j < 6 ? 44 : 40);
        const float pr = halo_clamp01(tm_press[j].s.x);
        HaloItem &btn = tm_btn[j], &t = tm_btxt[j];
        btn.kind = HI_RRECT, btn.x = X(bx), btn.y = Y(by), btn.w = bw, btn.h = bh;
        btn.r = bh / 2 - (act ? 14 : 6) * pr, btn.scale = s, btn.alpha = 1, btn.on_black = true;
        uint32_t tc = TEXT;
        float ka = k;
        const char *lbl;
        if (act) {
          lbl = j == 0 ? tm_act_lbl : "Reset";
          if (j == 0) btn.color = tm_state == 1 ? 0xFDD663 : 0x5CF08A, tc = 0x142018;
          else btn.color = CARD_HI, tc = tm_state ? TEXT : DIM, ka = tm_state ? k : 0.55f * k;
        } else if (j < 6) {
          lbl = TM_STEP_LBL[j - 2];
          btn.color = tm_state == 0 ? CARD_HI : 0x232528;
          ka = tm_state == 0 ? k : 0.55f * k;
        } else {
          lbl = TM_PRE_LBL[j - 6];
          const bool sel = tm_dur_s == TM_PRESETS[j - 6] && tm_state == 0;
          btn.color = sel ? PL_VOL_FILL : CARD_HI;
          tc = sel ? 0x1B1B1F : TEXT;
        }
        halo_view_commit(btn, v);
        text_mid(t, t_title, lbl, halo_text_mid(t_title, lbl), btn.x, btn.y, act ? 0.95f * s : 0.85f * s, tc, ka, &btn);
        t.on_black = true;
        halo_view_commit(t, v);
      }
    }
  }

  // Worm-dot indicator along the bottom arc (2 dots)
  const float P = halo_nav_pull(), lift = 26 * (1 - expf(-P / 140)), stretch = 30 * (1 - expf(-P / 120));
  const float R = 217, step = 20 / R, a0 = HALO_PI + step * (PG_N - 1) / 2;
  for (int i = 0; i < PG_N; i++) {
    const float a = a0 - i * step;
    HaloItem &d = pg_dot[i];
    d.kind = HI_CIRCLE, d.x = CX + R * sinf(a), d.y = CX - R * cosf(a) - lift, d.r = 6, d.scale = 1, d.color = 0xFFFFFF;
    d.alpha = 0.3f, d.on_black = true;
    halo_view_commit(d, v);
  }
  const float pc = halo_clamp01(p / (PG_N - 1)) * (PG_N - 1);
  const int i0 = (int)pc;
  const float fr = pc - i0, head = fminf(1, fr * 2), tail = fmaxf(0, fr * 2 - 1);
  const float aa = a0 - (i0 + tail) * step, ab = a0 - (i0 + head) * step;
  const bool pulled = stretch > 0.3f;
  pg_worm.kind = HI_ARC, pg_worm.x = CX, pg_worm.y = CX - lift, pg_worm.r = R, pg_worm.w = 12, pg_worm.scale = 1;
  pg_worm.a0 = fminf(aa, ab), pg_worm.a1 = fmaxf(aa, ab) + 0.0001f, pg_worm.color = 0xFFFFFF;
  pg_worm.alpha = pulled ? 0 : 1, pg_worm.on_black = true;
  halo_view_commit(pg_worm, v);

  const float ac = a0 - lroundf(pc) * step, dx = CX + R * sinf(ac), dy = CX - R * cosf(ac) - lift;
  pg_pull.kind = HI_RRECT, pg_pull.x = dx, pg_pull.y = dy - stretch / 2, pg_pull.w = 12, pg_pull.h = 12 + stretch;
  pg_pull.r = 6, pg_pull.scale = 1, pg_pull.color = 0xFFFFFF, pg_pull.alpha = pulled ? 1 : 0, pg_pull.on_black = true;
  halo_view_commit(pg_pull, v);
}

static void pages_draw() {
  halo_item_draw(sw_head), halo_item_draw(sw_main), halo_item_draw(sw_cs);
  for (int b = 0; b < 2; b++) halo_item_draw(sw_btn[b]), halo_item_draw(sw_btxt[b]);
  halo_item_draw(sw_lap);

  halo_item_draw(tm_head), halo_item_draw(tm_main);
  for (int j = 0; j < 10; j++) halo_item_draw(tm_btn[j]), halo_item_draw(tm_btxt[j]);

  for (auto &d : pg_dot) halo_item_draw(d);
  halo_item_draw(pg_worm), halo_item_draw(pg_pull);
}

static const HaloScreen PAGES = {pages_enter, pages_update, pages_layout, pages_draw, false, HALO_HOME_UP};

