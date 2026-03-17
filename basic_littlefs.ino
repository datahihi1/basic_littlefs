#include <WiFi.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <ESPWebDAV.h>
#include <esp_wifi.h>
#include <esp_sleep.h>

#define MAINTENANCE_INTERVAL (3 * 3600 * 1000)
#define SLEEP_DURATION (30 * 60)

#ifdef __cplusplus
extern "C" {
#endif
uint8_t temprature_sens_read();
#ifdef __cplusplus
}
#endif

const char* ssid = "Dat_ESP32";
const char* password = "28072004";
#define LED_PIN 2
const byte DNS_PORT = 53;
IPAddress apIP(192, 168, 4, 1);

DNSServer dnsServer;
WebServer server(80);
WiFiServer davServer(8080);
ESPWebDAV dav;

TaskHandle_t TaskNetworkHandle;
TaskHandle_t TaskSystemHandle;

String formatBytes(size_t bytes) {
  if (bytes < 1024) return String(bytes) + " B";
  else if (bytes < 1024 * 1024) return String(bytes / 1024.0, 1) + " KB";
  else return String(bytes / 1024.0 / 1024.0, 1) + " MB";
}

String getUptime() {
  unsigned long s = millis() / 1000;
  int h = s / 3600;
  int m = (s % 3600) / 60;
  int sec = s % 60;
  return String(h) + "h " + String(m) + "m " + String(sec) + "s";
}

String getTimeUntilMaintenance() {
  long remaining = MAINTENANCE_INTERVAL - millis();
  if (remaining < 0) remaining = 0;
  int h = remaining / 3600000;
  int m = (remaining % 3600000) / 60000;
  int s = (remaining % 60000) / 1000;
  return String(h) + "h " + String(m) + "m " + String(s) + "s";
}

String getContentType(const String &filename) {
  if (filename.endsWith(".htm") || filename.endsWith(".html")) return "text/html";
  else if (filename.endsWith(".css")) return "text/css";
  else if (filename.endsWith(".js")) return "application/javascript";
  else if (filename.endsWith(".png")) return "image/png";
  else if (filename.endsWith(".jpg") || filename.endsWith(".jpeg")) return "image/jpeg";
  else if (filename.endsWith(".ico")) return "image/x-icon";
  else if (filename.endsWith(".txt")) return "text/plain";
  return "application/octet-stream";
}

String getFileList() {
  String list = "";
  File root = LittleFS.open("/");
  if (!root) return "<div style='color:#8e8e93;'>Filesystem Error</div>";
  File file = root.openNextFile();
  while (file) {
    String name = String(file.name());
    String displayName = name.startsWith("/") ? name.substring(1) : name;
    list += "<div class='file-item'><span class='file-name'><a href='/" + displayName + "'>" + displayName + "</a></span>";
    list += "<span class='file-size'>" + formatBytes(file.size()) + "</span></div>";
    file = root.openNextFile();
  }
  return (list == "") ? "<div style='color:#8e8e93;padding:10px 0;'>No files found</div>" : list;
}

void handleRoot() {
  size_t total = LittleFS.totalBytes();
  size_t used = LittleFS.usedBytes();
  float usagePercent = (used / (float)total) * 100.0;
  float tempC = (temprature_sens_read() - 32) / 1.8;

  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
    <title>ESP32 Dashboard</title>
    <style>
        * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
        body { font-family: -apple-system, sans-serif; background-color: #f2f2f7; margin: 0; padding: 15px; color: #1c1c1e; }
        .box { max-width: 500px; margin: 0 auto; background: #fff; padding: 20px; border-radius: 12px; box-shadow: 0 8px 24px rgba(0,0,0,0.05); }
        h2 { margin: 0 0 15px 0; font-size: 22px; text-align: center; font-weight: 700; }
        .section { margin-top: 20px; font-size: 11px; color: #8e8e93; font-weight: 600; text-transform: uppercase; border-bottom: 0.5px solid #d1d1d6; padding-bottom: 5px; margin-bottom: 8px;}
        .stat { display: flex; justify-content: space-between; padding: 10px 0; border-bottom: 0.5px solid #f2f2f7; font-size: 15px; }
        .maintenance-box { background: #fff3cd; border-radius: 8px; padding: 12px; margin-top: 15px; border-left: 4px solid #ffc107; font-size: 14px; }
        .progress-container { background: #e5e5ea; border-radius: 10px; height: 12px; margin: 15px 0 5px 0; overflow: hidden; }
        .progress-bar { background: #34c759; height: 100%; width: {{PERCENT}}%; }
        .file-item { display: flex; justify-content: space-between; align-items: center; padding: 12px 0; border-bottom: 0.5px solid #f2f2f7; }
        .file-name a { color: #007aff; text-decoration: none; }
        .footer { margin-top: 25px; padding: 12px; background: #f8f8fa; border-radius: 8px; font-size: 12px; text-align: center; }
    </style>
</head>
<body>
    <div class="box">
        <h2>ESP32 Dashboard</h2>
        
        <div class="maintenance-box">
            <b>Chế độ bảo trì:</b> Hệ thống sẽ tạm nghỉ sau <b>{{REMAINING}}</b> để giảm nhiệt lõi (hiện {{TEMP}}°C).
        </div>

        <div class="section">Trạng thái</div>
        <div class="stat"><span>Uptime</span><span>{{UPTIME}}</span></div>
        <div class="stat"><span>Nhiệt độ chip</span><span>{{TEMP}}°C</span></div>

        <div class="section">Bộ nhớ ({{PERCENT}}%)</div>
        <div class="progress-container"><div class="progress-bar"></div></div>
        <div class="stat"><span>Trống</span><span>{{FREE}}</span></div>

        <div class="section">Tệp tin</div>
        {{FILES}}
        
        <div class="footer">WebDAV: <b>192.168.4.1:8080</b></div>
    </div>
</body>
</html>
)rawliteral";

  html.replace("{{TEMP}}", String(tempC, 1));
  html.replace("{{UPTIME}}", getUptime());
  html.replace("{{REMAINING}}", getTimeUntilMaintenance());
  html.replace("{{FREE}}", formatBytes(total - used));
  html.replace("{{PERCENT}}", String(usagePercent, 1));
  html.replace("{{FILES}}", getFileList());
  
  server.send(200, "text/html", html);
}

bool handleFileRead(String path) {
  if (path.endsWith("/")) path += "index.html";
  String contentType = getContentType(path);
  if (LittleFS.exists(path)) {
    File file = LittleFS.open(path, "r");
    server.streamFile(file, contentType);
    file.close();
    return true;
  }
  return false;
}

void networkTask(void * pvParameters) {
  for(;;) {
    dnsServer.processNextRequest();
    dav.handleClient();
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(1)); 
  }
}

void systemTask(void * pvParameters) {
  for(;;) {
    if (millis() > MAINTENANCE_INTERVAL) {
      Serial.println("System entering maintenance sleep...");
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);

      esp_sleep_enable_timer_wakeup(SLEEP_DURATION * 1000000ULL);
      esp_deep_sleep_start();
    }

    wifi_sta_list_t station_list;
    esp_wifi_ap_get_sta_list(&station_list);
    digitalWrite(LED_PIN, station_list.num > 0);
    
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS Mount Failed");
    return;
  }

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(ssid, password);

  dnsServer.start(DNS_PORT, "*", apIP);
  davServer.begin(8080);
  dav.begin(&davServer, &LittleFS);

  server.on("/", HTTP_GET, handleRoot);
  server.onNotFound([]() {
    if (!handleFileRead(server.uri())) {
      server.sendHeader("Location", "/", true);
      server.send(302, "text/plain", "");
    }
  });

  server.begin();

  xTaskCreatePinnedToCore(networkTask, "NetworkTask", 8192, NULL, 1, &TaskNetworkHandle, 0);
  xTaskCreatePinnedToCore(systemTask, "SystemTask", 4096, NULL, 1, &TaskSystemHandle, 1);

  Serial.println("System Ready with Auto-Maintenance");
}

void loop() {
  vTaskDelete(NULL); 
}