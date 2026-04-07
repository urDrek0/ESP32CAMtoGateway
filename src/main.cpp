#include <Arduino.h>
#include "WiFi.h"
#include <WebServer.h>
#include <HTTPClient.h>
#include "esp_camera.h"

// Pin definition for AI-THINKER board (Tetap)
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

const char* ssid = "Lantai 2.2";
const char* password = "jammalam";

const char* gatewayAddress = "http://esp32gate.local/register";
const char* gatewayUploadUrl = "http://esp32gate.local/upload-image";

// IP Gateway ESP32-S3
// const char* gatewayAddress = "http://192.168.1.110/register";
// const char* gatewayUploadUrl = "http://192.168.1.110/upload-image";

#define PIN_PIR 2

WebServer server(80);

bool isRegistered = false;
unsigned long lastAdvertTime = 0;
const long advertIntervalUnregistered = 5000;
const long advertIntervalRegistered = 30000;
volatile bool takeAndSendPhoto = false; 
volatile bool motionDetected = false; 

void advertiseDevice() {
  if (WiFi.status() != WL_CONNECTED) return;

  unsigned long currentMillis = millis();
  long currentInterval = isRegistered ? advertIntervalRegistered : advertIntervalUnregistered;

  if (currentMillis - lastAdvertTime >= currentInterval) {
    lastAdvertTime = currentMillis;
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(5000); // Timeout untuk iklan
    http.begin(gatewayAddress);
    http.addHeader("Content-Type", "application/octet-stream");

    String json = "{\"ip\":\"" + WiFi.localIP().toString() + "\",\"mac\":\"" + WiFi.macAddress() + "\"}";
    Serial.println(isRegistered ? "Re-advertising..." : "Advertising...");

    int httpResponseCode = http.POST(json);
    if (httpResponseCode == 200 || httpResponseCode == 201) {
      if (!isRegistered) {
        Serial.println("Berhasil terdaftar!");
        isRegistered = true;
      }
    }
    http.end();
  }
}

void captureAndPushImage() {
  if (!takeAndSendPhoto) return;
  takeAndSendPhoto = false; 

  camera_fb_t * fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Gagal ambil gambar!");
    return;
  }

  HTTPClient http;
  http.begin(gatewayUploadUrl);
  
  // PERBAIKAN: Set timeout global 20 detik untuk kirim foto
  http.setConnectTimeout(10000);
  http.setTimeout(30000); 
  
  http.setReuse(false);
  // UBAH Content-Type menjadi text/plain
  http.addHeader("Content-Type", "text/plain");

  if (motionDetected) {
    http.addHeader("X-Motion-Detected", "true");
    Serial.println("Motion detected! Mengirim gambar...");
  } else {
    http.addHeader("X-Motion-Detected", "false");
    Serial.println("No motion detected! Mengirim gambar...");
    motionDetected = false;
  }

  // --- SOLUSI: UBAH BINARY KE TEKS HEXADECIMAL ---
  char* hexBuf = new char[fb->len * 2 + 1];
  for (int i = 0; i < fb->len; i++) {
    sprintf(hexBuf + (i * 2), "%02X", fb->buf[i]);
  }
  hexBuf[fb->len * 2] = '\0'; // Penutup string

  Serial.printf("Mengirim gambar (%zu bytes -> HEX %zu chars)...\n", fb->len, fb->len * 2);
  
  // Kirim string Hexadecimal-nya
  int httpResponseCode = http.POST(hexBuf);
  delete[] hexBuf; // Bersihkan RAM setelah kirim
  // ----------------------------------------------

  if (httpResponseCode > 0) {
    Serial.printf("Respons Gateway: %d\n", httpResponseCode);
  } else {
    Serial.printf("Gagal upload: %s (%d)\n", http.errorToString(httpResponseCode).c_str(), httpResponseCode);
  }

  http.end();
  esp_camera_fb_return(fb);
}

// Handlers (Tetap)
void handleGetInfo() { server.send(200, "application/json", "{\"ip\":\""+WiFi.localIP().toString()+"\"}"); }
void handleTriggerPhoto() { server.send(202, "Accepted"); takeAndSendPhoto = true; }

// PERBAIKAN: Jangan pakai Serial.println di dalam ISR
void IRAM_ATTR handleMotionDetected() {
  takeAndSendPhoto = true;
  motionDetected = true;
}

void setup() {
  Serial.begin(115200);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  
  // WAJIB: S3 butuh koneksi stabil
  WiFi.setSleep(false); 
  
  Serial.println("\nWiFi OK");

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM; config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM; config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM; config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM; config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM; config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM; config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM; config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM; config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  
  config.frame_size = FRAMESIZE_QVGA; // Mulai dari kecil dulu
  config.jpeg_quality = 12; // Sedikit lebih tajam tapi file tetap kecil
  config.fb_count = 2;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) return;

  server.on("/trigger", handleTriggerPhoto);
  server.begin();
  
  pinMode(PIN_PIR, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_PIR), handleMotionDetected, FALLING);
}

void loop() {
  server.handleClient();
  advertiseDevice();

  if (takeAndSendPhoto) {
    captureAndPushImage();
    // Cooldown dikurangi karena S3 lebih cepat
    delay(3000); 
  }
}