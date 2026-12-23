#pragma once

#include <QDialog>
#include <QVector>

class ApiClient;
class QLabel;
class QListWidget;
class QPushButton;

struct SessionRow {
	QString id;
	QString device;
	QString client;
	QString ip;
	QString createdAt;
	QString lastActiveAt;
	bool current = false;
};

// 已登录设备管理：移除设备会连带清理该设备的剪贴板记录（同名设备仍有活跃会话时保留）。
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	explicit DeviceDialog(ApiClient *api, QWidget *parent = nullptr);

signals:
	void devicesChanged();

private:
	void load();
	void revokeSelected();
	void revokeOthers();
	void setBusy(bool busy);
	void updateButtons();

	ApiClient *m_api;
	QLabel *m_hint = nullptr;
	QListWidget *m_list = nullptr;
	QPushButton *m_refreshButton = nullptr;
	QPushButton *m_removeButton = nullptr;
	QPushButton *m_removeOthersButton = nullptr;
	QVector<SessionRow> m_rows;
	bool m_busy = false;
};
