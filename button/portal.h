// The settings page, in two places:
//  - setup access point: DNS answers every name with our address. Open until a password is set, then WPA2.
//  - on the LAN: at the button's own address, behind that password (any user name).
#pragma once
#include <WiFi.h>
#include <wifi_drv.h>

#include "battery.h"
#include "log.h"
#include "github.h"
#include "guard.h"
#include "hw.h"
#include "net.h"
#include "ota.h"
#include "report.h"
#include "settings.h"
#include "version.h"
#include "wifi_join.h"

extern "C" {
#include <sys_api.h>
// The core's DHCP server starts its own DNS service that refuses all other names; stop it to run ours.
void dns_server_deinit(void);
}

const unsigned long PORTAL_IDLE_MS = 5UL * 60UL * 1000UL;

static int webSocket = -1;
static int dnsSocket = -1;
static String networkOptions;
static String macText;
static String statusText;
static bool lanMode = false;

inline String macString() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char text[18];
    snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return String(text);
}

static String htmlEscape(const char *in) {
    String out;
    for (; *in; in++) {
        switch (*in) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += *in;
        }
    }
    return out;
}

static int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// value of one field in an application/x-www-form-urlencoded body
static String formField(const String &body, const char *name) {
    String key = String(name) + "=";
    int start = 0;
    while (start < (int)body.length()) {
        int end = body.indexOf('&', start);
        if (end < 0) end = body.length();
        if (body.substring(start, end).startsWith(key)) {
            String raw = body.substring(start + key.length(), end);
            String out;
            for (unsigned int i = 0; i < raw.length(); i++) {
                char c = raw[i];
                if (c == '+') {
                    c = ' ';
                } else if (c == '%' && i + 2 < raw.length() && hexValue(raw[i + 1]) >= 0 && hexValue(raw[i + 2]) >= 0) {
                    c = (char)(hexValue(raw[i + 1]) * 16 + hexValue(raw[i + 2]));
                    i += 2;
                }
                out += c;
            }
            return out;
        }
        start = end + 1;
    }
    return String();
}

static void handleDns(const IPAddress &ip) {
    static uint8_t packet[300];
    uint32_t from;
    uint16_t fromPort;
    int length = netReceive(dnsSocket, packet, sizeof(packet) - 16, &from, &fromPort);
    if (length < 17 || (packet[2] & 0x80)) return;  // too short, or a reply

    int pos = 12;
    while (pos < length && packet[pos] != 0) pos += packet[pos] + 1;
    if (pos + 5 > length) return;
    bool wantsA = packet[pos + 1] == 0 && packet[pos + 2] == 1;
    int end = pos + 5;  // end of the first question

    packet[2] = 0x81;
    packet[3] = 0x80;
    packet[4] = 0;
    packet[5] = 1;
    packet[6] = 0;
    packet[7] = wantsA ? 1 : 0;
    memset(packet + 8, 0, 4);
    if (wantsA) {
        const uint8_t answer[] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, ip[0], ip[1], ip[2], ip[3]};
        memcpy(packet + end, answer, sizeof(answer));
        end += sizeof(answer);
    }
    netSend(dnsSocket, packet, end, from, fromPort);
}

static void sendPage(WiFiClient &client, const String &content) {
    String page = F("<!DOCTYPE html><html><head><meta charset=utf-8>"
                    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Button setup</title>"
                    "<style>body{font-family:sans-serif;max-width:26em;margin:2em auto;padding:0 1em}"
                    "input{display:block;width:100%;box-sizing:border-box;font-size:1em;padding:.5em;margin:.2em 0 1em}"
                    "h3{margin-bottom:.5em}small{color:#666}.s{-webkit-text-security:disc}"
                    ".w{width:2em;height:2em;margin:1em auto;border:.3em solid #ccc;border-top-color:#333;"
                    "border-radius:50%;animation:r 1s linear infinite}@keyframes r{to{transform:rotate(360deg)}}</style>"
                    // spinner under a form while the button is busy answering it
                    "<script>function busy(f,t){f.querySelector('[type=submit]').disabled=true;"
                    "f.insertAdjacentHTML('afterend','<div class=w></div><p>'+t+'</p>')}</script>"
                    "</head><body><h2>Button setup</h2>");
    page += content;
    page += F("</body></html>");
    client.print("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                 "Connection: close\r\nContent-Length: ");
    client.print(page.length());
    client.print("\r\n\r\n");
    // send in pieces, the socket layer has a limited buffer
    for (unsigned int i = 0; i < page.length(); i += 512) {
        String part = page.substring(i, i + 512);
        client.write((const uint8_t *)part.c_str(), part.length());
    }
}

// a double-quoted string that is valid YAML and JSON
static String quoted(const char *in) {
    String out = "\"";
    for (; *in; in++) {
        if (*in == '"' || *in == '\\') out += '\\';
        if ((uint8_t)*in >= 0x20) out += *in;
    }
    return out + "\"";
}

static void sendSettingsFile(WiFiClient &client, const Settings &s, bool passwords) {
    String file = "# Button settings. Load on the button's settings page.\n";
    if (passwords) file += "# Holds passwords in plain text: keep it somewhere safe.\n";
    file += "wifi_ssid: " + quoted(s.ssid) + "\n";
    if (passwords) file += "wifi_password: " + quoted(s.password) + "\n";
    file += "mqtt_host: " + quoted(s.mqttHost) + "\n";
    file += "mqtt_port: " + String((unsigned long)s.mqttPort) + "\n";
    file += "mqtt_user: " + quoted(s.mqttUser) + "\n";
    if (passwords) file += "mqtt_password: " + quoted(s.mqttPassword) + "\n";
    file += "device_name: " + quoted(s.deviceName) + "\n";
    file += "report_minutes: " + String((unsigned long)s.reportMinutes) + "\n";
    if (passwords) file += "button_password: " + quoted(s.adminPassword) + "\n";
    file += String("optimize_channel: ") + ((s.flags & FLAG_OPTIMIZE_CHANNEL) ? "true" : "false") + "\n";
    file += String("debug_log: ") + ((s.flags & FLAG_DEBUG_LOG) ? "true" : "false") + "\n";
    file += "fixed_ip: " + quoted(s.fixedIp) + "\n";
    file += "netmask: " + quoted(s.netmask) + "\n";
    file += "gateway: " + quoted(s.gateway) + "\n";
    file += "dns: " + quoted(s.dns) + "\n";
    client.print("HTTP/1.1 200 OK\r\nContent-Type: application/yaml; charset=utf-8\r\n"
                 "Content-Disposition: attachment; filename=\"button-settings.yaml\"\r\n"
                 "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: ");
    client.print(file.length());
    client.print("\r\n\r\n");
    client.write((const uint8_t *)file.c_str(), file.length());
}

// fills the form from a settings file; nothing is sent to the button until Save is pressed
static const char LOAD_FILE_HTML[] =
    "<details><summary>Load a settings file</summary>"
    "<input type=file onchange=\"var r=new FileReader();r.onload=function(){fill(r.result)};r.readAsText(this.files[0])\">"
    "<textarea id=paste rows=4 style='width:100%' placeholder='or paste the file here'></textarea>"
    "<button type=button onclick=\"fill(document.getElementById('paste').value)\">Fill in the form</button>"
    "</details><p id=loaded></p>"
    "<script>function fill(text){var map={wifi_ssid:['ssid'],wifi_password:['pass'],mqtt_host:['mhost'],"
    "mqtt_port:['mport'],mqtt_user:['muser'],mqtt_password:['mpass'],device_name:['name'],report_minutes:['mins'],"
    "button_password:['admin','admin2'],optimize_channel:['optch'],debug_log:['debug'],fixed_ip:['ip'],netmask:['mask'],"
    "gateway:['gw'],dns:['dns']},n=0;text.split('\\n').forEach(function(line){"
    "var m=line.trim().match(/^([a-z_]+):\\s*(.*)$/);if(!m||!map[m[1]])return;var v=m[2];"
    "if(v.charAt(0)=='\"'){try{v=JSON.parse(v)}catch(e){return}}"
    "map[m[1]].forEach(function(k){var f=document.getElementsByName(k)[0];if(!f)return;"
    "if(f.type=='checkbox')f.checked=v=='true';else f.value=v});n++});"
    "document.getElementById('paste').value='';"
    "document.getElementById('loaded').textContent=n?n+' settings filled in. Check them and press Save.'"
    ":'No settings found in that text.'}</script>";

static String formPage(const Settings &s, const char *message) {
    String c;
    if (message) c += String("<p><b>") + message + "</b></p>";
    c += LOAD_FILE_HTML;
    c += F("<form method=post action=/save><h3>Wi-Fi</h3><label>Wi-Fi name</label><input name=ssid autocomplete=off autocapitalize=none autocorrect=off spellcheck=false maxlength=32 required list=nets value='");
    c += htmlEscape(s.ssid);
    c += F("'><datalist id=nets>");
    c += networkOptions;
    c += F("</datalist><label>Wi-Fi password</label><input name=pass class=s autocomplete=off autocapitalize=none autocorrect=off spellcheck=false maxlength=63 placeholder='");
    c += s.password[0] ? "unchanged if left empty" : "empty for an open network";
    c += F("'><h3>MQTT</h3><label>Broker address</label><input name=mhost maxlength=63 required placeholder='broker name or IP address' value='");
    c += htmlEscape(s.mqttHost);
    c += F("'><label>Port</label><input name=mport type=number min=1 max=65535 value=");
    c += String((unsigned long)s.mqttPort);
    c += F("><label>User name</label><input name=muser maxlength=32 autocomplete=off autocapitalize=none autocorrect=off spellcheck=false value='");
    c += htmlEscape(s.mqttUser);
    c += F("'><label>Password</label><input name=mpass class=s autocomplete=off autocapitalize=none autocorrect=off spellcheck=false maxlength=64 placeholder='");
    c += s.mqttPassword[0] ? "unchanged if left empty" : "";
    c += F("'><h3>Button</h3><label>Name in Home Assistant</label><input name=name maxlength=32 required value='");
    c += htmlEscape(s.deviceName);
    c += F("'><label>Report every (minutes)</label><input name=mins type=number min=1 max=1440 value=");
    c += String((unsigned long)s.reportMinutes);
    c += F("><h3>Network</h3><label><input type=checkbox name=optch value=yes style='display:inline;width:auto'");
    if (s.flags & FLAG_OPTIMIZE_CHANNEL) c += F(" checked");
    c += F("> Optimize channel choice</label><small>Fixed address: leave empty to use DHCP. This page always uses DHCP.</small>");
    const char *fields[][3] = {{"ip", "IP address", s.fixedIp},
                               {"mask", "Netmask", s.netmask},
                               {"gw", "Gateway", s.gateway},
                               {"dns", "DNS server (empty: the gateway)", s.dns}};
    for (int i = 0; i < 4; i++) {
        c += String("<label>") + fields[i][1] + "</label><input name=" + fields[i][0] +
             " maxlength=15 inputmode=decimal autocomplete=off value='" + htmlEscape(fields[i][2]) + "'>";
    }
    c += F("<h3>Debugging</h3><label><input type=checkbox name=debug value=yes style='display:inline;width:auto'");
    if (s.flags & FLAG_DEBUG_LOG) c += F(" checked");
    c += F("> Send debug log over MQTT</label>");
    c += F("<h3>Button password</h3><small>Protects this page and the setup network. 8 to 63 characters.</small>");
    String adminAttr = s.adminPassword[0] ? " placeholder='unchanged if left empty'" : " required";
    c += "<input name=admin class=s autocomplete=off autocapitalize=none autocorrect=off spellcheck=false minlength=8 maxlength=63" + adminAttr + ">";
    c += "<label>Repeat it</label><input name=admin2 class=s autocomplete=off autocapitalize=none autocorrect=off spellcheck=false maxlength=63" + adminAttr + ">";
    c += F("<label><input type=checkbox style='display:inline;width:auto' onclick=\"var f=document."
           "getElementsByTagName('input');for(var i=0;i<f.length;i++)if(/^(pass|mpass|admin2?)$/.test(f[i].name))"
           "f[i].className=this.checked?'':'s'\"> Show passwords</label>");
    c += F("<input type=submit value='Save and restart'></form>"
           "<form method=post action=/reboot><input type=submit value='Restart without saving'></form>");
    if (s.adminPassword[0]) {
        c += F("<form method=post action=/export><label><input type=checkbox name=secrets value=yes "
               "style='display:inline;width:auto'> Include passwords (plain text in the file)</label>"
               "<input type=submit value='Download saved settings'></form>");
    }
    if (s.adminPassword[0]) {
        c += F("<h3>Firmware</h3>");
        if (lanMode) {
            c += F("<form method=post action=/check onsubmit=\"busy(this,'Asking GitHub...')\"><input type=submit value='Check GitHub for update'></form>");
        }
        c += F("<label>Install from a file</label><input type=file id=fw accept=.bin>"
               "<label><input type=checkbox id=force style='display:inline;width:auto'> Force, even if older</label>"
               "<button type=button onclick=\"var f=document.getElementById('fw').files[0],o=document.getElementById('up');"
               "if(!f){o.textContent='Choose a file first.';return}var b=this;b.disabled=true;"
               "o.innerHTML='<div class=w></div>Installing, do not remove power...';"
               "fetch('/update'+(document.getElementById('force').checked?'?force=yes':''),{method:'POST',body:f})"
               ".then(function(r){return r.text()}).then(function(t){o.textContent=t;b.disabled=false})"
               ".catch(function(){o.textContent='Connection lost.';b.disabled=false})\">Upload and install</button><p id=up></p>");
    }
    c += F(
           "<form method=post action=/reset><label><input type=checkbox name=sure value=yes required "
           "style='display:inline;width:auto'> Erase all settings</label>"
           "<input type=submit value='Factory reset'></form><small>");
    c += statusText;
    c += F("</small>");
    String failed = failedLog();
    if (failed.length()) {
        c += "<details><summary>Log of the last failed report</summary><pre style='white-space:pre-wrap'>" +
             htmlEscape(failed.c_str()) + "</pre></details>";
    }
    return c;
}

static long contentLengthOf(const String &head) {
    String lower = head;
    lower.toLowerCase();
    int at = lower.indexOf("content-length:");
    return at < 0 ? 0 : lower.substring(at + 15).toInt();
}

// Reads one request; an upload's body is left on the socket. Returns false on timeout or oversize.
static bool readRequest(int sock, String &head, String &body) {
    uint8_t c;
    while (!head.endsWith("\r\n\r\n")) {
        if (head.length() > 3000 || netRead(sock, &c, 1, 3000) != 1) return false;
        head += (char)c;
    }
    if (head.startsWith("POST /update")) return true;
    long length = contentLengthOf(head);
    if (length > 2500) return false;
    while ((long)body.length() < length) {
        if (netRead(sock, &c, 1, 3000) != 1) return false;
        body += (char)c;
    }
    return true;
}

static String headerValue(const String &head, const char *name) {
    String lower = head;
    lower.toLowerCase();
    String key = String("\r\n") + name + ":";
    int at = lower.indexOf(key);
    if (at < 0) return String();
    int start = at + key.length();
    String value = head.substring(start, head.indexOf("\r\n", start));
    value.trim();
    return value;
}

static String base64Decode(const String &in) {
    String out;
    uint32_t bits = 0;
    int count = 0;
    for (unsigned int i = 0; i < in.length(); i++) {
        char c = in[i];
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else break;
        bits = (bits << 6) | v;
        count += 6;
        if (count >= 8) {
            count -= 8;
            out += (char)((bits >> count) & 0xFF);
        }
    }
    return out;
}

static bool passwordOk(const String &head, const Settings &s) {
    String auth = headerValue(head, "authorization");
    if (!auth.startsWith("Basic ")) return false;
    String login = base64Decode(auth.substring(6));
    int colon = login.indexOf(':');
    return s.adminPassword[0] && colon >= 0 && login.substring(colon + 1) == s.adminPassword;
}

// On the LAN: only requests addressed to our IP, and no form posts coming from another site.
static bool sameSite(const String &head, const IPAddress &ip) {
    char own[16];
    snprintf(own, sizeof(own), "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
    String host = headerValue(head, "host");
    if (host != own && host != String(own) + ":80") return false;
    String origin = headerValue(head, "origin");
    return origin.length() == 0 || origin == String("http://") + host;
}

static void copyField(char *to, size_t size, const String &from) {
    memset(to, 0, size);
    strncpy(to, from.c_str(), size - 1);
}

static void sendText(WiFiClient &client, const String &text) {
    client.print("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nConnection: close\r\nContent-Length: ");
    client.print(text.length());
    client.print("\r\n\r\n");
    client.print(text);
}

// the raw image is the request body; true when it was installed
static bool handleUpload(WiFiClient &client, int sock, const String &head) {
    bool force = head.startsWith("POST /update?force=yes ");
    long length = contentLengthOf(head);
    const char *error = updater.begin(length < 0 ? 0 : (uint32_t)length);
    static uint8_t chunk[1024];
    while (!error && updater.remaining()) {
        int got = netRead(sock, chunk, updater.remaining() < sizeof(chunk) ? updater.remaining() : sizeof(chunk), 15000);
        error = got > 0 ? updater.write(chunk, got) : "The upload stopped early.";
    }
    if (!error) error = updater.finish(NULL, force);
    rgb(0, 0, 0);
    if (error) {
        logLine("update refused: %s\r\n", error);
        // let the browser finish sending, or it never sees the answer
        while (netRead(sock, chunk, sizeof(chunk), 500) > 0) {
        }
        sendText(client, error);
        return false;
    }
    sendText(client, "Installed " + updater.newVersion + ". The button restarts now.");
    return true;
}

static String updatePage(const String &latest) {
    bool older = isDowngrade(firmwareVersion, latest.c_str());
    String c = "<p>Installed: <b>" + htmlEscape(firmwareVersion) + "</b><br>Latest release: <b>" +
               htmlEscape(latest.c_str()) + "</b></p>";
    if (latest == firmwareVersion) {
        c += F("<p>You have the latest release.</p>");
    } else if (older) {
        c += F("<p>The installed version is newer than the latest release.</p>");
    }
    c += "<form method=post action=/install onsubmit=\"busy(this,'Installing, do not remove power...')\"><input type=hidden name=tag value='" + htmlEscape(latest.c_str()) + "'>";
    if (older) c += F("<label><input type=checkbox name=force value=yes required style='display:inline;width:auto'> Force the older version</label>");
    c += F("<input type=submit value='Install'></form><small>Takes about a minute. Do not remove power.</small>"
           "<p><a href=/>Back</a></p>");
    return c;
}

// returns true when the chip should restart
static bool handleWeb(Settings &s, const IPAddress &ip, unsigned long &lastActivity) {
    int sock = netAccept(webSocket);
    if (sock < 0) return false;
    WiFiClient client((uint8_t)sock);

    String head, body;
    bool saved = false;
    bool updateFailed = false;
    if (readRequest(sock, head, body)) {
        // request line and host only: never headers or form data, they carry passwords
        logLine("web request: %s | %s\r\n", head.substring(0, head.indexOf('\r')).c_str(),
               headerValue(head, "host").c_str());
        if (lanMode && !sameSite(head, ip)) {
            client.print("HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
        } else if (lanMode && !passwordOk(head, s)) {
            client.print("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"Button\"\r\n"
                         "Connection: close\r\nContent-Length: 0\r\n\r\n");
        } else if (head.startsWith("POST /update") && s.adminPassword[0] && sameSite(head, ip)) {
            saved = handleUpload(client, sock, head);
            updateFailed = !saved;
            lastActivity = millis();
        } else if (head.startsWith("POST /check ") && lanMode) {
            String tag;
            const char *error = latestRelease(tag);
            logLine("update check: %s", error ? error : tag.c_str());
            updateFailed = error != NULL;
            lastActivity = millis();
            sendPage(client, error ? formPage(s, error) : updatePage(tag));
        } else if (head.startsWith("POST /install ") && lanMode) {
            const char *error = installRelease(formField(body, "tag"), formField(body, "force") == "yes");
            rgb(0, 0, 0);
            lastActivity = millis();
            if (error) {
                logLine("update refused: %s\r\n", error);
                updateFailed = true;
                sendPage(client, formPage(s, error));
            } else {
                sendPage(client, "<p>Installed " + htmlEscape(updater.newVersion.c_str()) + ". The button restarts now.</p>");
                saved = true;
            }
        } else if (head.startsWith("POST /export ") && s.adminPassword[0]) {
            lastActivity = millis();
            sendSettingsFile(client, s, formField(body, "secrets") == "yes");
        } else if (head.startsWith("POST /reboot ")) {
            sendPage(client, "<p>Restarting.</p>");
            saved = true;
        } else if (head.startsWith("POST /reset ") && formField(body, "sure") == "yes") {
            settingsErase();
            logLine("settings erased from the web page\r\n");
            sendPage(client, "<p>All settings erased. The button restarts as an open setup network.</p>");
            saved = true;
        } else if (head.startsWith("POST /save ")) {
            lastActivity = millis();
            String ssid = formField(body, "ssid");
            String pass = formField(body, "pass");
            long mins = formField(body, "mins").toInt();
            String mqttHost = formField(body, "mhost");
            long mqttPort = formField(body, "mport").toInt();
            String mqttUser = formField(body, "muser");
            String mqttPass = formField(body, "mpass");
            String name = formField(body, "name");
            String admin = formField(body, "admin");
            String admin2 = formField(body, "admin2");
            bool adminValid = admin.length() >= 8 && admin.length() <= 63;
            for (unsigned int i = 0; i < admin.length(); i++) {
                if (admin[i] < 0x20 || admin[i] > 0x7E) adminValid = false;  // WPA2 takes plain ASCII only
            }
            mqttHost.trim();
            mqttUser.trim();
            String fixedIp = formField(body, "ip"), netmask = formField(body, "mask");
            String gateway = formField(body, "gw"), dns = formField(body, "dns");
            fixedIp.trim();
            netmask.trim();
            gateway.trim();
            dns.trim();
            IPAddress parsed;
            bool addressOk = fixedIp.length() == 0 ||
                             (parseAddress(fixedIp.c_str(), parsed) && parseAddress(netmask.c_str(), parsed) &&
                              parseAddress(gateway.c_str(), parsed) &&
                              (dns.length() == 0 || parseAddress(dns.c_str(), parsed)));
            bool keep = pass.length() == 0 && ssid == s.ssid;
            if (ssid.length() < 1 || ssid.length() > 32) {
                sendPage(client, formPage(s, "Wi-Fi name must be 1 to 32 characters."));
            } else if (!keep && pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
                sendPage(client, formPage(s, "Password must be 8 to 63 characters."));
            } else if (mins < (long)MIN_REPORT_MINUTES || mins > (long)MAX_REPORT_MINUTES) {
                sendPage(client, formPage(s, "Interval must be 1 to 1440 minutes."));
            } else if (mqttHost.length() < 1 || mqttHost.length() > 63 || mqttPort < 1 || mqttPort > 65535) {
                sendPage(client, formPage(s, "Check the broker address and port."));
            } else if (mqttUser.length() > 32 || mqttPass.length() > 64 || name.length() < 1 || name.length() > 32) {
                sendPage(client, formPage(s, "User name, password or button name is too long or empty."));
            } else if (mqttUser.length() && mqttPass.length() == 0 && !s.mqttPassword[0]) {
                sendPage(client, formPage(s, "Enter the MQTT password for that user name."));
            } else if (!addressOk) {
                sendPage(client, formPage(s, "Fixed address: give a valid IP address, netmask and gateway, or leave the IP address empty."));
            } else if (admin != admin2) {
                sendPage(client, formPage(s, "The two button passwords differ."));
            } else if ((admin.length() || !s.adminPassword[0]) && !adminValid) {
                sendPage(client, formPage(s, "Choose a button password of 8 to 63 plain characters."));
            } else if (s.mqttPassword[0] && mqttUser.length() && mqttPass.length() == 0 &&
                       (mqttHost != s.mqttHost || mqttPort != (long)s.mqttPort || mqttUser != s.mqttUser)) {
                // never send a stored password to a broker or user it was not entered for
                sendPage(client, formPage(s, "Enter the MQTT password again after changing broker or user."));
            } else {
                Settings next = s;
                memset(next.ssid, 0, sizeof(next.ssid));
                strncpy(next.ssid, ssid.c_str(), sizeof(next.ssid) - 1);
                if (!keep) {
                    memset(next.password, 0, sizeof(next.password));
                    strncpy(next.password, pass.c_str(), sizeof(next.password) - 1);
                }
                next.reportMinutes = mins;
                next.flags = (formField(body, "optch") == "yes" ? FLAG_OPTIMIZE_CHANNEL : 0) |
                             (formField(body, "debug") == "yes" ? FLAG_DEBUG_LOG : 0);
                copyField(next.fixedIp, sizeof(next.fixedIp), fixedIp);
                copyField(next.netmask, sizeof(next.netmask), netmask);
                copyField(next.gateway, sizeof(next.gateway), gateway);
                copyField(next.dns, sizeof(next.dns), dns);
                next.mqttPort = mqttPort;
                if (admin.length()) copyField(next.adminPassword, sizeof(next.adminPassword), admin);
                copyField(next.mqttHost, sizeof(next.mqttHost), mqttHost);
                copyField(next.mqttUser, sizeof(next.mqttUser), mqttUser);
                copyField(next.deviceName, sizeof(next.deviceName), name);
                // empty password keeps the stored one; no user name means no password
                if (mqttUser.length() == 0 || mqttPass.length()) {
                    copyField(next.mqttPassword, sizeof(next.mqttPassword), mqttUser.length() ? mqttPass : String());
                }
                saved = settingsSave(next);
                if (saved) s = next;
                sendPage(client, saved ? String(F("<p>Saved. The button restarts now: green means the report reached "
                                                  "the broker, red means it did not.</p>"))
                                       : formPage(s, "Could not write to flash."));
            }
        } else if (head.startsWith("GET / ")) {
            lastActivity = millis();
            sendPage(client, formPage(s, NULL));
            // the page works, so a fix could be uploaded: no need to fall back
            if (s.adminPassword[0] && runningSlot()) confirmSlot(runningSlot());
        } else {
            // captive portal probes and everything else
            client.print("HTTP/1.1 302 Found\r\nLocation: http://");
            client.print(ip);
            client.print("/\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
        }
    }
    delay(50);
    client.stop();
    if (updateFailed && lanMode && (s.flags & FLAG_DEBUG_LOG)) publishLog(s);
    return saved;
}

static void scanForNames() {
    // switch the radio on (station mode) first: the MAC and the scan need it
    WiFiDrv::wifiDriverInit();
    networkOptions = "";
    int found = WiFi.scanNetworks();
    for (int i = 0; i < found && i < 20; i++) {
        String name = WiFi.SSID(i);
        if (name.length()) networkOptions += "<option value='" + htmlEscape(name.c_str()) + "'>";
    }
}

// Serves until a restart is asked for, or nothing happens for PORTAL_IDLE_MS (returns).
static void servePages(Settings &s, const IPAddress &ip) {
    macText = macString();
    uint32_t pinMv = batteryPinMillivolts();
    statusText = String("Firmware ") + firmwareVersion + ", built " + __DATE__ + " " + __TIME__ + ", slot " + (runningSlot() == SLOT2 ? "2" : "1") + "<br>MAC address: " + macText +
                 "<br>Battery: " + String((unsigned long)batteryMillivolts(pinMv)) + " mV, " + String(batteryPercent(pinMv)) + " %";
    unsigned long lastActivity = millis();
    while (millis() - lastActivity < PORTAL_IDLE_MS) {
        alive(120);
        digitalWrite(PIN_BLUE_LED, (millis() / 400) % 2);
        int ready = netWait(webSocket, dnsSocket, 50);
        if (ready & 2) handleDns(ip);
        if ((ready & 1) && handleWeb(s, ip, lastActivity)) {
            logLine("restarting\r\n");
            if (lanMode && (s.flags & FLAG_DEBUG_LOG)) publishLog(s);
            delay(1500);
            restart();
        }
    }
    logLine("settings page idle, giving up\r\n");
    if (lanMode && (s.flags & FLAG_DEBUG_LOG)) publishLog(s);
    digitalWrite(PIN_BLUE_LED, LOW);
}

// The settings page at the button's address on the network it has joined.
inline void runLanPage(Settings &s) {
    lanMode = true;
    rgb(0, 0, 0);
    IPAddress ip = WiFi.localIP();
    webSocket = netListen(80);
    dnsSocket = -1;
    if (webSocket < 0) logLine("web server did not start\r\n");
    logLine("SETTINGS PAGE on the LAN: http://%d.%d.%d.%d/ (button password), 5 min\r\n", ip[0], ip[1], ip[2],
           ip[3]);
    servePages(s, ip);
}

// The setup access point. Runs until a restart or the idle timeout.
// open: no password chosen yet; otherwise the button password protects the network.
inline void runPortal(Settings &s, bool open) {
    logLine("SETUP PORTAL starting\r\n");
    rgb(0, 0, 0);

    lanMode = false;
    // scan before the access point is up, to offer the network names
    scanForNames();

    uint8_t mac[6];
    WiFi.macAddress(mac);
    static char apName[24];
    snprintf(apName, sizeof(apName), "AWSButton-%02X%02X", mac[4], mac[5]);
    static char apPassword[64];
    strncpy(apPassword, s.adminPassword, sizeof(apPassword) - 1);
    static char channel[] = "6";
    // Samsung and some other Android phones only open the captive page for a public-looking address.
    // The network has no uplink, so nothing real is shadowed.
    IPAddress setupAddress(4, 3, 2, 1);
    WiFi.config(setupAddress, setupAddress, setupAddress, IPAddress(255, 255, 255, 0));
    int status = open ? WiFi.apbegin(apName, channel, (uint8_t)0)
                      : WiFi.apbegin(apName, apPassword, channel, (uint8_t)0);
    if (status != WL_CONNECTED) {
        logLine("could not start the access point\r\n");
        rgb(255, 0, 0);
        delay(3000);
        return;
    }
    delay(1000);
    IPAddress ip = WiFi.localIP();
    webSocket = netListen(80);
    if (webSocket < 0) logLine("web server did not start\r\n");
    dns_server_deinit();
    dnsSocket = netBindUdp(53);
    if (dnsSocket < 0) logLine("DNS did not start: open the address by hand\r\n");
    logLine("Join Wi-Fi '%s' (%s), then open http://%d.%d.%d.%d/\r\n", apName,
           open ? "open, no password" : "button password", ip[0], ip[1], ip[2], ip[3]);
    logLine("Button MAC address: %s\r\n", macString().c_str());
    servePages(s, ip);
}
