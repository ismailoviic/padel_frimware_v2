#pragma once
#include <PubSubClient.h>
#include <mbedtls/gcm.h>

// Bench relay. The public broker sees a hashed topic, timestamps of traffic
// and encrypted frames. Never send the network password, keys or raw scans.
WiFiClientSecure brokerTLS;
PubSubClient broker(brokerTLS);
void closeRelay(){
  if(broker.connected())broker.disconnect();
  brokerTLS.stop();
}
bool relay(const char *json){
  const String topic="rj2/v2/"+hashText("topic/"+viewer);
  if(!broker.connected()){
    brokerTLS.setCACert(ROOTS);
    brokerTLS.setHandshakeTimeout(9);
    broker.setServer("broker.emqx.io",8883);
    if(!broker.setBufferSize(640))return false;
    uint8_t id[8];esp_fill_random(id,sizeof id);
    String clientId=String("rj2-")+toHex(id,sizeof id);
    if(!broker.connect(clientId.c_str())){
      Serial.printf("MQTT connection failed (%d)\n",broker.state());
      return false;
    }
  }
  const String plaintext=String((unsigned long)time(nullptr))+"\n"+json;
  if(plaintext.length()>340)return false;
  uint8_t key[32],packet[12+340+16];
  String material="frame/"+viewer;
  if(mbedtls_sha256_ret((const uint8_t*)material.c_str(),material.length(),key,0))return false;
  esp_fill_random(packet,12);
  mbedtls_gcm_context ctx;
  mbedtls_gcm_init(&ctx);
  int status=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256);
  if(!status)status=mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,
    plaintext.length(),packet,12,(const uint8_t*)topic.c_str(),topic.length(),
    (const uint8_t*)plaintext.c_str(),packet+12,16,packet+12+plaintext.length());
  mbedtls_gcm_free(&ctx);
  return !status && broker.publish(topic.c_str(),packet,28+plaintext.length(),false);
}
