#pragma once

#include "ClipItem.h"

#include <QMainWindow>
#include <QVector>

class ApiClient;
class ClipboardSync;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSystemTrayIcon;
class QAction;
class QToolButton;
class QPoint;
class QTimer;

// 主窗口：左栏历史列表 + 右栏详情，常驻系统托盘，负责登录态与同步生命周期
class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	explicit MainWindow(QWidget *parent = nullptr);

protected:
	void closeEvent(QCloseEvent *event) override;

private:
	void setupUi();
	void setupTray();
	void showLogin();
	void refreshConfig();
	void onLoggedIn();
	void onSessionExpired();
	void loadDevices(bool reloadHistory = true);
	void showDeviceMenu(const QPoint &pos);
	void removeDeviceSessions(const QString &deviceName, const QStringList &sessionIds);
	void loadHistory(bool reset);
	void refreshList();
	void addListItem(const ClipItem &item);
	ClipItem selectedItem() const;
	QString deviceFilter() const;
	void copySelected();
	void exportSelected();
	void deleteSelected();
	void clearVisible();
	void openDevices();
	void openSettings();
	void doLogout();
	void setSyncEnabled(bool enabled);
	void updateSyncAction();
	void startHeartbeat();

	ApiClient *m_api;
	ClipboardSync *m_sync;
	QSystemTrayIcon *m_tray = nullptr;
	QAction *m_syncAction = nullptr;

	QLabel *m_statusLabel = nullptr;
	QLineEdit *m_search = nullptr;
	QTimer *m_searchTimer = nullptr;
	QTimer *m_heartbeatTimer = nullptr;
	QListWidget *m_deviceList = nullptr;
	QLabel *m_deviceCountLabel = nullptr;
	QPushButton *m_refreshButton = nullptr;
	QPushButton *m_pushButton = nullptr;
	QToolButton *m_moreButtonTop = nullptr;
	QListWidget *m_list = nullptr;
	QPushButton *m_moreButton = nullptr;
	QPushButton *m_clearButton = nullptr;
	QLabel *m_meta = nullptr;
	QPlainTextEdit *m_detail = nullptr;
	QPushButton *m_copyButton = nullptr;
	QPushButton *m_exportButton = nullptr;
	QPushButton *m_deleteButton = nullptr;

	QVector<ClipItem> m_items;
	QString m_currentSessionId;
	qint64 m_before = 0;
	int m_historyRequestId = 0;
	bool m_hasMore = false;
	bool m_quitting = false;
};
