//================= Blynk Template =================//
#define BLYNK_TEMPLATE_ID "YOUR_TEMPLATE_ID"     // กำหนด ID ของ template Blynk
#define BLYNK_TEMPLATE_NAME "YOUR_TEMPLATE_NAME" // กำหนดชื่อ template
#define BLYNK_AUTH_TOKEN "YOUR_AUTH_TOKEN"       // กำหนดโทเค็นการเชื่อมต่อ Blynk

#define BLYNK_FIRMWARE_VERSION "0.1.0" // กำหนดเวอร์ชันเฟิร์มแวร์
#define BLYNK_PRINT Serial // กำหนดให้ Blynk ใช้ Serial เป็น output สำหรับ debug

#include "HX711.h"                // ไลบรารีสำหรับ HX711 (load cell amplifier)
#include <BlynkSimpleEsp32_SSL.h> // ไลบรารี Blynk แบบ SSL สำหรับ ESP32
#include <ESP32Servo.h>           // ไลบรารีควบคุมเซอร์โวบน ESP32
#include <HTTPClient.h>           // ไลบรารี HTTP client ใช้ส่งข้อมูลไปเว็บ
#include <TimeLib.h>              // ไลบรารีจัดการเวลา
#include <WiFi.h>                 // ไลบรารี WiFi สำหรับ ESP32
#include <WidgetRTC.h>            // ไลบรารี RTC widget ของ Blynk

// WiFi Credentials  // ส่วนเก็บรหัส WiFi
char ssid[] = "YOUR_WIFI_SSID";     // ชื่อเครือข่าย WiFi
char pass[] = "YOUR_WIFI_PASSWORD"; // รหัสผ่าน WiFi

// Servo Configuration  // การตั้งค่าเซอร์โว
Servo myservo;    // ประกาศออบเจกต์เซอร์โว
int servoPin = 4; // พินที่เชื่อมต่อเซอร์โว

// Load Cell & HX711  // การตั้งค่าโหลดเซลล์
#define LOADCELL_DOUT_PIN 22     // พิน DOUT ของ HX711
#define LOADCELL_SCK_PIN 23      // พิน SCK ของ HX711
HX711 loadcell;                  // ประกาศออบเจกต์ HX711
float calibration_factor = 680;  // ค่าปรับเทียบสเกลของโหลดเซลล์
const float FOOD_PORTION = 60.0; // ปริมาณอาหารตั้งต้นที่คาดว่าจะเท (กรัม)
const float BOWL_WEIGHT = 0;     // น้ำหนักชาม (จะถูกลบออกจากการอ่าน)

// Ultrasonic HC-SR04  // การตั้งค่าสำหรับเซ็นเซอร์อัลตราโซนิก
#define TRIG_PIN 12 // พิน TRIG
#define ECHO_PIN 14 // พิน ECHO

// Blynk Timer & RTC  // ออบเจกต์สำหรับ timer และ RTC ของ Blynk
BlynkTimer timer; // ตัวตั้งเวลาเรียกเป็นระยะ
WidgetRTC rtc;    // ออบเจกต์ WidgetRTC สำหรับซิงค์เวลา

// Control Variables  // ตัวแปรควบคุมการทำงาน
int work = 0;                   // ธงบอกว่ามีงานที่ต้องทำหรือไม่ (1=มี)
bool feedingInProgress = false; // แสดงว่ากำลังให้อาหารอยู่หรือไม่

// Feeding State Machine  // นิยาม state machine ของกระบวนการให้อาหาร
enum FeedState {   // ประกาศ enum สำหรับสถานะต่าง ๆ
  IDLE,            // สถานะว่าง
  WEIGHING_BEFORE, // อ่านน้ำหนักก่อนเท
  DISPENSING,      // กำลังเทอาหาร
  WAITING_CAT,     // รอให้แมวกิน
  WEIGHING_AFTER,  // อ่านน้ำหนักหลัง
  LOGGING_DATA     // บันทึกข้อมูล
};

FeedState currentState = IDLE;   // กำหนดสถานะเริ่มต้นเป็น IDLE
float weightBefore = 0;          // เก็บน้ำหนักก่อนเท
float weightAfter = 0;           // เก็บน้ำหนักหลัง
float weightConsumed = 0;        // เก็บน้ำหนักที่แมวกินไป
unsigned long waitStartTime = 0; // เวลาเริ่มรอแมว
const unsigned long WAIT_TIME =
    1 * 60 *
    1000; // 2 minutes  // เวลารอ (มิลลิวินาทึ) — comment ระบุ 2 นาที แต่ค่าเป็น 1 นาที

// Timer Settings (2 meals)  // การตั้งเวลามื้ออาหารสูงสุด 2 มื้อ
long timer_trigger_set[2] = {
    0xFFFF, 0xFFFF}; // เก็บเวลาที่จะ trigger (หน่วยวินาทีของวัน) ค่า 0xFFFF หมายถึงปิด
unsigned char weekday_set[2] = {0}; // บิตแมปเก็บวันของสัปดาห์สำหรับมื้อแต่ละมื้อ
long rtc_sec;                       // เก็บเวลาปัจจุบันเป็นวินาทีของวัน
unsigned char day_of_week;          // เก็บวันของสัปดาห์

// Cat Setup Variables  // ตัวแปรการตั้งค่าจำนวนแมวและล็อก UI
int catCount = 1;    // จำนวนแมว
bool locked = false; // ถ้า true จะไม่อัปเดตคำแนะนำ

// Google Apps Script Web App URL  // URL สำหรับส่งข้อมูลไปเก็บบน Google Sheets ผ่าน
// Apps Script
const char *googleScriptURL = "https://script.google.com/macros/s/"
                              "YOUR_GOOGLE_SCRIPT_DEPLOYMENT_ID/"
                              "exec"; // URL ของ Web App

// Statistics Variables  // ตัวแปรสถิติการให้อาหาร
float todayTotal = 0; // รวมกรัมที่ให้วันนี้
int mealCount = 0;    // จำนวนมื้อที่บันทึก

// Meal Logs  // การเก็บบันทึกรายมื้อ
#define MAX_MEALS 14        // จำนวนบันทึกสูงสุด
String mealLogs[MAX_MEALS]; // อาร์เรย์เก็บสตริงบันทึกรายมื้อ
int mealIndex = 0;          // ดัชนีตำแหน่งบันทึกตัวถัดไป

//================= StableWeightReader Class =================  //
// คลาสช่วยอ่านน้ำหนักให้คงที่
class StableWeightReader { // ประกาศคลาส StableWeightReader
public:
  StableWeightReader(
      HX711 &scale, int samples = 5, int minValid = 3,
      unsigned long interval = 300) // ฟังก์ชัน: StableWeightReader (constructor) —
                                    // สร้าง instance ของ reader
      : loadcell(scale), maxSamples(samples), minValidReadings(minValid),
        sampleInterval(interval) { // กำหนดค่าเริ่มต้นของสมาชิกคลาส
    reset();                       // เรียก reset เพื่อเริ่มการอ่าน
  }

  void reset() {           // ฟังก์ชัน: reset — รีเซ็ตตัวแปรภายในสำหรับการอ่านชุดใหม่
    index = 0;             // รีเซ็ตตัวนับตัวอย่าง
    validCount = 0;        // รีเซ็ตจำนวนการอ่านที่ถูกต้อง
    done = false;          // กำหนดว่ายังไม่เสร็จ
    weight = 0;            // รีเซ็ตผล
    lastMillis = millis(); // เก็บเวลาปัจจุบันสำหรับอินเตอร์วอล
    startTime = millis();  // เก็บเวลาเริ่มต้นเพื่อใช้ตรวจ timeout
  }

  void update() { // ฟังก์ชัน: update — เรียกเพื่อทำการอ่านทีละตัวอย่างจนกว่าจะครบ
    if (done)
      return; // ถ้าเสร็จแล้ว ให้กลับออกทันที

    unsigned long now = millis(); // เก็บเวลาในปัจจุบัน

    // Timeout 30 วินาที
    if (now - startTime > 30000) {               // ถ้าเกิน 30 วินาทีตั้งแต่เริ่มอ่าน
      Serial.println("Weight reading timeout!"); // พิมพ์ข้อความเตือน
      weight = -1; // ตั้งค่าน้ำหนักเป็น -1 เพื่อแสดง error
      done = true; // ทำเครื่องหมายว่าเสร็จ (แต่เป็น error)
      return;      // ออกจากฟังก์ชัน
    }

    if (now - lastMillis >= sampleInterval) { // ถ้าเวลาผ่านอินเตอร์วอลที่ตั้งไว้
      lastMillis = now;                       // อัปเดต lastMillis

      if (loadcell.is_ready()) {                   // ถ้า HX711 พร้อมอ่าน
        float rawWeight = loadcell.get_units(1);   // อ่านหน่วยเดียวจากโหลดเซลล์
        float netWeight = rawWeight - BOWL_WEIGHT; // ลบน้ำหนักจาน

        if (netWeight < 0)
          netWeight = 0; // ป้องกันค่าติดลบ ถ้าน้อยกว่า 0 ให้เป็น 0

        readings[validCount++] =
            netWeight; // เก็บค่าน้ำหนักสุทธิลงอาร์เรย์และเพิ่ม validCount

        Serial.printf("[Sample %d] Raw: %.2f g -> Net: %.2f g\n", validCount,
                      rawWeight, netWeight); // พิมพ์ข้อมูลตัวอย่างสำหรับดีบัก
      }
      index++; // เพิ่มจำนวนตัวอย่างที่พยายามอ่าน

      if (index >= maxSamples) {              // ถ้าอ่านครบจำนวนตัวอย่างที่ตั้งไว้
        if (validCount >= minValidReadings) { // ถ้ามีการอ่านที่ถูกต้องเพียงพอ
          float sum = 0;                      // ตัวแปรสะสมผลรวม
          for (int i = 0; i < validCount; i++)
            sum += readings[i];      // บวกค่าน้ำหนักทั้งหมด
          weight = sum / validCount; // คำนวณค่าเฉลี่ย
          Serial.printf("Average weight: %.2f g (from %d samples)\n", weight,
                        validCount); // แสดงผลเฉลี่ย
        } else {
          weight = -1; // ถ้าไม่พอการอ่าน ให้กำหนดเป็น -1 (error)
          Serial.println("Not enough valid readings!"); // แสดงข้อความ
        }
        done = true; // ทำเครื่องหมายเสร็จสิ้นการอ่านชุดนี้
      }
    }
  }

  bool done; // ตัวแปรสาธารณะบอกว่าเสร็จหรือยัง
  float getWeight() {
    return weight;
  } // ฟังก์ชัน: getWeight — คืนค่าน้ำหนักเฉลี่ยที่คำนวณได้

private:
  HX711 &loadcell;              // อ้างอิงถึงออบเจกต์ HX711 ที่ส่งเข้ามา
  int maxSamples;               // จำนวนตัวอย่างสูงสุดที่ต้องการ
  int minValidReadings;         // จำนวนการอ่านที่ต้องถือว่าเพียงพอ
  unsigned long sampleInterval; // ช่วงเวลาระหว่างตัวอย่าง (มิลลิวินาที)
  unsigned long lastMillis;     // เก็บเวลาอ่านครั้งก่อนหน้า
  unsigned long startTime;      // เวลาเริ่มต้นสำหรับ timeout
  int index;                    // ตัวนับรวมของการพยายามอ่าน
  int validCount;               // จำนวนการอ่านที่ได้จริงและเก็บไว้
  float readings[10];           // อาร์เรย์เก็บค่าน้ำหนักตัวอย่าง
  float weight;                 // เก็บผลลัพธ์น้ำหนักเฉลี่ย
};

StableWeightReader *weightReader =
    nullptr; // พอยน์เตอร์ไปยังออบเจกต์ StableWeightReader

//================= Helper Functions =================//
String stateToString(
    int state) {   // ฟังก์ชัน: stateToString — แปลงสถานะ enum เป็นสตริงสำหรับแสดงผล
  switch (state) { // สวิตช์เช็คค่าของสถานะ
  case IDLE:
    return "IDLE"; // ถ้า IDLE คืน "IDLE"
  case WEIGHING_BEFORE:
    return "WEIGHING_BEFORE"; // ถ้า WEIGHING_BEFORE คืนค่าสตริงที่สื่อความหมาย
  case DISPENSING:
    return "DISPENSING"; // ถ้า DISPENSING คืนค่าสตริง
  case WAITING_CAT:
    return "WAITING_CAT"; // ถ้า WAITING_CAT คืนค่าสตริง
  case WEIGHING_AFTER:
    return "WEIGHING_AFTER"; // ถ้า WEIGHING_AFTER คืนค่าสตริง
  case LOGGING_DATA:
    return "LOGGING_DATA"; // ถ้า LOGGING_DATA คืนค่าสตริง
  default:
    return "UNKNOWN"; // กรณีอื่น ๆ คืน "UNKNOWN"
  }
}

void dispenseFood() { // ฟังก์ชัน: dispenseFood — กลไกการสั่งให้เซอร์โวเปิดเพื่อเทอาหาร
  Serial.println("Dispensing food..."); // พิมพ์สถานะเริ่มเทอาหาร

  // รอบที่ 1: เทอาหาร 0.5 วินาที
  Serial.println("[Round 1] Main Dispense 500ms"); // พิมพ์รายละเอียดรอบ 1
  myservo.write(90);  // สั่งเซอร์โวไปตำแหน่ง 90 (เปิดช่องเท)
  delay(500);         // เปิด 0.5 วิ — บล็อกโค้ดในช่วงนี้
  myservo.write(180); // หุบเซอร์โวกลับไปตำแหน่ง 180 (ปิด)
  delay(800);         // รออาหารตกลงชาม (800ms)

  // รอบที่ 2: สั่น 3 ครั้ง ครั้งละ 0.1 วิ
  Serial.println("[Round 2] Shake 3 times x 100ms"); // พิมพ์รายละเอียดรอบ 2
  for (int i = 0; i < 3; i++) {                      // ทำการสั่น 3 ครั้ง
    Serial.printf("  Shake %d/3\n", i + 1);          // พิมพ์เลขครั้งที่สั่น
    myservo.write(90);  // เปิดจังหวะสั่น (เซอร์โวไปตำแหน่ง 90)
    delay(100);         // เปิด 0.1 วิ — บล็อกโค้ดช่วงนี้
    myservo.write(180); // ปิดจังหวะสั่น (กลับไป 180)
    delay(200);         // หยุดระหว่างสั่น 200ms
  }

  Serial.println("Food dispensed"); // พิมพ์สถานะว่าการเทเสร็จ
}

float readWeight() {         // ฟังก์ชัน: readWeight — อ่านน้ำหนักแบบรวดเร็วจากโหลดเซลล์
  if (loadcell.is_ready()) { // ถ้า HX711 พร้อมอ่าน
    float rawWeight = loadcell.get_units(5);   // อ่านค่าเฉลี่ยจาก 5 ตัวอย่าง (ไลบรารี)
    float netWeight = rawWeight - BOWL_WEIGHT; // ลบน้ำหนักจาน

    if (netWeight < 0)
      netWeight = 0; // ป้องกันค่าติดลบ

    Serial.printf("Raw: %.2f g | Net: %.2f g\n", rawWeight,
                  netWeight); // แสดงค่าที่อ่าน
    return netWeight;         // คืนค่าน้ำหนักสุทธิ
  }
  Serial.println("Scale not ready!"); // ถ้าไม่พร้อมให้แจ้ง
  return -1;                          // คืนค่า error
}

float getStableWeight() {       // ฟังก์ชัน: getStableWeight — wrapper ที่ใช้
                                // StableWeightReader ให้ได้ค่าเสถียร
  weightReader->reset();        // รีเซ็ต reader สำหรับชุดการอ่านใหม่
  while (!weightReader->done) { // วนรอจนกว่า reader จะเสร็จ (blocking)
    weightReader->update();     // เรียก update เพื่ออ่านทีละตัวอย่าง
    delay(10);                  // หน่วงสั้น ๆ ระหว่างการอัปเดต
  }
  return weightReader->getWeight(); // คืนค่าน้ำหนักที่ได้
}

//================= Live Data to Blynk =================//
void sendLiveData() {     // ฟังก์ชัน: sendLiveData — ส่งสถานะปัจจุบันไปยัง Blynk
  String feederStatus;    // ตัวแปรเก็บสถานะเป็นสตริง
  switch (currentState) { // แปลงสถานะเป็นข้อความสำหรับ UI
  case IDLE:
    feederStatus = "Ready";
    break; // ถ้า IDLE ให้เป็น Ready
  case WEIGHING_BEFORE:
    feederStatus = "Weighing Before";
    break; // ขณะชั่งก่อน
  case DISPENSING:
    feederStatus = "Feeding";
    break; // ขณะกำลังเท
  case WAITING_CAT:
    feederStatus = "Waiting";
    break; // ขณะรอแมวกิน
  case WEIGHING_AFTER:
    feederStatus = "Weighing After";
    break; // ชั่งหลัง
  case LOGGING_DATA:
    feederStatus = "Logging";
    break; // ขณะบันทึกข้อมูล
  default:
    feederStatus = "Unknown";
    break; // กรณีไม่รู้สถานะ
  }
  Blynk.virtualWrite(V16, feederStatus); // ส่งสถานะไปยัง virtual pin V16
}

//================= URL Encode =================
String
urlEncode(String str) { // ฟังก์ชัน: urlEncode — ทำการ encode พารามิเตอร์สำหรับ URL
  String encoded = "";  // สตริงเก็บผลลัพธ์
  char c;               // ตัวแปรชั่วคราวเก็บตัวอักษร
  for (int i = 0; i < str.length(); i++) { // วนทุกตัวอักษรในสตริง
    c = str.charAt(i);                     // ดึงตัวอักษรแต่ละตัว
    if (c == ' ') {                        // ถ้าเป็นช่องว่าง
      encoded += "%20";                    // แปลงเป็น %20
    } else if (c == '/') {                 // ถ้าเป็น /
      encoded += "%2F";                    // แปลงเป็น %2F
    } else if (c == ':') {                 // ถ้าเป็น :
      encoded += "%3A";                    // แปลงเป็น %3A
    } else if (isAlphaNumeric(c) || c == '-' || c == '_' || c == '.' ||
               c == '~') { // ถ้าเป็นตัวอักษรหรือตัวที่ปลอดภัย
      // เพิ่ม '.' (จุด) ในรายการที่ไม่ต้อง encode
      encoded += c; // เติมตัวอักษรเดิมลงผลลัพธ์
    } else {
      encoded += '%';          // เริ่ม sequence ของ hex
      char hex[3];             // อาร์เรย์เก็บ string ของ hex
      sprintf(hex, "%02X", c); // แปลงตัวอักษรเป็นรหัส hex
      encoded += hex;          // เพิ่มรหัส hex ลงผลลัพธ์
    }
  }
  return encoded; // คืนค่าสตริงที่ encode แล้ว
}

bool sendDataToSheets(String url) { // ฟังก์ชัน: sendDataToSheets — ส่งคำขอ HTTP GET
                                    // ไปยัง Google Apps Script
  WiFiClientSecure client; // สร้าง WiFiClientSecure สำหรับการเชื่อมต่อ HTTPS
  client.setInsecure();    // ไม่เช็คใบรับรอง SSL (ปลอดภัยน้อยลง แต่ใช้งานง่าย)
  HTTPClient http;         // สร้าง HTTPClient
  http.begin(client, url); // เริ่มการเชื่อมต่อไปที่ URL

  int httpCode = http.GET(); // ส่งคำขอ GET และรับรหัสสถานะ
  int retries = 0;           // ตัวนับจำนวนการลองใหม่

  while (httpCode <= 0 && retries < 3) { // ถ้าส่งไม่สำเร็จ ให้ลองใหม่สูงสุด 3 ครั้ง
    Serial.println("Retrying send... (" + String(retries + 1) +
                   ")");   // แสดงข้อความ retry
    delay(2000);           // รอ 2 วินาที ก่อนลองใหม่
    httpCode = http.GET(); // ส่ง GET อีกครั้ง
    retries++;             // เพิ่มตัวนับ
  }

  if (httpCode > 0) {                        // ถ้าได้รับรหัสสถานะบวก (มีการตอบกลับ)
    String response = http.getString();      // อ่านเนื้อหาการตอบกลับ
    Serial.println("Response: " + response); // แสดง response ใน serial
    http.end();                              // ปิดการเชื่อมต่อ
    return response.indexOf("Success") >=
           0; // ถ้าตอบกลับมีคำว่า "Success" ให้ถือว่าส่งสำเร็จ
  } else {
    Serial.println("✗ HTTP Error: " + String(httpCode)); // แสดงข้อผิดพลาด
    http.end();                                          // ปิดการเชื่อมต่อ
    return false;                                        // คืนค่าว่าไม่สำเร็จ
  }
}

//================= Send to Google Sheets =================
void sendLatestMealToSheets() { // ฟังก์ชัน: sendLatestMealToSheets — แปลง log
                                // ล่าสุดเป็นพารามิเตอร์แล้วส่ง
  if (mealCount == 0) {         // ถ้ายังไม่มีมื้อบันทึก
    Serial.println("No data to send"); // แจ้งว่าไม่มีข้อมูลส่ง
    return;                            // ออกจากฟังก์ชัน
  }

  Serial.println("Auto-sending to Google Sheets..."); // แสดงว่ากำลังส่งอัตโนมัติ

  int latestIndex =
      (mealIndex - 1 + MAX_MEALS) % MAX_MEALS; // คำนวณดัชนีของบันทึกล่าสุด
  String log = mealLogs[latestIndex];          // ดึงสตริง log ล่าสุด

  if (log == "") {                              // ถ้าบันทึกเป็นค่าว่าง
    Serial.println("Latest meal log is empty"); // แจ้งว่าไม่มีข้อมูล
    return;                                     // ออก
  }

  int idx1 = log.indexOf(" | Before: "); // หาตำแหน่ง substring " | Before: "
  int idx2 = log.indexOf("g | After: "); // หาตำแหน่ง substring "g | After: "
  int idx3 = log.indexOf("g | Ate: ");   // หาตำแหน่ง substring "g | Ate: "

  if (idx1 == -1 || idx2 == -1 || idx3 == -1) { // ถ้าไม่พบรูปแบบที่คาดไว้
    // Serial.println("Invalid log format: " + log);
    return; // หยุดการส่ง
  }

  String datetime = log.substring(0, idx1); // ดึงส่วนวันที่และเวลาออกจาก log

  String beforeStr =
      log.substring(idx1 + 11, idx2); // ดึงสตริงก่อนเท (คอมเมนต์อธิบายความยาว)
  String afterStr = log.substring(idx2 + 12, idx3); // ดึงสตริงหลังเท
  String consumedStr = log.substring(idx3 + 9);     // ดึงสตริงปริมาณที่แมวกิน

  beforeStr.replace("g", "");   // ลบตัวอักษร g ออกจากสตริงก่อน
  afterStr.replace("g", "");    // ลบตัวอักษร g ออกจากสตริงหลัง
  consumedStr.replace("g", ""); // ลบตัวอักษร g ออกจากสตริงปริมาณที่กิน
  beforeStr.trim();             // ตัดช่องว่างรอบข้าง
  afterStr.trim();              // ตัดช่องว่างรอบข้าง
  consumedStr.trim();           // ตัดช่องว่างรอบข้าง

  int spaceIdx = datetime.indexOf(' ');           // หาตำแหน่งช่องว่างแยกวันที่กับเวลา
  String date = datetime.substring(0, spaceIdx);  // ดึงวันที่
  String time = datetime.substring(spaceIdx + 1); // ดึงเวลา

  Serial.println("=== Parsed Data ===");         // แสดงข้อความเริ่มแสดงข้อมูลที่แยกได้
  Serial.println("Original log: " + log);        // แสดง log ดั้งเดิม
  Serial.println("Date: " + date);               // แสดงวันที่
  Serial.println("Time: " + time);               // แสดงเวลา
  Serial.println("Before: [" + beforeStr + "]"); // แสดงค่าน้ำหนักก่อน
  Serial.println("After: [" + afterStr + "]");   // แสดงค่าน้ำหนักหลัง
  Serial.println("Consumed: [" + consumedStr + "]"); // แสดงค่าน้ำหนักที่กิน

  String url = String(googleScriptURL) + "?"; // เตรียม URL เริ่มต้นใส่ query string
  url += "date=" + urlEncode(date);           // เพิ่มพารามิเตอร์ date (encode)
  url += "&time=" + urlEncode(time);          // เพิ่มพารามิเตอร์ time (encode)
  url += "&before=" + beforeStr;              // เพิ่ม before
  url += "&after=" + afterStr;                // เพิ่ม after
  url += "&consumed=" + consumedStr;          // เพิ่ม consumed

  Serial.println("Final URL: " + url); // แสดง URL สุดท้ายสำหรับ debug

  bool success = sendDataToSheets(url);          // เรียกฟังก์ชันส่งข้อมูล
  if (success) {                                 // ถ้าส่งสำเร็จ
    Serial.println("✓ Data sent successfully!"); // แสดงผลสำเร็จ
    Blynk.logEvent("sheets_success",
                   "Logged: " + consumedStr + "g"); // บันทึก event ใน Blynk
  } else {                                          // ถ้าส่งไม่สำเร็จ
    Serial.println("✗ Failed to send data");        // แสดงข้อผิดพลาด
    Blynk.logEvent("sheets_error", "Failed to send data"); // บันทึก event ผิดพลาด
  }
}

//================= Log Feeding Data =================
void logFeedingData() { // ฟังก์ชัน: logFeedingData —
                        // สร้างสตริงบันทึกมื้อและอัปเดตตัวแปรสถิติ
  char buffer[50];      // บัฟเฟอร์ชั่วคราวสำหรับเก็บวันที่/เวลา
  sprintf(buffer, "%02d/%02d/%04d %02d:%02d", day(), month(), year(), hour(),
          minute()); // ฟอร์แมตวันที่และเวลา

  String logMessage = String(buffer); // แปลง buffer เป็น String
  logMessage.trim();                  // ตัดช่องว่างเผื่อมี

  logMessage += " | Before: " + String(weightBefore, 1) + // ต่อข้อความด้วยค่าก่อน
                "g | After: " + String(weightAfter, 1) +  // ต่อข้อความด้วยค่าหลัง
                "g | Ate: " + String(weightConsumed, 1) +
                "g"; // ต่อข้อความด้วยค่าที่กิน

  mealLogs[mealIndex] = logMessage;        // เก็บ log ลงอาร์เรย์
  mealIndex = (mealIndex + 1) % MAX_MEALS; // เลื่อนดัชนีแบบวงกลม

  todayTotal += weightConsumed; // อัปเดตยอดรวมวันนี้
  mealCount++;                  // เพิ่มจำนวนมื้อ
  float average = (mealCount > 0) ? todayTotal / mealCount : 0; // คำนวณค่าเฉลี่ย

  String weightSummary = "Before: " + String(weightBefore, 1) +
                         "g | After: " + String(weightAfter, 1) +
                         "g";            // สรุปน้ำหนัก
  Blynk.virtualWrite(V9, weightSummary); // ส่งสรุปน้ำหนักไป widget V9
  Blynk.virtualWrite(V10, String(weightConsumed, 1) + " g"); // ส่งปริมาณที่กินไป V10
  Blynk.virtualWrite(V12, String(todayTotal, 1) + " g"); // ส่งยอดรวมวันนี้ไป V12
  Blynk.virtualWrite(V13, String(average, 1) + " g");    // ส่งค่าเฉลี่ยไป V13

  sendLatestMealToSheets(); // เรียกส่ง log ล่าสุดไป Google Sheets

  currentState = IDLE;                       // รีเซ็ตสถานะเป็น IDLE
  work = 0;                                  // รีเซ็ตธงงาน
  feedingInProgress = false;                 // ระบุว่าไม่อยู่ในกระบวนการให้อาหารแล้ว
  Serial.println("Feeding cycle completed"); // แสดงสถานะเสร็จสิ้น
}

//================= Feeding State Machine =================
void handleFeedingProcess() { // ฟังก์ชัน: handleFeedingProcess — ควบคุม State
                              // Machine ของการให้อาหาร
  switch (currentState) {     // ตรวจสถานะปัจจุบัน
  case IDLE:
    break; // ถ้า IDLE ไม่ทำอะไร

  case WEIGHING_BEFORE:
    if (weightReader == nullptr) { // ตรวจว่า weightReader ถูกสร้างหรือยัง
      Serial.println(
          "ERROR: weightReader not initialized!"); // ถ้ายังไม่สร้างให้แจ้ง error
      currentState = IDLE; // กลับสถานะเป็น IDLE เพื่อหลีกเลี่ยงปัญหา
      work = 0;            // รีเซ็ตธงงาน
      break;               // ออกจาก case
    }
    if (!weightReader->done) { // ถ้ายังไม่ได้อ่านเสร็จ
      weightReader->update();  // เรียก update เพื่ออ่านทีละตัวอย่าง
    }
    if (weightReader->done) {                                 // ถ้าอ่านเสร็จแล้ว
      weightBefore = weightReader->getWeight();               // รับค่าน้ำหนักก่อนเท
      Serial.printf("Weight before: %.2f g\n", weightBefore); // แสดงผล
      if (weightBefore < 0) { // ถ้าเกิด error ขณะอ่าน
        Serial.println("Error reading weight, retrying..."); // แจ้ง error
        weightReader->reset(); // รีเซ็ต reader เพื่ออ่านใหม่
        return;                // ออกจากฟังก์ชันเพื่อรอสถานะถัดไป
      }
      currentState = DISPENSING; // ถ้าอ่านถูกต้อง ให้ไปสถานะการเท
    }
    break;

  case DISPENSING:
    dispenseFood();                                     // เรียกฟังก์ชันเทอาหาร
    Serial.printf("Added %.1f g food\n", FOOD_PORTION); // แสดงปริมาณที่คาดว่าเทไป
    currentState = WAITING_CAT;                         // เปลี่ยนสถานะเป็นรอแมวกิน
    waitStartTime = millis();                           // บันทึกเวลาเริ่มรอ
    break;

  case WAITING_CAT:
    if (millis() - waitStartTime >= WAIT_TIME) { // ถ้าผ่านเวลาที่รอตามที่ตั้งไว้
      weightReader->reset();                     // รีเซ็ต reader เพื่อเตรียมอ่านหลังเท
      currentState = WEIGHING_AFTER;             // ไปชั่งหลัง
    }
    break;

  case WEIGHING_AFTER:
    if (!weightReader->done) { // ถ้ายังไม่ได้อ่านให้เรียก update
      weightReader->update();  // อ่านตัวอย่าง
    }
    if (weightReader->done) {                  // ถ้าอ่านเสร็จ
      weightAfter = weightReader->getWeight(); // รับค่าน้ำหนักหลัง
      weightConsumed =
          (weightBefore + FOOD_PORTION) - weightAfter; // คำนวณน้ำหนักที่กิน
      if (weightConsumed < 0)
        weightConsumed = 0; // ถ้าค่าน้อยกว่า 0 ให้เป็น 0
      Serial.printf("Food consumed: %.1f g\n", weightConsumed); // แสดงปริมาณที่กิน
      currentState = LOGGING_DATA; // ไปสถานะบันทึกข้อมูล
    }
    break;

  case LOGGING_DATA:
    logFeedingData(); // เรียกฟังก์ชันบันทึกข้อมูล
    break;            // หลังบันทึกจะถูกตั้งสถานะเป็น IDLE ภายในฟังก์ชัน
  }
}

//================= Ultrasonic Sensor =================
long readDistanceCM() { // ฟังก์ชัน: readDistanceCM — วัดระยะจาก HC-SR04 เป็นเซนติเมตร
  digitalWrite(TRIG_PIN, LOW);  // ดึง TRIG ลงต่ำก่อนเริ่ม
  delayMicroseconds(2);         // รอ 2 us
  digitalWrite(TRIG_PIN, HIGH); // ปล่อยพัลส์ TRIG ขึ้นสูง
  delayMicroseconds(10);        // พัลส์ยาว 10 us
  digitalWrite(TRIG_PIN, LOW);  // หยุดพัลส์
  long duration =
      pulseIn(ECHO_PIN, HIGH, 30000);   // วัดเวลาพัลส์กลับ (timeout 30000 us)
  long distance = duration * 0.034 / 2; // แปลงระยะจากเวลาเป็นเซนติเมตร
  return distance;                      // คืนค่าระยะ
}

void checkFoodLevel() { // ฟังก์ชัน: checkFoodLevel — เช็คระดับอาหารในถังโดยใช้ median
                        // ของ 3 ค่า
  long distances[3];    // อาร์เรย์เก็บการอ่าน 3 ครั้ง
  for (int i = 0; i < 3; i++) {      // วนอ่าน 3 ครั้ง
    distances[i] = readDistanceCM(); // อ่านค่าระยะ
    delay(100);                      // หน่วงระหว่างการอ่านแต่ละครั้ง
  }

  // Sort และเอาค่ากลาง (median)
  if (distances[0] > distances[1]) {
    long t = distances[0];
    distances[0] = distances[1];
    distances[1] = t;
  } // เรียงตำแหน่ง 0 และ 1
  if (distances[1] > distances[2]) {
    long t = distances[1];
    distances[1] = distances[2];
    distances[2] = t;
  } // เรียงตำแหน่ง 1 และ 2
  if (distances[0] > distances[1]) {
    long t = distances[0];
    distances[0] = distances[1];
    distances[1] = t;
  } // ตรวจซ้ำเพื่อให้แน่ใจเรียงถูก

  long dist = distances[1]; // ค่า median เก็บใน dist

  String status;                // ตัวแปรเก็บสถานะข้อความ
  if (dist <= 5) {              // อาหารเต็ม (ระยะ 0-5 cm)
    status = "Food: FULL";      // กำหนดสถานะเต็ม
  } else if (dist <= 15) {      // อาหารปานกลาง (ระยะ 6-15 cm)
    status = "Food: OK";        // กำหนดสถานะ OK
  } else {                      // อาหารน้อย (ระยะ 16+ cm)
    status = "Food: LOW";       // กำหนดสถานะ LOW
    Blynk.logEvent("food_low"); // ส่ง event ไป Blynk แจ้งเตือนอาหารน้อย
  }
  Blynk.virtualWrite(V7, status); // เขียนสถานะไปยัง widget V7
}

//================= Update Widgets =================
void updateAdviceWidgets() { // ฟังก์ชัน: updateAdviceWidgets —
                             // อัปเดตข้อความคำแนะนำตามจำนวนแมว
  if (locked)
    return; // ถ้าล็อกไว้ให้ไม่อัปเดต

  String advice1 = " | Cats: " + String(catCount) +
                   " | Daily: " + String(catCount * 120) +
                   "g | "; // สร้างสตริงคำแนะนำหลัก
  String advice2 = " | Morning: " + String(catCount * 60) +
                   "g | Evening: " + String(catCount * 60) +
                   "g | "; // สร้างคำแนะนำมื้อเช้า/เย็น

  Blynk.virtualWrite(V4, advice1);  // ส่ง advice1 ไป V4
  Blynk.virtualWrite(V17, advice2); // ส่ง advice2 ไป V17
}

//================= Time Check =================
void checkTime() { // ฟังก์ชัน: checkTime — อัปเดตตัวแปรเวลา (rtc_sec และ
                   // day_of_week) จาก RTC
  if (year() < 2000)
    return;                // ถ้ายังไม่ได้ตั้งปีจริง ให้ข้าม (ยังไม่มีเวลา)
  day_of_week = weekday(); // อ่านวันของสัปดาห์จาก TimeLib (1=Sunday)
  if (day_of_week == 1)
    day_of_week = 7; // ปรับให้เป็นรูปแบบที่ต้องการ (1=Monday -> 7=Sunday)
  else
    day_of_week -= 1; // ลดค่าเพื่อให้ 1..7 เป็น Mon..Sun
  rtc_sec = (hour() * 3600) + (minute() * 60) + second(); // คำนวณวินาทีของวัน
}

//================= Scheduled Feeding Logic =================
void Logic_state() { // ฟังก์ชัน: Logic_state —
                     // ตรวจสอบเวลาตามตารางและเริ่มการให้อาหารถ้าตรงเวลา
  if (currentState != IDLE)
    return; // ถ้ากำลังทำงานอยู่ ให้ข้ามการตรวจเวลา

  static bool fed[2] = {false,
                        false}; // ตัวแปรสแตติกเก็บว่าแต่ละมื้อได้ถูกเทแล้วในวินาทีนั้นหรือยัง
  static long lastCheckSec[2] = {-1, -1}; // เก็บเวลาที่เช็คล่าสุด (ไม่ได้ใช้งานในโค้ดเพิ่ม)

  for (int i = 0; i < 2; i++) {           // วนตรวจมื้อที่ 0 และ 1
    if (timer_trigger_set[i] == 0xFFFF) { // ถ้ามื้อถูกปิด (0xFFFF)
      continue;                           // ข้ามมื้อนี้
    }

    // เช็คว่าถึงเวลาที่กำหนดหรือยัง
    bool isTargetTime =
        (rtc_sec == timer_trigger_set[i]); // true ถ้าวินาทีของวันตรงกับที่ตั้งไว้

    // เช็คว่าวันนี้ตรงกับที่ตั้งไว้ไหม
    bool dayMatch =
        (weekday_set[i] == 0x00) ||
        (weekday_set[i] & (0x01 << (day_of_week - 1))); // ถ้าวันถูกเลือกหรือเลือกทุกวัน

    // ถ้าถึงเวลา + วันตรง + ยังไม่เคยเทในวินาทีนี้
    if (isTargetTime && dayMatch && !fed[i] && !feedingInProgress) {
      feedingInProgress = true; // ระบุว่าเริ่มให้อาหารแล้ว
      work = 1;                 // ตั้งธงงาน
      if (weightReader)
        weightReader->reset();        // รีเซ็ต reader ถ้ามี
      currentState = WEIGHING_BEFORE; // ตั้งสถานะเริ่มกระบวนการชั่งก่อน
      fed[i] = true;                  // ทำเครื่องหมายว่ามื้อนี้ถูกเทแล้วในวินาทีนั้น
      Serial.printf("Scheduled feeding triggered (Meal %d at %02d:%02d:%02d)\n",
                    i + 1, hour(), minute(), second()); // แสดง log ว่าถูก trigger
    }

    // Reset flag เมื่อเวลาเปลี่ยน (เลยวินาทีนั้นไปแล้ว)
    if (rtc_sec != timer_trigger_set[i]) {
      fed[i] = false; // รีเซ็ต flag เมื่อตอนเวลาผ่านไป
    }
  }
}

//================= Blynk Virtual Pins =================
BLYNK_WRITE(V0) {           // ฟังก์ชัน Callback: V0 — ปุ่ม Manual feed บน Blynk
  if (param.asInt() == 1) { // ถ้ากดปุ่ม (value เป็น 1)
    if (currentState == IDLE && !feedingInProgress) { // ถ้าไม่มีการให้อาหารกำลังทำอยู่
      feedingInProgress = true;                       // เริ่มกระบวนการ
      work = 1;                                       // ตั้งธงงาน
      if (weightReader)
        weightReader->reset();               // รีเซ็ต reader
      currentState = WEIGHING_BEFORE;        // เริ่มชั่งก่อน
      Serial.println("Manual Feed Started"); // แสดง log
    } else {
      Serial.println(
          "Feeding in progress, please wait"); // ถ้ามีการให้อาหารอยู่แล้ว แจ้งผู้ใช้
    }
    Blynk.virtualWrite(V0, 0); // รีเซ็ตปุ่มบน UI ให้เป็น 0
  }
}

BLYNK_WRITE(V1) {             // ฟังก์ชัน Callback: V1 — TimeInput สำหรับมื้อที่ 1
  unsigned char week_day = 0; // ตัวแปรบิตแมปวัน
  TimeInputParam t(param);    // สร้างวัตถุ TimeInputParam จาก param ของ Blynk

  if (t.hasStartTime()) { // ถ้ามีเวลาที่ตั้งไว้
    // ใช้แค่ StartTime เป็นเวลาที่ต้องการเท
    timer_trigger_set[0] = (t.getStartHour() * 3600) +
                           (t.getStartMinute() * 60) +
                           t.getStartSecond(); // คำนวณเป็นวินาทีของวัน

    // เก็บวันที่เลือก
    for (int i = 1; i <= 7; i++) {     // วนตั้งแต่ 1 ถึง 7 (วัน)
      if (t.isWeekdaySelected(i)) {    // ถ้าวันที่ i ถูกเลือก
        week_day |= (0x01 << (i - 1)); // ตั้งบิตที่ตำแหน่งนั้น
      }
    }
    weekday_set[0] = week_day; // เก็บบิตแมปวันที่สำหรับมื้อ 1

    Serial.printf("Meal 1 set: %02d:%02d:%02d\n", t.getStartHour(),
                  t.getStartMinute(), t.getStartSecond()); // แสดงเวลาที่ตั้ง
  } else {
    timer_trigger_set[0] = 0xFFFF;     // ถ้าไม่มีเวลา ให้ปิดมื้อ 1
    Serial.println("Meal 1 disabled"); // แจ้งว่ามื้อ 1 ถูกปิด
  }
}

BLYNK_WRITE(V2) {             // ฟังก์ชัน Callback: V2 — TimeInput สำหรับมื้อที่ 2
  unsigned char week_day = 0; // ตัวแปรบิตแมปวันสำหรับมื้อ 2
  TimeInputParam t(param);    // สร้าง TimeInputParam

  if (t.hasStartTime()) { // ถ้ามีเวลาที่ตั้งไว้
    timer_trigger_set[1] = (t.getStartHour() * 3600) +
                           (t.getStartMinute() * 60) +
                           t.getStartSecond(); // คำนวณเป็นวินาทีของวัน

    for (int i = 1; i <= 7; i++) { // วนตรวจวันที่ถูกเลือก
      if (t.isWeekdaySelected(i)) {
        week_day |= (0x01 << (i - 1)); // ตั้งบิตตามวัน
      }
    }
    weekday_set[1] = week_day; // เก็บบิตแมปวันที่สำหรับมื้อ 2

    Serial.printf("Meal 2 set: %02d:%02d:%02d\n", t.getStartHour(),
                  t.getStartMinute(), t.getStartSecond()); // แสดงเวลาที่ตั้งมื้อ 2
  } else {
    timer_trigger_set[1] = 0xFFFF;     // ถ้าไม่มีเวลา ให้ปิดมื้อ 2
    Serial.println("Meal 2 disabled"); // แจ้งว่ามื้อ 2 ถูกปิด
  }
}

BLYNK_WRITE(V3) {           // ฟังก์ชัน Callback: V3 — ปรับจำนวนแมว (catCount)
  catCount = param.asInt(); // อ่านค่าจำนวนแมวจาก param
  updateAdviceWidgets();    // อัปเดต widget คำแนะนำตามจำนวนแมว
}

BLYNK_WRITE(V5) {              // ฟังก์ชัน Callback: V5 — ปุ่มล็อก (lock)
  if (param.asInt() == 1) {    // ถ้ากดปุ่มล็อก
    locked = true;             // ตั้งสถานะล็อก
    Blynk.virtualWrite(V5, 0); // รีเซ็ตปุ่มบน UI ให้เป็น 0
  }
}

BLYNK_WRITE(V6) {              // ฟังก์ชัน Callback: V6 — ปุ่มปลดล็อก (unlock)
  if (param.asInt() == 1) {    // ถ้ากดปุ่ม
    locked = false;            // ปลดล็อก
    updateAdviceWidgets();     // อัปเดตคำแนะนำ
    Blynk.virtualWrite(V6, 0); // รีเซ็ตปุ่มบน UI
  }
}

BLYNK_WRITE(V18) { // ฟังก์ชัน Callback: V18 — รับคำสั่งเป็นข้อความ (เช่น RESET)
  String input = param.asStr(); // อ่านสตริงจาก param
  input.toUpperCase();          // แปลงเป็นตัวพิมพ์ใหญ่เพื่อเช็คคำสั่ง

  if (input == "RESET") {                 // ถ้าผู้ใช้พิมพ์ RESET
    catCount = 1;                         // รีเซ็ตจำนวนแมวเป็น 1
    todayTotal = 0;                       // รีเซ็ตยอดรวมวันนี้
    mealCount = 0;                        // รีเซ็ตจำนวนมื้อ
    mealIndex = 0;                        // รีเซ็ตดัชนีบันทึก
    for (int i = 0; i < MAX_MEALS; i++) { // วนล้างอาร์เรย์บันทึกทุกช่อง
      mealLogs[i] = "";                   // ตั้งเป็นสตริงว่าง
    }

    Blynk.virtualWrite(V9, "");  // ล้าง widget V9
    Blynk.virtualWrite(V10, 0);  // ล้าง widget V10
    Blynk.virtualWrite(V12, 0);  // ล้าง widget V12
    Blynk.virtualWrite(V13, 0);  // ล้าง widget V13
    Blynk.virtualWrite(V18, ""); // ล้าง input field V18

    Serial.println("Statistics Reset Done"); // แสดง log ว่าล้างเรียบร้อย
    Blynk.logEvent("reset_complete",
                   "All data cleared"); // ส่ง event แจ้งใน Blynk
  } else {
    Serial.println("Type 'RESET' to clear all data"); // ถ้าไม่ใช่คำสั่งที่รู้จัก ให้แจ้งผู้ใช้
  }
}

BLYNK_CONNECTED() {              // ฟังก์ชัน Callback: เมื่อเชื่อมต่อ Blynk สำเร็จ
  rtc.begin();                   // เริ่ม widget RTC
  Blynk.syncVirtual(V1, V2, V3); // ซิงค์ค่าจาก server สำหรับ V1 V2 V3
  updateAdviceWidgets();         // อัปเดตคำแนะนำบน UI
}

//================= Setup & Loop =================
void setup() {          // ฟังก์ชัน: setup — เริ่มต้นฮาร์ดแวร์และการเชื่อมต่อ
  Serial.begin(115200); // เริ่ม Serial ที่ baud rate 115200

  // Load Cell
  Serial.println("Initializing Load Cell..."); // พิมพ์ข้อความเริ่มต้น
  loadcell.begin(LOADCELL_DOUT_PIN,
                 LOADCELL_SCK_PIN);       // เริ่มใช้งาน HX711 ด้วยพินที่ตั้ง
  loadcell.set_scale(calibration_factor); // ตั้งค่าสเกลเพื่อแปลงค่าเป็นกรัม
  loadcell.tare();                        // ทำการ tare (เคลียร์ค่าน้ำหนักเริ่มต้น)
  weightReader =
      new StableWeightReader(loadcell); // สร้าง instance ของ StableWeightReader
  Serial.printf("Load Cell initialized (Bowl Weight: %.2f g)\n",
                BOWL_WEIGHT); // แสดงผลการเริ่มต้น

  // Ultrasonic
  pinMode(TRIG_PIN, OUTPUT); // ตั้ง TRIG เป็น output
  pinMode(ECHO_PIN, INPUT);  // ตั้ง ECHO เป็น input

  // Servo
  myservo.attach(servoPin, 500, 2400); // แนบเซอร์โวเข้ากับพินและตั้งพารามิเตอร์
  myservo.write(180);                  // กำหนดตำแหน่งเริ่มต้นของเซอร์โว (ปิด)

  // Blynk
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass, "blynk.cloud",
              443); // เริ่มการเชื่อมต่อ Blynk

  // Timers
  timer.setInterval(1000L, checkTime);      // ตั้งให้เรียก checkTime ทุก 1 วินาที
  timer.setInterval(5000L, checkFoodLevel); // ตั้งให้เรียก checkFoodLevel ทุก 5 วินาที
  timer.setInterval(5000L, sendLiveData);   // ตั้งให้เรียก sendLiveData ทุก 5 วินาที

  Serial.println("Cat Feeder System Ready!"); // แสดงว่าเซ็ตอัพเสร็จเรียบร้อย
}

void loop() {    // ฟังก์ชัน: loop — ลูปรันหลักของโปรแกรม
  Blynk.run();   // ให้ Blynk ทำงาน (จัดการการสื่อสารกับ server)
  timer.run();   // ให้ timer ทำงาน (เรียก callback ที่ตั้งไว้)
  Logic_state(); // เรียกฟังก์ชันตรวจสอบตารางการให้อาหาร

  if (work == 1) {          // ถ้ามีธงงานตั้งไว้ (ต้องดำเนินการให้อาหาร)
    handleFeedingProcess(); // เรียก state machine เพื่อจัดการกระบวนการให้อาหาร
  }
}