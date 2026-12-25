#pragma once

#include "ClipItem.h"

#include <QMainWindow>
#include <QVector>

class ApiClient;
class ClipboardSync;
class QAction;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPoint;
class QPushButton;
class QScrollArea;
class QSystemTrayIcon;
class QTimer;
class SpinToolButton;
class QVBoxLayout;
class QWidget;

// 主窗口：左栏设备列表 + 右栏剪贴板记录卡片流，与网页端布局一致；常驻系统托盘
class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	explicit MainWindow(QWidget *parent = nullptr);
	// 已有实例被再次启动时调用：从托盘/最小化恢复并置前
	void bringToFront();

protected:
	void closeEvent(QCloseEvent *event) override;

private:
	enum class ViewMode { Browse, Compose };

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
	void clearSearch(bool reload = true);
	void refreshList();
	void updateHeader();
	void enterComposeMode();
	void exitComposeMode();
	void saveCompose();
	void showStatus(const QString &text);
	ClipItem itemById(qint64 id) const;
	QString deviceFilter() const;
	QString deviceFilterId() const;
	void copyItem(qint64 id);
	void exportItem(qint64 id);
	void deleteItem(qint64 id);
	void clearVisible();
	void openDevices();
	void openSettings();
	void openAccount();
	void updateUserButton();
	void doLogout();
	void setSyncEnabled(bool enabled);
	void updateSyncAction();
	void startHeartbeat();

	ApiClient *m_api;
	ClipboardSync *m_sync;
	QSystemTrayIcon *m_tray = nullptr;
	QAction *m_syncAction = nullptr;

	ViewMode m_mode = ViewMode::Browse;
	QLabel *m_deviceCountLabel = nullptr;
	QListWidget *m_deviceList = nullptr;
	SpinToolButton *m_refreshButton = nullptr;

	QLabel *m_histTitle = nullptr;
	QLabel *m_histMeta = nullptr;
	QPushButton *m_readClipButton = nullptr;
	QPushButton *m_newButton = nullptr;
	QPushButton *m_userButton = nullptr;
	QLineEdit *m_search = nullptr;
	QTimer *m_searchTimer = nullptr;

	QScrollArea *m_cardsScroll = nullptr;
	QWidget *m_cardsHost = nullptr;
	QVBoxLayout *m_cardsLayout = nullptr;
	QWidget *m_composeWidget = nullptr;
	QPlainTextEdit *m_composeEdit = nullptr;
	QLabel *m_composeCount = nullptr;

	QWidget *m_browseFoot = nullptr;
	QPushButton *m_clearButton = nullptr;
	QWidget *m_composeFoot = nullptr;

	QTimer *m_heartbeatTimer = nullptr;
	QVector<ClipItem> m_items;
	QString m_currentSessionId;
	QString m_currentDeviceName;
	QString m_currentDeviceId;
	qint64 m_before = 0;
	int m_historyRequestId = 0;
	bool m_hasMore = false;
	bool m_quitting = false;
};
