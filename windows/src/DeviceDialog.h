#pragma once

#include <QDialog>
#include <QVector>

class ApiClient;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QWidget;

struct SessionRow {
	QString id;
	QString device;
	QString client;
	QString username;
	QString ip;
	QString createdAt;
	QString expiresAt;
	QString lastActiveAt;
	bool current = false;
};

// 已登录设备管理：卡片式布局与网页版控制台一致；移除设备会连带清理该设备剪贴板记录。
class DeviceDialog : public QDialog {
	Q_OBJECT
public:
	explicit DeviceDialog(ApiClient *api, QWidget *parent = nullptr);

signals:
	void devicesChanged();

private:
	void load(int page = 1);
	void renderRows();
	void revoke(const QString &sessionId, const QString &deviceName);
	void revokeOthers();
	void setBusy(bool busy);
	void updatePager();
	QWidget *createRowWidget(const SessionRow &row);

	ApiClient *m_api = nullptr;
	QLabel *m_countBadge = nullptr;
	QLabel *m_messageLabel = nullptr;
	QLabel *m_pagerInfo = nullptr;
	QLabel *m_pagerPage = nullptr;
	QPushButton *m_refreshButton = nullptr;
	QPushButton *m_removeOthersButton = nullptr;
	QPushButton *m_prevButton = nullptr;
	QPushButton *m_nextButton = nullptr;
	QScrollArea *m_scroll = nullptr;
	QVBoxLayout *m_rowsLayout = nullptr;
	QVector<SessionRow> m_rows;
	int m_page = 1;
	int m_total = 0;
	int m_totalPages = 1;
	bool m_busy = false;
};
