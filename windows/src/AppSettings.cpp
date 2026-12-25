#include "AppSettings.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QSysInfo>
#include <QUuid>

namespace {
constexpr const char *KEY_SERVER = "server";
constexpr const char *KEY_TOKEN = "token";
constexpr const char *KEY_USERNAME = "username";
constexpr const char *KEY_DEVICE = "device";
constexpr const char *KEY_DEVICE_ID = "deviceId";
constexpr const char *KEY_AUTO_UPLOAD = "autoUpload";
constexpr const char *KEY_AUTO_DOWNLOAD = "autoDownload";
constexpr const char *KEY_POLL_SECONDS = "pollSeconds";
constexpr const char *KEY_MAX_LENGTH = "maxContentLength";
constexpr const char *KEY_MINIMIZE = "minimizeToTray";
constexpr const char *KEY_LAST_SEEN = "lastSeenId";
const QString RUN_KEY =
	QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
const QString RUN_NAME = QStringLiteral("ZETAIClipboard");
}

AppSettings::AppSettings()
	: m_settings(QSettings::IniFormat, QSettings::UserScope,
				 QStringLiteral("ZETAI"), QStringLiteral("ZETAIClipboard")) {}

AppSettings &AppSettings::instance() {
	static AppSettings settings;
	return settings;
}

QString AppSettings::defaultDeviceName() {
	const QString host = QSysInfo::machineHostName().trimmed();
	return host.isEmpty() ? QStringLiteral("Windows 桌面") : QStringLiteral("Windows · ") + host;
}

QString AppSettings::server() const {
	QString value = m_settings.value(KEY_SERVER, QStringLiteral("https://clipboard.zetai.site"))
						.toString()
						.trimmed();
	while (value.endsWith(QLatin1Char('/')) && value.size() > 1) value.chop(1);
	return value;
}

void AppSettings::setServer(const QString &value) {
	QString v = value.trimmed();
	while (v.endsWith(QLatin1Char('/')) && v.size() > 1) v.chop(1);
	m_settings.setValue(KEY_SERVER, v);
	m_settings.sync();
}

QString AppSettings::token() const { return m_settings.value(KEY_TOKEN).toString(); }
void AppSettings::setToken(const QString &value) {
	m_settings.setValue(KEY_TOKEN, value);
	m_settings.sync();
}
QString AppSettings::username() const { return m_settings.value(KEY_USERNAME).toString(); }
void AppSettings::setUsername(const QString &value) {
	m_settings.setValue(KEY_USERNAME, value);
	m_settings.sync();
}

QString AppSettings::deviceName() const {
	return m_settings.value(KEY_DEVICE).toString().isEmpty() ? defaultDeviceName()
															 : m_settings.value(KEY_DEVICE).toString();
}
void AppSettings::setDeviceName(const QString &value) {
	m_settings.setValue(KEY_DEVICE, value);
	m_settings.sync();
}

QString AppSettings::deviceId() const {
	QString value = m_settings.value(KEY_DEVICE_ID).toString().trimmed();
	if (value.isEmpty()) {
		value = QUuid::createUuid().toString(QUuid::WithoutBraces);
		m_settings.setValue(KEY_DEVICE_ID, value);
		m_settings.sync();
	}
	return value;
}

QString AppSettings::regenerateDeviceId() {
	const QString value = QUuid::createUuid().toString(QUuid::WithoutBraces);
	m_settings.setValue(KEY_DEVICE_ID, value);
	m_settings.sync();
	return value;
}

bool AppSettings::autoUpload() const { return m_settings.value(KEY_AUTO_UPLOAD, true).toBool(); }
void AppSettings::setAutoUpload(bool value) { m_settings.setValue(KEY_AUTO_UPLOAD, value); m_settings.sync(); }
bool AppSettings::autoDownload() const { return m_settings.value(KEY_AUTO_DOWNLOAD, true).toBool(); }
void AppSettings::setAutoDownload(bool value) { m_settings.setValue(KEY_AUTO_DOWNLOAD, value); m_settings.sync(); }
int AppSettings::pollSeconds() const {
	const int value = m_settings.value(KEY_POLL_SECONDS, 5).toInt();
	return value < 1 ? 1 : (value > 300 ? 300 : value);
}
void AppSettings::setPollSeconds(int value) { m_settings.setValue(KEY_POLL_SECONDS, value); m_settings.sync(); }
int AppSettings::maxContentLength() const {
	const int value = m_settings.value(KEY_MAX_LENGTH, 100000).toInt();
	return value > 0 ? value : 100000;
}
void AppSettings::setMaxContentLength(int value) {
	m_settings.setValue(KEY_MAX_LENGTH, value > 0 ? value : 100000);
	m_settings.sync();
}
bool AppSettings::minimizeToTray() const { return m_settings.value(KEY_MINIMIZE, true).toBool(); }
void AppSettings::setMinimizeToTray(bool value) { m_settings.setValue(KEY_MINIMIZE, value); m_settings.sync(); }

bool AppSettings::autoStart() const {
	QSettings run(RUN_KEY, QSettings::NativeFormat);
	return run.contains(RUN_NAME);
}
void AppSettings::setAutoStart(bool value) {
	QSettings run(RUN_KEY, QSettings::NativeFormat);
	if (value) {
		const QString exe = QCoreApplication::applicationFilePath();
		run.setValue(RUN_NAME, QStringLiteral("\"") + QFileInfo(exe).absoluteFilePath().replace(QLatin1Char('/'), QLatin1Char('\\')) + QStringLiteral("\""));
	} else {
		run.remove(RUN_NAME);
	}
	run.sync();
}

qint64 AppSettings::lastSeenId() const {
	return m_settings.value(KEY_LAST_SEEN, 0).toLongLong();
}
void AppSettings::setLastSeenId(qint64 value) {
	if (value > lastSeenId()) m_settings.setValue(KEY_LAST_SEEN, value);
	m_settings.sync();
}

void AppSettings::resetLastSeenId() {
	m_settings.setValue(KEY_LAST_SEEN, 0);
	m_settings.sync();
}

bool AppSettings::isLoggedIn() const { return !server().isEmpty() && !token().isEmpty(); }
void AppSettings::clearSession() {
	setToken(QString());
	setUsername(QString());
	m_settings.setValue(KEY_LAST_SEEN, 0);
	m_settings.sync();
}
