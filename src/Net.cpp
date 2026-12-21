#include "Net.h"

#include <ArduinoOTA.h>
#include <mdns.h>
#include <string.h>

#include "config.h"
#include "secrets.h"
#include "Display.h"
#include "Log.h"
#include "Settings.h"
#include "Ui.h"

namespace
{
	constexpr uint32_t WIFI_REBEGIN_MS = 30000;
	constexpr uint32_t JOIN_TIMEOUT_MS = 25000;			// A new network has this long to connect
	constexpr uint32_t TRY_BUILT_IN_AFTER_MS = 120000;	// Saved network down this long: take turns with the built-in one

	struct Creds
	{
		char name[sizeof(Settings::deviceName)];
		char ssid[net::SSID_SIZE];
		char password[net::PASSWORD_SIZE];
	};

	Creds active{};			// The network we belong on (saved, else built-in) and the device name
	Creds attempt{};		// What WiFi.begin() was last given
	Creds trial{};			// join(): being tried
	char appliedName[sizeof(Settings::deviceName)] = "";
	char otaName[sizeof(Settings::deviceName)] = "";

	net::Join joinStatus = net::Join::none;
	uint32_t joinStartedAt = 0;

	bool otaStarted = false;
	bool otaActive = false;
	bool wasConnected = false;
	bool everConnected = false;			// Since this start
	bool nextIsBuiltIn = false;
	uint32_t lostAt = 0;
	uint32_t lastBegin = 0;

	void copyCreds(Creds& to, const char* name, const char* ssid, const char* password)
	{
		strlcpy(to.name, name, sizeof(to.name));
		strlcpy(to.ssid, ssid, sizeof(to.ssid));
		strlcpy(to.password, password, sizeof(to.password));
	}

	// The saved network if there is one, else the built-in one; the saved device name either way.
	void loadActive()
	{
		const Settings& s = settings::get();
		if (s.wifiSsid[0]) copyCreds(active, s.deviceName, s.wifiSsid, s.wifiPassword);
		else copyCreds(active, s.deviceName, WIFI_SSID, WIFI_PASSWORD);
	}

	void startOta()
	{
		ArduinoOTA.setHostname(appliedName);	// Also starts mDNS as <name>.local
		ArduinoOTA.setPassword(OTA_PASSWORD);
		ArduinoOTA.setRebootOnSuccess(true);
		ArduinoOTA.onStart([]() {
			otaActive = true;
			LOGF("OTA update starting");
			display::showOta("Receiving...", 0);
		});
		ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
			static int lastPercent = -1;
			const int percent = total ? static_cast<int>((done * 100ULL) / total) : 0;
			if (percent != lastPercent && percent % 5 == 0)
			{
				lastPercent = percent;
				display::showOta("Receiving...", percent);
			}
		});
		ArduinoOTA.onEnd([]() { display::showOta("Done - rebooting", 100); });
		ArduinoOTA.onError([](ota_error_t error) {
			otaActive = false;
			const char* reason = error == OTA_AUTH_ERROR ? "Auth failed" : error == OTA_BEGIN_ERROR ? "Begin failed"
							   : error == OTA_CONNECT_ERROR ? "Connect failed" : error == OTA_RECEIVE_ERROR ? "Receive failed"
							   : error == OTA_END_ERROR ? "End failed" : "Unknown error";
			LOGF("OTA error: %s", reason);
			display::showOta(reason, -1);
		});
		ArduinoOTA.begin();
		otaStarted = true;
		strlcpy(otaName, appliedName, sizeof(otaName));
		LOGF("OTA ready: %s.local", appliedName);
	}

	// (Re)connect.  A new device name goes to the DHCP server with the next request.
	void beginStation(const Creds& c)
	{
		if (strcmp(c.name, appliedName) != 0)
		{
			strlcpy(appliedName, c.name, sizeof(appliedName));
			WiFi.setHostname(appliedName);			// For interfaces started from now on
			WiFi.STA.setHostname(appliedName);		// The running one
		}
		attempt = c;
		WiFi.disconnect();
		WiFi.begin(c.ssid, c.password);
		lastBegin = millis();
	}

	void commitTrial()
	{
		Settings& s = settings::get();
		strlcpy(s.deviceName, trial.name, sizeof(s.deviceName));
		strlcpy(s.wifiSsid, trial.ssid, sizeof(s.wifiSsid));
		strlcpy(s.wifiPassword, trial.password, sizeof(s.wifiPassword));
		settings::save();
		active = trial;
		joinStatus = net::Join::joined;
		LOGF("WiFi: joined %s as %s - saved", trial.ssid, trial.name);
	}
}

namespace net
{
	void begin()
	{
		loadActive();
		strlcpy(appliedName, active.name, sizeof(appliedName));
		// The hostname must be set before the station interface starts.
		WiFi.setHostname(appliedName);
		WiFi.mode(WIFI_STA);
		WiFi.setSleep(false);
		WiFi.setAutoReconnect(true);
		WiFi.setScanTimeout(10000);		// A scan never holds the panel up for long
		attempt = active;
		WiFi.begin(active.ssid, active.password);
		lastBegin = lostAt = millis();
		LOGF("WiFi: connecting to %s%s as %s", active.ssid, hasSaved() ? "" : " (built-in)", active.name);
	}

	void loop()
	{
		const bool connected = WiFi.status() == WL_CONNECTED;
		const uint32_t now = millis();

		if (connected && !wasConnected)
		{
			LOGF("WiFi connected to %s, IP %s, RSSI %d", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
			if (!otaStarted)
			{
				startOta();
			}
		}
		else if (!connected && wasConnected)
		{
			LOGF("WiFi lost");
			lostAt = now;
		}
		wasConnected = connected;
		everConnected = everConnected || connected;

		// A renamed device: answer to the new <name>.local (mDNS, which OTA also uses).
		if (connected && otaStarted && strcmp(otaName, appliedName) != 0)
		{
			ArduinoOTA.setHostname(appliedName);
			const esp_err_t err = mdns_hostname_set(appliedName);
			mdns_instance_name_set(appliedName);
			strlcpy(otaName, appliedName, sizeof(otaName));
			LOGF("mDNS: now %s.local%s", appliedName, err == ESP_OK ? "" : " (failed)");
		}

		if (joinStatus == Join::trying)
		{
			if (connected && strcmp(WiFi.SSID().c_str(), trial.ssid) == 0)
			{
				commitTrial();
			}
			else if (now - joinStartedAt >= JOIN_TIMEOUT_MS)
			{
				joinStatus = Join::failed;
				LOGF("WiFi: couldn't join %s - back to %s", trial.ssid, active.ssid);
				beginStation(active);
				lostAt = now;
			}
		}
		else if (!connected)
		{
			if (now - lastBegin >= WIFI_REBEGIN_MS)
			{
				// Down a while with a saved network: take turns with the built-in one.
				const bool builtInDiffers = hasSaved() && (strcmp(active.ssid, WIFI_SSID) != 0 || strcmp(active.password, WIFI_PASSWORD) != 0);
				nextIsBuiltIn = builtInDiffers && now - lostAt >= TRY_BUILT_IN_AFTER_MS ? !nextIsBuiltIn : false;
				Creds c = active;
				if (nextIsBuiltIn)
				{
					copyCreds(c, active.name, WIFI_SSID, WIFI_PASSWORD);
					LOGF("WiFi: %s unreachable - trying the built-in network %s", active.ssid, WIFI_SSID);
				}
				beginStation(c);
			}
			// A restart can unstick a hung WiFi stack - but only if WiFi worked since this start (a network
			// that isn't there won't appear after a restart, and the box works without it), and not while
			// someone is using the panel (they may be typing in new details).
			if (WIFI_DOWN_RESTART_MINUTES > 0 && everConnected && now - lostAt >= WIFI_DOWN_RESTART_MINUTES * 60000UL &&
				ui::msSinceKey() >= 5 * 60000UL)
			{
				LOGF("WiFi down for %lu minutes - restarting", static_cast<unsigned long>(WIFI_DOWN_RESTART_MINUTES));
				ESP.restart();
			}
		}
		serviceOta();
	}

	void serviceOta()
	{
		if (otaStarted)
		{
			ArduinoOTA.handle();
		}
	}

	bool wifiConnected() { return WiFi.status() == WL_CONNECTED; }
	bool otaInProgress() { return otaActive; }

	const char* hostname() { return appliedName; }
	const char* ssid() { return attempt.ssid; }
	const char* builtInSsid() { return WIFI_SSID; }
	bool hasSaved() { return settings::get().wifiSsid[0] != '\0'; }
	bool onBuiltIn() { return strcmp(attempt.ssid, WIFI_SSID) == 0 && strcmp(attempt.password, WIFI_PASSWORD) == 0; }

	uint8_t scan(Network* out, uint8_t max)
	{
		// While it's trying to connect (wrong details, network gone) the radio won't scan: stop
		// trying first, and hold off the next attempt for a while.
		if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
		int16_t found = WiFi.scanNetworks(false, false);
		if (found < 0)
		{
			WiFi.disconnect();
			delay(200);
			found = WiFi.scanNetworks(false, false);
		}
		lastBegin = millis();
		if (found < 0) LOGF("WiFi: scan failed");
		uint8_t count = 0;
		for (int16_t i = 0; i < found; i++)
		{
			const String name = WiFi.SSID(i);
			if (name.length() == 0 || name.length() >= SSID_SIZE) continue;		// Hidden, or too long
			const int8_t rssi = static_cast<int8_t>(WiFi.RSSI(i));
			int16_t same = -1;
			for (uint8_t j = 0; j < count; j++) if (strcmp(out[j].ssid, name.c_str()) == 0) same = j;
			if (same >= 0)
			{
				if (rssi > out[same].rssi) out[same].rssi = rssi;	// Several access points, one name
				continue;
			}
			if (count >= max) continue;
			strlcpy(out[count].ssid, name.c_str(), SSID_SIZE);
			out[count].rssi = rssi;
			out[count].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
			count++;
		}
		WiFi.scanDelete();
		for (uint8_t i = 1; i < count; i++)		// Strongest first
		{
			for (uint8_t j = i; j > 0 && out[j].rssi > out[j - 1].rssi; j--)
			{
				const Network t = out[j];
				out[j] = out[j - 1];
				out[j - 1] = t;
			}
		}
		return count;
	}

	void join(const char* name, const char* ssid, const char* password)
	{
		copyCreds(trial, settings::validDeviceName(name) ? name : active.name, ssid,
				  password ? password : (strcmp(ssid, attempt.ssid) == 0 ? attempt.password : ""));
		joinStatus = Join::trying;
		joinStartedAt = millis();
		LOGF("WiFi: trying %s as %s (back to %s if it fails)", trial.ssid, trial.name, active.ssid);
		beginStation(trial);
	}

	Join joinState() { return joinStatus; }
	uint32_t joinSeconds() { return (millis() - joinStartedAt) / 1000; }
	const char* joinSsid() { return trial.ssid; }

	void forget()
	{
		Settings& s = settings::get();
		s.wifiSsid[0] = '\0';
		s.wifiPassword[0] = '\0';
		strlcpy(s.deviceName, DEVICE_NAME, sizeof(s.deviceName));
		settings::save();
		loadActive();
		joinStatus = Join::none;
		LOGF("WiFi: saved network and name cleared - back to %s on the built-in network %s", active.name, active.ssid);
		beginStation(active);
		lostAt = millis();
	}
}
