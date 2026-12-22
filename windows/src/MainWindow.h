#pragma once

#include "ClipItem.h"

#include <QMainWindow>
#include <QVector>

class ApiClient;
class ClipboardSync;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSystemTrayIcon;
class QAction;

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
	void loadDevices();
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

	ApiClient *m_api;
	ClipboardSync *m_sync;
	QSystemTrayIcon *m_tray = nullptr;
	QAction *m_syncAction = nullptr;

	QLabel *m_statusLabel = nullptr;
	QLineEdit *m_search = nullptr;
	QComboBox *m_deviceCombo = nullptr;
	QPushButton *m_refreshButton = nullptr;
	QPushButton *m_pushButton = nullptr;
	QPushButton *m_manageDevicesButton = nullptr;
	QPushButton *m_settingsButton = nullptr;
	QPushButton *m_logoutButton = nullptr;
	QListWidget *m_list = nullptr;
	QPushButton *m_moreButton = nullptr;
	QPushButton *m_clearButton = nullptr;
	QLabel *m_meta = nullptr;
	QPlainTextEdit *m_detail = nullptr;
	QPushButton *m_copyButton = nullptr;
	QPushButton *m_exportButton = nullptr;
	QPushButton *m_deleteButton = nullptr;

	QVector<ClipItem> m_items;
	qint64 m_before = 0;
	bool m_hasMore = false;
	bool m_loading = false;
	bool m_quitting = false;
};
