// J4 uses 3.3 V dividers (fit W2). J5.1 drives the external LED driver.
// J7 RST is pulled up by R5. C1 is across 3.3 V and GND. Never bridge C1.

#include <Arduino.h>
#include "Online.h"
#include "Relay.h"
#include "FastMode.h"
#include <SPI.h>
#include <MFRC522.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

constexpr uint8_t BLUE[] = {17, 12, 5, 2};  // J3 pins 1..4
constexpr uint8_t LDR[]  = {36, 35, 32};   // J4 pins 3..5
constexpr uint8_t WHITE = 33;              // J5 pin 1, both LEDs
constexpr bool WHITE_ACTIVE_HIGH = true;   // false for an inverting driver
constexpr uint8_t RC_CS = 15, RC_SCK = 14, RC_MOSI = 4, RC_MISO = 39;
constexpr uint32_t SAMPLE_MS = 50;
constexpr uint32_t REPORT_MS = 3000;
constexpr uint32_t BLUE_FLASH_MS = 200;
constexpr size_t BLUE_COUNT = sizeof(BLUE)/sizeof(BLUE[0]);
constexpr size_t RESULT_SIZE = 21;         // up to 10 UID bytes in hex + NUL

MFRC522 reader(RC_CS, MFRC522::UNUSED_PIN);
void readBadge(char *out) {
  byte atqa[2];
  byte length = sizeof(atqa);
  // Wake up a badge even if we halted it on the previous pass.
  const auto status = reader.PICC_WakeupA(atqa, &length);
  if (status == MFRC522::STATUS_TIMEOUT) {
    strcpy(out, "-");
    return;
  }
  if (status != MFRC522::STATUS_OK && status != MFRC522::STATUS_COLLISION) {
    strcpy(out, "RF_ERR");
    return;
  }
  if (!reader.PICC_ReadCardSerial()) {
    strcpy(out, "UID_ERR");
    return;
  }
  const char hex[] = "0123456789ABCDEF";
  size_t n = 0;
  for (byte i = 0; i < reader.uid.size && n + 2 < RESULT_SIZE; ++i) {
    const byte b = reader.uid.uidByte[i];
    out[n++] = hex[b >> 4];
    out[n++] = hex[b & 15];
  }
  out[n] = 0;
  reader.PICC_HaltA();  // no authentication or writes to the badge
}


struct Sample {
  uint32_t ms;
  int ldr[3], blue, white;
  char uid[RESULT_SIZE];
};
QueueHandle_t snapshots;
TaskHandle_t sensors = nullptr;
bool hasReader=false;

void sampleTask(void*) {
  TickType_t tick=xTaskGetTickCount();
  size_t nextBlue=0;
  bool flashing=false, whiteOn=true;
  uint32_t flashStart=0;
  digitalWrite(WHITE,whiteOn==WHITE_ACTIVE_HIGH?HIGH:LOW);
  uint32_t lastHit=0;
  char recent[RESULT_SIZE]={};
  for(;;) {
    Sample s={};
    s.ms=millis();
    // Only a successful publish or HTTP 204 notifies this task.
    if(flashing && s.ms-flashStart>=BLUE_FLASH_MS){
      digitalWrite(BLUE[nextBlue],LOW);
      flashing=false;
      if(++nextBlue==BLUE_COUNT){
        nextBlue=0;
        if(!fastmode::on)whiteOn=!whiteOn;  // blinking would look like a hand
        digitalWrite(WHITE,whiteOn==WHITE_ACTIVE_HIGH?HIGH:LOW);
      }
    }
    if(!flashing && ulTaskNotifyTake(pdFALSE,0)){
      digitalWrite(BLUE[nextBlue],HIGH);
      flashStart=s.ms;
      flashing=true;
    }
    s.blue=nextBlue+1;  // pulse associated with this report, numbered 1..4
    s.white=whiteOn;    // illumination during the LDR reading
    for(int j=0;j<3;j++)s.ldr[j]=analogRead(LDR[j]);
    if(hasReader)readBadge(s.uid); else strcpy(s.uid,"OFFLINE");
    if(strlen(s.uid)>=8 && strcmp(s.uid,"OFFLINE")!=0){
      strcpy(recent,s.uid);lastHit=s.ms;
    }
    if(recent[0] && s.ms-lastHit<3000)strcpy(s.uid,recent);
    else recent[0]=0;
    xQueueOverwrite(snapshots,&s);
    if(xTaskGetTickCount()-tick>=pdMS_TO_TICKS(SAMPLE_MS))tick=xTaskGetTickCount();
    vTaskDelayUntil(&tick,pdMS_TO_TICKS(SAMPLE_MS));
  }
}
void setup() {
  Serial.begin(115200);
  for(auto pin:BLUE){pinMode(pin,OUTPUT); digitalWrite(pin,LOW);}
  pinMode(WHITE,OUTPUT);digitalWrite(WHITE,WHITE_ACTIVE_HIGH?LOW:HIGH);
  identity();
  network();
  checkOTA();
  analogReadResolution(12);
  for(auto pin:LDR)pinMode(pin,INPUT);
  SPI.begin(RC_SCK,RC_MISO,RC_MOSI,RC_CS);
  reader.PCD_Init();
  delay(10);
  byte v=reader.PCD_ReadRegister(MFRC522::VersionReg);
  Serial.printf("RFID chip: 0x%02X\n",v);
  hasReader=v!=0 && v!=255;
  if(hasReader){
    reader.PCD_WriteRegister(MFRC522::TReloadRegH,0);
    reader.PCD_WriteRegister(MFRC522::TReloadRegL,120);
  }
  fastmode::begin(RJ2_BUILD,!host.length());
  snapshots=xQueueCreate(1,sizeof(Sample));
  if(!snapshots || xTaskCreatePinnedToCore(sampleTask,"sensors",4096,nullptr,2,&sensors,1)!=pdPASS)restartBoard();
  if(!host.length())Serial.println("Encrypted test relay enabled. Send S for setup.");
}
void sent(uint32_t &lastPost) {
  xTaskNotifyGive(sensors);
  fastmode::sent();
  if(fastmode::on)return;
  // Leave time for a new snapshot after the pulse even on a slow connection.
  if(millis()-lastPost >= REPORT_MS-BLUE_FLASH_MS-2*SAMPLE_MS) lastPost=millis();
}
void loop() {
  static uint32_t lastCheck=millis(),lastPost=millis()-REPORT_MS;
  static int misses=0;
  if(Serial.available() && toupper(Serial.read())=='S')portal();
  if(millis()-lastCheck>=(!strcmp(otaState,"current")?900000UL:120000UL)){
    closeRelay();checkOTA();lastCheck=millis();
  }
  if(!host.length() && broker.connected()) broker.loop();
  fastmode::check();
  if(millis()-lastPost<(fastmode::on?fastmode::REPORT_MS:REPORT_MS)){delay(10);return;}
  lastPost=millis();
  if(wired? !ETH.linkUp():WiFi.status()!=WL_CONNECTED)restartBoard();
  Sample s;
  if(xQueuePeek(snapshots,&s,pdMS_TO_TICKS(500))!=pdTRUE)return;
  char body[320];
  snprintf(body,sizeof body,R"({"id":"%s","fw":%d,"ms":%lu,"ldr":[%d,%d,%d],"blue":%d,"white":%d,"uid":"%s","net":"%s","ota":"%s"})",
    boardId,RJ2_BUILD,(unsigned long)s.ms,s.ldr[0],s.ldr[1],s.ldr[2],s.blue,s.white,s.uid,wired?"ETH":"WiFi",otaState);
  Serial.println(body);
  if(time(nullptr)<1735689600 || host=="off")return;
  if(!host.length()){
    if(relay(body)){
      sent(lastPost);
      misses=0;Serial.println("Encrypted sample sent");
    }else if(++misses>=4){
      if(!reachable())restartBoard();
      misses=0;
    }
    return;
  }
  WiFiClientSecure tls;
  HTTPClient http;
  if(!beginTLS(http,tls,"https://"+host+"/api/sample"))return;
  http.addHeader("Authorization","Bearer "+writer);
  http.addHeader("Content-Type","application/json");
  int code=http.POST(String(body));
  http.end();
  Serial.printf("Dashboard HTTP %d\n",code);
  if(code==204){sent(lastPost);misses=0;}
  else if(++misses>=4){
    if(!reachable())restartBoard();
    misses=0;
  }
}
