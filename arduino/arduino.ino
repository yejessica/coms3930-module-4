// Fetch live MTA arrivals through the Python server.
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Arduino_JSON.h>
#include <ESP32Servo.h>
#include "Config.h"

constexpr int BUTTON_LEFT = 0;
constexpr int BUTTON_RIGHT = 35;
constexpr uint32_t FETCH_INTERVAL_MS = 30000;

TFT_eSPI tft;
TFT_eSprite screen(&tft);
Servo servo;

uint64_t serverNowMs = 0;
uint32_t lastClockMs = 0;
uint32_t lastFetchMs = 0;
uint64_t arrivalMs[3];
int arrivalCount = 0;
String stationName;
String lineName;
String directionName = "Downtown";
bool uptownSelected = false;
String statusMessage = "Connecting to Wi-Fi";
bool refreshRequested = true;
int lastWifiStatus = -1;
int lastServoAngle = -1;
uint64_t lastDisplayedMinutes = UINT64_MAX;
bool redrawNeeded = true;

struct Button {
  int pin;
  bool previous = HIGH;
};

Button leftButton{BUTTON_LEFT};
Button rightButton{BUTTON_RIGHT};

// Round down: under 60 seconds points to zero.
uint64_t remainingMinutes(uint64_t arrival, uint64_t now) {
  if (arrival <= now) {
    return 0;
  }
  const uint64_t remaining = arrival - now;
  return remaining / 60000ULL;
}

int angleForMinutes(uint64_t minutes) {
  uint64_t clamped = minutes;
  if (minutes > DIAL_MAX_MINUTES) {
    clamped = DIAL_MAX_MINUTES;
  }
  const float fraction = float(clamped) / float(DIAL_MAX_MINUTES);
  return int(roundf(SERVO_LEFT_ANGLE + fraction * (SERVO_RIGHT_ANGLE - SERVO_LEFT_ANGLE)));
}

bool wasPressed(Button &button) {
  const bool reading = digitalRead(button.pin);
  const bool pressed = button.previous == HIGH && reading == LOW;
  button.previous = reading;
  return pressed;
}

bool fetchArrivals() {
  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(3000);
  String url = String(SERVER_URL) + "?direction=";
  String expectedDirection;
  if (uptownSelected) {
    url += "uptown";
    expectedDirection = "Uptown";
  } else {
    url += "downtown";
    expectedDirection = "Downtown";
  }
  http.begin(client, url);
  const int code = http.GET();
  String response;
  if (code == HTTP_CODE_OK) {
    response = http.getString();
  }
  http.end();

  if (code != HTTP_CODE_OK) {
    if (code == 503) {
      statusMessage = "MTA unavailable";
    } else {
      statusMessage = "Server unavailable";
    }
    Serial.printf("GET failed (%d): %s\n", code, url.c_str());
    return false;
  }

  JSONVar data = JSON.parse(response);
  if (JSON.typeof(data) != "object" ||
      JSON.typeof(data["server_time"]) != "number" ||
      JSON.typeof(data["arrivals"]) != "array" ||
      JSON.typeof(data["station"]) != "string" ||
      JSON.typeof(data["line"]) != "string" ||
      JSON.typeof(data["direction"]) != "string" ||
      JSON.typeof(data["status"]) != "string" ||
      String((const char*)data["status"]) != "ok") {
    statusMessage = "Invalid server data";
    return false;
  }

  if (String((const char*)data["direction"]) != expectedDirection) {
    statusMessage = "Direction mismatch";
    return false;
  }

  JSONVar arrivals = data["arrivals"];
  const int count = min(arrivals.length(), 3);
  for (int i = 0; i < count; i++) {
    if (JSON.typeof(arrivals[i]["arrival_time"]) != "number") {
      statusMessage = "Invalid arrival time";
      return false;
    }
  }
  for (int i = 0; i < count; i++) {
    arrivalMs[i] = uint64_t((double)arrivals[i]["arrival_time"]) * 1000;
  }
  arrivalCount = count;
  serverNowMs = uint64_t((double)data["server_time"]) * 1000;
  lastClockMs = millis();
  stationName = (const char*)data["station"];
  lineName = (const char*)data["line"];
  directionName = (const char*)data["direction"];
  statusMessage = "Server connected";
  return true;
}

void advancePastTrains() {
  while (arrivalCount > 0 && arrivalMs[0] <= serverNowMs) {
    for (int i = 1; i < arrivalCount; i++) {
      arrivalMs[i - 1] = arrivalMs[i];
    }
    arrivalCount--;
    redrawNeeded = true;
  }
}

void updateWifi() {
  const int status = WiFi.status();
  if (status != lastWifiStatus) {
    lastWifiStatus = status;
    redrawNeeded = true;
    if (status == WL_CONNECTED) {
      statusMessage = "Fetching arrivals";
      refreshRequested = true;
      Serial.print("Wi-Fi connected. IP: ");
      Serial.println(WiFi.localIP());
    } else {
      statusMessage = "Connecting to Wi-Fi";
      arrivalCount = 0;
    }
  }
}

void drawFrame(uint64_t minutes) {
  screen.fillSprite(TFT_BLACK);
  screen.setTextDatum(TL_DATUM);

  screen.fillCircle(22, 24, 17, TFT_RED);
  screen.setTextColor(TFT_WHITE, TFT_RED);
  screen.setTextDatum(MC_DATUM);
  screen.drawString(lineName, 22, 24, 4);
  screen.setTextDatum(TL_DATUM);
  screen.setTextColor(TFT_WHITE, TFT_BLACK);
  const int separator = stationName.indexOf('-');
  if (separator >= 0) {
    screen.drawString(stationName.substring(0, separator), 48, 0, 4);
    screen.drawString(stationName.substring(separator + 1), 48, 26, 4);
  } else {
    screen.drawString(stationName, 48, 0, 4);
  }

  screen.setTextColor(TFT_CYAN, TFT_BLACK);
  screen.drawString(directionName, 8, 53, 2);
  screen.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  screen.setTextDatum(TR_DATUM);
  if (statusMessage == "Server connected") {
    screen.drawString("Connected to MTA API", 232, 57, 1);
  } else {
    screen.drawString(statusMessage, 232, 57, 1);
  }
  screen.setTextDatum(TL_DATUM);

  screen.setTextColor(TFT_WHITE, TFT_BLACK);
  if (arrivalCount > 0) {
    String countdown = String((unsigned long)minutes);
    screen.drawString(countdown, 8, 69, 6);
    screen.drawString("min", 16 + screen.textWidth(countdown, 6), 86, 4);
    String following = "Then ";
    for (int i = 1; i < arrivalCount; i++) {
      if (i > 1) {
        following += ", ";
      }
      following += String((unsigned long)remainingMinutes(arrivalMs[i], serverNowMs));
    }
    screen.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    if (arrivalCount > 1) {
      screen.drawString(following + " min", 8, 119, 2);
    }
  } else {
    if (statusMessage == "Server connected") {
      screen.drawString("No arrivals", 8, 75, 4);
    } else {
      screen.drawString("Waiting for data", 8, 75, 4);
    }
  }

  screen.pushSprite(0, 0);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_LEFT, INPUT_PULLUP);
  pinMode(BUTTON_RIGHT, INPUT);

  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  screen.setColorDepth(16);
  screen.createSprite(tft.width(), tft.height());

  ESP32PWM::allocateTimer(0);
  servo.setPeriodHertz(50);
  servo.attach(SERVO_PIN, SERVO_PULSE_MIN_US, SERVO_PULSE_MAX_US);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("MTA arrival server: ");
  Serial.println(SERVER_URL);
  lastClockMs = millis();
}

void loop() {
  const uint32_t now = millis();
  serverNowMs += uint32_t(now - lastClockMs);
  lastClockMs = now;

  const bool leftPressed = wasPressed(leftButton);
  const bool rightPressed = wasPressed(rightButton);
  if (leftPressed || rightPressed) {
    uptownSelected = !uptownSelected;
    if (uptownSelected) {
      directionName = "Uptown";
    } else {
      directionName = "Downtown";
    }
    arrivalCount = 0;
    statusMessage = "Fetching arrivals";
    refreshRequested = true;
    redrawNeeded = true;
  }

  updateWifi();
  if (WiFi.status() == WL_CONNECTED &&
      (refreshRequested || uint32_t(now - lastFetchMs) >= FETCH_INTERVAL_MS)) {
    refreshRequested = false;
    if (!fetchArrivals()) {
      arrivalCount = 0;
      Serial.println(statusMessage);
    }
    lastFetchMs = millis();
    redrawNeeded = true;
  }
  advancePastTrains();
  uint64_t minutes = UINT64_MAX;
  if (arrivalCount > 0) {
    minutes = remainingMinutes(arrivalMs[0], serverNowMs);
  }
  if (minutes != lastDisplayedMinutes) {
    lastDisplayedMinutes = minutes;
    if (arrivalCount > 0) {
      const int angle = angleForMinutes(minutes);
      if (angle != lastServoAngle) {
        servo.write(angle);
        lastServoAngle = angle;
      }
    }
    redrawNeeded = true;
  }
  if (redrawNeeded) {
    drawFrame(minutes);
    redrawNeeded = false;
  }
}
