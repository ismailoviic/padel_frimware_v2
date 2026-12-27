#pragma once
#include <ETH.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Update.h>
#include "RJ2Crypto.h"
#include <esp_netif.h>
#include <lwip/tcpip.h>
#include <lwip/netif.h>
#include "Version.h"
#include "Roots.h"

const char *channel="https://raw.githubusercontent.com/ismailoviic/padel_frimware_v2/ota/";
const char *defaultHost="";
Preferences prefs;
// Shared setup-network password for bench testing only. Keep the viewing key per device.
constexpr char AP_PASSWORD[] = "12345678";
static_assert(sizeof(AP_PASSWORD) >= 9 && sizeof(AP_PASSWORD) <= 64, "Invalid Wi-Fi passphrase length");
String writer, viewer, host;
char boardId[7];
bool wired=false;
const char *otaState="unavailable";

String toHex(const uint8_t *bytes, size_t n) {
  String out;
  out.reserve(n*2);
  const char *digits="0123456789abcdef";
  while (n--) {
    const uint8_t b=*bytes++;
    out+=digits[b>>4]; out+=digits[b&15];
  }
  return out;
}
String secret(const char *name) {
  String value=prefs.getString(name,"");
  if(value.length()!=32) {
    uint8_t random[16];
    esp_fill_random(random,sizeof random);
    value=toHex(random,sizeof random);
    if(!prefs.putString(name,value)) { Serial.println("NVS error"); delay(5000); ESP.restart(); }
  }
  return value;
}
String hashText(const String &s) {
  uint8_t digest[32];
  if(!rj2::hash(s,digest)) {
    Serial.println("SHA-256 initialization failed");
    delay(3000);
    ESP.restart();
    return "";
  }
  return toHex(digest,sizeof digest);
}
void identity() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA); // enable the RF entropy source before creating keys
  prefs.begin("rj2",false);
  snprintf(boardId,sizeof boardId,"%06X",(unsigned)(ESP.getEfuseMac()>>24)&0xffffff);
  writer=secret("write");
  viewer=hashText(writer).substring(0,32);
  host=prefs.getString("host",defaultHost);
  Serial.printf("\nRJ2 %s | Build %d\nViewing key: %s\nSetup password: %s\n",
                boardId,RJ2_BUILD,viewer.c_str(),AP_PASSWORD);
}
void restartBoard() { Serial.flush(); delay(600); ESP.restart(); }

void portal() {
  WiFi.disconnect();
  WiFi.mode(WIFI_AP);
  String ap=String("Padel-RJ2-")+boardId;
  if(!WiFi.softAP(ap.c_str(),AP_PASSWORD)) restartBoard();
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  IPAddress ip=WiFi.softAPIP();
  Serial.printf("Join %s | http://%s\n",ap.c_str(),ip.toString().c_str());
  DNSServer dns;
  dns.start(53,"*",ip);
  WebServer page(80);
  const String nonce=secret("csrf");
  page.onNotFound([&](){
    page.sendHeader("Location","http://192.168.4.1/");
    page.send(302,"text/plain","");
  });
  page.on("/",HTTP_GET,[&](){
    if(page.client().localIP()!=ip){page.send(403);return;}
    page.sendHeader("Cache-Control","no-store");
    page.sendHeader("X-Frame-Options","DENY");
    String html=F("<meta name=viewport content='width=device-width,initial-scale=1'><style>body{font:16px system-ui;background:#101e21;color:white;max-width:420px;margin:32px auto;padding:16px}input,button{display:block;padding:12px;margin:6px 0 15px;width:100%;box-sizing:border-box;font:inherit;border-radius:9px;border:none}button{background:#c6fc68}code{overflow-wrap:anywhere;color:#c6fc68}</style><h2>Padel RJ2 setup</h2>Copy your viewing key before saving<p><code>");
    html+=viewer+"</code></p><form method=post action='/save'><input type=hidden name=nonce value='"+nonce+"'>";
    html+=F("2.4 GHz Wi-Fi name<input name=ssid maxlength=32 placeholder='Leave blank to keep current settings'>Wi-Fi password<input type=password name=pass maxlength=63>Optional HTTPS dashboard host<input name=host placeholder='your-project.vercel.app' value='");
    html+=host+"'><button>Save and restart</button></form>Use a dashboard you control. Blank uses the encrypted EMQX test relay. Type off for Serial only.";
    page.send(200,"text/html",html);
  });
  page.on("/save",HTTP_POST,[&](){
    if(page.client().localIP()!=ip || page.arg("nonce")!=nonce){page.send(403);return;}
    String ssid=page.arg("ssid"),password=page.arg("pass"),domain=page.arg("host");
    domain.trim(); domain.toLowerCase();
    if(domain.startsWith("https://")) domain.remove(0,8);
    if(domain.endsWith("/"))domain.remove(domain.length()-1);
    bool ok=domain.length()<=120 && (!domain.length()||domain=="off"||domain.indexOf('.')>0);
    for(size_t i=0;i<domain.length();i++)ok &= isalnum(domain[i])||domain[i]=='.'||domain[i]=='-';
    if(!ok||ssid.length()>32||password.length()>63||(password.length()&&password.length()<8)) {
      page.send(400,"text/plain","Check SSID, password and dashboard hostname.");return;
    }
    if(ssid.length()){prefs.putString("ssid",ssid);prefs.putString("pass",password);}
    prefs.putString("host",domain);
    page.send(200,"text/plain","Saved. Reconnect to your regular network. Restarting RJ2.");
    restartBoard();
  });
  page.begin();
  const uint32_t begin=millis();
  while(millis()-begin < 300000){dns.processNextRequest();page.handleClient();delay(3);}
  restartBoard();
}

#if ESP_ARDUINO_VERSION_MAJOR < 3
// Pin the default route to STA when an Ethernet LAN supplies DHCP without Internet.
void preferStation(void*) {
  esp_netif_t *iface=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if(iface) {
    auto *net=netif_get_by_index(esp_netif_get_netif_impl_index(iface));
    if(net) netif_set_default(net);
  }
}
#endif
bool startEthernet() {
  // WT32-ETH01 uses a LAN8720 at address 1. GPIO16 enables the PHY clock.
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  return ETH.begin(ETH_PHY_LAN8720,1,23,18,16,ETH_CLOCK_GPIO0_IN);
#else
  return ETH.begin(1,16,23,18,ETH_PHY_LAN8720,ETH_CLOCK_GPIO0_IN);
#endif
}
bool reachable() {
  WiFiClient socket;
  return socket.connect("raw.githubusercontent.com",443,3500) ||
    (host.length() && socket.connect(host.c_str(),443,3500));
}
void network() {
  Serial.println("Checking Ethernet (send S for setup)...");
  if(startEthernet()) {
    const uint32_t start=millis();
    while(millis()-start<9500) {
      if(Serial.available() && toupper(Serial.read())=='S') portal();
      if(millis()-start>1800 && ETH.linkUp() && ETH.localIP()[0]) {
        if(reachable())wired=true;
        break;
      }
      delay(50);
    }
  }
  if(!wired){
    String ssid=prefs.getString("ssid","");
    if(!ssid.length())portal();
    Serial.println("Checking saved Wi-Fi...");
    WiFi.begin(ssid.c_str(),prefs.getString("pass","").c_str());
    uint32_t start=millis();
    while(WiFi.status()!=WL_CONNECTED && millis()-start<16000)delay(100);
    if(WiFi.status()!=WL_CONNECTED)portal();
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    WiFi.STA.setDefault();
#else
    tcpip_callback(preferStation,nullptr);
#endif
    delay(150);
    if(!reachable())portal();
  }
  Serial.printf("%s online, IP %s\n",wired?"ETH":"WiFi",(wired?ETH.localIP():WiFi.localIP()).toString().c_str());
  configTime(0,0,"pool.ntp.org","time.google.com","time.cloudflare.com");
  uint32_t start=millis();
  while(time(nullptr)<1735689600 && millis()-start<15000)delay(150);
}
bool beginTLS(HTTPClient &http,WiFiClientSecure &tls,const String &url) {
  tls.setCACert(ROOTS);
  tls.setHandshakeTimeout(10);
  http.setConnectTimeout(6000); http.setTimeout(12000);
  http.setReuse(false);
  if(!http.begin(tls,url))return false;
  http.addHeader("Accept-Encoding","identity");
  return true;
}

class ImageSink: public Stream {
  rj2::Sha256 hash;
public:
  size_t count=0;
  int available() override{return 0;}
  int read() override{return -1;}
  int peek() override{return -1;}
  void flush() override{}
  size_t write(uint8_t b) override{return write(&b,1);}
  size_t write(const uint8_t *p,size_t n) override{
    if(!n || (!count && *p!=0xe9) || Update.write(const_cast<uint8_t*>(p),n)!=n)return 0;
    if(!hash.add(p,n))return 0;
    count+=n;return n;
  }
  String digest(){
    uint8_t result[32];
    if(!hash.finish(result))return "";
    return toHex(result,sizeof result);
  }
};
bool installImage(String digest,int bytes) {
  WiFiClientSecure tls;
  HTTPClient http;
  if(!beginTLS(http,tls,String(channel)+digest+".bin")||http.GET()!=200)return false;
  if((http.getSize()!=-1 && http.getSize()!=bytes)||!Update.begin(bytes))return false;
  ImageSink sink;
  const int received=http.writeToStream(&sink);
  http.end();
  if(received!=bytes||sink.count!=bytes||sink.digest()!=digest){Update.abort();return false;}
  return Update.end(false);
}
void checkOTA() {
  otaState="unavailable";
  if(time(nullptr)<1735689600){Serial.println("Clock not synced. Retrying later.");return;}
  String manifest;
  {
    WiFiClientSecure tls;
    HTTPClient http;
    if(!beginTLS(http,tls,String(channel)+"manifest.txt"))return;
    int code=http.GET();
    Serial.printf("GitHub OTA HTTP %d\n",code);
    if(code!=200||http.getSize()>128)return;
    manifest=http.getString();
  }
  int version=0,bytes=0;
  char digest[65]={},extra=0;
  if(sscanf(manifest.c_str(),"RJ2 %d %d %64[0-9a-f] %c",&version,&bytes,digest,&extra)!=3 ||
     strlen(digest)!=64 || version<1 || bytes<100000 || bytes>0x1e0000)return;
  Serial.printf("Running %d, GitHub %d\n",RJ2_BUILD,version);
  if(version<=RJ2_BUILD){otaState=version==RJ2_BUILD?"current":"local";return;}
  if(installImage(digest,bytes)){Serial.println("Image verified. Restarting.");restartBoard();}
  otaState="failed";
  Serial.println("OTA failed. Keeping installed firmware.");
}
