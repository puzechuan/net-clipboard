#pragma once

#include <QDialog>
#include <QJsonObject>

class ApiClient;
class QLabel;
class QLineEdit;
class QPushButton;

// 仅支持登录；找回密码与注册通过链接在浏览器打开网页端
class LoginDialog : public QDialog {
	Q_OBJECT
public:
	explicit LoginDialog(ApiClient *api, QWidget *parent = nullptr);

private:
	void setupUi();
	void testServer();
	void doLogin();
	void openExternalPage(const QString &path);
	void updateLinks();
	QString baseUrl() const;
	void setBusy(bool busy, const QString &hint);
	void saveSession(const QJsonObject &data);
	void applyConfig(const QJsonObject &config);

	ApiClient *m_api;
	QLineEdit *m_server = nullptr;
	QLineEdit *m_device = nullptr;
	QLineEdit *m_username = nullptr;
	QLineEdit *m_password = nullptr;
	QLabel *m_hint = nullptr;
	QPushButton *m_testButton = nullptr;
	QPushButton *m_loginButton = nullptr;
	QPushButton *m_forgotLink = nullptr;
	QPushButton *m_registerLink = nullptr;
	QLabel *m_linkDot = nullptr;
	bool m_busy = false;
	bool m_retriedDevice = false;
};
