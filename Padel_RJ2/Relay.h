#pragma once
#include <PubSubClient.h>
#include "RJ2Crypto.h"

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
  if(!rj2::hash(material,key))return false;
  if(!rj2::seal(key,topic,plaintext,packet,sizeof packet))return false;
  return broker.publish(topic.c_str(),packet,28+plaintext.length(),false);
}
