#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <SD.h>
#include <SPI.h>
#include <Preferences.h>
#include <esp_system.h>
#include <lvgl.h>
#include <Arduino_GFX_Library.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include "logo.h"
// Waveshare ESP32-S3-Touch-AMOLED-1.64 pins (Dev Device Pins header had an
// outdated Arduino_CO5300 signature: width/height landed in ips/w -> pink screen)
#define BAT_ADC 4
#define SD_SCK 41
#define SD_MOSI 39
#define SD_MISO 40
#define SD_CS 38
#define I2C_SDA 47
#define I2C_SCL 48
#define I2C_FREQ 100000UL // Waveshare examples use 100kHz for FT3168+QMI8658
#define GFX_SPEED 80000000UL
static Arduino_DataBus *bus = new Arduino_ESP32QSPI(9, 10, 11, 12, 13, 14);
static Arduino_CO5300 *gfx = new Arduino_CO5300(bus, 21, 0, false, 280, 456, 20, 0, 180, 24);

static const uint16_t W = 280, H = 456;
static lv_disp_draw_buf_t drawBuf;
static lv_color_t *buf1 = nullptr, *buf2 = nullptr;
static Preferences prefs;
static uint8_t brightness = 180;
static lv_obj_t *scrHome, *scrMenu, *scrPage, *scrCat, *scrSet, *scrMsg, *shade, *scrSplash;
static lv_obj_t *menuBtns[6], *homeBtns[6], *langLbl, *touchLbl;
static uint8_t lang=0; //0 EN 1 RU 2 AR 3 ES 4 FR 5 DE (no Hebrew, per Eli)
static lv_obj_t *statusLbl[8]; static int statusN=0;
static lv_obj_t *statusBatt[8], *statusClock[8], *statusRadio[8];
static lv_obj_t *radarLine=nullptr; static lv_point_t radarPts[2]={{140,138},{226,138}};
static lv_obj_t *blipObjs[12]={0}; static lv_obj_t *radarLbl=nullptr;
// Live AP cache fed by async Wi-Fi scans (home radar + tool pages share it)
struct ApInfo{char ssid[33]; char bssid[18]; int rssi; int ch; int enc;};
static ApInfo aps[24]; static int apCount=0; static uint32_t apUpdatedMs=0;
static bool scanRunning=false; static uint32_t scanStartedMs=0; static int scanSeq=0;
static int livePageId=-1; static int msgRxCount=0,msgTxCount=0;
static void updateBlips(); static void startAsyncScan(); static void pollScan();
static lv_obj_t *catTitle, *catBtns[10], *msgInbox, *shadeInfo;
static lv_obj_t *lblClock, *lblBatt, *barBatt, *lblStatus, *pageTitle, *pageBody;
static uint32_t bootMs = 0;

static void flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color) {
  uint32_t w = area->x2 - area->x1 + 1, h = area->y2 - area->y1 + 1;
  gfx->draw16bitRGBBitmap(area->x1, area->y1, (uint16_t*)color, w, h);
  lv_disp_flush_ready(drv);
}
static bool readTouch(uint16_t &x, uint16_t &y) {
  Wire.beginTransmission(0x38); Wire.write(0x02);
  if (Wire.endTransmission(true) != 0) return false;
  if (Wire.requestFrom((uint8_t)0x38, (uint8_t)5) != 5) return false;
  uint8_t n = Wire.read();
  uint8_t xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
  uint8_t pts=n&0x0F; if (pts==0||pts>2) return false; // 0 / 0x0F = no touch
  uint8_t ev=xh>>6; if (ev==1||ev==3) return false; // FT3168: 0=down 2=contact
  x = ((xh & 0x0F) << 8) | xl; y = ((yh & 0x0F) << 8) | yl;
  if (x >= W) x = W - 1; if (y >= H) y = H - 1;
  return true;
}
static void rounder(lv_disp_drv_t*, lv_area_t *a){
  a->x1 &= ~1; a->y1 &= ~1; a->x2 |= 1; a->y2 |= 1;
  if(a->x2>=W)a->x2=W-1; if(a->y2>=H)a->y2=H-1;
}
static void touchRead(lv_indev_drv_t *drv, lv_indev_data_t *data) {
  uint16_t x, y; static int startY=-1; static bool gestured=false;
  static lv_coord_t lastX=140,lastY=228; data->point.x=lastX; data->point.y=lastY;
  if (readTouch(x, y)) { static uint32_t lastLog=0; if(millis()-lastLog>300){lastLog=millis(); Serial.printf("TOUCH %u,%u\n",x,y);} if(touchLbl){char tb[32];snprintf(tb,sizeof(tb),"touch: %u,%u",x,y);lv_label_set_text(touchLbl,tb);} data->state = LV_INDEV_STATE_PR; data->point.x = x; data->point.y = y; lastX=x; lastY=y;
    if(startY<0){startY=y;gestured=false;}
    if(!gestured && shade){
      if(startY<44 && (int)y-startY>55){ lv_obj_clear_flag(shade,LV_OBJ_FLAG_HIDDEN); lv_obj_move_foreground(shade); gestured=true; }
      else if(!lv_obj_has_flag(shade,LV_OBJ_FLAG_HIDDEN) && startY>180 && startY-(int)y>55){ lv_obj_add_flag(shade,LV_OBJ_FLAG_HIDDEN); gestured=true; }
    }
  } else { data->state = LV_INDEV_STATE_REL; startY=-1; }
}
static float batteryVolts() {
  uint32_t mv = 0; for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(BAT_ADC);
  return (mv / 16.0f) * 3.0f / 1000.0f; // onboard x3 divider
}
static int batteryPct(float v) {
  if (v >= 4.35f) return 100;
  int p = (int)((v - 3.30f) * 100.0f / (4.20f - 3.30f));
  return constrain(p, 0, 100);
}
static lv_obj_t* label(lv_obj_t *p, const char *t, const lv_font_t *f, lv_color_t c, int x, int y) {
  lv_obj_t *l = lv_label_create(p); lv_label_set_text(l, t);
  lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, c, 0);
  lv_obj_set_pos(l, x, y); return l;
}
static lv_obj_t* button(lv_obj_t *p, const char *t, int x, int y, int w, int h, lv_event_cb_t cb, void *ud=nullptr) {
  lv_obj_t *b = lv_btn_create(p); lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 8, 0); // angular cyberpunk tiles, as agreed concept
  lv_obj_set_style_bg_color(b, lv_color_hex(0x07121e), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x12303a), LV_STATE_PRESSED);
  lv_obj_set_style_border_color(b, lv_color_hex(0x1de9b6), 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, t);
  lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0); lv_obj_center(l);
  return b;
}
static void showHome(lv_event_t*) { lv_scr_load_anim(scrHome, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 200, 0, false); }
static void showMenu(lv_event_t*) { lv_scr_load_anim(scrMenu, LV_SCR_LOAD_ANIM_MOVE_LEFT, 200, 0, false); }

static String imuText() {
  auto rd = [](uint8_t reg, uint8_t *buf, uint8_t n)->bool{
    Wire.beginTransmission(0x6B); Wire.write(reg);
    if (Wire.endTransmission(true) != 0) return false;
    if (Wire.requestFrom((uint8_t)0x6B, n) != n) return false;
    for (uint8_t i=0;i<n;i++) buf[i]=Wire.read(); return true;
  };
  uint8_t id=0; if (!rd(0x00,&id,1)) return "QMI8658: not responding";
  uint8_t b[12]; if (!rd(0x35,b,12)) return "QMI8658: read error";
  int16_t ax=(b[1]<<8)|b[0], ay=(b[3]<<8)|b[2], az=(b[5]<<8)|b[4];
  int16_t gx=(b[7]<<8)|b[6], gy=(b[9]<<8)|b[8], gz=(b[11]<<8)|b[10];
  float pitch=atan2f((float)ax,sqrtf((float)ay*ay+(float)az*az))*57.2958f;
  float roll=atan2f((float)ay,(float)az)*57.2958f;
  char s[320]; snprintf(s,sizeof(s),"QMI8658 ID 0x%02X\n\nPitch: %.1f deg\nRoll: %.1f deg\n\nAccel raw\nX %d\nY %d\nZ %d\n\nGyro raw\nX %d\nY %d\nZ %d",id,pitch,roll,ax,ay,az,gx,gy,gz);
  return s;
}
static String sdText() {
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, SPI, 10000000)) return "TF card: not inserted\nor not FAT formatted";
  char s[192]; snprintf(s,sizeof(s),"TF card OK\n\nSize: %llu MB\nUsed: %llu MB\nType: %d\n\nRoot files:",
    SD.totalBytes()/1048576ULL, SD.usedBytes()/1048576ULL, (int)SD.cardType());
  String b=s; File root=SD.open("/"); int shown=0,total=0;
  if(root){ File f=root.openNextFile();
    while(f){ total++; if(shown<8){ b+="\n"+String(f.name())+(f.isDirectory()?"/":" "+String((unsigned long)f.size())+"B"); shown++; }
      f=root.openNextFile(); } }
  b+="\nTotal entries: "+String(total);
  return b;
}

static bool hotspotOn=false;
// Termux bridge: board cannot run Termux itself (no Android/Linux), so the
// phone joins the board AP and Termux talks TCP to 192.168.4.1:8023.
// Commands are a fixed safe set (no shell, no arbitrary exec on the board).
static WiFiServer termuxServer(8023);
static WiFiClient termuxClient;
static bool termuxOn=false;
static int termuxRx=0, termuxTx=0;
static String termuxLastCmd="-", termuxLine="";
static void termuxStop(){
  if(termuxClient) termuxClient.stop();
  if(termuxOn) termuxServer.stop();
  termuxOn=false; termuxLine="";
}
static float distM(int rssi,int ch){
  float f = ch<=14 ? 2400+ch*5 : 5000+ch*5;
  return powf(10.0f,(27.55f-20*log10f(f)+abs(rssi))/20.0f);
}
static const char* encName(int e){
  switch(e){case WIFI_AUTH_OPEN:return "OPEN";case WIFI_AUTH_WEP:return "WEP";
  case WIFI_AUTH_WPA_PSK:return "WPA";case WIFI_AUTH_WPA2_PSK:return "WPA2";
  case WIFI_AUTH_WPA_WPA2_PSK:return "WPA/2";case WIFI_AUTH_WPA2_ENTERPRISE:return "WPA2-E";
  case WIFI_AUTH_WPA3_PSK:return "WPA3";case WIFI_AUTH_WPA2_WPA3_PSK:return "WPA2/3";
  default:return "ENC?";}
}
static void fillCache(int n){
  apCount=0;
  for(int i=0;i<n&&apCount<24;i++){
    ApInfo&a=aps[apCount++];
    strncpy(a.ssid,WiFi.SSID(i).c_str(),32); a.ssid[32]=0;
    strncpy(a.bssid,WiFi.BSSIDstr(i).c_str(),17); a.bssid[17]=0;
    a.rssi=WiFi.RSSI(i); a.ch=WiFi.channel(i); a.enc=(int)WiFi.encryptionType(i);
  }
  // sort strongest first
  for(int i=0;i<apCount;i++)for(int j=i+1;j<apCount;j++)
    if(aps[j].rssi>aps[i].rssi){ApInfo t=aps[i];aps[i]=aps[j];aps[j]=t;}
  apUpdatedMs=millis(); scanSeq++;
  Serial.printf("RADAR scan #%d aps=%d strongest=%s %ddBm\n",scanSeq,apCount,
    apCount?aps[0].ssid:"-",apCount?aps[0].rssi:0);
}
static bool ensureCache(){ // one blocking scan only if we have nothing yet
  if(apCount>0) return true;
  if(scanRunning) return false;
  WiFi.mode(WIFI_STA); WiFi.disconnect(); delay(60);
  int n=WiFi.scanNetworks(false,true);
  if(n>0) fillCache(n); WiFi.scanDelete();
  return apCount>0;
}
static String liveHdr(){
  char h[96]; uint32_t age=apUpdatedMs?(millis()-apUpdatedMs)/1000:0;
  snprintf(h,sizeof(h),"LIVE scan #%d - %d AP - %lus ago%s\n",scanSeq,apCount,
    (unsigned long)age,scanRunning?" - scanning...":"");
  return h;
}
static String wifiText(bool radar){
  ensureCache();
  String b = radar ? "ANTENNA RADAR\n" : "WI-FI ANALYZER\n";
  b+=liveHdr();
  if(radar) b+="Ring=distance (RSSI),\nangle=ID spread, no compass.\nTap radar on home = here.\n";
  int chCount[15]={0};
  for(int i=0;i<apCount;i++) if(aps[i].ch>=1&&aps[i].ch<=14)chCount[aps[i].ch]++;
  for(int i=0;i<apCount&&i<8;i++){
    char line[192];
    const char* nm=aps[i].ssid[0]?aps[i].ssid:"(hidden)";
    if(radar) snprintf(line,sizeof(line),"\n%s\n %ddBm ch%d %s ~%.1fm",nm,aps[i].rssi,aps[i].ch,encName(aps[i].enc),distM(aps[i].rssi,aps[i].ch));
    else snprintf(line,sizeof(line),"\n%s\n %ddBm ch%d %s ~%.1fm\n %s",nm,aps[i].rssi,aps[i].ch,encName(aps[i].enc),distM(aps[i].rssi,aps[i].ch),aps[i].bssid);
    b+=line;
  }
  if(!apCount) b+="\nNo networks yet - scanning...";
  if(!radar&&apCount){int best=1;for(int c=1;c<=13;c++)if(chCount[c]<chCount[best])best=c;
    b+="\n\nQuietest channel: "+String(best);}
  return b;
}
static bool bleReady=false;
static void initBle(){ if(!bleReady){ BLEDevice::init("ELI-OS"); bleReady=true; } }
static String bleText(){
  initBle();
  BLEScan* sc=BLEDevice::getScan(); sc->setActiveScan(true);
  BLEScanResults r=sc->start(4,false);
  String b="BLE SCANNER\nFound: "+String(r.getCount())+"\n";
  for(int i=0;i<r.getCount()&&i<7;i++){
    BLEAdvertisedDevice d=r.getDevice(i); char line[160];
    snprintf(line,sizeof(line),"\n%s\n %ddBm ~%.1fm%s%s",d.haveName()?d.getName().c_str():d.getAddress().toString().c_str(),d.getRSSI(),distM(d.getRSSI(),40),d.haveServiceUUID()?" svc":"",d.haveManufacturerData()?" mfr":"");
    b+=line;
  }
  sc->clearResults(); return b;
}
static volatile uint32_t monTotal=0,monBeacon=0,monProbe=0,monData=0; static volatile uint32_t monCh[14]={0};
static void IRAM_ATTR monCb(void* buf, wifi_promiscuous_pkt_type_t type){
  monTotal++;
  { wifi_promiscuous_pkt_t* p=(wifi_promiscuous_pkt_t*)buf;
    uint8_t c=p->rx_ctrl.channel; if(c>=1&&c<=13) monCh[c]++; }
  if(type==WIFI_PKT_MGMT){ wifi_promiscuous_pkt_t* pkt=(wifi_promiscuous_pkt_t*)buf;
    uint8_t sub=(pkt->payload[0]>>4)&0xF;
    if(sub==8)monBeacon++; else if(sub==4||sub==5)monProbe++; }
  else if(type==WIFI_PKT_DATA) monData++;
}
static String monitorText(){
  termuxStop();
  WiFi.mode(WIFI_STA); WiFi.disconnect(); hotspotOn=false;
  monTotal=monBeacon=monProbe=monData=0; for(int i=0;i<14;i++)monCh[i]=0;
  esp_wifi_set_promiscuous_rx_cb(monCb);
  esp_wifi_set_promiscuous(true);
  for(int ch=1;ch<=13;ch++){esp_wifi_set_channel(ch,WIFI_SECOND_CHAN_NONE); delay(300);}
  esp_wifi_set_promiscuous(false);
  int busy=1; for(int c=1;c<=13;c++) if(monCh[c]>monCh[busy])busy=c;
  String b; char h[320];
  snprintf(h,sizeof(h),"AIR MONITOR\n(listen only, ch1-13)\n\nFrames: %lu\nBeacons: %lu\nProbes: %lu\nData: %lu\nBusiest: ch%d (%lu frames)\n",
    (unsigned long)monTotal,(unsigned long)monBeacon,(unsigned long)monProbe,(unsigned long)monData,busy,(unsigned long)monCh[busy]);
  b=h;
  for(int c=1;c<=13;c++) if(monCh[c]) b+="\nch"+String(c)+": "+String((unsigned long)monCh[c]);
  b+="\n\nDefense: watch unknown\nbeacons / probe floods.";
  return b;
}

static String inbox="No messages yet.\nESP-NOW ch1 broadcast.\nWorks off-grid, no router.\nRange grows with antenna /\nrepeater node nearby.";
static bool espNowReady=false;
static void sendPreset(const char*t);
static void onRecv(const uint8_t* mac,const uint8_t* data,int len){ msgRxCount++;
  char buf[96]; int n=min(len,90); memcpy(buf,data,n); buf[n]=0;
  inbox=String("From ")+String(mac[3],HEX)+":"+String(mac[4],HEX)+":"+String(mac[5],HEX)+"\n"+buf+"\n\n"+inbox;
  if(msgInbox) lv_label_set_text(msgInbox,inbox.c_str());
}
static void initEspNow(){
  termuxStop();
  WiFi.mode(WIFI_STA); WiFi.disconnect(); hotspotOn=false; esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE);
  esp_now_deinit();
  if(esp_now_init()!=ESP_OK){espNowReady=false;return;}
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer={}; memset(peer.peer_addr,0xFF,6); peer.channel=1; peer.encrypt=false;
  if(!esp_now_is_peer_exist(peer.peer_addr)) esp_now_add_peer(&peer);
  espNowReady=true;
}
static void sendMsg(lv_event_t*e){ sendPreset((const char*)lv_event_get_user_data(e)); }

static String wifiScanMode(int mode){
  ensureCache(); String b=liveHdr();
  int ch[15]={0}; int chBest[15]; for(int i=0;i<15;i++)chBest[i]=-999;
  int open=0,hidden=0;
  for(int i=0;i<apCount;i++){int c=aps[i].ch;
    if(c>=1&&c<=14){ch[c]++; if(aps[i].rssi>chBest[c])chBest[c]=aps[i].rssi;}
    if(aps[i].enc==WIFI_AUTH_OPEN)open++;
    if(!aps[i].ssid[0])hidden++;}
  if(mode==0){b="CHANNEL MAP\n"+b;
    for(int c=1;c<=13;c++){ b+="\nch"+String(c)+": "+String(ch[c])+" AP";
      for(int k=0;k<ch[c]&&k<8;k++)b+="#";
      if(ch[c]) b+=" best "+String(chBest[c]); }
    int q=1; for(int c=1;c<=13;c++) if(ch[c]<ch[q])q=c;
    b+="\n\nQuietest: ch"+String(q)+"\nUse it for hotspot.";}
  else if(mode==1){b="SIGNAL METER\n"+b+"Top signals (live):\n";
    for(int i=0;i<apCount&&i<6;i++){int bars=constrain((aps[i].rssi+95)/6,0,10);
      b+="\n"+String(aps[i].ssid[0]?aps[i].ssid:"(hidden)")+"\n"+String(aps[i].rssi)+"dBm ";
      for(int k=0;k<bars;k++)b+="#";
      char d[32];snprintf(d,sizeof(d)," ~%.1fm",distM(aps[i].rssi,aps[i].ch));b+=d;}
    if(!apCount)b+="\nNo networks yet";}
  else if(mode==2){b="HIDDEN NETWORKS\n"+b+"Hidden SSID: "+String(hidden)+" / "+String(apCount)+"\n";
    for(int i=0;i<apCount;i++) if(!aps[i].ssid[0]){
      char l[96];snprintf(l,sizeof(l),"\n%s\n %ddBm ch%d %s",aps[i].bssid,aps[i].rssi,aps[i].ch,encName(aps[i].enc));b+=l;}}
  else if(mode==3){b="OPEN-NET AUDIT\n"+b+"Open: "+String(open)+" Protected: "+String(apCount-open)+"\n";
    for(int i=0;i<apCount;i++) if(aps[i].enc==WIFI_AUTH_OPEN){
      char l[128];snprintf(l,sizeof(l),"\nOPEN %s\n %ddBm ch%d ~%.1fm",aps[i].ssid[0]?aps[i].ssid:"(hidden)",aps[i].rssi,aps[i].ch,distM(aps[i].rssi,aps[i].ch));b+=l;}
    b+="\n\nDefense: never join\nunknown open APs.";}
  else {b="ROGUE AP WATCH\n"+b+"Same name, many BSSIDs\ncan mean a rogue AP.\n";
    int dup=0;
    for(int i=0;i<apCount;i++){bool first=true;
      for(int j=0;j<i;j++) if(aps[i].ssid[0]&&!strcmp(aps[i].ssid,aps[j].ssid))first=false;
      if(!first||!aps[i].ssid[0])continue;
      int cnt=0; for(int j=0;j<apCount;j++) if(!strcmp(aps[i].ssid,aps[j].ssid))cnt++;
      if(cnt>1){dup++; b+="\n"+String(aps[i].ssid)+": "+String(cnt)+" BSSIDs";
        for(int j=0;j<apCount;j++) if(!strcmp(aps[i].ssid,aps[j].ssid))
          b+="\n "+String(aps[j].bssid)+" "+String(aps[j].rssi)+"dBm ch"+String(aps[j].ch);}}
    b+="\n\nDuplicate names: "+String(dup);
    if(!dup)b+="\nNo duplicates seen now.";}
  return b;
}
static String blePrivacyText(){
  initBle(); BLEScan* sc=BLEDevice::getScan(); sc->setActiveScan(true);
  BLEScanResults r=sc->start(4,false); int named=0,strong=0;
  for(int i=0;i<r.getCount();i++){BLEAdvertisedDevice d=r.getDevice(i);
    if(d.haveName())named++; if(d.getRSSI()>-60)strong++;}
  char b[256];snprintf(b,sizeof(b),"BLE PRIVACY\n\nDevices: %d\nNamed: %d\nUnnamed: %d\nVery close (<-60dBm): %d",r.getCount(),named,r.getCount()-named,strong);
  sc->clearResults(); return b;
}
static void sendPreset(const char*t){
  initEspNow();
  uint8_t bc[6]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}; char msg[96];
  snprintf(msg,sizeof(msg),"ELI-OS: %s",t);
  esp_err_t r=esp_now_send(bc,(uint8_t*)msg,strlen(msg)); if(r==ESP_OK)msgTxCount++;
  inbox=String(r==ESP_OK?"Sent: ":"Send failed: ")+t+"\n\n"+inbox;
  if(msgInbox) lv_label_set_text(msgInbox,inbox.c_str());
}

// ---------- Termux bridge (TCP command server for Termux on the phone) ----------
static bool termuxWantStop=false, termuxWantReboot=false;
static String termuxHelp(){
  return "ELI OS v2.6 - Termux bridge\n"
         "Fixed safe commands (no shell on board):\n"
         " help            this list\n"
         " status          battery/uptime/heap/temp\n"
         " batt            battery detail\n"
         " wifi            last live AP scan (cache)\n"
         " sensors         IMU pitch/roll/raw\n"
         " storage         TF card + root files\n"
         " clients         who is on the AP\n"
         " brightness N    set display 10-255\n"
         " msg TEXT        post to board inbox\n"
         " echo TEXT       echo back\n"
         " ping            pong\n"
         " version         about\n"
         " stop            stop bridge + hotspot\n"
         " reboot          restart board";
}
static String termuxExec(String line){
  line.trim(); if(!line.length()) return "";
  int sp=line.indexOf(' ');
  String cmd=sp<0?line:line.substring(0,sp); cmd.toLowerCase();
  String arg=sp<0?"":line.substring(sp+1); arg.trim();
  float v=batteryVolts(); int pct=batteryPct(v);
  char t[512];
  if(cmd=="help"||cmd=="?") return termuxHelp();
  if(cmd=="ping") return "pong";
  if(cmd=="echo") return arg;
  if(cmd=="status"){ snprintf(t,sizeof(t),
    "ELI OS v2.6 DARK SIGNAL\nBattery: %d%% %.2fV (%s)\nUptime: %lu s\nHeap free: %u KB  PSRAM free: %u KB\nChip temp: %.1f C\nAP clients: %d  Bridge RX %d TX %d\nLast AP scan: %d APs",
    pct,v,v>=4.35f?"USB/charging":"battery",(millis()-bootMs)/1000,
    ESP.getFreeHeap()/1024,ESP.getFreePsram()/1024,temperatureRead(),
    WiFi.softAPgetStationNum(),termuxRx,termuxTx,apCount); return t; }
  if(cmd=="batt"||cmd=="battery"){ snprintf(t,sizeof(t),
    "Battery %d%%  %.2fV\n%s\nADC GPIO%d x3 divider",pct,v,
    v>=4.35f?"USB power / charging":"On battery",BAT_ADC); return t; }
  if(cmd=="wifi"||cmd=="scan"){
    if(!apCount) return "No scan cached yet.\nOpen home/SCAN on the board\nbefore starting the bridge.";
    String b="Last live scan: "+String(apCount)+" APs";
    for(int i=0;i<apCount&&i<12;i++){ char l[160];
      snprintf(l,sizeof(l),"\n%s  %ddBm ch%d %s ~%.1fm",
        aps[i].ssid[0]?aps[i].ssid:"(hidden)",aps[i].rssi,aps[i].ch,
        encName(aps[i].enc),distM(aps[i].rssi,aps[i].ch)); b+=l; }
    return b; }
  if(cmd=="sensors"||cmd=="imu") return imuText();
  if(cmd=="storage"||cmd=="sd") return sdText();
  if(cmd=="clients"){ String b="AP clients: "+String(WiFi.softAPgetStationNum());
    wifi_sta_list_t sl; if(esp_wifi_ap_get_sta_list(&sl)==ESP_OK)
      for(int i=0;i<sl.num;i++){ char m[64];
        snprintf(m,sizeof(m),"\n%02X:%02X:%02X:%02X:%02X:%02X RSSI %d",
          sl.sta[i].mac[0],sl.sta[i].mac[1],sl.sta[i].mac[2],
          sl.sta[i].mac[3],sl.sta[i].mac[4],sl.sta[i].mac[5],sl.sta[i].rssi); b+=m; }
    return b; }
  if(cmd=="brightness"){ int n=arg.toInt();
    if(n<10||n>255) return "Usage: brightness 10-255";
    brightness=(uint8_t)n; gfx->setBrightness(brightness);
    prefs.putUChar("bright",brightness);
    return "Brightness set to "+String(n); }
  if(cmd=="msg"){ if(!arg.length()) return "Usage: msg TEXT";
    msgRxCount++;
    inbox=String("Termux: ")+arg+"\n\n"+inbox;
    if(msgInbox) lv_label_set_text(msgInbox,inbox.c_str());
    return "Posted to board inbox."; }
  if(cmd=="version"||cmd=="about")
    return "ELI DARK SIGNAL Technology\nCreated by Eli\nELI OS v2.6\nWaveshare ESP32-S3-Touch-AMOLED-1.64\nMore projects soon - hope you enjoy!";
  if(cmd=="stop"||cmd=="off"){ termuxWantStop=true;
    return "Stopping bridge + hotspot. Bye."; }
  if(cmd=="reboot"){ termuxWantReboot=true; return "Rebooting..."; }
  return "Unknown command: "+cmd+"\nType: help";
}
static bool startTermux(){
  if(termuxOn) return true;
  if(!hotspotOn){ WiFi.mode(WIFI_AP);
    hotspotOn=WiFi.softAP("ELI-DARK-SIGNAL","elios1234"); }
  if(!hotspotOn) return false;
  termuxServer.begin(); termuxServer.setNoDelay(true);
  termuxOn=true; termuxWantStop=false; termuxWantReboot=false;
  Serial.printf("TERMUX bridge on %s:8023\n",WiFi.softAPIP().toString().c_str());
  return true;
}
static String termuxPageText(){
  char t[768];
  snprintf(t,sizeof(t),
    "TERMUX BRIDGE %s\n\n"
    "1. Phone Wi-Fi join:\n   ELI-DARK-SIGNAL\n   Pass: elios1234\n"
    "2. In Termux:\n   pkg install netcat-openbsd\n"
    "3. Connect:\n   nc 192.168.4.1 8023\n"
    "4. Type: help\n\n"
    "AP IP: %s  Port: 8023\nClients: %d\n"
    "Client: %s\nRX %d  TX %d\nLast cmd: %s\n\n"
    "Trusted devices only.\nSend 'stop' to close.\n"
    "Radar pauses while AP is on.",
    termuxOn?"ON":"FAILED",WiFi.softAPIP().toString().c_str(),
    WiFi.softAPgetStationNum(),
    (termuxClient&&termuxClient.connected())?
      termuxClient.remoteIP().toString().c_str():"none",
    termuxRx,termuxTx,termuxLastCmd.c_str());
  return t;
}

static String termuxStatusText(){
  char t[640];
  snprintf(t,sizeof(t),
    "BRIDGE STATUS: %s\n\n"
    "AP: %s\nSSID: ELI-DARK-SIGNAL\nAP IP: %s  Port: 8023\n"
    "Clients: %d\nClient: %s\nRX %d  TX %d\nLast cmd: %s\n\n%s",
    termuxOn?"ON":"OFF", hotspotOn?"ON":"OFF",
    WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum(),
    (termuxClient&&termuxClient.connected())?
      termuxClient.remoteIP().toString().c_str():"none",
    termuxRx,termuxTx,termuxLastCmd.c_str(),
    termuxOn?"In Termux: nc 192.168.4.1 8023\nthen type: help"
            :"Tap Start Bridge in the\nEXTRAS category to open it.");
  return t;
}
static String termuxGuideText(){
  return "CONNECT GUIDE\n\n"
    "Board cannot run Termux\nitself (no Android/Linux).\n"
    "Termux on the phone talks\nto the board bridge.\n\n"
    "1. EXTRAS > Start Bridge\n"
    "2. Phone Wi-Fi join:\n   ELI-DARK-SIGNAL\n   Pass: elios1234\n"
    "3. In Termux (once):\n   pkg install netcat-openbsd\n"
    "4. Connect:\n   nc 192.168.4.1 8023\n"
    "5. Type: help\n\n"
    "Cable: USB-C serial 115200\nshows TERMUX client/cmd.\n"
    "Radar pauses while AP on.\nSend 'stop' to close.";
}
static String termuxScriptText(){
  return "SCRIPT eli.sh\n\n"
    "Helper script is in the\nproject: termux/eli.sh\n"
    "Copy it to the phone,\njoin ELI-DARK-SIGNAL, then:\n\n"
    "sh eli.sh\n  interactive session\n"
    "sh eli.sh status\n"
    "sh eli.sh wifi\n"
    "sh eli.sh sensors\n"
    "sh eli.sh msg \"hello\"\n"
    "sh eli.sh brightness 200\n\n"
    "No script? Plain nc works:\nnc 192.168.4.1 8023";
}
static String termuxSecurityText(){
  return "SECURITY\n\n"
    "Fixed safe commands only.\nNo shell, no free exec\non the board.\n\n"
    "AP pass: elios1234\nAnyone on the AP who\nknows it can send the\nfixed commands.\n"
    "Trusted devices only.\nOne client at a time.\n\n"
    "Close it: send 'stop'\nfrom Termux, or EXTRAS >\nStop Bridge on the board.\n"
    "Bridge does not start\nby itself at boot.";
}
static String netHunterText(){
  char t[900];
  snprintf(t,sizeof(t),
    "NETHUNTER SUPPORT %s\n\n"
    "Board cannot run NetHunter\nitself (no Android/Linux).\n"
    "It bridges to NetHunter\non the phone instead.\n\n"
    "1. Phone Wi-Fi join:\n   ELI-DARK-SIGNAL\n   Pass: elios1234\n"
    "2. Open NetHunter Terminal\n   (Kali shell) and run:\n"
    "   nc 192.168.4.1 8023\n"
    "   (no nc? apt install netcat)\n"
    "3. Type: help\n\n"
    "Same fixed safe commands\nas Termux: status wifi\nsensors storage clients\nbrightness msg stop.\n\n"
    "AP IP: %s  Port: 8023\nClients: %d  RX %d TX %d\n"
    "Trusted devices only.\nSend 'stop' to close.",
    termuxOn?"ON":"FAILED",WiFi.softAPIP().toString().c_str(),
    WiFi.softAPgetStationNum(),termuxRx,termuxTx);
  return t;
}
static String strykerText(){
  char t[900];
  snprintf(t,sizeof(t),
    "STRYKEROSS SUPPORT %s\n\n"
    "Board cannot run StrykerOSS\nitself (no Android/Linux).\n"
    "It bridges to StrykerOSS /\nStryker Terminal on phone.\n\n"
    "1. Phone Wi-Fi join:\n   ELI-DARK-SIGNAL\n   Pass: elios1234\n"
    "2. Open Stryker Terminal\n   and run:\n"
    "   nc 192.168.4.1 8023\n"
    "   (or Termux: pkg install\n    netcat-openbsd)\n"
    "3. Type: help\n\n"
    "Same fixed safe commands\nas Termux: status wifi\nsensors storage clients\nbrightness msg stop.\n\n"
    "AP IP: %s  Port: 8023\nClients: %d  RX %d TX %d\n"
    "Trusted devices only.\nSend 'stop' to close.",
    termuxOn?"ON":"FAILED",WiFi.softAPIP().toString().c_str(),
    WiFi.softAPgetStationNum(),termuxRx,termuxTx);
  return t;
}
static void pollTermux(){
  if(!termuxOn) return;
  WiFiClient c=termuxServer.available();
  if(c){ if(termuxClient) termuxClient.stop();
    termuxClient=c; termuxLine="";
    termuxClient.print(termuxHelp()+"\neli> "); termuxTx++;
    Serial.printf("TERMUX client %s\n",c.remoteIP().toString().c_str()); }
  if(termuxClient&&!termuxClient.connected()){ termuxClient.stop();
    Serial.println("TERMUX client left"); return; }
  while(termuxClient&&termuxClient.available()){
    char ch=(char)termuxClient.read();
    if(ch=='\r') continue;
    if(ch=='\n'){ String line=termuxLine; termuxLine=""; line.trim();
      if(!line.length()){ termuxClient.print("eli> "); continue; }
      termuxRx++; termuxLastCmd=line;
      Serial.printf("TERMUX cmd: %s\n",line.c_str());
      String resp=termuxExec(line);
      termuxClient.print(resp+"\n"); termuxTx++;
      if(termuxWantReboot){ termuxClient.flush(); delay(300); ESP.restart(); }
      if(termuxWantStop){ termuxWantStop=false; termuxClient.flush();
        termuxStop(); WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA); hotspotOn=false;
        Serial.println("TERMUX bridge stopped"); return; }
      termuxClient.print("eli> ");
    } else if(termuxLine.length()<160) termuxLine+=ch;
  }
}
static void showSettings(lv_event_t*){ if(shade)lv_obj_add_flag(shade,LV_OBJ_FLAG_HIDDEN); lv_scr_load_anim(scrSet,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); }
static void hideShade(lv_event_t*){ if(shade)lv_obj_add_flag(shade,LV_OBJ_FLAG_HIDDEN); }
static void shadeMenu(lv_event_t*){ hideShade(nullptr); showMenu(nullptr); }
static void shadeMsg(lv_event_t*){ hideShade(nullptr); initEspNow(); lv_scr_load_anim(scrMsg,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); }
static const char* itemNamesFwd(int id);
static void cycleLang(lv_event_t*);
static void openPageId(int id) {
  Serial.printf("TOOL open id=%d\n",id);
  livePageId=(id==2||id==4||id==12||id==13||id==14||id==16||id==17||id==40||id==42||id==47||id==48)?id:-1;
  bool slow=(id==3||id==5||id==15||id==18||id==19);
  if(slow){ // show progress first: scans block for seconds, screen must not look dead
    lv_label_set_text(pageTitle,itemNamesFwd(id));
    lv_label_set_text(pageBody,"Working...\n\nScanning the air.\nWait a few seconds.");
    lv_scr_load(scrPage); lv_refr_now(nullptr); delay(60);
  }
  String title, body;
  float v = batteryVolts(); int pct = batteryPct(v);
  switch(id) {
    case 0: title="Battery"; { char s[192]; snprintf(s,sizeof(s),"%s\n\nVoltage: %.2f V\nLevel: %d%%\nADC GPIO%d x3\nCharge header: MX1.25\n3.7V Li-ion", v>=4.35f?"USB power / charging":"On battery",v,pct,BAT_ADC); body=s; } break;
    case 1: title="Sensors"; body=imuText(); break;
    case 2: title="Wi-Fi"; body=wifiText(false); break;
    case 3: title="BLE"; body=bleText(); break;
    case 4: title="Antenna"; body=wifiText(true); break;
    case 5: title="Monitor"; body=monitorText(); break;
    case 6: title="Hotspot"; {
      if(!hotspotOn){ WiFi.mode(WIFI_AP); hotspotOn=WiFi.softAP("ELI-DARK-SIGNAL","elios1234");
        body=hotspotOn?"Hotspot ON\n\nSSID: ELI-DARK-SIGNAL\nPass: elios1234\nIP: "+WiFi.softAPIP().toString():"Hotspot failed"; }
      else { termuxStop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); hotspotOn=false; body="Hotspot OFF"; }
    } break;
    case 7: title="Storage"; body=sdText(); break;
    case 8: title="System"; { char s[320]; snprintf(s,sizeof(s),"ESP32-S3R8\n240 MHz dual core\nFlash: 16 MB\nPSRAM: %u KB free\nHeap: %u KB free\nDisplay: 280x456 AMOLED\nCO5300 QSPI\nTouch: FT3168 I2C\nUptime: %lu s",ESP.getFreePsram()/1024,ESP.getFreeHeap()/1024,(millis()-bootMs)/1000); body=s; } break;
    case 10: initEspNow(); if(msgInbox)lv_label_set_text(msgInbox,inbox.c_str());
      lv_scr_load_anim(scrMsg,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); return;
    case 11: showSettings(nullptr); return;

    case 12: title="Channels"; body=wifiScanMode(0); break;
    case 13: title="Signal"; body=wifiScanMode(1); break;
    case 14: title="Hidden"; body=wifiScanMode(2); break;
    case 15: title="Tilt"; body=imuText()+"\n\nTilt the board and\nre-open to see change."; break;
    case 16: title="Open Audit"; body=wifiScanMode(3); break;
    case 17: title="Rogue Watch"; body=wifiScanMode(4); break;
    case 18: title="Probe Watch"; body=monitorText(); break;
    case 19: title="BLE Privacy"; body=blePrivacyText(); break;
    case 20: title="Batt Guard"; {char t[192];snprintf(t,sizeof(t),"Level: %d%%\nVoltage: %.2fV\n\n%s",pct,v,pct<20?"LOW - charge soon!":pct<50?"OK - plan charging":"Healthy");body=t;} break;
    case 21: title="Integrity"; {char t[384];snprintf(t,sizeof(t),"ELI OS v2.6\nFlash: %u MB\nSketch: %u KB\nFree OTA space: %u KB\nPSRAM free: %u KB\nHeap free: %u KB\nChip rev: %d\nCPU: %u MHz\nTemp: %.1f C\nReset reason: %d\nUptime: %lu s",ESP.getFlashChipSize()/1048576,ESP.getSketchSize()/1024,ESP.getFreeSketchSpace()/1024,ESP.getFreePsram()/1024,ESP.getFreeHeap()/1024,ESP.getChipRevision(),ESP.getCpuFreqMHz(),temperatureRead(),(int)esp_reset_reason(),(millis()-bootMs)/1000);body=t;} break;
    case 22: title="AP Clients"; if(hotspotOn){ body="SSID: ELI-DARK-SIGNAL\nClients: "+String(WiFi.softAPgetStationNum());
      wifi_sta_list_t sl; if(esp_wifi_ap_get_sta_list(&sl)==ESP_OK)
        for(int i=0;i<sl.num;i++){char m[64];snprintf(m,sizeof(m),"\n%02X:%02X:%02X:%02X:%02X:%02X RSSI %d",sl.sta[i].mac[0],sl.sta[i].mac[1],sl.sta[i].mac[2],sl.sta[i].mac[3],sl.sta[i].mac[4],sl.sta[i].mac[5],sl.sta[i].rssi);body+=m;}
      if(!WiFi.softAPgetStationNum())body+="\n\nNo one connected yet.";
    } else body="Hotspot is OFF.\nTurn it on in CONNECT."; break;
    case 23: title="Net Info"; { uint8_t prim=0; wifi_second_chan_t sec; esp_wifi_get_channel(&prim,&sec);
      int8_t txp=0; esp_wifi_get_max_tx_power(&txp);
      char t[320]; snprintf(t,sizeof(t),"STA MAC:\n%s\nAP MAC:\n%s\nAP IP: %s\nHotspot: %s\nRadio channel: %d\nTX power: %.1f dBm\nAPs in live cache: %d",WiFi.macAddress().c_str(),WiFi.softAPmacAddress().c_str(),WiFi.softAPIP().toString().c_str(),hotspotOn?"ON":"OFF",prim,txp*0.25f,apCount); body=t; } break;
    case 24: sendPreset("PING"); lv_scr_load_anim(scrMsg,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); return;
    case 25: title="Link Test"; ensureCache(); { int chC[14]={0};
      for(int i=0;i<apCount;i++) if(aps[i].ch>=1&&aps[i].ch<=13)chC[aps[i].ch]++;
      int q=1; for(int c=1;c<=13;c++) if(chC[c]<chC[q])q=c;
      char t[384];
      if(apCount) snprintf(t,sizeof(t),"LINK TEST (live)\n%sStrongest: %s\n%d dBm ch%d ~%.1fm\nAPs around: %d\nQuietest channel: %d\n\nOff-grid: ESP-NOW ch1\nTX %d RX %d msgs\nAntenna/repeater nearby\nextends range. Raise the\nboard, keep line-of-sight.",liveHdr().c_str(),aps[0].ssid[0]?aps[0].ssid:"(hidden)",aps[0].rssi,aps[0].ch,distM(aps[0].rssi,aps[0].ch),apCount,q,msgTxCount,msgRxCount);
      else snprintf(t,sizeof(t),"LINK TEST\nNo APs in cache yet.\nScanning... reopen soon.\n\nOff-grid ESP-NOW ch1\nTX %d RX %d",msgTxCount,msgRxCount);
      body=t; } break;
    case 26: title="Power / USB"; {char t[320];snprintf(t,sizeof(t),"USB-C native ESP32-S3\nVID:PID 303A:1001\nSerial 115200\n\nPower: %s\nBattery: %d%% %.2fV\nChip temp: %.1f C\nUptime: %lu s\nHeap free: %u KB",v>=4.35f?"USB / charging":"battery",pct,v,temperatureRead(),(millis()-bootMs)/1000,ESP.getFreeHeap()/1024);body=t;} break;
    case 27: case 28: case 29: case 30: case 31: case 32: case 33: {
      const char* presets[]={"HELLO","OK","SOS","MEET","HELP","YES","NO"};
      sendPreset(presets[id-27]);
      lv_scr_load_anim(scrMsg,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); return; }
    case 34: inbox="Inbox cleared.\nESP-NOW ch1 broadcast."; if(msgInbox)lv_label_set_text(msgInbox,inbox.c_str());
      lv_scr_load_anim(scrMsg,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false); return;
    case 35: title="Msg Channel"; { esp_now_peer_num_t pn={0,0}; esp_now_get_peer_num(&pn);
      char t[384]; snprintf(t,sizeof(t),"ESP-NOW channel 1\nBroadcast, no router\nOff-grid messaging\n\nReady: %s\nPeers: %d total, %d enc\nSent: %d  Received: %d\nMy MAC:\n%s\n\nRange grows with\nantenna / repeater node.",espNowReady?"yes":"not yet (open Inbox)",pn.total_num,pn.encrypt_num,msgTxCount,msgRxCount,WiFi.macAddress().c_str()); body=t; } break;
    case 36: title="Touch Test"; if(touchLbl)lv_obj_clear_flag(touchLbl,LV_OBJ_FLAG_HIDDEN);
      body="Touch anywhere:\nbottom line shows\ntouch: x,y live.\nFT3168 I2C 0x38\nSDA47 SCL48 100kHz\nBOOT button = nav fallback"; break;
    case 37: showSettings(nullptr); return;
    case 38: cycleLang(nullptr); showSettings(nullptr); return;
    case 39: title="Reboot"; body="Rebooting in 1s...";
      lv_label_set_text(pageTitle,title.c_str()); lv_label_set_text(pageBody,body.c_str());
      lv_scr_load(scrPage); lv_timer_handler(); delay(1000); ESP.restart(); return;
    case 40: title="Start Bridge"; startTermux(); body=termuxPageText(); break;
    case 41: title="Stop Bridge"; { bool was=termuxOn||hotspotOn;
      termuxStop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); hotspotOn=false;
      body=was?"Bridge + hotspot OFF.\n\nRadio is free again:\nradar / ESP-NOW resume.\nStart again in TERMUX >\nStart Bridge."
              :"Bridge was already OFF.\n\nStart it in TERMUX >\nStart Bridge."; } break;
    case 42: title="Bridge Status"; body=termuxStatusText(); break;
    case 43: title="Connect Guide"; body=termuxGuideText(); break;
    case 44: title="Commands"; body=termuxHelp(); break;
    case 45: title="Script eli.sh"; body=termuxScriptText(); break;
    case 46: title="Security"; body=termuxSecurityText(); break;
    case 47: title="NetHunter"; startTermux(); body=netHunterText(); break;
    case 48: title="StrykerOSS"; startTermux(); body=strykerText(); break;
    default: title="About"; body="ELI DARK SIGNAL\nTechnology\n\nCreated by Eli\nELI OS v2.6\n\nCategories:\nSCAN DEFEND CONNECT\nMESSAGES EXTRAS SYSTEM\nWi-Fi/BLE, radar, monitor,\nhotspot, EXTRAS: Termux,\nNetHunter, StrykerOSS,\noff-grid msgs,\nbattery, sensors, TF,\n6 languages, settings.\n\nMore projects soon -\nhope you enjoy!"; break;
  }
  lv_label_set_text(pageTitle, title.c_str());
  lv_label_set_text(pageBody, body.c_str());
  if(lv_scr_act()!=scrPage) lv_scr_load_anim(scrPage, LV_SCR_LOAD_ANIM_MOVE_LEFT, 200, 0, false);
  else lv_refr_now(nullptr);
}
static void openPage(lv_event_t *e) { openPageId((int)(intptr_t)lv_event_get_user_data(e)); }
static void brightCb(lv_event_t *e) {
  brightness = lv_slider_get_value(lv_event_get_target(e));
  gfx->setBrightness(brightness);
  prefs.putUChar("bright", brightness);
}
static lv_obj_t* newScreen() {
  lv_obj_t *s = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(s, lv_color_hex(0x02080c), 0);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}
static void addStatusBar(lv_obj_t*scr){
  lv_obj_t*bar=lv_obj_create(scr); lv_obj_set_pos(bar,0,0); lv_obj_set_size(bar,280,34);
  lv_obj_set_style_bg_color(bar,lv_color_hex(0x0a1c26),0); lv_obj_set_style_border_width(bar,0,0);
  lv_obj_set_style_radius(bar,0,0); lv_obj_clear_flag(bar,LV_OBJ_FLAG_SCROLLABLE);
  // Agreed concept status bar: battery left, clock center, Wi-Fi/BT right, gear far right.
  // Swipe down from here opens the notifications shade.
  lv_obj_t*bl=label(bar,LV_SYMBOL_BATTERY_FULL " --%",&lv_font_montserrat_14,lv_color_hex(0x00e5ff),8,8);
  lv_obj_t*cl=label(bar,"00:00",&lv_font_montserrat_16,lv_color_white(),122,7);
  lv_obj_t*rl=label(bar,LV_SYMBOL_WIFI " " LV_SYMBOL_BLUETOOTH,&lv_font_montserrat_14,lv_color_hex(0x00e5ff),192,8);
  if(statusN<8){statusLbl[statusN]=bl;statusBatt[statusN]=bl;statusClock[statusN]=cl;statusRadio[statusN]=rl;statusN++;}
  lv_obj_t*line=lv_obj_create(bar); lv_obj_set_pos(line,0,33); lv_obj_set_size(line,280,1);
  lv_obj_set_style_bg_color(line,lv_color_hex(0xff2ea6),0); lv_obj_set_style_border_width(line,0,0); lv_obj_set_style_radius(line,0,0);
  label(bar,LV_SYMBOL_SETTINGS,&lv_font_montserrat_16,lv_color_hex(0x1de9b6),248,7);
  lv_obj_t*gear=lv_btn_create(bar); lv_obj_set_pos(gear,228,0); lv_obj_set_size(gear,52,34);
  lv_obj_set_style_bg_opa(gear,LV_OPA_TRANSP,0); lv_obj_set_style_border_width(gear,0,0);
  lv_obj_set_style_shadow_width(gear,0,0); lv_obj_add_event_cb(gear,showSettings,LV_EVENT_CLICKED,nullptr);
}
static const char* langNames[6]={"English","Russian (Russkiy)","Arabic (Arabi)","Spanish (Espanol)","French (Francais)","German (Deutsch)"};
// Transliterated labels: built-in Montserrat has no AR/RU glyphs yet.
static const char* catNamesL[6][6]={
 {"SCAN","DEFEND","CONNECT","MESSAGES","EXTRAS","SYSTEM"},
 {"SKAN","ZASHITA","SVYAZ","SOOBSHENIYA","RAZNOE","SISTEMA"},
 {"MASH","HIMAYA","ITISAL","RASAIL","MUTANAWI","NIZAM"},
 {"ESCANEAR","DEFENDER","CONECTAR","MENSAJES","VARIOS","SISTEMA"},
 {"SCAN","DEFENSE","LIER","MESSAGES","DIVERS","SYSTEME"},
 {"SCAN","SCHUTZ","LINK","NACHRICHT","EXTRAS","SYSTEM"}};
static const char* catIcons[6]={LV_SYMBOL_EYE_OPEN,LV_SYMBOL_WARNING,LV_SYMBOL_WIFI,LV_SYMBOL_ENVELOPE,LV_SYMBOL_PLUS,LV_SYMBOL_SETTINGS};
static const uint32_t catColors[6]={0x00e5ff,0xff2ea6,0x00ff9d,0xffc857,0x7cff00,0xb388ff};
// Visual tile slots: SCAN DEFEND / CONNECT MESSAGES / EXTRAS SYSTEM
// 6 categories total. EXTRAS (misc/shonot) holds Termux bridge +
// NetHunter + StrykerOSS phone-terminal support.
static const int tilePos[6][2]={{0,0},{1,0},{0,1},{1,1},{0,2},{1,2}};
static const int catItems[6][10]={{2,3,4,5,12,13,14,1,15,16},{5,18,17,16,19,20,21,6,12,0},{6,22,2,3,23,24,25,26,4,10},{10,27,28,29,30,31,32,33,34,35},{40,47,48,43,44,45,42,46,41,22},{0,1,7,8,11,37,38,36,39,9}};
static void styleTile(lv_obj_t*b,int cat){
  lv_obj_set_style_bg_color(b,lv_color_hex(0x0a1622),0);
  lv_obj_set_style_border_color(b,lv_color_hex(catColors[cat]),0);
  lv_obj_set_style_border_width(b,2,0);
  lv_obj_set_style_radius(b,8,0);
  lv_obj_set_style_shadow_color(b,lv_color_hex(catColors[cat]),0);
  lv_obj_set_style_shadow_width(b,8,0); lv_obj_set_style_shadow_opa(b,LV_OPA_40,0);
  lv_obj_t*l=lv_obj_get_child(b,0);
  lv_obj_set_style_text_color(l,lv_color_hex(catColors[cat]),0);
  lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);
}
static void applyLang(){
  for(int i=0;i<6;i++){
    char t[80]; snprintf(t,sizeof(t),"%s %s",catIcons[i],catNamesL[lang][i]);
    if(menuBtns[i]) lv_label_set_text(lv_obj_get_child(menuBtns[i],0),t);
    char h[80]; snprintf(h,sizeof(h),"%s\n%s",catIcons[i],catNamesL[lang][i]);
    if(homeBtns[i]) lv_label_set_text(lv_obj_get_child(homeBtns[i],0),h);
  }
  if(langLbl){ char t[64]; snprintf(t,sizeof(t),"Language: %s\n(tap to change)",langNames[lang]); lv_label_set_text(langLbl,t); }
}
static void cycleLang(lv_event_t*){ lang=(lang+1)%6; prefs.putUChar("lang",lang); applyLang(); }
static int catBtnIds[10]={0};
static const char* itemNames[49]={"Battery","Sensors","Wi-Fi Analyzer","BLE Scanner","Antenna Radar","Air Monitor","Hotspot","Storage TF","System","About","Inbox","Settings","Channel Map","Signal Meter","Hidden Nets","Tilt / IMU","Open-Net Audit","Rogue AP Watch","Probe Watch","BLE Privacy","Battery Guard","Integrity","AP Clients","Net Info","ESP-NOW Ping","Link Test","Power / USB","Send HELLO","Send OK","Send SOS","Send MEET","Send HELP","Send YES","Send NO","Clear Inbox","Msg Channel","Touch Test","Brightness","Language","Reboot","Start Bridge","Stop Bridge","Bridge Status","Connect Guide","Commands","Script eli.sh","Security","NetHunter","StrykerOSS"};
static const char* itemNamesFwd(int id){ return (id>=0&&id<49)?itemNames[id]:"Tool"; }
static void openCat(lv_event_t*e){
  int c=(int)(intptr_t)lv_event_get_user_data(e);
  char ct[64]; snprintf(ct,sizeof(ct),"%s %s",catIcons[c],catNamesL[lang][c]);
  lv_label_set_text(catTitle,ct);
  lv_obj_set_style_text_color(catTitle,lv_color_hex(catColors[c]),0);
  for(int i=0;i<10;i++){int id=catItems[c][i];
    if(id<0){lv_obj_add_flag(catBtns[i],LV_OBJ_FLAG_HIDDEN);}
    else{lv_obj_clear_flag(catBtns[i],LV_OBJ_FLAG_HIDDEN);
      char it[64]; snprintf(it,sizeof(it),"%s",itemNames[id]);
      lv_label_set_text(lv_obj_get_child(catBtns[i],0),it);
      lv_obj_set_style_border_color(catBtns[i],lv_color_hex(catColors[c]),0);
      catBtnIds[i]=id;
      lv_obj_set_user_data(catBtns[i],(void*)(intptr_t)id);} }
  lv_scr_load_anim(scrCat,LV_SCR_LOAD_ANIM_MOVE_LEFT,200,0,false);
}
static void catBtnCb(lv_event_t*e){
  lv_obj_t*btn=(lv_obj_t*)lv_event_get_current_target(e);
  for(int i=0;i<10;i++) if(catBtns[i]==btn){ openPageId(catBtnIds[i]); return; }
  openPageId((int)(intptr_t)lv_obj_get_user_data(btn));
}
static void radarTick(lv_timer_t*){
  static float ang=0; ang+=0.14f; if(ang>6.283f)ang-=6.283f;
  radarPts[0].x=140; radarPts[0].y=138;
  radarPts[1].x=140+(lv_coord_t)(86*cosf(ang));
  radarPts[1].y=138+(lv_coord_t)(86*sinf(ang));
  if(radarLine) lv_line_set_points(radarLine,radarPts,2);
}
static void radarCircle(lv_obj_t*p,int d,uint32_t col){
  lv_obj_t*c=lv_obj_create(p); lv_obj_set_pos(c,140-d/2,138-d/2); lv_obj_set_size(c,d,d);
  lv_obj_set_style_bg_opa(c,LV_OPA_TRANSP,0);
  lv_obj_set_style_border_color(c,lv_color_hex(col),0); lv_obj_set_style_border_width(c,1,0);
  lv_obj_set_style_radius(c,LV_RADIUS_CIRCLE,0);
  lv_obj_clear_flag(c,LV_OBJ_FLAG_SCROLLABLE); lv_obj_clear_flag(c,LV_OBJ_FLAG_CLICKABLE);
}
static void buildUI() {
  scrHome=newScreen(); scrMenu=newScreen(); scrPage=newScreen();
  scrCat=newScreen(); scrSet=newScreen(); scrMsg=newScreen();
  // Home = agreed cyberpunk concept: status bar top (battery/clock/Wi-Fi/BT),
  // big radar with rotating sweep + blips, info strip, 6 icon tiles
  // (6 categories, EXTRAS = Termux/NetHunter/StrykerOSS). Swipe down = shade.
  addStatusBar(scrHome);
  label(scrHome,"ELI OS v2.6",&lv_font_montserrat_14,lv_color_hex(0x00e5ff),104,40);
  label(scrHome,"DARK SIGNAL",&lv_font_montserrat_12,lv_color_hex(0xff2ea6),104,58);
  radarCircle(scrHome,184,0x00e5ff); radarCircle(scrHome,144,0x0e5a6e);
  radarCircle(scrHome,104,0x0e5a6e); radarCircle(scrHome,64,0xff2ea6);
  { // crosshair
    lv_obj_t*h=lv_obj_create(scrHome); lv_obj_set_pos(h,48,138); lv_obj_set_size(h,184,1);
    lv_obj_set_style_bg_color(h,lv_color_hex(0x0e5a6e),0); lv_obj_set_style_border_width(h,0,0); lv_obj_set_style_radius(h,0,0);
    lv_obj_clear_flag(h,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t*v=lv_obj_create(scrHome); lv_obj_set_pos(v,140,46); lv_obj_set_size(v,1,184);
    lv_obj_set_style_bg_color(v,lv_color_hex(0x0e5a6e),0); lv_obj_set_style_border_width(v,0,0); lv_obj_set_style_radius(v,0,0);
    lv_obj_clear_flag(v,LV_OBJ_FLAG_CLICKABLE);
    // live blips: position/size/color set by updateBlips() from real scans
    for(int i=0;i<12;i++){ lv_obj_t*d=lv_obj_create(scrHome); lv_obj_set_pos(d,136,134); lv_obj_set_size(d,8,8);
      lv_obj_set_style_bg_color(d,lv_color_hex(0x00e5ff),0);
      lv_obj_set_style_border_width(d,0,0); lv_obj_set_style_radius(d,LV_RADIUS_CIRCLE,0);
      lv_obj_clear_flag(d,LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(d,LV_OBJ_FLAG_HIDDEN);
      blipObjs[i]=d; }
  }
  radarLine=lv_line_create(scrHome); lv_line_set_points(radarLine,radarPts,2);
  lv_obj_set_style_line_color(radarLine,lv_color_hex(0xff2ea6),0);
  lv_obj_set_style_line_width(radarLine,2,0);
  lv_obj_clear_flag(radarLine,LV_OBJ_FLAG_CLICKABLE);
  lv_timer_create(radarTick,90,nullptr);
  label(scrHome,LV_SYMBOL_WIFI,&lv_font_montserrat_28,lv_color_hex(0x00e5ff),124,122);
  radarLbl=label(scrHome,"LIVE --",&lv_font_montserrat_12,lv_color_hex(0x00ff9d),18,52);
  { // tap the radar itself -> live Antenna Radar page
    lv_obj_t*hit=lv_btn_create(scrHome); lv_obj_set_pos(hit,44,42); lv_obj_set_size(hit,192,192);
    lv_obj_set_style_bg_opa(hit,LV_OPA_TRANSP,0); lv_obj_set_style_border_width(hit,0,0);
    lv_obj_set_style_shadow_width(hit,0,0); lv_obj_set_style_radius(hit,LV_RADIUS_CIRCLE,0);
    lv_obj_add_event_cb(hit,[](lv_event_t*){openPageId(4);},LV_EVENT_CLICKED,nullptr);
  }
  // Info strip under radar (concept: big number + bars)
  lblClock=label(scrHome,"00:00:00",&lv_font_montserrat_20,lv_color_white(),96,236);
  lblBatt=label(scrHome,"Battery --%",&lv_font_montserrat_14,lv_color_white(),18,240);
  lblStatus=label(scrHome,"USB",&lv_font_montserrat_12,lv_color_hex(0xffc857),226,242);
  barBatt=lv_bar_create(scrHome); lv_obj_set_pos(barBatt,18,264); lv_obj_set_size(barBatt,244,8);
  lv_obj_set_style_bg_color(barBatt,lv_color_hex(0x12303a),LV_PART_MAIN);
  lv_obj_set_style_bg_color(barBatt,lv_color_hex(0x00ff9d),LV_PART_INDICATOR);
  lv_obj_set_style_radius(barBatt,2,LV_PART_MAIN); lv_obj_set_style_radius(barBatt,2,LV_PART_INDICATOR);
  for(int i=0;i<6;i++){
    int col=tilePos[i][0],row=tilePos[i][1];
    homeBtns[i]=button(scrHome,"CAT",14+col*130,278+row*56,122,50,openCat,(void*)(intptr_t)i);
    styleTile(homeBtns[i],i);
  }
  // Menu: 6 category tiles, EXTRAS holds Termux/NetHunter/StrykerOSS
  addStatusBar(scrMenu);
  label(scrMenu,LV_SYMBOL_LIST " MENU",&lv_font_montserrat_28,lv_color_hex(0x00e5ff),72,42);
  label(scrMenu,"CATEGORIES",&lv_font_montserrat_12,lv_color_hex(0xffc857),42,76);
  for(int i=0;i<6;i++){
    int col=tilePos[i][0],row=tilePos[i][1];
    menuBtns[i]=button(scrMenu,"CAT",14+col*130,94+row*86,122,78,openCat,(void*)(intptr_t)i);
    styleTile(menuBtns[i],i);
    lv_obj_set_style_text_font(lv_obj_get_child(menuBtns[i],0),&lv_font_montserrat_16,0);
  }
  button(scrMenu,LV_SYMBOL_LEFT " Back",70,398,140,44,showHome);
  // Category
  addStatusBar(scrCat);
  catTitle=label(scrCat,"SCAN",&lv_font_montserrat_28,lv_color_hex(0x00e5ff),24,40);
  label(scrCat,"scroll down",&lv_font_montserrat_12,lv_color_hex(0xffc857),24,74);
  lv_obj_t*catList=lv_obj_create(scrCat); lv_obj_set_pos(catList,14,94); lv_obj_set_size(catList,252,292);
  lv_obj_set_style_bg_opa(catList,LV_OPA_TRANSP,0); lv_obj_set_style_border_width(catList,0,0);
  lv_obj_set_style_pad_all(catList,4,0); lv_obj_add_flag(catList,LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scroll_dir(catList,LV_DIR_VER); lv_obj_set_scrollbar_mode(catList,LV_SCROLLBAR_MODE_AUTO);
  for(int i=0;i<10;i++){ catBtns[i]=button(catList,"Item",6,i*50,228,44,catBtnCb,(void*)(intptr_t)0);
    lv_obj_set_style_bg_color(catBtns[i],lv_color_hex(0x0a1622),0);
    lv_obj_set_style_border_width(catBtns[i],2,0); }
  button(scrCat,LV_SYMBOL_LEFT " Menu",70,396,140,44,showMenu);
  // Page
  addStatusBar(scrPage);
  pageTitle=label(scrPage,"Page",&lv_font_montserrat_28,lv_color_hex(0x1de9b6),24,44);
  lv_obj_t*pageScroll=lv_obj_create(scrPage); lv_obj_set_pos(pageScroll,14,86); lv_obj_set_size(pageScroll,252,300);
  lv_obj_set_style_bg_opa(pageScroll,LV_OPA_TRANSP,0); lv_obj_set_style_border_width(pageScroll,0,0);
  lv_obj_set_style_pad_all(pageScroll,4,0); lv_obj_add_flag(pageScroll,LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(pageScroll,LV_DIR_VER); lv_obj_set_scrollbar_mode(pageScroll,LV_SCROLLBAR_MODE_AUTO);
  pageBody=label(pageScroll,"",&lv_font_montserrat_16,lv_color_white(),8,4);
  lv_obj_set_width(pageBody,228); lv_label_set_long_mode(pageBody,LV_LABEL_LONG_WRAP);
  button(scrPage,LV_SYMBOL_LEFT " Menu",70,398,140,44,showMenu);
  // Settings
  addStatusBar(scrSet);
  label(scrSet,"SETTINGS",&lv_font_montserrat_28,lv_color_hex(0x1de9b6),52,44);
  label(scrSet,"Brightness",&lv_font_montserrat_16,lv_color_white(),25,104);
  lv_obj_t*sl2=lv_slider_create(scrSet); lv_obj_set_pos(sl2,25,132); lv_obj_set_size(sl2,230,14);
  lv_slider_set_range(sl2,10,255); lv_slider_set_value(sl2,brightness,LV_ANIM_OFF);
  lv_obj_add_event_cb(sl2,brightCb,LV_EVENT_VALUE_CHANGED,nullptr);
  langLbl=label(scrSet,"Language",&lv_font_montserrat_16,lv_color_white(),25,164);
  button(scrSet,LV_SYMBOL_REFRESH " Language",55,216,170,48,cycleLang);
  label(scrSet,"Swipe down from top:\nnotifications + brightness",&lv_font_montserrat_14,lv_color_hex(0x8fb8c4),25,276);
  button(scrSet,LV_SYMBOL_HOME " About",55,324,170,48,openPage,(void*)(intptr_t)9);
  button(scrSet,LV_SYMBOL_LEFT " Menu",70,398,140,44,showMenu);
  // Messages off-grid
  addStatusBar(scrMsg);
  label(scrMsg,"MESSAGES",&lv_font_montserrat_28,lv_color_hex(0x1de9b6),42,44);
  label(scrMsg,"Off-grid ESP-NOW",&lv_font_montserrat_14,lv_color_hex(0xffc857),72,82);
  msgInbox=label(scrMsg,inbox.c_str(),&lv_font_montserrat_14,lv_color_white(),20,112);
  lv_obj_set_width(msgInbox,240); lv_obj_set_height(msgInbox,164); lv_label_set_long_mode(msgInbox,LV_LABEL_LONG_DOT);
  button(scrMsg,"HELLO",18,286,76,44,sendMsg,(void*)"HELLO");
  button(scrMsg,"OK",102,286,76,44,sendMsg,(void*)"OK");
  button(scrMsg,"SOS",186,286,76,44,sendMsg,(void*)"SOS");
  button(scrMsg,"MEET",18,338,76,44,sendMsg,(void*)"MEET");
  button(scrMsg,"HELP",102,338,76,44,sendMsg,(void*)"HELP");
  button(scrMsg,"YES",186,338,76,44,sendMsg,(void*)"YES");
  button(scrMsg,LV_SYMBOL_LEFT " Menu",70,398,140,44,showMenu);
  // Pull-down shade on top layer
  shade=lv_obj_create(lv_layer_top()); lv_obj_set_pos(shade,0,0); lv_obj_set_size(shade,280,364);
  lv_obj_set_style_bg_color(shade,lv_color_hex(0x0a1c26),0);
  lv_obj_set_style_border_color(shade,lv_color_hex(0x1de9b6),0); lv_obj_set_style_border_width(shade,1,0);
  lv_obj_clear_flag(shade,LV_OBJ_FLAG_SCROLLABLE);
  label(shade,"NOTIFICATIONS",&lv_font_montserrat_20,lv_color_hex(0x1de9b6),58,14);
  shadeInfo=label(shade,"ELI OS ready",&lv_font_montserrat_16,lv_color_white(),20,54);
  lv_obj_set_width(shadeInfo,240); lv_label_set_long_mode(shadeInfo,LV_LABEL_LONG_WRAP);
  label(shade,"Brightness",&lv_font_montserrat_14,lv_color_white(),20,150);
  lv_obj_t*sl3=lv_slider_create(shade); lv_obj_set_pos(sl3,20,176); lv_obj_set_size(sl3,240,14);
  lv_slider_set_range(sl3,10,255); lv_slider_set_value(sl3,brightness,LV_ANIM_OFF);
  lv_obj_add_event_cb(sl3,brightCb,LV_EVENT_VALUE_CHANGED,nullptr);
  button(shade,LV_SYMBOL_SETTINGS " Settings",20,210,116,48,showSettings);
  button(shade,LV_SYMBOL_UP " Close",144,210,116,48,hideShade);
  button(shade,LV_SYMBOL_LIST " Menu",20,266,116,48,shadeMenu);
  button(shade,LV_SYMBOL_ENVELOPE " Messages",144,266,116,48,shadeMsg);
  label(shade,"Swipe up to close",&lv_font_montserrat_12,lv_color_hex(0x8fb8c4),82,326);
  lv_obj_add_flag(shade,LV_OBJ_FLAG_HIDDEN);
  touchLbl=label(lv_layer_top(),"touch: --",&lv_font_montserrat_12,lv_color_hex(0x557788),96,434); lv_obj_add_flag(touchLbl,LV_OBJ_FLAG_HIDDEN); // touch verified working, diag hidden
  applyLang();
  // Splash: real ELI DARK SIGNAL logo image
  scrSplash=newScreen();
  lv_obj_t*logo=lv_img_create(scrSplash); lv_img_set_src(logo,&eli_logo);
  lv_obj_set_pos(logo,16,56);
  label(scrSplash,"ELI DARK SIGNAL",&lv_font_montserrat_20,lv_color_hex(0xff3344),52,320);
  label(scrSplash,"TECHNOLOGY",&lv_font_montserrat_14,lv_color_hex(0x1de9b6),92,348);
  label(scrSplash,"ELI OS v2.6 - tap to start",&lv_font_montserrat_14,lv_color_hex(0x8fb8c4),48,386);
  lv_obj_add_flag(scrSplash,LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(logo,LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(scrSplash,showHome,LV_EVENT_CLICKED,nullptr);
  lv_obj_add_event_cb(logo,showHome,LV_EVENT_CLICKED,nullptr);
  lv_scr_load(scrSplash);
}
static void tick(lv_timer_t*) {
  uint32_t s=(millis()-bootMs)/1000;
  char t[16]; snprintf(t,sizeof(t),"%02lu:%02lu:%02lu",s/3600,(s/60)%60,s%60);
  lv_label_set_text(lblClock,t);
  float v=batteryVolts(); int pct=batteryPct(v);
  char b[64]; snprintf(b,sizeof(b),"%d%% %.1fV",pct,v);
  lv_label_set_text(lblBatt,b); lv_bar_set_value(barBatt,pct,LV_ANIM_ON);
  lv_label_set_text(lblStatus, v>=4.35f?"USB":"BATT");
  char sb[32]; snprintf(sb,sizeof(sb),"%s %d%%",v>=4.35f?LV_SYMBOL_CHARGE:LV_SYMBOL_BATTERY_FULL,pct);
  char sc[16]; snprintf(sc,sizeof(sc),"%02lu:%02lu",(s/3600)%24,(s/60)%60);
  char sr[32]; snprintf(sr,sizeof(sr),"%s%s %s",LV_SYMBOL_WIFI,hotspotOn?"AP":"",LV_SYMBOL_BLUETOOTH);
  for(int i=0;i<statusN;i++){ lv_label_set_text(statusBatt[i],sb);
    lv_label_set_text(statusClock[i],sc); lv_label_set_text(statusRadio[i],sr); }
  if(shadeInfo){char si[192]; snprintf(si,sizeof(si),"Battery %d%% %.2fV\n%s\nHotspot: %s\nTermux bridge: %s",pct,v,v>=4.35f?"USB / charging":"On battery",hotspotOn?"ELI-DARK-SIGNAL":"off",termuxOn?"ON 192.168.4.1:8023":"off"); lv_label_set_text(shadeInfo,si);}
}
static void updateBlips(){
  for(int i=0;i<12;i++){ if(!blipObjs[i])continue;
    if(i>=apCount){ lv_obj_add_flag(blipObjs[i],LV_OBJ_FLAG_HIDDEN); continue; }
    int rssi=constrain(aps[i].rssi,-95,-30);
    int rad=14+( -30-rssi)*72/65;              // strong=near center, weak=edge
    uint32_t h=0; for(int k=0;aps[i].bssid[k];k++) h=h*31+(uint8_t)aps[i].bssid[k];
    float ang=(h%628)/100.0f;                   // stable ID spread, not direction
    int sz=aps[i].rssi>-55?11:aps[i].rssi>-70?9:7;
    lv_obj_set_size(blipObjs[i],sz,sz);
    lv_obj_set_pos(blipObjs[i],140+(int)(rad*cosf(ang))-sz/2,138+(int)(rad*sinf(ang))-sz/2);
    lv_obj_set_style_bg_color(blipObjs[i],lv_color_hex(
      aps[i].enc==WIFI_AUTH_OPEN?0xff3344:aps[i].rssi>-60?0x00e5ff:aps[i].rssi>-75?0xff2ea6:0x557788),0);
    lv_obj_clear_flag(blipObjs[i],LV_OBJ_FLAG_HIDDEN);
  }
  if(radarLbl){ char t[64];
    if(apCount) snprintf(t,sizeof(t),"LIVE %d AP",apCount);
    else snprintf(t,sizeof(t),"LIVE --");
    lv_label_set_text(radarLbl,t); }
}
static void startAsyncScan(){
  if(scanRunning||hotspotOn) return;
  WiFi.mode(WIFI_STA);
  int r=WiFi.scanNetworks(true,true);          // async, show hidden
  if(r==WIFI_SCAN_RUNNING){ scanRunning=true; scanStartedMs=millis(); }
  else if(r>=0){ fillCache(r); WiFi.scanDelete(); updateBlips(); }
}
static void refreshLivePage(){
  if(livePageId<0||lv_scr_act()!=scrPage) return;
  String b;
  if(livePageId==2)b=wifiText(false);
  else if(livePageId==4)b=wifiText(true);
  else if(livePageId==12)b=wifiScanMode(0);
  else if(livePageId==13)b=wifiScanMode(1);
  else if(livePageId==14)b=wifiScanMode(2);
  else if(livePageId==16)b=wifiScanMode(3);
  else if(livePageId==17)b=wifiScanMode(4);
  else if(livePageId==40)b=termuxPageText();
  else if(livePageId==42)b=termuxStatusText();
  else if(livePageId==47)b=netHunterText();
  else if(livePageId==48)b=strykerText();
  else return;
  lv_label_set_text(pageBody,b.c_str());
}
static void pollScan(){
  if(!scanRunning) return;
  int n=WiFi.scanComplete();
  if(n>=0){ scanRunning=false; fillCache(n); WiFi.scanDelete(); updateBlips(); refreshLivePage();
    if(espNowReady) esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE); // back to msg channel
  } else if(n==WIFI_SCAN_FAILED||millis()-scanStartedMs>15000){
    scanRunning=false; WiFi.scanDelete(); Serial.println("RADAR scan failed/timeout");
  }
}
void setup() {
  bootMs=millis(); Serial.begin(115200); delay(200); pinMode(0,INPUT_PULLUP); // BOOT button fallback nav
  prefs.begin("elios", false); brightness=prefs.getUChar("bright",180); lang=prefs.getUChar("lang",0)%6;
  Wire.begin(I2C_SDA, I2C_SCL, I2C_FREQ); Wire.setTimeOut(50);
  auto ftReg=[](uint8_t r,uint8_t v){Wire.beginTransmission(0x38);Wire.write(r);Wire.write(v);Wire.endTransmission();};
  ftReg(0xA5,0x00); // FT3168 power mode: active (factory defaults for the rest)
  bool touchFound=false,imuFound=false; for(uint8_t a=1;a<127;a++){Wire.beginTransmission(a); if(Wire.endTransmission()==0){Serial.printf("I2C device 0x%02X\n",a); if(a==0x38)touchFound=true; if(a==0x6B)imuFound=true;}} Serial.printf("TOUCH FT3168 %s IMU %s\n",touchFound?"FOUND":"NOT FOUND",imuFound?"FOUND":"NOT FOUND");
  analogReadResolution(12); analogSetPinAttenuation(BAT_ADC, ADC_11db);
  if (!gfx->begin(GFX_SPEED)) Serial.println("GFX begin failed");
  gfx->fillScreen(RGB565_BLACK); gfx->setBrightness(brightness);
  lv_init();
  static lv_color_t sbuf1[W*20], sbuf2[W*20];
  buf1=sbuf1; buf2=sbuf2; lv_disp_draw_buf_init(&drawBuf,buf1,buf2,W*20);
  static lv_disp_drv_t dd; lv_disp_drv_init(&dd); dd.hor_res=W; dd.ver_res=H; dd.flush_cb=flush; dd.rounder_cb=rounder; dd.draw_buf=&drawBuf; lv_disp_drv_register(&dd);
  static lv_indev_drv_t id; lv_indev_drv_init(&id); id.type=LV_INDEV_TYPE_POINTER; id.read_cb=touchRead; lv_indev_drv_register(&id);
  buildUI(); if(touchLbl) lv_label_set_text(touchLbl,touchFound?"touch: FT3168 OK":"touch: NOT FOUND"); lv_timer_create(tick,1000,nullptr); tick(nullptr);
  lv_timer_t*sp=lv_timer_create([](lv_timer_t*t){ if(lv_scr_act()==scrSplash) lv_scr_load_anim(scrHome,LV_SCR_LOAD_ANIM_FADE_IN,300,0,false); lv_timer_del(t); },2400,nullptr); (void)sp;
  Serial.printf("ELI OS ready flash=%u psram=%u batt=%.2f\n",ESP.getFlashChipSize(),ESP.getPsramSize(),batteryVolts());
}
void loop() {
  lv_timer_handler();
  pollScan();
  pollTermux();
  { static uint32_t lastTermuxUi=0;
    if((livePageId==40||livePageId==42)&&lv_scr_act()==scrPage&&
       millis()-lastTermuxUi>2000){ lastTermuxUi=millis(); refreshLivePage(); } }
  { // realtime radar: rescan every ~4s while home or a live tool page is open
    lv_obj_t*cur=lv_scr_act();
    bool wantLive=(cur==scrHome)||(cur==scrPage&&livePageId>=0);
    if(wantLive&&!hotspotOn&&!scanRunning&&millis()-bootMs>3200&&
       (!apUpdatedMs||millis()-apUpdatedMs>4000)) startAsyncScan();
  }
  { static bool bootPrev=true; bool bootNow=digitalRead(0);
    if(bootPrev && !bootNow){ delay(30); if(!digitalRead(0)){
      lv_obj_t*cur=lv_scr_act();
      if(cur==scrSplash) lv_scr_load(scrHome);
      else if(cur==scrHome) lv_scr_load(scrMenu);
      else if(cur==scrMenu) lv_scr_load(scrHome);
      else lv_scr_load(scrMenu);
      Serial.println("BOOT button nav");
    }}
    bootPrev=bootNow; }
  static bool splashDone=false;
  if(!splashDone && millis()-bootMs>2600){ splashDone=true;
    if(lv_scr_act()==scrSplash) lv_scr_load_anim(scrHome,LV_SCR_LOAD_ANIM_FADE_IN,300,0,false); }
  delay(5);
}
