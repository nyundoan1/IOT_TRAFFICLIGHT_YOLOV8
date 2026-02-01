// =============================================================
// FULL CODE (FIXED): Traffic FSM + UART + Reset + Turbo +
// Two 7-seg Modules (each 2-digit via 2x74HC595)
// FIXES:
//  - swapped tens/units (send units first, then tens)
//  - inverted segment logic by sending ~segCode (common-anode behavior)
// =============================================================

#include <Ticker.h>

Ticker clk;
volatile bool clk_flag = false;

void onTick() { clk_flag = true; }

// =============================================================
// UART CONFIG
// =============================================================
int pending_level = -1;
bool waiting_level = false;

bool system_ready = false;  // FSM chỉ chạy sau khi nhận lần đầu

// =============================================================
// RESET BUTTON
// =============================================================
const int RESET_BTN = 23;
int reset_state = HIGH;
int last_reset_state = HIGH;

unsigned long reset_last_time = 0;
const int debounce_delay = 40;

// =============================================================
// SPEED BUTTON (TURBO)
// =============================================================
const int SPEED_BTN = 2;
int speed_btn_state = HIGH;
int last_speed_btn_state = HIGH;

unsigned long speed_last_time = 0;

int tick_per_second_normal = 20;  // 1s mô phỏng
int tick_per_second_turbo  = 3;   // turbo
int tick_per_second_current = 20;

// =============================================================
// FSM CONFIG
// =============================================================
enum State {
  RED1_GREEN2,
  RED1_YELLOW2,
  GREEN1_RED2,
  YELLOW1_RED2
};

State current = RED1_GREEN2;
void enter_state(State s);

// Các level chuẩn theo M1–M4
int RED_TIME[4]   = {20, 45, 60, 90};
int GREEN_TIME[4] = {17, 42, 57, 87};
const int YELLOW_TIME = 3;

// DEFAULT MODE (khi timeout, KHÔNG nhận được M1–M4)
int RED_DEFAULT   = 30;
int GREEN_DEFAULT = 27;

int level = 0;
int c1_left = 0;
int c2_left = 0;

// =============================================================
// TICK
// =============================================================
int tick_ms = 50;
int tick_counter = 0;

// =============================================================
// TRAFFIC LED PINS
// =============================================================
const int T1_RED    = 17;
const int T1_YELLOW = 4;
const int T1_GREEN  = 16;

const int T2_RED    = 32;
const int T2_YELLOW = 25;
const int T2_GREEN  = 33;

// =============================================================
// 7-SEG MODULE (each module = 2 digits = 2 chained 74HC595)
// =============================================================
const int SEG1_DATA  = 5;
const int SEG1_CLK   = 18;
const int SEG1_LATCH = 19;

const int SEG2_DATA  = 27;
const int SEG2_CLK   = 26;
const int SEG2_LATCH = 14;

// =============================================================
// 7-SEG CODE (BASIC PATTERN FOR COMMON CATHODE REPRESENTATION)
// We will invert bits when sending to support common-anode wiring (or inverse wiring)
// =============================================================
byte segCode[10] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66,
  0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

// =============================================================
// INITIAL YELL
// =============================================================
void send_initial_yell() {
  Serial.println("[RESET] Sending initial YELL...");
  Serial.println("YELL");

  waiting_level = true;
  pending_level = -1;
  system_ready = false;
}

// =============================================================
// UART RECEIVE
// =============================================================
void uart_check() {
  if (!Serial.available()) return;

  String r = Serial.readStringUntil('\n');
  r.trim();
  Serial.printf("[RX] %s\n", r.c_str());

  if      (r == "m1") pending_level = 0;
  else if (r == "m2") pending_level = 1;
  else if (r == "m3") pending_level = 2;
  else if (r == "m4") pending_level = 3;
  else Serial.println("[RX] Unknown command");
}

// =============================================================
// RESET BUTTON DEBOUNCE
// =============================================================
void check_reset_button() {
  int reading = digitalRead(RESET_BTN);

  if (reading != last_reset_state) reset_last_time = millis();

  if ((millis() - reset_last_time) > debounce_delay) {
    if (reading != reset_state) {
      reset_state = reading;

      if (reset_state == LOW) {
        Serial.println("[BTN RESET] Pressed → YELL again");
        send_initial_yell();
      }
    }
  }

  last_reset_state = reading;
}

// =============================================================
// TURBO BUTTON
// =============================================================
void check_speed_button() {
  int reading = digitalRead(SPEED_BTN);

  if (reading != last_speed_btn_state) speed_last_time = millis();

  if ((millis() - speed_last_time) > debounce_delay) {
    if (reading != speed_btn_state) {
      speed_btn_state = reading;

      if (speed_btn_state == LOW) {
        tick_per_second_current = tick_per_second_turbo;
        Serial.println("[SPEED] Turbo mode");
      } else {
        tick_per_second_current = tick_per_second_normal;
        Serial.println("[SPEED] Normal mode");
      }
    }
  }

  last_speed_btn_state = reading;
}

// =============================================================
// PRINT STATE
// =============================================================
void print_state(const char* c1, int t1, const char* c2, int t2, const char* name) {
  Serial.println("----------------------------");
  Serial.printf("STATE: %s\n", name);
  Serial.printf("C1: %-6s | %2d s left\n", c1, t1);
  Serial.printf("C2: %-6s | %2d s left\n", c2, t2);
  Serial.println("----------------------------");
}

// =============================================================
// 7-SEG (2-digit) WRITER - FIXED ORDER & INVERTED BITS
// - Send UNITS first, then TENS (to correct swapped digits)
// - Send inverted bits: (byte)~segCode[...] (to fix inverse ON/OFF)
// =============================================================
void displayTwoDigit(int dataPin, int clockPin, int latchPin, int value) {
  if (value < 0) value = 0;
  if (value > 99) value %= 100;

  int tens  = (value / 10) % 10;
  int units = value % 10;

  digitalWrite(latchPin, LOW);

  // **SEND UNITS FIRST** (fix swapped digits)
  // **INVERT BITS** using ~ to match your module wiring (fix inverse logic)
  shiftOut(dataPin, clockPin, MSBFIRST, (byte)~segCode[units]);
  shiftOut(dataPin, clockPin, MSBFIRST, (byte)~segCode[tens]);

  digitalWrite(latchPin, HIGH);
}

void update_display() {
  displayTwoDigit(SEG1_DATA, SEG1_CLK, SEG1_LATCH, c1_left);
  displayTwoDigit(SEG2_DATA, SEG2_CLK, SEG2_LATCH, c2_left);
}

// =============================================================
// UPDATE TRAFFIC LEDS
// =============================================================
void update_traffic_leds() {
  switch (current) {

    case RED1_GREEN2:
      digitalWrite(T1_RED, HIGH);
      digitalWrite(T1_YELLOW, LOW);
      digitalWrite(T1_GREEN, LOW);

      digitalWrite(T2_RED, LOW);
      digitalWrite(T2_YELLOW, LOW);
      digitalWrite(T2_GREEN, HIGH);
      break;

    case RED1_YELLOW2:
      digitalWrite(T1_RED, HIGH);
      digitalWrite(T1_YELLOW, LOW);
      digitalWrite(T1_GREEN, LOW);

      digitalWrite(T2_RED, LOW);
      digitalWrite(T2_YELLOW, HIGH);
      digitalWrite(T2_GREEN, LOW);
      break;

    case GREEN1_RED2:
      digitalWrite(T1_RED, LOW);
      digitalWrite(T1_YELLOW, LOW);
      digitalWrite(T1_GREEN, HIGH);

      digitalWrite(T2_RED, HIGH);
      digitalWrite(T2_YELLOW, LOW);
      digitalWrite(T2_GREEN, LOW);
      break;

    case YELLOW1_RED2:
      digitalWrite(T1_RED, LOW);
      digitalWrite(T1_YELLOW, HIGH);
      digitalWrite(T1_GREEN, LOW);

      digitalWrite(T2_RED, HIGH);
      digitalWrite(T2_YELLOW, LOW);
      digitalWrite(T2_GREEN, LOW);
      break;
  }
}

// =============================================================
// FSM 1 SECOND (SIMULATED)
// =============================================================
void fsm_tick_second() {

  if (!system_ready) {
    uart_check();

    if (pending_level != -1) {
      level = pending_level;
      Serial.printf("[INIT] Start with M%d\n", level + 1);

      waiting_level = false;
      system_ready = true;

      enter_state(RED1_GREEN2);
    }

    update_display();
    update_traffic_leds();
    return;
  }

  uart_check();

  if (c1_left > 0) c1_left--;
  if (c2_left > 0) c2_left--;

  switch (current) {

    case RED1_GREEN2:
      print_state("RED", c1_left, "GREEN", c2_left, "RED1_GREEN2");
      if (c2_left == 0) enter_state(RED1_YELLOW2);
      break;

    case RED1_YELLOW2:
      print_state("RED", c1_left, "YELLOW", c2_left, "RED1_YELLOW2");
      if (c2_left == 0) enter_state(GREEN1_RED2);
      break;

    case GREEN1_RED2:
      print_state("GREEN", c1_left, "RED", c2_left, "GREEN1_RED2");

      if (c1_left == 0) {
        Serial.println("[TX] Sending YELL");
        Serial.println("YELL");

        waiting_level = true;
        pending_level = -1;

        enter_state(YELLOW1_RED2);
      }
      break;

    case YELLOW1_RED2:
      print_state("YELLOW", c1_left, "RED", c2_left, "YELLOW1_RED2");

      if (c1_left == 0) {

        if (pending_level == -1) {
          Serial.println("[TIMEOUT] No response → Using DEFAULT TIMING");

          // áp dụng cấu hình mặc định
          RED_TIME[level]   = RED_DEFAULT;
          GREEN_TIME[level] = GREEN_DEFAULT;
        }
        else {
          level = pending_level;
          Serial.printf("[APPLY] Applying M%d\n", level + 1);
        }

        waiting_level = false;
        pending_level = -1;

        enter_state(RED1_GREEN2);
      }
      break;
  }

  update_display();
  update_traffic_leds();
}

// =============================================================
// ENTER STATE
// =============================================================
void enter_state(State s) {
  current = s;

  switch (s) {

    case RED1_GREEN2:
      c1_left = RED_TIME[level];
      c2_left = GREEN_TIME[level];
      break;

    case RED1_YELLOW2:
      c2_left = YELLOW_TIME;
      break;

    case GREEN1_RED2:
      c1_left = GREEN_TIME[level];
      c2_left = RED_TIME[level];
      break;

    case YELLOW1_RED2:
      c1_left = YELLOW_TIME;
      break;
  }
}

// =============================================================
// SETUP
// =============================================================
void setup() {

  Serial.begin(115200);
  delay(10);

  pinMode(RESET_BTN, INPUT_PULLUP);
  pinMode(SPEED_BTN, INPUT_PULLUP);

  pinMode(T1_RED, OUTPUT);
  pinMode(T1_YELLOW, OUTPUT);
  pinMode(T1_GREEN, OUTPUT);

  pinMode(T2_RED, OUTPUT);
  pinMode(T2_YELLOW, OUTPUT);
  pinMode(T2_GREEN, OUTPUT);

  pinMode(SEG1_DATA, OUTPUT);
  pinMode(SEG1_CLK, OUTPUT);
  pinMode(SEG1_LATCH, OUTPUT);

  pinMode(SEG2_DATA, OUTPUT);
  pinMode(SEG2_CLK, OUTPUT);
  pinMode(SEG2_LATCH, OUTPUT);

  // default outputs
  digitalWrite(T1_RED, LOW);
  digitalWrite(T1_YELLOW, LOW);
  digitalWrite(T1_GREEN, LOW);

  digitalWrite(T2_RED, LOW);
  digitalWrite(T2_YELLOW, LOW);
  digitalWrite(T2_GREEN, LOW);

  digitalWrite(SEG1_DATA, LOW);
  digitalWrite(SEG1_CLK, LOW);
  digitalWrite(SEG1_LATCH, HIGH);

  digitalWrite(SEG2_DATA, LOW);
  digitalWrite(SEG2_CLK, LOW);
  digitalWrite(SEG2_LATCH, HIGH);

  clk.attach_ms(tick_ms, onTick);

  send_initial_yell();
}

// =============================================================
// LOOP
// =============================================================
void loop() {

  check_reset_button();
  check_speed_button();

  if (!clk_flag) return;
  clk_flag = false;

  tick_counter++;

  if (tick_counter >= tick_per_second_current) {
    tick_counter = 0;
    fsm_tick_second();
  }
}
