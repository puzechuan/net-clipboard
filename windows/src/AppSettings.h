#pragma once

#include <QSettings>
#include <QString>

// 本地配置：QSettings(IniFormat, UserScope)，默认位于
// %APPDATA%/ZETAI/ZETAIClipboard.ini
class AppSettings {
public:
	static AppSettings &instance();

	QString server() const;
	void setServer(const QString &value);

	QString token() const;
	void setToken(const QString &value);
	QString username() const;
	void setUsername(const QString &value);

	QString deviceName() const;
	void setDeviceName(const QString &value);
	static QString defaultDeviceName();

	// 本机设备 ID：首次启动时用 UUID 生成并持久化，用于服务端区分同名设备
	QString deviceId() const;
	QString regenerateDeviceId();

	bool autoUpload() const;      // 本机剪贴板变化自动上传
	void setAutoUpload(bool value);
	bool autoDownload() const;    // 远端新内容自动写回本机剪贴板
	void setAutoDownload(bool value);
	int pollSeconds() const;      // 轮询间隔（秒）
	void setPollSeconds(int value);
	int maxContentLength() const;  // 服务端 /api/config 下发的单条长度上限
	void setMaxContentLength(int value);
	bool minimizeToTray() const;
	void setMinimizeToTray(bool value);
	bool autoStart() const;       // 开机自启（注册表 Run 键）
	void setAutoStart(bool value);

	qint64 lastSeenId() const;    // 已处理的最新记录 id，用于 ?after= 轮询
	void setLastSeenId(qint64 value);
	void resetLastSeenId();

	bool isLoggedIn() const;
	void clearSession();

private:
	AppSettings();
	mutable QSettings m_settings;
};
